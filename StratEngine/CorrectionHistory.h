#pragma once

#include "Move.h"
#include "MoveHelper.h"
#include "PawnCache.h"
#include "Sort.h"
#include "TranspositionTable.h"
#include "defines.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>

// The weight of each table beside the pawn one, in CorrectionHistory::kWeightScale units. 0 leaves that
// table unread and untaught, and computes no key for it. A struct because two adjacent int parameters
// swap without a warning.
struct CorrectionWeights {
	int non_pawn = 0;
	int continuation = 0;
	int minor = 0;
};

// Per-thread correction history: how far completed main searches land from the static evaluation,
// learnt online per side to move and added to the eval reverse and frontier futility read, and with
// correction_history_qsearch to quiescence's stand-pat. Every read and write is behind SearchTuning's
// correction_history_enabled.
//
// The position-keyed tables are each indexed by [side to move][key]. One is keyed on pawn structure. With
// a non-zero correction_history_non_pawn_weight two more are keyed on each colour's non-pawn pieces (king
// included), which can learn error from piece placement that averages out inside a pawn slot. With a
// non-zero correction_history_minor_weight another is keyed on both colours' knights and bishops together
// (minor_key()). With a non-zero correction_history_continuation_weight the last is keyed on the last move
// (ThreadData's cont_key), for error no position key can see, such as a threat that move made. Every
// table's entry adds to the pawn one (correction()), and every table takes the same bonus from the same
// residual (update()).
//
// Its samples are search bounds the current pruning produced, not pure eval error, so the tables are
// cleared with a new game and on SetTuning(), never aged. No tag: a slot collision shares a
// correction, which only blurs it.
class CorrectionHistory {
  public:
	// clang-format off
	static constexpr int     kSlotBits       = 14;            // 16384 slots per side: int16_t [2][16384], 64 KiB a table
	static constexpr int32_t kLimit          = 1024;          // |entry| <= kLimit, the gravity bound
	static constexpr int32_t kBonusMax       = 256;           // one update moves at most a quarter of the range
	static constexpr int32_t kBonusDivisor   = 8;             // a 100 cp residual at depth 3 is a bonus of 37
	static constexpr int32_t kWeightScale    = 128;           // a table at weight 128 counts as much as the pawn table
	static constexpr int32_t kMaxNonPawnWeight = 256;         // SearchTuning's upper bounds
	static constexpr int32_t kMaxContinuationWeight = 256;
	static constexpr int32_t kMaxMinorWeight = 256;
	// clang-format on
	// The grain is SearchTuning's correction_history_grain: correction = entry sum / grain, truncated and
	// clamped to kLimit / grain cp. At grain 16 (64 cp) a correction stays below the smallest margin it
	// shifts (reverse futility's 100 cp at depth 1); at 8 (128 cp) it can prune a node by itself, and at
	// the default 4 (256 cp) it also exceeds quiescence's 200 cp delta margin. At the minimum, 2 (512 cp),
	// it exceeds every margin that reads the corrected eval.
	// entry * |bonus| <= 1024 * 256 and kLimit * (the sum of every weight at its maximum) fit int32_t.
	static constexpr std::size_t kSlots = std::size_t{1} << kSlotBits;
	static_assert(kLimit <= INT16_MAX && kBonusMax <= kLimit);
	static_assert(int64_t{kLimit} * (kWeightScale + 2 * kMaxNonPawnWeight + kMaxContinuationWeight + kMaxMinorWeight) <=
	              INT32_MAX);

	// Centipawns to add to the side-to-move-relative static eval; |result| <= kLimit / grain. cont_key is
	// the node's ThreadData::cont_key. The other entries add w / kWeightScale each to the pawn entry rather
	// than averaging with it: a non-pawn key changes with most piece moves, so most of its reads find an
	// empty slot, and a mean would shrink the pawn correction by those zeros. Added, an empty slot costs
	// nothing, and the clamp keeps the pawn-only cap. With every weight 0 the result is the pawn entry /
	// grain exactly.
	// Forced inline into its one engine caller, corrected_static_eval(): a call per corrected eval otherwise.
	STRAT_FORCEINLINE int correction(eColor side, std::span<const BITBOARD> boards, uint16_t cont_key, int grain,
	                                 CorrectionWeights w) const noexcept
	{
		assert(grain >= 1);
		assert(w.non_pawn >= 0 && w.non_pawn <= kMaxNonPawnWeight);
		assert(w.continuation >= 0 && w.continuation <= kMaxContinuationWeight);
		assert(w.minor >= 0 && w.minor <= kMaxMinorWeight);
		const int32_t sum = position_sum(side, boards, w) + minor_term(side, boards, w.minor) +
		                    continuation_term(cont_key, w.continuation);
		const int cap = kLimit / grain;
		return std::clamp(sum / (kWeightScale * grain), -cap, cap);
	}

	// The non-pawn tables' share of correction(), before the clamp: for the profile build.
	int non_pawn_part(eColor side, std::span<const BITBOARD> boards, int grain, int non_pawn_weight) const noexcept
	{
		return non_pawn_weight * non_pawn_sum(side, boards) / (kWeightScale * grain);
	}

	// The continuation table's, likewise, but not truncated to whole cp: its mean is a few cp, so dropping
	// the fractions would bias it low.
	double continuation_part(uint16_t cont_key, int grain, int continuation_weight) const noexcept
	{
		return static_cast<double>(continuation_term(cont_key, continuation_weight)) / (kWeightScale * grain);
	}

	// The stored entries, |entry| <= kLimit.
	int pawn_entry(eColor side, std::span<const BITBOARD> boards) const noexcept
	{
		return pawn_[side][slot(pawn_key(boards))];
	}
	int non_pawn_entry(eColor side, eColor pieces, std::span<const BITBOARD> boards) const noexcept
	{
		return non_pawn_[pieces][side][slot(non_pawn_key(boards, pieces))];
	}
	int minor_entry(eColor side, std::span<const BITBOARD> boards) const noexcept
	{
		return minor_[side][slot(minor_key(boards))];
	}
	int continuation_entry(uint16_t cont_key) const noexcept
	{
		assert(cont_key < kPieceSquares);
		return continuation_[cont_key];
	}

	// residual is best_value minus the CORRECTED eval, not the raw one. Fed the raw error, gravity's fixed
	// point E[delta - entry * |delta| / L] = 0 sits at L * E[d] / E|d|: a signal-to-noise ratio of the
	// bonuses, not the bias's size, which saturates once every sample shares a sign. Fed the residual it
	// integrates towards the bias with feedback, still shrunk by the gravity term: at fixed depth, no
	// clipping and no rounding, the correction settles near bias / (1 + grain * E|r| / L), about 0.39 of
	// the bias at grain 16 and a mean |residual| of 100 cp, 0.56 at grain 8, 0.72 at grain 4. With
	// stand-pat correction on, quiescence leaves carry the same slot's correction and the residual stops
	// shrinking it. Depth weights, the bonus clip, truncation and pvs()'s per-frame cache all move that,
	// so it is an illustration, not a forecast. depth is the frame's post-IIR depth, the one its TT entry
	// claims.
	//
	// Every table with a non-zero weight takes this same bonus. The tables then share one error rather
	// than each learning all of it: a bias the pawn slot already carries leaves no residual for the
	// others. Fed residual plus its own entry, each table would learn the whole bias.
	//
	// The price is loop speed: before gravity, one unit of bonus moves the correction of the position that
	// taught it by S / grain cp, with S the sum of the weights / kWeightScale, the pawn table's 1 and the
	// non-pawn weight twice included. So turning a table on also speeds the loop, and its Elo measures
	// both effects. A table that has no key at a node leaves S there one weight lower: the continuation
	// table without a last move, the minor table without a minor piece on the board. The clamp in
	// correction() still holds the cap.
	// Forced inline: clang otherwise keeps it out of pvs(), a per-node call.
	STRAT_FORCEINLINE void update(eColor side, std::span<const BITBOARD> boards, uint16_t cont_key, int residual,
	                              int depth, CorrectionWeights w) noexcept
	{
		assert(depth >= 1 && depth <= MAX_PLY);
		assert(std::abs(residual) < 2 * GameValues::Mate);
		const int32_t bonus = std::clamp(residual * depth / kBonusDivisor, -kBonusMax, kBonusMax);
		apply(pawn_[side][slot(pawn_key(boards))], bonus);
		if (w.non_pawn != 0)
			update_non_pawn(side, boards, bonus);
		if (w.minor != 0)
			update_minor(side, boards, bonus);
		if (w.continuation != 0 && cont_key != kNoContinuation) {
			assert(cont_key < kPieceSquares);
			apply(continuation_[cont_key], bonus);
		}
	}

	void clear() noexcept
	{
		for (auto& side : pawn_)
			side.fill(0);
		for (auto& table : non_pawn_)
			for (auto& side : table)
				side.fill(0);
		continuation_.fill(0);
		for (auto& side : minor_)
			side.fill(0);
	}

	bool operator==(const CorrectionHistory&) const = default;

	// One colour's knights, bishops, rooks, queens and king, multiply-xor like pawn_structure_hash() so
	// the top bits mix every piece. Recomputed at each read rather than kept incrementally in Board:
	// that would add work to every DoMove/UndoMove, including the many nodes that never read a
	// correction.
	static uint64_t non_pawn_key(std::span<const BITBOARD> boards, eColor pieces) noexcept
	{
		const std::size_t colour = pieces;
		const uint64_t mixed = (boards[ePiece::WHITE_KNIGHT + colour] * kKnightFactor) ^
		                       (boards[ePiece::WHITE_BISHOP + colour] * kBishopFactor) ^
		                       (boards[ePiece::WHITE_ROOK + colour] * 0x165667B19E3779F9ULL) ^
		                       (boards[ePiece::WHITE_QUEEN + colour] * 0xFF51AFD7ED558CCDULL) ^
		                       (boards[ePiece::WHITE_KING + colour] * 0xC4CEB9FE1A85EC53ULL);
		return mixed * kFinalFactor;
	}

	// Both colours' knights and bishops in one key, for error from how the two sides' minor pieces stand
	// against each other, which no per-colour key can see. No kings: each king move would start a cold
	// slot, and the non-pawn keys already hold them.
	//
	// Black's products are rotated so that the key tells the colours apart. The rotation must be odd: at
	// 32, swapping the colours leaves the key unchanged for some real placements. The factors are
	// non_pawn_key()'s, so the compiler can reuse its products.
	static uint64_t minor_key(std::span<const BITBOARD> boards) noexcept
	{
		const uint64_t white =
		    (boards[ePiece::WHITE_KNIGHT] * kKnightFactor) ^ (boards[ePiece::WHITE_BISHOP] * kBishopFactor);
		const uint64_t black =
		    (boards[ePiece::BLACK_KNIGHT] * kKnightFactor) ^ (boards[ePiece::BLACK_BISHOP] * kBishopFactor);
		return (white ^ std::rotl(black, 29)) * kFinalFactor;
	}

  private:
	using Table = std::array<std::array<int16_t, kSlots>, NUM_COLORS>;

	static constexpr uint64_t kKnightFactor = 0x9E3779B97F4A7C15ULL;
	static constexpr uint64_t kBishopFactor = 0xC2B2AE3D27D4EB4FULL;
	static constexpr uint64_t kFinalFactor = 0xD6E8FEB86659FD93ULL;

	int32_t non_pawn_sum(eColor side, std::span<const BITBOARD> boards) const noexcept
	{
		return non_pawn_entry(side, WHITE, boards) + non_pawn_entry(side, BLACK, boards);
	}

	// The pawn and non-pawn tables' weighted sum, in kWeightScale units of an entry.
	int32_t position_sum(eColor side, std::span<const BITBOARD> boards, CorrectionWeights w) const noexcept
	{
		const int32_t pawn = kWeightScale * pawn_entry(side, boards);
		return w.non_pawn == 0 ? pawn : pawn + w.non_pawn * non_pawn_sum(side, boards);
	}

	// Without a knight or bishop the minor table is neither read nor taught: every such ending has key 0, so
	// one slot would pool them all. Asked of the boards, not the key, which a position with minors can share.
	static bool has_minor_piece(std::span<const BITBOARD> boards) noexcept
	{
		return (boards[ePiece::WHITE_KNIGHT] | boards[ePiece::BLACK_KNIGHT] | boards[ePiece::WHITE_BISHOP] |
		        boards[ePiece::BLACK_BISHOP]) != 0;
	}

	// The minor table's weighted entry, same units; 0 where it is skipped.
	int32_t minor_term(eColor side, std::span<const BITBOARD> boards, int weight) const noexcept
	{
		return weight == 0 || !has_minor_piece(boards) ? 0 : weight * minor_entry(side, boards);
	}

	// The last move's weighted entry, same units; 0 where no last move is recorded.
	int32_t continuation_term(uint16_t cont_key, int weight) const noexcept
	{
		return weight == 0 || cont_key == kNoContinuation ? 0 : weight * continuation_entry(cont_key);
	}

	static uint64_t pawn_key(std::span<const BITBOARD> boards) noexcept
	{
		return pawn_structure_hash(boards[ePiece::WHITE_PAWN], boards[ePiece::BLACK_PAWN]);
	}

	// Out of update()'s body so the weight-0 path stays small enough to inline into pvs().
	void update_non_pawn(eColor side, std::span<const BITBOARD> boards, int32_t bonus) noexcept
	{
		for (const eColor pieces : {WHITE, BLACK})
			apply(non_pawn_[pieces][side][slot(non_pawn_key(boards, pieces))], bonus);
	}

	void update_minor(eColor side, std::span<const BITBOARD> boards, int32_t bonus) noexcept
	{
		if (has_minor_piece(boards))
			apply(minor_[side][slot(minor_key(boards))], bonus);
	}

	static std::size_t slot(uint64_t key) noexcept { return static_cast<std::size_t>(key >> (64 - kSlotBits)); }

	// The gravity rule ThreadData::apply_history() uses: |value|, |bonus| <= kLimit keep the result in
	// [-kLimit, kLimit].
	static void apply(int16_t& entry, int32_t bonus) noexcept
	{
		const int32_t value = entry;
		entry = static_cast<int16_t>(value + bonus - value * std::abs(bonus) / kLimit);
	}

	Table pawn_{};
	std::array<Table, NUM_COLORS> non_pawn_{};
	// Keyed by continuation_index() of the last move. No side-to-move index: the piece in the key belongs
	// to the side that just moved. kNoContinuation (the root, a null move's child) has no slot and is
	// skipped: one slot would pool the root with every null-move child.
	std::array<int16_t, kPieceSquares> continuation_{};
	Table minor_{};
};

// Whether a completed pvs() frame may teach the tables. Sited at pvs()'s end-of-node classification,
// below the per-move abort guard, so an aborted frame never reaches it. raw_is_draw_score: the raw eval
// equals draw_score(), a settled dead draw that is no estimate to correct (and pawnless dead draws all
// share one pawn slot).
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
	if (std::abs(best_value) >= GameValues::Proven_Threshold)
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
