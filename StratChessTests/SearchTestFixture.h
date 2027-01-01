// SearchTestFixture.h — shared test infrastructure for the [search] test files:
// the STRAT_ENABLE_TEST_ACCESS fixtures and the legal-move helper they share.
//
// Requires STRAT_ENABLE_TEST_ACCESS in the test project preprocessor definitions.
// See Docs/TestDesign.md §"AIPerplex Test Access" for the mechanism.

#pragma once

#include <catch2/catch_test_macros.hpp>
#include "AIPerplex.h"
#include "Board.h"
#include "MoveFormatter.h"
#include "MoveGenerator.h"
#include "MoveHelper.h"
#include "SearchPlayer.h"
#include "See.h"
#include "Sort.h"
#include "ThreadData.h"
#include "TranspositionTable.h"
#include "defines.h"
#include "PrefetchTarget.h"
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// ============================================================================
// Player-owned search accessor
// ============================================================================
// Must be defined here — the name must match the friend declaration inside
// SearchPlayer.h: friend class SearchPlayerTestFixture;
class SearchPlayerTestFixture {
  public:
	static AIPerplex& search(IPlayer& player) { return dynamic_cast<SearchPlayer&>(player).search_; }
};

// ============================================================================
// Helper
// ============================================================================
// Returns any legal move from the starting position.
// Used by the fixture's per-game-state pokes below.
inline Move AnyLegalMove()
{
	Board board("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
	MoveList ml;
	MoveGenerator::ComputeLegalMoves(board, ml);
	REQUIRE(!ml.empty());
	return ml[0];
}

// WAC-004 after Qxh7+ Kxh7. White is far behind and mates with hxg6; its only other capture is Bxg6+, and
// both of its other checks lose material.
inline constexpr const char* kWac004AfterKxh7 = "r1bq2r1/pp3pbk/2p1p1p1/7P/3P4/2PB1N2/PP3PPR/2KR4 w - - 0 2";

// ============================================================================
// AIPerplex test fixture
// ============================================================================
// Must be defined here — the name must match the friend declaration inside
// AIPerplex.h: friend class AIPerlexTestFixture;
//
class AIPerlexTestFixture {
  public:
	static constexpr uint64_t TT_MARKER_KEY = 0x7fff'ffff'ffff'ffffULL;

	// The budget pvs() hands a fresh quiescence node. Re-exported because AIPerplex keeps it
	// private and the TEST_CASE functions below are not friends.
	static constexpr int QSEARCH_BUDGET = AIPerplex::QSEARCH_BUDGET;

	using State = Engine::IterationState;

	Board board_;
	std::unique_ptr<AIPerplex> ai_owner;
	AIPerplex* ai = nullptr;

	explicit AIPerlexTestFixture(const std::string& fen = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
	                             unsigned max_depth = 4)
	    : board_(fen)
	{
		// max_depth sets the IDS hard cap used if Search() receives empty limits.
		// Defaults to 4, a don't-care for the many [search] tests that never call
		// Search(); the node-limit tests below raise it so the node poll — not the
		// depth cap — is what stops the search.
		// A 1 MiB table (TestDesign.md → Test Isolation Rules).
		ai_owner = std::make_unique<AIPerplex>(
		    AIPerplexConfig{.default_depth = max_depth, .hash_mb = 1, .verbose_logging = false});
		ai = ai_owner.get();
		ai->td_.board = board_;
	}

	// The PV written by the emergency path lives in ai->td_.pv_table.
	bool emergency(State& s) const { return ai->handle_empty_move_emergency(ai->td_, s); }

	// pvs() establishes the zugzwang floor once per node and hands it to both pruning guards, so
	// the fixture computes it from the same board the way the search does. That keeps the material
	// cases below driven by the position rather than by a flag the test passes in.
	bool try_null_move(int depth, int beta, int ply, bool is_pv_node, bool in_check) const
	{
		return ai->should_try_null_move(ai->td_, depth, beta, ply, is_pv_node, in_check, zugzwang_safe());
	}

	bool zugzwang_safe() const { return AIPerplex::has_two_non_pawn_pieces(ai->td_.board); }

	// Pokes the consecutive-null-move guard array inside the private td_
	// member. Needed because td_ is private on AIPerplex — only
	// AIPerlexTestFixture (the declared friend) can reach it, not the free
	// TEST_CASE functions.
	void set_last_move_was_null(int ply, bool value) const { ai->td_.last_move_was_null[ply] = value; }

	// --- Contempt pokes ---
	// Search() is what sets root_color_ in production, and the pvs() entry points below never go
	// through it, so a sign test has to state the root colour it is asserting about rather than
	// inherit the member's default.
	//
	// Both setters re-push the drawn evaluation values, which Search() is likewise the only
	// production site for. Without that a dead-drawn leaf would keep answering the evaluator's
	// default of GameValues::Draw and a contempt assertion about one would pass on a stale value.
	void set_contempt(int centipawns) const
	{
		ai->tuning_.contempt = centipawns;
		sync_draw_scores();
	}
	void set_root_color(eColor color) const
	{
		ai->root_color_ = color;
		sync_draw_scores();
	}
	void sync_draw_scores() const { ai->publish_draw_scores(); }
	int draw_score() const { return ai->draw_score(ai->td_); }

	// Reaches the private tuning_ member. Used by the poll-gate tests, which need a search whose
	// cost does not move every time pruning improves.
	void set_see_pruning(bool enabled) const { ai->tuning_.see_pruning_enabled = enabled; }
	void set_see_pruning_margin(int margin) const { ai->tuning_.see_pruning_margin = margin; }

	// Reads the actual thread configuration for the [smp] clamp tests.
	unsigned threads() const { return ai->threads_; }

	// --- Singular-extension pokes ---
	// The feature ships disabled, so every test that exercises it has to turn it on first;
	// the eligibility-boundary tests then move one knob at a time off a known-good baseline.
	void set_singular_enabled(bool enabled) const { ai->tuning_.singular_extensions_enabled = enabled; }
	void set_singular_min_depth(int depth) const { ai->tuning_.singular_min_depth = depth; }
	void set_singular_tt_depth_margin(int margin) const { ai->tuning_.singular_tt_depth_margin = margin; }
	void set_singular_margin_factor(int factor) const { ai->tuning_.singular_margin_factor = factor; }
	void set_singular_multicut(bool enabled) const { ai->tuning_.singular_multicut_enabled = enabled; }
	bool singular_multicut_eligible(int verify_value, int singular_beta, int beta, bool is_pv_node) const
	{
		return ai->singular_multicut_eligible(verify_value, singular_beta, beta, is_pv_node);
	}

	// --- Reverse futility pokes ---
	// The feature ships enabled. Its tests still set the flag explicitly, so each one names the
	// configuration it asserts about, and then move one guard at a time off a known-good baseline.
	void set_reverse_futility(bool enabled) const { ai->tuning_.reverse_futility_enabled = enabled; }
	void set_reverse_futility_max_depth(int depth) const { ai->tuning_.reverse_futility_max_depth = depth; }
	void set_reverse_futility_margin(int margin) const { ai->tuning_.reverse_futility_margin = margin; }
	void set_reverse_futility_tt_refine(bool enabled) const
	{
		ai->tuning_.reverse_futility_tt_refine_enabled = enabled;
	}

	// Every guard except the static evaluation, which is what pvs() calls before evaluating.
	bool reverse_futility_eligible(int depth, int beta, bool is_pv_node, bool in_check, bool is_exclusion_frame) const
	{
		return ai->reverse_futility_eligible(depth, beta, is_pv_node, in_check, is_exclusion_frame, zugzwang_safe());
	}

	void set_mate_distance_pruning(bool enabled) const { ai->tuning_.mate_distance_pruning_enabled = enabled; }

	// --- Razoring pokes ---
	// Ships enabled; each test still sets the flag, so it names the configuration it asserts about.
	void set_razoring(bool enabled, int margin = SearchTuning{}.razoring_margin) const
	{
		ai->tuning_.razoring_enabled = enabled;
		ai->tuning_.razoring_margin = margin;
	}
	void set_razoring_checks(bool enabled) const { ai->tuning_.razoring_checks_enabled = enabled; }
	int64_t razor_cuts(int depth) const { return ai->td_.telemetry.razor.cuts[static_cast<size_t>(depth - 1)]; }
	// Every guard except the eval margin, read on the fixture's position.
	bool razoring_eligible(int depth, int alpha, int beta, bool is_pv_node, bool in_check,
	                       bool is_exclusion_frame) const
	{
		return ai->razoring_eligible(board_, depth, alpha, beta, is_pv_node, in_check, is_exclusion_frame);
	}

	// --- Frontier futility pokes ---
	// Ships enabled; each test still sets the flag, so it names the configuration it asserts about.
	void set_frontier_futility(bool enabled) const { ai->tuning_.frontier_futility_enabled = enabled; }
	int frontier_futility_margin() const { return ai->tuning_.frontier_futility_margin; }
	void set_frontier_futility_max_depth(int depth) const { ai->tuning_.frontier_futility_max_depth = depth; }
	int64_t frontier_skips() const { return ai->td_.telemetry.frontier.skips; }
	// Whether the search board is back on the fixture's position after a search_node() call.
	bool search_board_restored() const { return ai->td_.board.get_zobrist_hash() == board_.get_zobrist_hash(); }

	bool frontier_futility_eligible(int depth, int alpha, bool is_pv_node, bool in_check, bool is_exclusion_frame) const
	{
		return ai->frontier_futility_eligible(depth, alpha, is_pv_node, in_check, is_exclusion_frame);
	}

	void store_killer_uci(int ply, std::string_view uci) const
	{
		const Move move = MoveFormatter::FromUCI(uci, board_);
		REQUIRE_FALSE(move.is_null());
		ai->td_.store_killer(ply, move);
	}

	// An independent tally of the moves frontier futility may skip at a depth-1 node on an empty
	// TT: legal, not the first legal move in search order, not a capture or promotion, not a live
	// killer at `ply`, not giving check, and not drawing on the spot. Tests hold the engine's skip
	// count against it.
	int count_frontier_candidates(int ply) const { return tally_late_moves(board_, ply, 1).candidates; }

	// What a count-based pruning guard sees at a node on an empty TT, walking the search order.
	// "Late" means a legal index of at least min_legal_index; each late_* field counts late moves one
	// exemption protects that no earlier-listed exemption already covers, so a test can require the
	// exemption it is about to be exercised before holding the skip count against `candidates`.
	struct LateMoveTally {
		int candidates = 0;
		int late_captures = 0;
		int late_en_passant = 0; // also counted in late_captures
		int late_promotions = 0;
		int late_killers = 0;
		int late_checks = 0;
		int late_draws = 0;
		// The candidate count if pseudo-legal moves DoMove rejects advanced the index.
		int candidates_by_pseudo_index = 0;
	};

	LateMoveTally tally_late_moves(int ply, int min_legal_index) const
	{
		return tally_late_moves(board_, ply, min_legal_index);
	}

	LateMoveTally tally_late_moves(Board copy, int ply, int min_legal_index) const
	{
		MoveList list;
		MoveGenerator::ComputeLegalMoves(copy, list);

		const Move k0 = ai->td_.killers[ply][0];
		const Move k1 = ai->td_.killers[ply][1];
		ScoredMoves scored{};
		const int n = static_cast<int>(list.size());
		MoveSorter::ScoreMoves(list, n, {copy, k0, k1, ai->td_.history, {}}, Move::EmptyMove(), scored);

		LateMoveTally tally;
		int legal_index = 0;
		for (int i = 0; i < n; ++i) {
			const Move move = list[scored[i].second];
			if (!copy.DoMove(move))
				continue;
			const bool gives_check = copy.InCheck();
			const bool draws = copy.is_repetition(ply + 1) || copy.halfmove_clock() >= HALFMOVE_CLOCK_LIMIT;
			copy.UndoMove(move);

			const bool late = legal_index++ >= min_legal_index;
			const bool late_by_pseudo = i >= min_legal_index;
			const bool quiet = !MoveHelper::IsCapture(move) && !MoveHelper::IsPromote(move);
			const bool candidate = quiet && move != k0 && move != k1 && !gives_check && !draws;
			if (late_by_pseudo && candidate)
				++tally.candidates_by_pseudo_index;
			if (!late)
				continue;

			if (candidate)
				++tally.candidates;
			else if (MoveHelper::IsCapture(move)) {
				++tally.late_captures;
				if (MoveHelper::IsEnPassant(move))
					++tally.late_en_passant;
			} else if (MoveHelper::IsPromote(move))
				++tally.late_promotions;
			else if (move == k0 || move == k1)
				++tally.late_killers;
			else if (gives_check)
				++tally.late_checks;
			else
				++tally.late_draws;
		}
		return tally;
	}

	// --- Correction history pokes ---
	void set_correction_history(bool enabled) const { ai->tuning_.correction_history_enabled = enabled; }
	void set_correction_history_qsearch(bool enabled) const { ai->tuning_.correction_history_qsearch = enabled; }
	void set_correction_history_grain(int grain) const { ai->tuning_.correction_history_grain = grain; }
	void set_correction_history_non_pawn_weight(int weight) const
	{
		ai->tuning_.correction_history_non_pawn_weight = weight;
	}
	void set_correction_history_continuation_weight(int weight) const
	{
		ai->tuning_.correction_history_continuation_weight = weight;
	}
	void set_correction_history_minor_weight(int weight) const { ai->tuning_.correction_history_minor_weight = weight; }
	CorrectionHistory& correction_history() const { return *ai->td_.correction_history; }
	// The fixture board's pawn slot for its side to move.
	int correction_entry() const
	{
		return correction_history().pawn_entry(board_.GetCurrentColor(), board_.GetBitBoards());
	}
	// Moves the fixture board's own slots by `updates` maximal bonuses of `sign` (the non-pawn and minor ones only
	// at a non-zero weight): 2 reach an entry of 448 (a 56 cp correction at grain 8), 64 its +-kLimit bound.
	void seed_correction(int sign, int updates) const
	{
		for (int i = 0; i < updates; ++i)
			correction_history().update(board_.GetCurrentColor(), board_.GetBitBoards(), kNoContinuation, sign * 10'000,
			                            8, ai->correction_weights());
	}
	void saturate_correction(int sign) const { seed_correction(sign, 64); }
	// The correction pvs() reads on the fixture's board where no last move is recorded: the pawn slot plus,
	// at a non-zero weight, the non-pawn and minor ones.
	int correction() const
	{
		return correction_history().correction(board_.GetCurrentColor(), board_.GetBitBoards(), kNoContinuation,
		                                       ai->tuning_.correction_history_grain, ai->correction_weights());
	}
	// What pvs() reads for a raw eval on the fixture's board at the root.
	int corrected_static_eval(int raw_eval) const
	{
		ai->td_.board = board_;
		return ai->corrected_static_eval(ai->td_, raw_eval, /*ply=*/0);
	}
	// Every allocated Lazy SMP helper's table.
	std::vector<CorrectionHistory*> helper_correction_tables() const
	{
		std::vector<CorrectionHistory*> tables;
		for (const auto& helper : ai->helper_tds_)
			tables.push_back(helper->correction_history.get());
		return tables;
	}

	// --- Aspiration window pokes ---
	void set_aspiration(bool enabled) const { ai->tuning_.aspiration_enabled = enabled; }
	void set_aspiration_initial_delta(int delta) const { ai->tuning_.aspiration_initial_delta = delta; }
	void set_aspiration_max_retries(int retries) const { ai->tuning_.aspiration_max_retries = retries; }

	// --- Late move pruning pokes ---
	void set_late_move_pruning(bool enabled) const { ai->tuning_.late_move_pruning_enabled = enabled; }
	bool late_move_pruning_enabled() const { return ai->tuning_.late_move_pruning_enabled; }
	void set_late_move_pruning_min_index(int index) const { ai->tuning_.late_move_pruning_min_index = index; }
	void set_late_move_pruning_depth2_store_upper(bool enabled) const
	{
		ai->tuning_.late_move_pruning_depth2_store_upper = enabled;
	}
	void set_late_move_pruning_depth3(bool enabled) const { ai->tuning_.late_move_pruning_depth3_enabled = enabled; }
	void set_late_move_pruning_depth3_min_index(int index) const
	{
		ai->tuning_.late_move_pruning_depth3_min_index = index;
	}
	int64_t lmp_skips() const { return ai->td_.telemetry.lmp.skips; }

	// --- Quiet SEE pruning pokes ---
	void set_quiet_see_pruning(bool enabled, int min_depth = 1, int max_depth = 3, int margin = 20) const
	{
		ai->tuning_.quiet_see_pruning_enabled = enabled;
		ai->tuning_.quiet_see_pruning_min_depth = min_depth;
		ai->tuning_.quiet_see_pruning_max_depth = max_depth;
		ai->tuning_.quiet_see_pruning_margin = margin;
	}
	int64_t quiet_see_skips() const { return ai->td_.telemetry.quiet_see.skips; }

	// What the guard should do at this node, worked out independently of the search: `candidates` must
	// equal its skip count, and each other field is a SEE-losing move an exemption keeps searched.
	struct QuietSeeTally {
		int candidates = 0;
		int losing_first = 0;
		int losing_captures = 0;
		int losing_promotions = 0;
		int losing_killers = 0;
		int losing_checks = 0;
		int losing_draws = 0;
	};

	QuietSeeTally tally_quiet_see(int ply, int threshold) const
	{
		Board copy = board_;
		MoveList list;
		MoveGenerator::ComputeLegalMoves(copy, list);

		const Move k0 = ai->td_.killers[ply][0];
		const Move k1 = ai->td_.killers[ply][1];
		ScoredMoves scored{};
		const int n = static_cast<int>(list.size());
		MoveSorter::ScoreMoves(list, n, {copy, k0, k1, ai->td_.history, {}}, Move::EmptyMove(), scored);

		QuietSeeTally tally;
		int legal_index = 0;
		for (int i = 0; i < n; ++i) {
			const Move move = list[scored[i].second];
			const bool castle = MoveHelper::IsCastle(move);
			const bool losing = !castle && !See::see_ge(copy, move, threshold);
			if (!copy.DoMove(move))
				continue;
			const bool gives_check = copy.InCheck();
			const bool draws = copy.is_repetition(ply + 1) || copy.halfmove_clock() >= HALFMOVE_CLOCK_LIMIT;
			copy.UndoMove(move);

			const bool first = legal_index++ == 0;
			if (!losing)
				continue;

			if (first)
				++tally.losing_first;
			else if (MoveHelper::IsCapture(move))
				++tally.losing_captures;
			else if (MoveHelper::IsPromote(move))
				++tally.losing_promotions;
			else if (move == k0 || move == k1)
				++tally.losing_killers;
			else if (gives_check)
				++tally.losing_checks;
			else if (draws)
				++tally.losing_draws;
			else
				++tally.candidates;
		}
		return tally;
	}

	bool quiet_see_pruning_eligible(int depth, int alpha, bool is_pv_node, bool in_check, bool is_exclusion_frame,
	                                bool zugzwang_safe) const
	{
		return ai->quiet_see_pruning_eligible(depth, alpha, is_pv_node, in_check, is_exclusion_frame, zugzwang_safe);
	}

	// --- History pruning pokes ---
	void set_history_pruning(int max_depth, int threshold = 0) const
	{
		ai->tuning_.history_pruning_max_depth = max_depth;
		ai->tuning_.history_pruning_threshold = threshold;
	}
	int64_t histprune_skips() const { return ai->td_.telemetry.history_pruning.skips; }

	bool history_pruning_eligible(int depth, int alpha, int beta, bool is_pv_node, bool in_check,
	                              bool is_exclusion_frame, bool zugzwang_safe) const
	{
		return ai->history_pruning_eligible(depth, alpha, beta, is_pv_node, in_check, is_exclusion_frame,
		                                    zugzwang_safe);
	}

	// Gives one quiet move of `on`'s side to move the butterfly malus a searched quiet takes below a
	// cutter: from an empty entry, depth 1 leaves -1, depth 2 -4 and depth 3 -9.
	void penalize_history_uci(std::string_view uci, int depth) const { penalize_history_uci(board_, uci, depth); }
	void penalize_history_uci(const Board& on, std::string_view uci, int depth) const
	{
		const Move move = MoveFormatter::FromUCI(uci, on);
		REQUIRE_FALSE(move.is_null());
		ai->td_.penalize_history(on.GetCurrentColor(), move, depth);
	}

	// Gives one quiet move a continuation malus under the cont_key[ply] a test set, and no butterfly one.
	void penalize_continuation_uci(int ply, std::string_view uci, int depth) const
	{
		const Move move = MoveFormatter::FromUCI(uci, board_);
		REQUIRE_FALSE(move.is_null());
		const ContinuationRows rows = ai->td_.continuation_rows(ply, 1);
		REQUIRE(rows.one_ply != nullptr);
		ai->td_.board = board_;
		const eColor side = board_.GetCurrentColor();
		const int32_t butterfly = ai->td_.history[side][move.from()][move.to()];
		ai->td_.penalize_history(side, move, depth, rows);
		ai->td_.history[side][move.from()][move.to()] = butterfly;
	}

	// What history pruning should do at a node on an empty TT, scored with the node's continuation rows, worked out
	// independently of the search: `candidates` must equal its skip count once the node is eligible, and
	// each other field is a quiet an exemption keeps searched. A negative score is one below -threshold.
	struct HistoryPruneTally {
		int candidates = 0;
		int negative_first = 0;
		int negative_castles = 0;
		int negative_checks = 0;
		int negative_draws = 0;
		int at_threshold = 0; // quiets scored exactly -threshold, threshold > 0
		int unseen = 0;       // quiets scored exactly 0
	};

	HistoryPruneTally tally_history_pruning(int ply, int threshold) const
	{
		return tally_history_pruning(board_, ply, threshold);
	}

	HistoryPruneTally tally_history_pruning(Board copy, int ply, int threshold) const
	{
		MoveList list;
		MoveGenerator::ComputeLegalMoves(copy, list);

		const Move k0 = ai->td_.killers[ply][0];
		const Move k1 = ai->td_.killers[ply][1];
		ScoredMoves scored{};
		const int n = static_cast<int>(list.size());
		const ContinuationRows rows = ai->td_.continuation_rows(ply, ai->tuning_.continuation_history_plies);
		MoveSorter::ScoreMoves(list, n, {copy, k0, k1, ai->td_.history, rows}, Move::EmptyMove(), scored);

		HistoryPruneTally tally;
		int legal_index = 0;
		for (int i = 0; i < n; ++i) {
			const Move move = list[scored[i].second];
			const int score = scored[i].first;
			if (!copy.DoMove(move))
				continue;
			const bool gives_check = copy.InCheck();
			const bool draws = copy.is_repetition(ply + 1) || copy.halfmove_clock() >= HALFMOVE_CLOCK_LIMIT;
			copy.UndoMove(move);

			const bool first = legal_index++ == 0;
			if (MoveHelper::IsCapture(move) || MoveHelper::IsPromote(move))
				continue;
			if (score == 0)
				++tally.unseen;
			if (threshold > 0 && score == -threshold)
				++tally.at_threshold;
			if (score >= -threshold)
				continue;

			if (first)
				++tally.negative_first;
			else if (MoveHelper::IsCastle(move))
				++tally.negative_castles;
			else if (gives_check)
				++tally.negative_checks;
			else if (draws)
				++tally.negative_draws;
			else
				++tally.candidates;
		}
		return tally;
	}

	// --- Capture SEE pruning pokes ---
	void set_capture_see_pruning(bool enabled, int max_depth = 4, int margin = 100) const
	{
		ai->tuning_.capture_see_pruning_enabled = enabled;
		ai->tuning_.capture_see_pruning_max_depth = max_depth;
		ai->tuning_.capture_see_pruning_margin = margin;
	}
	int64_t capture_see_skips() const { return ai->td_.telemetry.capture_see.skips; }

	// What the guard should do at this node, worked out independently of the search, from SEE itself
	// rather than the losing-tier score: `candidates` must equal its skip count, and each other field is a
	// SEE-losing capture an exemption keeps searched.
	struct CaptureSeeTally {
		int candidates = 0;
		int losing_first = 0;
		int losing_recaptures = 0;
		int losing_checks = 0;
	};

	CaptureSeeTally tally_capture_see(int ply, int threshold) const
	{
		Board copy = board_;
		MoveList list;
		MoveGenerator::ComputeLegalMoves(copy, list);

		const Move k0 = ai->td_.killers[ply][0];
		const Move k1 = ai->td_.killers[ply][1];
		ScoredMoves scored{};
		const int n = static_cast<int>(list.size());
		MoveSorter::ScoreMoves(list, n, {copy, k0, k1, ai->td_.history, {}}, Move::EmptyMove(), scored);

		const uint16_t previous = ai->td_.cont_key[ply];
		CaptureSeeTally tally;
		int legal_index = 0;
		for (int i = 0; i < n; ++i) {
			const Move move = list[scored[i].second];
			const bool losing =
			    MoveHelper::IsCapture(move) && !MoveHelper::IsPromote(move) && !See::see_ge(copy, move, threshold);
			if (!copy.DoMove(move))
				continue;
			const bool gives_check = copy.InCheck();
			copy.UndoMove(move);

			const bool first = legal_index++ == 0;
			if (!losing)
				continue;

			if (first)
				++tally.losing_first;
			else if (previous != kNoContinuation && continuation_to(previous) == move.to())
				++tally.losing_recaptures;
			else if (gives_check)
				++tally.losing_checks;
			else
				++tally.candidates;
		}
		return tally;
	}

	// Sets cont_key[ply] as if the opponent's last move had landed on the destination of `uci`, a move
	// on the fixture's board, with the piece standing there now.
	void set_previous_move_to(int ply, std::string_view uci) const
	{
		const Move move = MoveFormatter::FromUCI(uci, board_);
		REQUIRE_FALSE(move.is_null());
		ai->td_.cont_key[ply] = static_cast<uint16_t>(continuation_index(board_.GetPiece(move.to()), move.to()));
	}

	bool capture_see_pruning_eligible(int depth, int alpha, bool is_pv_node, bool in_check, bool is_exclusion_frame,
	                                  bool zugzwang_safe) const
	{
		return ai->capture_see_pruning_eligible(board_, depth, alpha, is_pv_node, in_check, is_exclusion_frame,
		                                        zugzwang_safe);
	}
	const LmrStats& lmr_profile() const { return ai->td_.telemetry.lmr; }
	bool late_move_pruning_eligible(int depth, int alpha, int beta, bool is_pv_node, bool in_check,
	                                bool is_exclusion_frame) const
	{
		return ai->late_move_pruning_eligible(depth, alpha, beta, is_pv_node, in_check, is_exclusion_frame);
	}

	// --- Internal iterative reduction pokes ---
	void set_iir(bool enabled, int min_depth = SearchTuning{}.iir_min_depth) const
	{
		ai->tuning_.iir_enabled = enabled;
		ai->tuning_.iir_min_depth = min_depth;
	}
	bool iir_eligible(int depth, bool is_pv_node, bool in_check, bool is_exclusion_frame, const Move& hash_move) const
	{
		return ai->iir_eligible(depth, is_pv_node, in_check, is_exclusion_frame, hash_move);
	}
	// Plants a MAIN entry for the fixture's board carrying a hash move, too shallow to cut anything off.
	void store_hash_move(std::string_view uci, int ply) const
	{
		const Move move = MoveFormatter::FromUCI(uci, board_);
		REQUIRE_FALSE(move.is_null());
		ai->tt_->store(board_.get_zobrist_hash(), 0, 1, static_cast<int16_t>(ply), move, BoundType::LOWER,
		               NodeType::CUT_NODE, SearchPhase::MAIN, kNoStaticEval);
	}

	// --- Staged generation pokes ---
	void set_staged_generation(bool enabled) const { ai->tuning_.staged_generation_enabled = enabled; }
	bool staged_generation_eligible(int depth, bool in_check, const Move& hash_move) const
	{
		return ai->staged_generation_eligible(depth, in_check, hash_move);
	}

	// The fixture's board after a UCI move list, carrying the repetition history the moves built.
	Board board_after(std::initializer_list<const char*> moves) const
	{
		Board board = board_;
		for (const char* uci : moves) {
			const Move move = MoveFormatter::FromUCI(uci, board);
			REQUIRE(board.DoMove(move));
		}
		return board;
	}

	// One pvs() node at the position a move list reaches, at the ply that list is long.
	int search_node_after(std::initializer_list<const char*> moves, int depth, int alpha, int beta,
	                      bool is_pv_node) const
	{
		ai->td_.board = board_after(moves);
		return ai->pvs(ai->td_, depth, alpha, beta, static_cast<int>(moves.size()), is_pv_node,
		               /*cut_node=*/false, *ai->tt_);
	}

	// The same static evaluation the guard compares against beta, so a test can compute the exact
	// margin boundary instead of guessing at one.
	int static_eval() const { return ai->evaluate(ai->td_); }

	int64_t singular_eligible() const { return ai->td_.telemetry.singular.eligible; }
	int64_t singular_verifications() const { return ai->td_.telemetry.singular.verifications; }
	int64_t singular_extensions() const { return ai->td_.telemetry.singular.extensions; }
	int64_t singular_multicuts() const { return ai->td_.telemetry.singular.multicuts; }
	// Main + quiescence edges spent inside verification searches, on the same scale as
	// mainnodes() + qnodes(), so it can be subtracted from them.
	int64_t singular_verification_nodes() const { return ai->td_.telemetry.singular.verification_nodes; }
	void clear_singular_telemetry() const { ai->td_.telemetry.singular = SingularStats{}; }

	// A MAIN entry carrying a real best_move. store_main_entry() plants an empty one, which
	// can never be a singular candidate — the gate requires a move to extend.
	void store_main_entry_with_move(int16_t value, int16_t depth, int ply, BoundType bound, std::string_view uci) const
	{
		const Move move = MoveFormatter::FromUCI(uci, board_);
		REQUIRE_FALSE(move.is_null());
		ai->tt_->store(board_.get_zobrist_hash(), value, depth, static_cast<int16_t>(ply), move, bound,
		               NodeType::CUT_NODE, SearchPhase::MAIN, kNoStaticEval);
	}

	// The first move ScoreMoves would put in front of the search. Eligibility requires the
	// hash move to be sorted first, so a test that wants the gate to pass has to name this one.
	std::string first_sorted_move_uci() const { return MoveFormatter::ToUCI(first_sorted_move()); }

	Move first_sorted_move() const
	{
		MoveList list;
		MoveGenerator::ComputeLegalMoves(board_, list);
		REQUIRE(!list.empty());

		ScoredMoves scored{};
		const int n = static_cast<int>(list.size());
		MoveSorter::ScoreMoves(list, n, {board_, Move::EmptyMove(), Move::EmptyMove(), ai->td_.history, {}},
		                       Move::EmptyMove(), scored);
		return list[scored[0].second];
	}

	Move excluded_move(int ply) const { return ai->td_.excluded_move[ply]; }

	// The private per-thread state itself, for tests that need to hold an ExcludedMoveGuard
	// across several calls rather than around a single search.
	ThreadData& thread_data() const { return ai->td_; }

	// Latches the abort flag up front, so the next search frame takes its early-exit path.
	// search_node_excluding() arms a 60s clock of its own, so waiting for the node poll to
	// fire would never abort anything.
	void request_stop() const { ai->Stop(); }

	// Latches an abort mid-tree, on the `polls`-th node from now: a node budget already spent, and
	// the poll counter wound forward so the 1024-node poll fires on that node.
	void arm_abort_after_polls(int polls) const
	{
		ai->control_.ApplyLimits(SearchLimits::fixed_nodes(1));
		ai->td_.nodes_since_check = 1024 - polls;
	}

	// Runs one pvs() node as a verification search would see it: the exclusion slot set for
	// the duration of the call, through the same guard the search uses.
	//
	// Enables singular extensions: pvs() reads the exclusion slot only when the feature is enabled,
	// so leaving it disabled would drive a state the search cannot produce.
	int search_node_excluding(int depth, int ply, std::string_view uci, int alpha, int beta) const
	{
		set_singular_enabled(true);
		ai->control_.ApplyLimits(SearchLimits::fixed_time(std::chrono::milliseconds(60'000)));
		ai->td_.board = board_;
		ai->td_.nodes_since_check = 0;

		const Move excluded = MoveFormatter::FromUCI(uci, board_);
		REQUIRE_FALSE(excluded.is_null());

		const ExcludedMoveGuard guard(ai->td_, ply, excluded);
		return ai->pvs(ai->td_, depth, alpha, beta, ply, /*is_pv_node=*/false, /*cut_node=*/false, *ai->tt_);
	}

	void store_tt_marker() const
	{
		ai->tt_->store(TT_MARKER_KEY, 123, 1, 0, Move::EmptyMove(), BoundType::EXACT, NodeType::PV_NODE,
		               SearchPhase::MAIN, kNoStaticEval);
	}

	bool has_tt_marker() const { return ai->tt_->probe(TT_MARKER_KEY, 0).has_value(); }

	uint8_t tt_age() const { return ai->tt_->currentAge(); }

	void start_new_game() const { ai->StartNewGame(); }

	// --- root_game_state pokes, for proving init_search() resets the per-call carrier ---

	void set_root_game_state(GameStates s) const { ai->td_.root_game_state = s; }
	GameStates root_game_state() const { return ai->td_.root_game_state; }
	void call_init_search() const { ai->init_search(board_); }

	// --- Per-game state pokes, for proving StartNewGame() resets them ---

	void poke_history() const { ai->td_.update_history(WHITE, AnyLegalMove(), 4); }
	bool history_is_clear() const { return history_range() == std::pair<int32_t, int32_t>{0, 0}; }
	std::pair<int32_t, int32_t> history_range() const
	{
		std::pair<int32_t, int32_t> range{0, 0};
		for (const auto& side : ai->td_.history)
			for (const auto& from : side)
				for (int32_t score : from)
					range = {std::min(range.first, score), std::max(range.second, score)};
		return range;
	}

	void set_continuation_history_plies(int plies) const { ai->tuning_.continuation_history_plies = plies; }
	void set_lmr_history_divisor(int divisor) const { ai->tuning_.lmr_history_divisor = divisor; }
	void set_lmr_cap_slack(int slack) const { ai->tuning_.lmr_cap_slack = slack; }
	void set_lmr_cut_node_extra(int extra) const { ai->tuning_.lmr_cut_node_extra = extra; }
	void set_lmr_pv_nodes(bool enabled) const { ai->tuning_.lmr_pv_nodes_enabled = enabled; }
	void set_lmr_log(int base, int divisor) const
	{
		ai->tuning_.lmr_log_base = base;
		ai->tuning_.lmr_log_divisor = divisor;
	}
	std::pair<int16_t, int16_t> continuation_range() const
	{
		std::pair<int16_t, int16_t> range{0, 0};
		for (const auto& row : *ai->td_.cont_history)
			for (int16_t score : row)
				range = {std::min(range.first, score), std::max(range.second, score)};
		return range;
	}
	uint16_t& cont_key(int ply) const { return ai->td_.cont_key[ply]; }

	void poke_killer(int ply) const { ai->td_.store_killer(ply, AnyLegalMove()); }
	bool has_killer(int ply) const { return !ai->td_.killers[ply][0].is_null(); }
	std::string first_killer_uci(int ply) const { return MoveFormatter::ToUCI(ai->td_.killers[ply][0]); }

	// --- PV table pokes ---
	// A row seeded here stands in for what a real search leaves behind: row 0 for a completed
	// aspiration retry, row 1 for whatever subtree last reached ply 1. Both are the input the
	// abort and emergency paths have to refuse to publish.
	void seed_pv_row(int ply, const Move& move) const { ai->td_.pv_table.update(ply, move); }
	int pv_length(int ply) const { return ai->td_.pv_table.get_length(ply); }
	Move pv_move(int ply) const { return ai->td_.pv_table.get_pv_move(ply); }
	std::span<const Move> pv_line(int ply) const
	{
		return {ai->td_.pv_table.get_line(ply).data(), static_cast<size_t>(ai->td_.pv_table.get_length(ply))};
	}

	void add_fake_helper() const { ai->helper_tds_.push_back(std::make_unique<ThreadData>()); }
	size_t helper_count() const { return ai->helper_tds_.size(); }

	// The helper threads' own counters, for checking Search()'s post-join aggregation exactly
	// rather than by inequality — a helper that never got scheduled contributes a legitimate 0.
	int64_t helper_nodes() const
	{
		int64_t total = 0;
		for (const auto& htd : ai->helper_tds_)
			total += htd->nodes_searched;
		return total;
	}

	int64_t helper_qnodes() const
	{
		int64_t total = 0;
		for (const auto& htd : ai->helper_tds_)
			total += htd->qnodes_searched;
		return total;
	}

	// Every allocated helper's telemetry, including helpers the current Threads setting leaves idle.
	SearchTelemetry all_helper_telemetry() const
	{
		SearchTelemetry total;
		for (const auto& htd : ai->helper_tds_)
			total.add(htd->telemetry);
		return total;
	}

	const SearchTelemetry& helper_telemetry(size_t index) const { return ai->helper_tds_.at(index)->telemetry; }

	int64_t helper_nodes(size_t index) const { return ai->helper_tds_.at(index)->nodes_searched; }
	int64_t helper_qnodes(size_t index) const { return ai->helper_tds_.at(index)->qnodes_searched; }

	// A helper still holding an earlier search's telemetry and node counts, numbered as Search()
	// numbers helpers.
	void add_stale_helper(const SearchTelemetry& telemetry, int64_t stale_nodes) const
	{
		add_fake_helper();
		ThreadData& htd = *ai->helper_tds_.back();
		htd.thread_id = static_cast<int>(ai->helper_tds_.size());
		htd.telemetry = telemetry;
		htd.nodes_searched = stale_nodes;
		htd.qnodes_searched = stale_nodes;
	}

	// --- Quiescence ordering helpers ---

	// The order quiescence would search this position's moves in, as UCI strings. Calls the
	// same private helper the node itself calls, so reverting that helper's in-check branch
	// makes the ordering tests below fail.
	std::vector<std::string> quiescence_order() const
	{
		MoveList list;
		const bool in_check = ai->td_.board.InCheck();
		if (in_check)
			MoveGenerator::ComputeLegalMoves(ai->td_.board, list);
		else
			MoveGenerator::ComputeCaptures(ai->td_.board, list);

		ai->order_quiescence_moves(ai->td_, list, in_check, 0);

		std::vector<std::string> order;
		order.reserve(list.size());
		for (const auto& move : list)
			order.push_back(MoveFormatter::ToUCI(move));
		return order;
	}

	// Gives one quiet move the history score a real cutoff would have left behind.
	void seed_history(std::string_view uci, int depth) const
	{
		const Move move = MoveFormatter::FromUCI(uci, ai->td_.board);
		REQUIRE_FALSE(move.is_null());
		ai->td_.update_history(ai->td_.board.GetCurrentColor(), move, depth);
	}

	void search_depth_one()
	{
		REQUIRE(board_.fullmove_count() == 1);
		const Move move = ai->Search(board_, SearchLimits::fixed_depth(1)).best_move;
		REQUIRE_FALSE(move.is_null());
	}

	// One complete Search() at a chosen thread count — the only way to observe the aggregation
	// Search() performs after joining its helpers.
	SearchResult get_move_at_threads(unsigned threads, int depth) const
	{
		ai->SetThreads(threads);
		return ai->Search(board_, SearchLimits::fixed_depth(depth));
	}

	// --- Terminal-node helpers ---

	// Counts the moves that survive DoMove(). ComputeLegalMoves() is pseudo-legal at
	// the edges and pvs() relies on DoMove() to reject the rest, so this is the same
	// notion of "has a move" the search uses. Zero makes the position terminal.
	// The first move the generator emits that is legal: what an unfiltered emergency move would be.
	Move first_legal_move() const
	{
		Board copy = board_;
		MoveList ml;
		MoveGenerator::ComputeLegalMoves(copy, ml);
		for (const Move& move : ml)
			if (copy.DoMove(move)) {
				copy.UndoMove(move);
				return move;
			}
		return Move::EmptyMove();
	}

	int count_legal_moves() const
	{
		Board copy = board_;
		MoveList ml;
		MoveGenerator::ComputeLegalMoves(copy, ml);

		int legal = 0;
		for (const auto& move : ml) {
			if (copy.DoMove(move)) {
				++legal;
				copy.UndoMove(move);
			}
		}
		return legal;
	}

	// Runs one pvs() node on the fixture's board at an arbitrary ply, with the
	// thread-local state a real search would have set up. Lets the terminal-node
	// tests place a mate/stalemate node at a chosen ply without building a tree.
	int search_node(int depth, int ply, int alpha = -GameValues::Search_Init, int beta = GameValues::Search_Init,
	                bool is_pv_node = true) const
	{
		ai->td_.board = board_;
		return ai->pvs(ai->td_, depth, alpha, beta, ply, is_pv_node, /*cut_node=*/false, *ai->tt_);
	}

	// Starts the clock the per-node poll reads, for a search_node() call deep enough to reach
	// it: a default-constructed TimeManager sits at the epoch, so the 1024-node poll would
	// latch an abort. Deliberately not folded into search_node(), which is also used to drive
	// a frame whose abort flag the test latched on purpose.
	void arm_clock() const
	{
		ai->control_.ApplyLimits(SearchLimits::fixed_time(std::chrono::milliseconds(60'000)));
		ai->td_.nodes_since_check = 0;
	}

	// --- Tablebase pokes ---
	// Search() sets the ply from its root; the pvs() entry points never go through it.
	void set_first_probe_ply(int ply) const { ai->first_probe_ply_ = ply; }
	int first_probe_ply(const Board& root) const { return ai->first_probe_ply(root); }
	bool tt_may_hold_table_scores() const { return ai->tt_may_hold_table_scores_; }
	// Empties the table alone, as a reference for the clear Search() does itself.
	void clear_tt_only() const { (void)ai->tt_->clear(); }
	int64_t& tbhits() const { return ai->td_.tbhits; }
	int64_t& helper_tbhits(size_t index) const { return ai->helper_tds_.at(index)->tbhits; }

	std::optional<TTEntry> probe_tt(int ply) const { return ai->tt_->probe(board_.get_zobrist_hash(), ply); }

	std::optional<TTEntry> probe_tt(uint64_t key, int ply) const { return ai->tt_->probe(key, ply); }

	// Runs one quiescence() node on the fixture's board. The timer is armed because
	// quiescence polls the wall clock every 1024 nodes and a default-constructed
	// TimeManager has its start_time_ at the epoch, which would latch an abort.
	int quiesce_node(int alpha, int beta, int qsearch_budget, int ply) const
	{
		ai->control_.ApplyLimits(SearchLimits::fixed_time(std::chrono::milliseconds(60'000)));
		ai->td_.board = board_;
		ai->td_.nodes_since_check = 0;
		return ai->quiescence(ai->td_, alpha, beta, qsearch_budget, ply, *ai->tt_);
	}

	// One quiescence() node on an ALREADY-ABORTED search. Separate from quiesce_node() because the
	// ApplyLimits() call there clears the abort latch: a test that calls request_stop() first gets
	// its stop silently undone and measures an ordinary evaluation instead of the abort path.
	int quiesce_node_aborted(int alpha, int beta, int qsearch_budget, int ply) const
	{
		ai->control_.ApplyLimits(SearchLimits::fixed_time(std::chrono::milliseconds(60'000)));
		ai->td_.board = board_;
		ai->td_.nodes_since_check = 0;
		ai->Stop();
		return ai->quiescence(ai->td_, alpha, beta, qsearch_budget, ply, *ai->tt_);
	}

	// Enters quiescence the way the search does — through pvs() with no depth left — so the
	// budget under test is the one pvs() hands out, not one the test chose. Passing the budget
	// in directly would assert nothing about the unit it is expressed in.
	int quiesce_via_pvs(int alpha, int beta, int ply) const
	{
		ai->control_.ApplyLimits(SearchLimits::fixed_time(std::chrono::milliseconds(60'000)));
		ai->td_.board = board_;
		ai->td_.nodes_since_check = 0;
		return ai->pvs(ai->td_, /*depth=*/0, alpha, beta, ply, /*is_pv_node=*/true, /*cut_node=*/false, *ai->tt_);
	}

	// Plants a quiescence entry for the fixture's board with a chosen remaining budget, so a
	// test can prove which budgets a later probe is willing to reuse.
	void store_qsearch_entry(int16_t value, int16_t qsearch_budget, int ply) const
	{
		ai->tt_->store(board_.get_zobrist_hash(), value, qsearch_budget, static_cast<int16_t>(ply), Move::EmptyMove(),
		               BoundType::EXACT, NodeType::PV_NODE, SearchPhase::QUIESCENCE, kNoStaticEval);
	}

	// Plants an entry for the fixture's board whose only usable content is its static eval: a
	// quiescence budget no node has, so no probe can take its bound.
	void store_eval_only_entry(int16_t static_eval) const
	{
		ai->tt_->store(board_.get_zobrist_hash(), 0, -100, 0, Move::EmptyMove(), BoundType::UPPER, NodeType::ALL_NODE,
		               SearchPhase::QUIESCENCE, static_eval);
	}

	// Plants a MAIN entry for the fixture's board, so a test can prove what quiescence() will
	// and will not do with a main-search bound for the position in front of it.
	void store_main_entry(int16_t value, int16_t depth, int ply, BoundType bound) const
	{
		ai->tt_->store(board_.get_zobrist_hash(), value, depth, static_cast<int16_t>(ply), Move::EmptyMove(), bound,
		               NodeType::CUT_NODE, SearchPhase::MAIN, kNoStaticEval);
	}

	// Replays a UCI move list onto td_.board, then runs one quiescence() node at the
	// resulting ply. Lets a test place the node inside a line, with real repetition history
	// behind it, rather than at a synthetic root.
	int quiesce_after(std::initializer_list<const char*> moves, int alpha, int beta) const
	{
		ai->control_.ApplyLimits(SearchLimits::fixed_time(std::chrono::milliseconds(60'000)));
		ai->td_.board = board_;
		ai->td_.nodes_since_check = 0;

		int ply = 0;
		for (const char* uci : moves) {
			const Move move = MoveFormatter::FromUCI(uci, ai->td_.board);
			REQUIRE(ai->td_.board.DoMove(move));
			++ply;
		}
		return ai->quiescence(ai->td_, alpha, beta, AIPerplex::QSEARCH_BUDGET, ply, *ai->tt_);
	}

	int64_t qnodes() const { return ai->td_.qnodes_searched; }

	int64_t mainnodes() const { return ai->td_.nodes_searched; }

	// Plants a value the search itself could never produce, so a test can prove
	// init_search() replaced the counters rather than added to them.
	void poison_node_counters(int64_t value) const
	{
		ai->td_.nodes_searched = value;
		ai->td_.qnodes_searched = value;
	}

	// Static evaluation of the fixture's board — the value stand-pat would have used.
	int evaluate() const { return evaluate(board_); }

	// The margin delta pruning adds to its bound. Read rather than hardcoded so a
	// test can place alpha exactly at the pruning threshold without pinning a
	// tuning value it does not care about.
	int delta_pruning_margin() const { return ai->tuning_.delta_pruning_margin; }
	// The bound delta pruning compares with alpha for a non-promoting capture of this piece at a stand-pat.
	int capture_delta_bound(int stand_pat, ePiece captured) const
	{
		return stand_pat + PieceHelper::Value(captured) + delta_pruning_margin();
	}
	// Raising the margin far enough makes the bound unreachable, which is the only
	// way to switch delta pruning off -- it has no enable flag the way SEE does.
	// Lets a test show the pruner is live by the edges it stops the search visiting.
	void set_delta_pruning_margin(int margin) const { ai->tuning_.delta_pruning_margin = margin; }

	// Full fixed-depth search from the fixture's board.
	Move search_to_depth(int depth) const { return ai->Search(board_, SearchLimits::fixed_depth(depth)).best_move; }
	SearchResult result_to_depth(int depth) const { return ai->Search(board_, SearchLimits::fixed_depth(depth)); }
	SearchResult result_to_depth(int depth, IterationObserver observer) const
	{
		return ai->Search(board_, SearchLimits::fixed_depth(depth), std::move(observer));
	}

	// --- TT prefetch targets ---
	PrefetchTarget tt_prefetch_target() const { return ai->tt_->prefetch_target(); }
	// The main board's target, then every allocated helper's.
	std::vector<PrefetchTarget> search_board_targets() const
	{
		std::vector<PrefetchTarget> targets{ai->td_.board.prefetch_target()};
		for (const auto& htd : ai->helper_tds_)
			targets.push_back(htd->board.prefetch_target());
		return targets;
	}

	// Full search bounded by a node budget instead of a fixed depth. Requires the
	// fixture to be constructed with a max_depth high enough that the node poll,
	// not the IDS depth cap, is what stops the search.
	Move search_with_nodes(int64_t nodes) const
	{
		return ai->Search(board_, SearchLimits::fixed_nodes(nodes)).best_move;
	}
	void set_null_move_enabled(bool enabled) const { ai->tuning_.null_move_enabled = enabled; }
	void set_null_move_min_depth(int depth) const { ai->tuning_.null_move_min_depth = depth; }
	void set_null_move_depth_divisor(int divisor) const { ai->tuning_.null_move_depth_divisor = divisor; }
	bool null_move_enabled() const { return ai->tuning_.null_move_enabled; }

	void set_probcut(bool enabled, int margin = SearchTuning{}.probcut_margin) const
	{
		ai->tuning_.probcut_enabled = enabled;
		ai->tuning_.probcut_margin = margin;
	}
	void set_probcut_min_depth(int depth) const { ai->tuning_.probcut_min_depth = depth; }
	void set_probcut_tt_skip_proven_only(bool on) const { ai->tuning_.probcut_tt_skip_proven_only = on; }
	bool probcut_eligible(int depth, int beta, bool is_pv_node, bool in_check, bool is_exclusion_frame) const
	{
		return ai->probcut_eligible(depth, beta, is_pv_node, in_check, is_exclusion_frame);
	}
	static bool probcut_tt_skips(const std::optional<TTEntry>& entry, int depth, int probcut_beta, bool proven_only)
	{
		return AIPerplex::probcut_tt_skips(entry, depth, probcut_beta, proven_only);
	}
	const ProbCutStats& probcut_stats() const { return ai->td_.telemetry.probcut; }

	// For a frame driven directly: Search() latches the abort on every return, so after one this is always
	// true and spent_node_budget() is the question to ask.
	bool search_is_aborted() const { return ai->control_.IsAborted(); }
	// Whether the last node-limited Search() ran out of nodes rather than out of depth.
	bool spent_node_budget(int64_t nodes) const { return mainnodes() + qnodes() >= nodes; }

	// The same search, but handing back the whole result. The abort tests need game_state and
	// best_move together, and Threads=1 so the node poll is the only thing that stops it.
	SearchResult result_with_nodes(int64_t nodes) const
	{
		ai->SetThreads(1);
		return ai->Search(board_, SearchLimits::fixed_nodes(nodes));
	}

	// Entries the poll gate counted for the last search: pvs() and quiescence() entries together,
	// which is not nodes_searched + qnodes_searched (those increment past several early returns).
	// iterative_deepening() zeroes it, so this is a per-search figure.
	int64_t poll_ticks() const { return ai->td_.nodes_since_check; }

	// --- Multi-PV pokes ---
	int root_excluded_count() const { return ai->td_.root_excluded_count; }
	Move root_rank_hint() const { return ai->td_.root_rank_hint; }
	// The best move of one root pvs() that may not play `excluded` and is told to try `hint` first.
	Move best_of_excluded_root(const Move& excluded, const Move& hint, int depth) const
	{
		ai->td_.board = board_;
		RootExclusionGuard guard(ai->td_);
		guard.add(excluded);
		ai->td_.root_rank_hint = hint;
		(void)ai->pvs(ai->td_, depth, -GameValues::Search_Init, GameValues::Search_Init, 0, true, false, *ai->tt_);
		return ai->td_.pv_table.get_pv_move(0);
	}
	int64_t multipv_rank1_resorted() const { return ai->multipv_rank1_resorted_; }
	// Any board as a search frame would evaluate it, from its side to move, with the evaluation the tuning
	// selects. The worker's own board is put back.
	int evaluate(const Board& board) const
	{
		const Board searched = ai->td_.board;
		ai->td_.board = board;
		const int score = ai->evaluate(ai->td_);
		ai->td_.board = searched;
		return score;
	}
	// For a test whose premise needs classical scores; each use says which (Docs/TestDesign.md).
	void use_classical_evaluation() const { ai->tuning_.nnue_enabled = false; }

	static bool verbose_logging(const AIPerplex& ai) { return ai.verbose_logging_; }
	static const SearchTuning& tuning(const AIPerplex& ai) { return ai.tuning_; }
	static unsigned configured_threads(const AIPerplex& ai) { return ai.threads_; }
	static TranspositionTable& tt(AIPerplex& ai) { return *ai.tt_; }
	static uint64_t game_generation(const AIPerplex& ai) { return ai.game_generation_; }
	static void set_launch_barrier(AIPerplex& ai, std::function<void()> barrier)
	{
		ai.launch_barrier_ = std::move(barrier);
	}
	static void set_nnue_observer(AIPerplex& ai, std::function<void(const ThreadData&, int)> observer)
	{
		ai.nnue_observer_ = std::move(observer);
	}
};
