#pragma once

#include "Move.h"
#include "MoveHelper.h"
#include "PawnCache.h"
#include "TranspositionTable.h"
#include "defines.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

// Per-thread correction history: how far completed main searches land from the static evaluation,
// learnt online per [side to move][pawn structure] and added to the eval reverse and frontier futility
// read, and with correction_history_qsearch to quiescence's stand-pat. Every read and write is behind SearchTuning's correction_history_enabled.
//
// Its samples are search bounds the current pruning produced, not pure eval error, so the table is
// cleared with a new game and on SetTuning(), never aged. No tag: a slot collision shares a
// correction, which only blurs it.
class CorrectionHistory {
  public:
	// clang-format off
	static constexpr int     kSlotBits     = 14;              // 16384 slots per side: int16_t [2][16384], 64 KiB
	static constexpr int32_t kLimit        = 1024;            // |entry| <= kLimit, the gravity bound
	static constexpr int32_t kBonusMax     = 256;             // one update moves at most a quarter of the range
	static constexpr int32_t kBonusDivisor = 8;               // a 100 cp residual at depth 3 is a bonus of 37
	// clang-format on
	// The grain is SearchTuning's correction_history_grain: correction = entry / grain, truncated, so at
	// most kLimit / grain cp. At grain 16 (64 cp) a correction stays below the smallest margin it shifts
	// (reverse futility's 100 cp at depth 1); at 8 (128 cp) it can prune a node by itself.
	// entry * |bonus| <= 1024 * 256 fits int32_t.
	static constexpr std::size_t kSlots = std::size_t{1} << kSlotBits;
	static_assert(kLimit <= INT16_MAX && kBonusMax <= kLimit);

	// Centipawns to add to the side-to-move-relative static eval; |result| <= kLimit / grain.
	int correction(eColor side, BITBOARD white_pawns, BITBOARD black_pawns, int grain) const noexcept
	{
		assert(grain >= 1);
		return table_[side][slot(white_pawns, black_pawns)] / grain;
	}

	// The stored entry, |entry| <= kLimit; correction() is it divided by the grain.
	int entry(eColor side, BITBOARD white_pawns, BITBOARD black_pawns) const noexcept
	{
		return table_[side][slot(white_pawns, black_pawns)];
	}

	// residual is best_value minus the CORRECTED eval, not the raw one. Fed the raw error, gravity's fixed
	// point E[delta - entry * |delta| / L] = 0 sits at L * E[d] / E|d|: a signal-to-noise ratio of the
	// bonuses, not the bias's size, which saturates once every sample shares a sign. Fed the residual it
	// integrates towards the bias with feedback, still shrunk by the gravity term: at fixed depth, no
	// clipping and no rounding, the correction settles near bias / (1 + grain * E|r| / L), about 0.39 of
	// the bias at grain 16 and a mean |residual| of 100 cp, 0.56 at grain 8. With stand-pat correction on,
	// quiescence leaves carry the same slot's correction and the residual stops shrinking it. Depth weights, the bonus clip, truncation and pvs()'s
	// per-frame cache all move that, so it is an illustration, not a forecast. depth is the frame's
	// post-IIR depth, the one its TT entry claims.
	void update(eColor side, BITBOARD white_pawns, BITBOARD black_pawns, int residual, int depth) noexcept
	{
		assert(depth >= 1 && depth <= MAX_PLY);
		assert(std::abs(residual) < 2 * GameValues::Mate);
		const int32_t bonus = std::clamp(residual * depth / kBonusDivisor, -kBonusMax, kBonusMax);
		int16_t& entry = table_[side][slot(white_pawns, black_pawns)];
		const int32_t value = entry;
		// The gravity rule ThreadData::apply_history() uses: |value|, |bonus| <= kLimit keep the result in
		// [-kLimit, kLimit].
		entry = static_cast<int16_t>(value + bonus - value * std::abs(bonus) / kLimit);
	}

	void clear() noexcept
	{
		for (auto& side : table_)
			side.fill(0);
	}

	bool operator==(const CorrectionHistory&) const = default;

  private:
	static std::size_t slot(BITBOARD white_pawns, BITBOARD black_pawns) noexcept
	{
		return static_cast<std::size_t>(pawn_structure_hash(white_pawns, black_pawns) >> (64 - kSlotBits));
	}

	std::array<std::array<int16_t, kSlots>, NUM_COLORS> table_{};
};

// Whether a completed pvs() frame may teach the table. Sited at pvs()'s end-of-node classification,
// below the per-move abort guard, so an aborted frame never reaches it. raw_is_draw_score: the raw eval
// equals draw_score(), a settled dead draw that is no estimate to correct (and pawnless dead draws all
// share one slot).
//
// The sign gate measures the error against the CORRECTED eval: EXACT always, LOWER only above it, UPPER
// only below it. Frontier futility's fail-low floor is corrected eval + margin >= the corrected eval
// under UPPER, so the strict test always rejects a frame's own floor. The LMP / SEE alpha floors pass
// when alpha lies below the corrected eval, the same selective claim the TT stores from that frame.
//
// The best move is tested only above alpha. pvs() sets best_move on value > best_value, so at a
// fail-low ties keep the first move searched -- the hash move or the best capture -- and a capture test
// there would reject nearly every fail-low in a position with a capture, biasing the table upward.
//
// The guarantee stops at the frame: a child pruned on its own correction returns a bound this frame
// learns from, and quiescence can take a MAIN bound an earlier corrected search stored. The table
// learns these policy-dependent bounds; the lab measures the combined heuristic. With
// correction_history_qsearch a child's corrected stand-pat also feeds this frame's best_value, so the
// residual no longer shrinks as the entry grows, and a steady bias can drive a slot to its cap.
inline bool correction_update_allowed(bool enabled, bool eval_known, bool raw_is_draw_score, bool in_check,
                                      bool any_exclusion, BoundType bound, const Move& best_move, int best_value,
                                      int corrected_eval) noexcept
{
	if (!enabled || !eval_known || raw_is_draw_score || in_check || any_exclusion)
		return false;
	if (bound != BoundType::UPPER && (MoveHelper::IsCapture(best_move) || MoveHelper::IsPromote(best_move)))
		return false;
	if (std::abs(best_value) >= GameValues::Mate_Threshold)
		return false;
	switch (bound) {
	case BoundType::EXACT:
		return true;
	case BoundType::LOWER:
		return best_value > corrected_eval;
	case BoundType::UPPER:
		return best_value < corrected_eval;
	}
	return false;
}
