// This is an independent project of an individual developer. Dear PVS-Studio, please check it.

// PVS-Studio Static Code Analyzer for C, C++ and C#: http://www.viva64.com
#include "Common.h"
#include "AIPerplex.h"
#include "MoveGenerator.h"
#include "See.h"
#include "Sort.h"
#include "defines.h"
#include "MoveHelper.h"
#include <cmath>
#include <cstring>
#include <iterator>

namespace {
	// Both quiescence pruners -- delta and SEE -- assume the evaluation is ADDITIVE IN
	// MATERIAL: that a child's value is this node's score plus the material the move wins.
	// The endgame scale is a MULTIPLIER on the whole score, so a capture that
	// enters or leaves a scaled class moves the child by a fraction of the position's value
	// instead, in either direction. Both pruners then discard moves they have no bound for.
	//
	// The guard counts the men on the SIDE THAT HAS FEWER -- not material, which can disagree,
	// and not the men on the board -- because that is what every scaled class constrains. Each
	// strips one side to a king plus at most one man: a bare king for the drawn classes and
	// for the wrong-bishop fortress, king and one man for the three scaled rook endings and for
	// opposite-coloured bishops, whose defender may hold no pawn. So every
	// scaled position has min(white, black) <= 2, one capture removes at most one man, and
	// every parent of one therefore has min <= 3. Four is the first safe value, and it covers
	// entering and leaving alike.
	//
	// Counting total men instead looks equivalent and is not: rook pawns inflate it without
	// touching the defender, so a fortress with four of them reaches eight men and escapes a
	// man-count guard while still being one capture from a scale of zero. The defending king
	// is bare at any pawn count, so this formulation closes the whole family.
	//
	// ADDING A SCALED CLASS whose smaller side holds three or more men invalidates the
	// threshold -- see the note on the scale constants in Eval.h.
	//
	// Promotions are covered by the same count, and by nothing else: underpromotion reaches a
	// scaled class with no queen anywhere (K+R+P vs K+R+R, bxa8=N gives K+R+N vs K+R), so any
	// argument resting on "a promotion puts a queen on the board" is false. It does not need
	// one -- a promotion changes no man count and a capture-promotion removes exactly one, so
	// the bound above already holds for them.
	//
	// Three would very likely do: the side a scale HELPS is the side that is behind, and in
	// every class that side holds at most two men, which it keeps across its own capture. That
	// is a property of which side benefits rather than of which side is smaller, and it is the
	// more fragile of the two to hang a pruning guard on, so this keeps the coarser bound.
	//
	// Pruning is worth little down here anyway: a side reduced to three men has almost no
	// captures to prune. Two popcounts cost fractionally more than one, and the real cost is
	// the extra quiescence edges -- both measured in the bench, not assumed.
	constexpr int MATERIAL_PRUNING_MIN_PIECES = 4;

	// Whether both sides keep MATERIAL_PRUNING_MIN_PIECES men, the floor below which a SEE-pruned move may
	// be an endgame-scale change SEE cannot see. Shared by quiescence's pruners, razoring's check search and
	// capture SEE pruning.
	bool enough_men_for_see_pruning(const Board& board) noexcept
	{
		const auto boards = board.GetBitBoards();
		return std::min(std::popcount(boards[ePiece::ALL_WHITE_PIECES]),
		                std::popcount(boards[ePiece::ALL_BLACK_PIECES])) >= MATERIAL_PRUNING_MIN_PIECES;
	}

	// The highest score delta pruning credits a capture with; quiescence skips one whose bound is below alpha.
	// Shared with razoring's check search, which looks for exactly the skipped ones.
	int delta_pruning_bound(const Board& board, const Move& move, int stand_pat, int margin) noexcept
	{
		return stand_pat + MoveHelper::DeltaGain(move, board.GetEffectiveMovPiece(move), board.GetCapturedPiece(move)) +
		       margin;
	}

	// The node-level terms of the pruners with no eval margin or late index behind them -- quiet SEE,
	// capture SEE and history pruning; each adds its own flag and depth band.
	bool unmargined_pruning_node_eligible(int alpha, bool is_pv_node, bool in_check, bool is_exclusion_frame,
	                                      bool zugzwang_safe) noexcept
	{
		// A verification search's fail-low grants a singular extension, so it must come from a search.
		if (is_exclusion_frame || is_pv_node || in_check)
			return false;
		// With few pieces the key move is often a push, sacrifice or deflection these guards call bad, and
		// no eval margin or late index stands behind them to catch it.
		if (!zugzwang_safe)
			return false;
		return std::abs(alpha) < GameValues::Mate_Threshold;
	}

	// Whether `move`, read on the board before it is made, puts `side`'s pawn one step from promotion.
	bool pawn_push_to_seventh(const Board& board, const Move& move, eColor side) noexcept
	{
		const BITBOARD seventh = side == eColor::WHITE ? MASK_RANK_7 : MASK_RANK_2;
		return PieceHelper::IsPawn(board.GetPiece(move.from())) && ((UNIT << move.to()) & seventh) != 0;
	}

	// Razoring's depth band is 1 to 3: shallow enough that one quiescence search stands in for the subtree.
	constexpr int kRazoringMaxDepth = 3;

	// Whether the side to move has a pawn one quiet push from pawn_push_to_seventh()'s square.
	bool side_to_move_has_pawn_on_sixth(const Board& board) noexcept
	{
		const auto boards = board.GetBitBoards();
		return board.GetCurrentColor() == eColor::WHITE ? (boards[ePiece::WHITE_PAWN] & MASK_RANK_6) != 0
		                                                : (boards[ePiece::BLACK_PAWN] & MASK_RANK_3) != 0;
	}

} // namespace

bool AIPerplex::poll_search_limits(ThreadData& td)
{
	// Helpers never even reach the ++, so their nodes_since_check stays at 0 for the whole
	// search. They do still call StopRequested() elsewhere — search_with_aspiration() at
	// every retry boundary, and pvs()'s LMR re-search guard — so this gate bounds how often
	// the clock is read, not which threads read it.
	if (td.thread_id != 0 || (++td.nodes_since_check & 1023) != 0)
		return false;

	return control_.StopRequested() || control_.NodeLimitReached(td.nodes_searched + td.qnodes_searched);
}

namespace {
	// Whether a TT entry already resolves a node searched under (alpha, beta). Cutoff only: pvs() and
	// quiescence() never use an entry to narrow the window -- see the comments at their probes.
	bool tt_entry_cuts_off(const TTEntry& entry, int alpha, int beta) noexcept
	{
		return entry.bound == BoundType::EXACT || (entry.bound == BoundType::LOWER && entry.value >= beta) ||
		       (entry.bound == BoundType::UPPER && entry.value <= alpha);
	}

	// The entry claims the node is worth at least its value (LOWER or EXACT), and the value is no table
	// result or mate, against which margin arithmetic is meaningless.
	bool tt_value_is_unproven_lower_bound(const TTEntry& entry) noexcept
	{
		return (entry.bound == BoundType::LOWER || entry.bound == BoundType::EXACT) &&
		       std::abs(static_cast<int>(entry.value)) < GameValues::Proven_Threshold;
	}

	// A searched MAIN value that may raise reverse futility's comparison. A rule-50 context guard added
	// to the TT cutoff must apply here too.
	bool tt_refines_reverse_futility(const std::optional<TTEntry>& entry) noexcept
	{
		return entry && entry->phase == SearchPhase::MAIN && tt_value_is_unproven_lower_bound(*entry);
	}

	// Whether pvs()'s move loop must skip move: the singular verification's excluded move in such a
	// frame, else one excluded at the root: dropped by the tablebases or taken by an earlier multi-PV rank.
	bool is_excluded(const ThreadData& td, int ply, const Move& move, bool singular_frame) noexcept
	{
		return singular_frame ? move == td.excluded_move[ply] : td.is_root_excluded(move);
	}

	void record_tt_store(ThreadData& td, TTStoreOutcome outcome) noexcept
	{
		if constexpr (kTTStatsCompiled)
			td.telemetry.tt.record(outcome);
	}

	// Profiles a fail-high. Neither the root's nor a singular verification frame's is a cut: the
	// verification searches a reduced move set at its parent's ply. spent_before is the
	// nesting-exclusive node count of the moves searched before the cutting one.
	void record_ordering_cut(ThreadData& td, Move move, Move hash_move, int move_number, int depth, int ply,
	                         bool is_exclusion_frame, int64_t spent_before) noexcept
	{
		if constexpr (kSearchProfileCompiled) {
			if (ply == 0 || is_exclusion_frame)
				return;
			using enum OrderingStats::CutMove;
			const OrderingStats::CutMove type = move == hash_move ? HashMove
			                                    : MoveHelper::IsCapture(move) || MoveHelper::IsPromote(move)
			                                        ? CaptureOrPromotion
			                                    : move == td.killers[ply][0] || move == td.killers[ply][1] ? Killer
			                                                                                               : Quiet;
			td.telemetry.ordering.record_cut(move_number, type, depth, !hash_move.is_null(), spent_before);
		}
	}

	// Profiles how the history adjustment moved one reduction R away from its base. The base includes any
	// cut-node ply R got, so `capped` counts the bases that ply pushed onto the cap.
	void record_lmr_reach(LmrStats& stats, int depth, int move_number, int ordering_score, int r, int log_base,
	                      int log_divisor, int cap_slack, int cut_extra) noexcept
	{
		if constexpr (kSearchProfileCompiled) {
			const int base =
			    lmr_reduction(depth, move_number, ordering_score, 0, log_base, log_divisor, cap_slack, cut_extra);
			if (base == lmr_cap(depth, cap_slack))
				stats.capped++;
			if (r == base)
				return;
			if (std::abs(ordering_score) > 3 * ThreadData::HISTORY_MAX)
				stats.killer_adjusted++;
			else if (r < base)
				stats.adjusted_less++;
			else
				stats.adjusted_more++;
		}
	}

	// Profiles LmrCutNodeExtra's reach: whether the cut-node ply would move this reduction (R with the
	// ply against R without, same inputs, whatever the option is set to), under pvs()'s alternation label
	// and under the profile's Knuth-Moore one, so the counts say what switching rules would change. A PV
	// frame is cut under neither.
	void record_lmr_cut_reach(ThreadData& td, int ply, bool is_pv_node, bool alternation_cut, int depth,
	                          int move_number, int ordering_score, const SearchTuning& tuning) noexcept
	{
		if constexpr (kSearchProfileCompiled) {
			const bool knuth_moore_cut = td.telemetry.nodetypes.type_of(ply, is_pv_node) == NodeTypeStats::Cut;
			if (!alternation_cut && !knuth_moore_cut)
				return;
			const auto r = [&](int cut_extra) {
				return lmr_reduction(depth, move_number, ordering_score, tuning.lmr_history_divisor,
				                     tuning.lmr_log_base, tuning.lmr_log_divisor, tuning.lmr_cap_slack, cut_extra);
			};
			if (r(1) == r(0))
				return;
			LmrStats& stats = td.telemetry.lmr;
			if (!alternation_cut)
				stats.cut_knuth_moore_only++;
			else {
				stats.cut_raised++;
				if (!knuth_moore_cut)
					stats.cut_alternation_only++;
			}
		}
	}
} // namespace

// ProbCut's TT skip: the frame's MAIN entry is at least as deep as the store a cut would make (depth - 3)
// and valued below probcut_beta. An UPPER or EXACT entry there says a search as deep as the probe stayed
// below its bar; a LOWER one leaves open whether the probe would clear it. proven_only
// (ProbCutTtSkipProvenOnly) picks the side of that trade: true, the default, lets a LOWER entry's frame try,
// and false skips on any bound, giving up cuts for probes never started.
// ProbCutStats counts the skips. A QUIESCENCE entry carries another depth unit and is ignored, as at the cutoff.
bool AIPerplex::probcut_tt_skips(const std::optional<TTEntry>& entry, int depth, int probcut_beta,
                                 bool proven_only) noexcept
{
	return entry && entry->phase == SearchPhase::MAIN && entry->depth >= depth - 3 && entry->value < probcut_beta &&
	       (!proven_only || entry->bound != BoundType::LOWER);
}

// Out of line for has_no_legal_move()'s reason: the capture list would otherwise sit on the frame of every
// pvs() node, not only the few that try ProbCut.
//
// A capture is tried only when SEE says it can clear probcut_beta from the corrected eval. The threshold is
// not clamped: with the eval already above probcut_beta it is negative, so a capture SEE calls slightly
// losing still qualifies. Each qualifying capture first runs a
// quiescence pre-test against the raised bar, and only a pass pays for the depth - 4 probe; without the
// pre-test every failure would cost a probe rather than a quiescence.
//
// The probe child is not a cut node: the probe cuts only if that child fails low, the null-move child's
// reasoning. Its abort guards are the move loop's, one after the pre-test so an aborted quiescence never
// launches a probe, one after UndoMove; an aborted attempt keeps nothing (see the caller).
template <class PruningEval>
STRAT_NOINLINE AIPerplex::ProbCutResult AIPerplex::probcut(ThreadData& td, int depth, int probcut_beta, int ply,
                                                           const Move& hash_move, const PruningEval& pruning_eval,
                                                           TranspositionTable& tt)
{
	// ComputeCaptures also adds quiet promotions; the loop skips them, keeping capture-promotions. Ordered by
	// MVV-LVA, the order ScoreMoves gives inside a capture tier, with the hash move first when it is a capture.
	MoveList captures;
	MoveGenerator::ComputeCaptures(td.board, captures);
	MoveSorter::SortMovesByValue(captures, td.board);
	if (const auto hash_at = std::find(captures.begin(), captures.end(), hash_move); hash_at != captures.end())
		std::rotate(captures.begin(), hash_at, hash_at + 1);

	auto& stats = td.telemetry.probcut;
	const int64_t start_nodes = td.nodes_searched + td.qnodes_searched;
	const int64_t start_fail_nodes = stats.fail_nodes;

	// Read through the frame's cache once a capture exists, so with ProbCut on, a frame that reaches here
	// knows its static eval and then stores it in the TT and may update correction history at the bottom
	// of pvs(). Accepted: an uncached read would make ProbCut the one eval reader bypassing the
	// cache, and would pay an Evaluate() the frame then throws away. So a lab arm with only this option
	// changed measures ProbCut together with those effects.
	std::optional<int> see_threshold;
	int pretests = 0;
	for (const Move move : captures) {
		if (!MoveHelper::IsCapture(move))
			continue;
		if (!see_threshold)
			see_threshold = probcut_beta - pruning_eval();
		if (!See::see_ge(td.board, move, *see_threshold))
			continue;
		if (!td.board.DoMove(move))
			continue;

		// Scratch like the move loop's, and a searched edge like its moves.
		td.set_child_continuation_key(ply, move);
		td.nodes_searched++;
		if constexpr (kSearchProfileCompiled) {
			if (pretests == 0)
				stats.tried++;
			else
				stats.later++;
			stats.qsearches++;
		}
		++pretests;

		int value = -quiescence(td, -probcut_beta, -probcut_beta + 1, QSEARCH_BUDGET, ply + 1, tt);
		if (control_.IsAborted()) {
			td.board.UndoMove(move);
			return {ProbCutOutcome::Aborted, 0, Move::EmptyMove()};
		}
		if (value >= probcut_beta) {
			if constexpr (kSearchProfileCompiled) {
				stats.probes++;
				td.telemetry.nodetypes.expect_null_child(ply);
			}
			value = -pvs(td, depth - 4, -probcut_beta, -probcut_beta + 1, ply + 1, false, false, tt);
		}
		td.board.UndoMove(move);

		if (control_.IsAborted())
			return {ProbCutOutcome::Aborted, 0, Move::EmptyMove()};
		if (value >= probcut_beta)
			return {ProbCutOutcome::Cut, value, move};
	}

	if constexpr (kSearchProfileCompiled)
		if (pretests != 0)
			stats.record_failed(td.nodes_searched + td.qnodes_searched - start_nodes, start_fail_nodes);
	return {};
}

// Out of line to keep the MoveLists off pvs()'s frame. The child is in check, so it searches every evasion; its
// budget is the one quiescence gives a child of its own.
STRAT_NOINLINE bool AIPerplex::safe_check_beats_alpha(ThreadData& td, int alpha, int beta, int ply, int stand_pat,
                                                      TranspositionTable& tt)
{
	// Searches a check already on the board and takes it back.
	const auto made_check_beats_alpha = [&](const Move& move) {
		// A searched edge and a continuation key, like quiescence's own moves.
		td.qnodes_searched++;
		td.set_child_continuation_key(ply, move);
		const int score = -quiescence(td, -beta, -alpha, QSEARCH_BUDGET - 1, ply + 1, tt);
		td.board.UndoMove(move);

		// Unwind invariant, see pvs()'s move loop.
		return !control_.IsAborted() && score > alpha;
	};

	MoveList quiet_checks;
	MoveGenerator::ComputeQuietChecks(td.board, quiet_checks);
	for (const Move move : quiet_checks) {
		if (!See::see_ge(td.board, move, 0) || !td.board.DoMove(move))
			continue;
		if (made_check_beats_alpha(move))
			return true;
		if (control_.IsAborted())
			return false;
	}

	// Below this count quiescence delta-prunes nothing, so its verification searched every capture.
	if (!enough_men_for_see_pruning(td.board))
		return false;

	MoveList captures;
	MoveGenerator::ComputeCaptures(td.board, captures);
	for (const Move move : captures) {
		if (MoveHelper::IsPromote(move) ||
		    delta_pruning_bound(td.board, move, stand_pat, tuning_.delta_pruning_margin) >= alpha ||
		    !See::see_ge(td.board, move, 0) || !td.board.DoMove(move))
			continue;
		if (!td.board.InCheck()) {
			td.board.UndoMove(move);
			continue;
		}
		if (made_check_beats_alpha(move))
			return true;
		if (control_.IsAborted())
			return false;
	}
	return false;
}

// The tables' answer for a node at or past first_probe_ply_, stored and returned, or empty.
//
// WDL tables answer for a halfmove clock of zero. That misses almost nothing: the root has more men than the
// tables cover, so the first node they cover follows a capture, and it returns here, so nothing below it
// is searched. A covered node with a running clock lies only below a probe that failed, or in quiescence, which
// does not probe: that would cost more speed than the few mistakes it still avoids are worth.
//
// The store is EXACT, although a win might also be a quicker mate: the node returns this value in every
// window, so a hit agrees with a new probe. It outranks every searched depth, because the answer holds at any
// remaining depth, so ageing hardly retires it within a game. It is exempt from the unwind invariant like the
// stand-pat store: the value follows from the position alone, and no child was searched to produce it.
STRAT_NOINLINE std::optional<int> AIPerplex::probe_tables_at_node(ThreadData& td, std::uint64_t key, int ply,
                                                                  TranspositionTable& tt)
{
	if (td.board.halfmove_clock() != 0 || std::popcount(td.board.GetBitBoards()[ALL_PIECES]) > Syzygy::kMaxMen)
		return std::nullopt;
	const std::optional<Syzygy::Wdl> wdl = Syzygy::ProbeWdl(td.board);
	// The tables call a checkmated side merely lost; the ordinary search gives it the mate score.
	if (!wdl || (*wdl == Syzygy::Wdl::Loss && td.board.IsCheckmated()))
		return std::nullopt;
	++td.tbhits;
	const int value = Syzygy::NodeScore(*wdl, ply, draw_score(td));
	record_tt_store(td, tt.store(key, static_cast<int16_t>(value), static_cast<int16_t>(MAX_PLY - 1),
	                             static_cast<int16_t>(ply), Move::EmptyMove(), BoundType::EXACT, NodeType::ALL_NODE,
	                             SearchPhase::MAIN, kNoStaticEval));
	return value;
}

int AIPerplex::pvs(ThreadData& td, int depth, int alpha, int beta, int ply, bool is_pv_node, bool cut_node,
                   TranspositionTable& tt)
{
	assert(!(is_pv_node && cut_node));

	// Absolute backstop, first because it is what bounds every ply-indexed access below --
	// including the excluded_move[ply] read the PV clear is guarded on. A singular extension
	// searches a child at the parent's depth, so depth alone does not terminate the recursion
	// and ply has to bound it. The limit is MAX_PLY - 1 rather than MAX_PLY because the
	// null-move attempt below writes last_move_was_null[ply + 1].
	//
	// A verification search can never reach this: it runs at its parent's ply, and that
	// parent returned from this same test before it could launch one. So there is no row
	// another frame is building, and the clear is unconditional.
	if (ply >= MAX_PLY - 1) {
		td.pv_table.clear_ply(ply);
		return evaluate(td);
	}

	if (ply > td.seldepth)
		td.seldepth = ply;

	// This frame is a singular verification search when the slot is set: it re-enters pvs()
	// at the ply its parent is still working on, so it must leave that parent's PV row alone.
	// Everything else the exclusion state suppresses is guarded further down.
	//
	// The runtime flag is tested FIRST so a search with the feature off never reads excluded_move[]:
	// only the enabled feature can create an exclusion frame.
	const bool is_exclusion_frame = tuning_.singular_extensions_enabled && td.excluded_move[ply] != Move::EmptyMove();

	// A verification search is a null-window probe by construction; a PV exclusion frame would
	// mean the caller asked for a principal variation from a search forbidden a legal move.
	assert(!(is_exclusion_frame && is_pv_node) && "exclusion frame must not be a PV node");

	// Cleared before the two abort exits below, not after them. A frame that returns from either
	// has searched nothing, and its return value is the fabricated GameValues::Draw — safe for a
	// parent frame, which discards it at its own unwind guard, but not for the root: the value
	// travels out through search_with_aspiration() to iterative_deepening(), which would accept
	// it as this iteration's score alongside a still-populated row 0 from an earlier aspiration
	// retry. An empty row makes metrics.current_move empty, which is the INCOMPLETE rejection
	// the machinery already has — the same signal search_with_aspiration() publishes explicitly
	// when it is interrupted before entering pvs() at all.
	if (!is_exclusion_frame)
		td.pv_table.clear_ply(ply);

	// Fast early exit: IsAborted() reads only the latched atomic (no clock call).
	// After the first StopRequested() fires and latches the flag, this collapses
	// the entire call stack in O(depth) steps instead of O(tree_size).
	if (control_.IsAborted())
		return GameValues::Draw;

	if (poll_search_limits(td))
		return GameValues::Draw;

	// Test for 50 moves rule and threefold repetition. Unlike the two abort exits above, this is
	// a real game result, so it carries contempt.
	if (td.check_draws(ply))
		return draw_score(td);

	// Mate-distance pruning: this node scores at least -Mate + ply (mated now) and at most Mate - ply - 1
	// (mating with this move), so a window outside that range is settled. The root must return a move.
	//
	// A parent may store a bound built on this return, and any ply may read it: relative to this node it says
	// "mates in one at best" or "mated now at worst", which every position satisfies. ply decides only where the
	// tree is cut. The window is tested, never narrowed, for the reason given at the TT cutoff below.
	//
	// After the draw test, so a drawn node still scores the draw; before the horizon and the probes, which it saves.
	if (tuning_.mate_distance_pruning_enabled && ply > 0 &&
	    (alpha >= GameValues::Mate - ply - 1 || beta <= -GameValues::Mate + ply))
		return std::max(alpha, -GameValues::Mate + ply);

	// Horizon reached: quiescence resolves the node.
	if (depth <= 0) {
		if constexpr (kSearchProfileCompiled)
			td.telemetry.qsearch.roots++;
		return quiescence(td, alpha, beta, QSEARCH_BUDGET, ply, tt);
	}

	if constexpr (kSearchProfileCompiled)
		td.telemetry.nodetypes.record_frame(ply, is_pv_node, depth);

	const auto key = td.board.get_zobrist_hash();
	const int original_alpha = alpha;
	Move hash_move;

	// This node's own probe result, a copy: the lock-free table may replace the slot under another
	// thread. Empty for an exclusion frame, which does not probe.
	std::optional<TTEntry> tt_entry;

	// Singular eligibility inputs, filled from the same probe that supplies hash_move so the
	// entry is read once. Meaningless unless tt_usable_for_singular is true.
	bool tt_usable_for_singular = false;
	int tt_value_for_singular = 0;

	// This node's static evaluation, computed at most once and shared by every pruner that reads it, or
	// served by the probe below from an entry of either phase. Only ever call node_eval() while
	// td.board holds THIS position: after DoMove() it holds a child, whose evaluation is a different
	// number from the other side's point of view.
	int static_eval = 0;
	bool static_eval_known = false;
	bool static_eval_served = false; // served and not yet counted; read only by a stats build

	// TT probe. Skipped entirely for a verification search: this key describes the position
	// with every legal move available, and an exclusion search is asking about a strictly
	// smaller move set. Taking a cutoff from it would answer the wrong question, and the
	// store side is suppressed for the same reason at the bottom of this function.
	if (!is_exclusion_frame) {
		if constexpr (kTTStatsCompiled)
			++td.telemetry.tt.main_probes;
		tt_entry = tt.probe(key, ply);
		if (const auto& entry = tt_entry) {
			if constexpr (kTTStatsCompiled)
				++td.telemetry.tt.main_hits;
			if (entry->static_eval != kNoStaticEval) {
				static_eval = entry->static_eval;
				static_eval_known = true;
				static_eval_served = true;
			}
			// Quiescence entries carry a different depth unit and are not trusted here.
			if (entry->phase == SearchPhase::MAIN) {
				hash_move = entry->best_move;

				// Critical: Don't use TT cutoffs at PV nodes.
				//
				// Cutoff only: an entry is used when it already resolves this node against the
				// caller's window, and never to narrow alpha or beta. A narrowing is invisible to
				// the classification at the bottom of this function, which measures best_value
				// against the original_alpha captured above, so the node would search under one
				// window and report under another -- returning, and storing as EXACT, a value the
				// caller never asked about.
				//
				// It costs nothing: every call site that passes is_pv_node = false also passes a
				// null window, so beta == alpha + 1 here and neither bound had room to move.
				if (!is_pv_node && entry->depth >= depth && tt_entry_cuts_off(*entry, alpha, beta)) {
					if constexpr (kTTStatsCompiled)
						++td.telemetry.tt.main_cutoffs;
					return entry->value;
				}

				// A singular candidate needs an entry that already claims this move is at
				// least as good as its value (LOWER or EXACT), is no table result or mate --
				// the margin arithmetic below is meaningless against one -- and was searched
				// to nearly this depth.
				tt_usable_for_singular = tuning_.singular_extensions_enabled && hash_move != Move::EmptyMove() &&
				                         tt_value_is_unproven_lower_bound(*entry) &&
				                         entry->depth >= depth - tuning_.singular_tt_depth_margin;
				tt_value_for_singular = entry->value;
			}
		}
	}

	// Tablebases. One comparison for a search without them, whose first_probe_ply_ no ply reaches. A PV node
	// returns too: its line ends where the tables begin.
	if (ply >= first_probe_ply_) [[unlikely]] {
		if (const std::optional<int> table_value = probe_tables_at_node(td, key, ply, tt)) {
			// The parent of a verification search is the same position, so it would have returned here first.
			assert(!is_exclusion_frame && "a verification search below a node the tables answer");
			return *table_value;
		}
	}

	// A multi-PV rank after the first, or any root the tablebases filtered: an ordinary PV root that may
	// not play the excluded moves. Unlike a singular verification it probes, writes its PV row and keeps
	// every other root behaviour; only its stores at this key are suppressed, below. The probe finds an
	// excluded move, or nothing this root stored, so the previous depth's move at this rank orders the root
	// instead.
	const bool root_exclusion_frame = ply == 0 && td.root_excluded_count != 0;
	if (root_exclusion_frame && !td.root_rank_hint.is_null() && !td.is_root_excluded(td.root_rank_hint))
		hash_move = td.root_rank_hint;
	const bool any_exclusion = is_exclusion_frame || root_exclusion_frame;

	const bool in_check = td.board.InCheck();

	// Internal iterative reduction. Everything below sees the reduced depth, the TT store included, so
	// the entry claims only the depth actually searched.
	if (iir_eligible(depth, is_pv_node, in_check, is_exclusion_frame, hash_move))
		--depth;

	// The zugzwang floor the pruning guards below rest on, established once per node rather than
	// once per guard. The two preconditions lead only as an ordering optimisation, so a PV node or
	// one in check never pays for the popcount; each guard still tests them for itself. A node
	// that clears those two but bails on a later guard -- an exclusion frame, a mate-range beta, a
	// null-move child -- still pays the popcount.
	const bool zugzwang_safe = !is_pv_node && !in_check && has_two_non_pawn_pieces(td.board);

	const auto node_eval = [&] {
		if (!static_eval_known) {
			static_eval = evaluate(td);
			static_eval_known = true;
			if constexpr (kTTStatsCompiled)
				++td.telemetry.tt.eval_computed;
		} else if (static_eval_served) {
			if constexpr (kTTStatsCompiled)
				++td.telemetry.tt.eval_served;
			static_eval_served = false;
		}
		return static_eval;
	};

	// The eval razoring, ProbCut, reverse futility and frontier futility read: node_eval() plus this thread's
	// correction history while correction_history_enabled, else node_eval() itself. Computed once and cached for the frame,
	// and the cache is load-bearing: descendants that share a key with this frame write the same
	// slot during the move loop, so a recomputed value could differ between frontier's skip test and its
	// fail-low floor, and the floor could then exceed the alpha it skipped under. static_eval stays raw
	// for the TT (storable_static_eval()). Same board rule as node_eval().
	int corrected_eval = 0;
	bool corrected_eval_known = false;
	// Search profile only: the pawn slot's correction when corrected_eval was cached, so the update compares
	// both against the entries pruning read, not ones this frame's descendants have since moved.
	int pawn_only_correction = 0;
	const auto pruning_eval = [&] {
		if (!tuning_.correction_history_enabled)
			return node_eval();
		if (!corrected_eval_known) {
			corrected_eval = corrected_static_eval(td, node_eval(), ply);
			corrected_eval_known = true;
			if constexpr (kSearchProfileCompiled)
				pawn_only_correction =
				    td.correction_history->pawn_entry(td.board.GetCurrentColor(), td.board.GetBitBoards()) /
				    tuning_.correction_history_grain;
		}
		return corrected_eval;
	};
	// Search profile: one read per frame and consumer, at its pruning comparison only.
	bool frontier_read_recorded = false;
	const auto record_correction_read = [&](CorrectionStats::Consumer consumer) {
		if constexpr (kSearchProfileCompiled)
			if (tuning_.correction_history_enabled)
				record_correction_read_stats(td, consumer, depth, static_eval, corrected_eval, ply);
	};

	// Reverse futility pruning. A shallow non-PV node whose static evaluation (pruning_eval()) already stands
	// a margin above beta is reported as a fail-high without being searched. A node the transposition
	// table already resolved never reaches here, and in_check is available by now. The eligibility test
	// leads so the Evaluate() call -- the feature's entire first-order cost -- is paid only on a
	// node that could actually be cut.
	if (reverse_futility_eligible(depth, beta, is_pv_node, in_check, is_exclusion_frame, zugzwang_safe)) {
		// Fail-hard, and no transposition store. The evidence is one static evaluation and not
		// a search, so storing it would let a speculative bound answer a later, deeper probe.
		//
		// Returning beta rather than the evaluation is load-bearing, not a style choice. Every
		// caller that can reach this guard passes a null window, so beta lands back at the parent
		// as exactly its alpha -- no improvement, hence no killer, history or PV write, and a
		// null-move child returns beta - 1, one below the cutoff that would otherwise store a
		// LOWER bound. A fail-soft return would break all of that at once.
		//
		// A TT LOWER or EXACT value raises only this comparison, never pruning_eval(): frontier futility's
		// fail-low floor reports pruning_eval() + margin, and a raised one could exceed the alpha it skipped
		// under.
		// Any stored depth: an entry as deep as the pre-IIR depth that clears the margin has already cut
		// off above, so refining entries are shallower -- or, after IIR, at the reduced depth. Read here,
		// not in the probe, so a node that never reaches reverse futility pays nothing for it.
		int rfp_eval = pruning_eval();
		record_correction_read(CorrectionStats::ReverseFutility);
		if (tuning_.reverse_futility_tt_refine_enabled && tt_refines_reverse_futility(tt_entry))
			rfp_eval = std::max(rfp_eval, static_cast<int>(tt_entry->value));
		if (rfp_eval - tuning_.reverse_futility_margin * depth >= beta) {
			if constexpr (kSearchProfileCompiled)
				td.telemetry.pruning.record_rfp(depth);
			return beta;
		}
	}

	// Declared before razoring so the unwind guards below it, razoring's, null move's and ProbCut's,
	// have the same value to return as the guard in the move loop: the best score over the children that
	// actually completed, still the -Search_Init sentinel when none did.
	int best_value = -GameValues::Search_Init;

	// Razoring: reverse futility's mirror. A shallow node whose eval stands a margin below alpha
	// verifies with the quiescence search the horizon would run, and returns without a search when that
	// fails low too. After reverse futility, which wins when both could fire, and before null move, which
	// such a node would fail.
	//
	// Fail-hard alpha, and no TT store. The null-window parent sees exactly its beta and cuts on quiescence
	// evidence, as it does after LMP's depth-2 fail-low; a MAIN UPPER at this depth would answer later probes
	// that the verification's own QSEARCH entry already answers. Nothing else persistent is written here.
	//
	// That quiescence sees no quiet check, and delta-prunes a capture on its material gain even when it mates,
	// so RazoringChecks searches the safe checks of both kinds before the cut. Here and not inside quiescence,
	// where entries at one key and budget would then mean two different searches, and every node would pay a
	// gives-check test. A check that beats alpha only reopens the frame: its score is not returned, so razoring
	// still claims nothing but fail-lows.
	if (razoring_eligible(td.board, depth, alpha, beta, is_pv_node, in_check, is_exclusion_frame) &&
	    pruning_eval() + tuning_.razoring_margin * depth < alpha) {
		if constexpr (kSearchProfileCompiled) {
			td.telemetry.razor.record_try(depth);
			td.telemetry.qsearch.roots++;
		}
		const int value = quiescence(td, alpha, beta, QSEARCH_BUDGET, ply, tt);
		if (control_.IsAborted())
			return best_value;
		bool cut = value <= alpha;
		if (cut && tuning_.razoring_checks_enabled) {
			// The stand-pat quiescence reads here, not pruning_eval(): they differ while CorrectionHistoryQsearch
			// is off.
			cut = !safe_check_beats_alpha(td, alpha, beta, ply, quiescence_stand_pat(td, node_eval(), ply), tt);
			if (control_.IsAborted())
				return best_value;
		}
		if (cut) {
			if constexpr (kSearchProfileCompiled)
				td.telemetry.razor.record_cut(depth);
			return alpha;
		}
	}

	// Null-move pruning: cheap cutoff attempt before move generation.
	// should_try_null_move() centralises every guard (enabled flag, exclusion frame, PV/in-check,
	// depth, mate-score, consecutive-null, zugzwang) so it can be unit tested directly.
	if (should_try_null_move(td, depth, beta, ply, is_pv_node, in_check, zugzwang_safe)) {
		const int R = null_move_reduction(depth, tuning_.null_move_reduction, tuning_.null_move_depth_divisor);

		// Search profile: the pass's child is expected to fail low, and a failed attempt's nodes exclude
		// those already counted by failed attempts nested inside it.
		auto& null_stats = td.telemetry.nullmove;
		int64_t null_start = 0;
		int64_t null_start_fail = 0;
		if constexpr (kSearchProfileCompiled) {
			null_stats.tried++;
			null_start = td.nodes_searched + td.qnodes_searched;
			null_start_fail = null_stats.fail_nodes;
			td.telemetry.nodetypes.expect_null_child(ply);
		}

		td.last_move_was_null[ply + 1] = true;
		// Scratch for the child about to be searched, overwritten before any other reader, so like
		// last_move_was_null it may be written above the abort guard.
		td.cont_key[ply + 1] = kNoContinuation;
		td.board.DoNullMove();
		// Not a cut node: the pass cuts only if this child fails low (see pvs()'s cut_node).
		const int null_score = -pvs(td, depth - 1 - R, -beta, -beta + 1, ply + 1, false, false, tt);
		td.board.UndoNullMove();
		td.last_move_was_null[ply + 1] = false;

		// Unwind invariant, see the move loop below: null_score comes from a search that was
		// cut off, so the store it would justify is not ours to make.
		if (control_.IsAborted())
			return best_value;

		if (null_score >= beta) {
			if constexpr (kSearchProfileCompiled)
				null_stats.cutoffs++;
			record_tt_store(td,
			                tt.store(key, static_cast<int16_t>(null_score), static_cast<int16_t>(depth),
			                         static_cast<int16_t>(ply), Move::EmptyMove(), BoundType::LOWER, NodeType::CUT_NODE,
			                         SearchPhase::MAIN, storable_static_eval(td, static_eval_known, static_eval)));
			return null_score;
		}

		if constexpr (kSearchProfileCompiled)
			null_stats.record_failed(td.nodes_searched + td.qnodes_searched - null_start, null_start_fail);
	}

	// ProbCut: a capture that clears beta + margin in quiescence and
	// then at depth - 4 is taken as proof the frame would fail high at full depth. Here, after null move, so a
	// frame null move cut never reaches it, and before the singular verification, which a cut pre-empts
	// along with multi-cut. The guards are in probcut_eligible().
	//
	// No material guard (MATERIAL_PRUNING_MIN_PIECES): that protects moves SEE prunes unverified, while
	// here SEE only filters, and the cut comes from real searches scored by the real eval, endgame scale
	// included. In a scaled ending SEE can forgo a cut but not create one; the risk left is a long
	// conversion depth - 4 misses, which the tactical gates and the lab cover.
	if (probcut_eligible(depth, beta, is_pv_node, in_check, is_exclusion_frame)) {
		const int probcut_beta = beta + tuning_.probcut_margin;
		if constexpr (kSearchProfileCompiled)
			td.telemetry.probcut.eligible++;
		if (probcut_tt_skips(tt_entry, depth, probcut_beta, tuning_.probcut_tt_skip_proven_only)) {
			if constexpr (kSearchProfileCompiled)
				td.telemetry.probcut.tt_skips++;
		} else {
			const ProbCutResult probe = probcut(td, depth, probcut_beta, ply, hash_move, pruning_eval, tt);
			// The unwind invariant: an aborted attempt stores nothing and best_value is still the sentinel.
			if (probe.outcome == ProbCutOutcome::Aborted)
				return best_value;
			if (probe.outcome == ProbCutOutcome::Cut) {
				if constexpr (kSearchProfileCompiled)
					td.telemetry.probcut.cutoffs++;
				// LOWER at depth - 3: the capture plus its depth - 4 child is nominally a depth - 3 search of
				// this node, and the child's fail-soft value bounds it there. A full-depth store (null move's
				// rule) would let one probe answer later visits at depth - 1 and depth. Then fail-hard beta: the
				// claim at this depth is the speculative one, so the null-window caller gets exactly its alpha
				// and writes no killer, history or PV, and this frame's own writes lie below this return. Where
				// the entry is reused: Docs/EngineContracts.md.
				record_tt_store(td,
				                tt.store(key, static_cast<int16_t>(probe.value), static_cast<int16_t>(depth - 3),
				                         static_cast<int16_t>(ply), probe.move, BoundType::LOWER, NodeType::CUT_NODE,
				                         SearchPhase::MAIN, storable_static_eval(td, static_eval_known, static_eval)));
				return beta;
			}
		}
	}

	// In check, only the legal evasions, typically a handful of the pseudo-legal moves, in the same
	// relative order: the tree is the same, without scoring, sorting and rejecting the rest.
	// A staged frame starts with the captures and promotions alone; the loop appends the quiets.
	MoveList move_list;
	bool quiets_pending = staged_generation_eligible(depth, in_check, hash_move);
	if (in_check)
		MoveGenerator::ComputeEvasions(td.board, move_list);
	else if (quiets_pending)
		MoveGenerator::ComputeCaptures(td.board, move_list);
	else
		MoveGenerator::ComputeLegalMoves(td.board, move_list);

	Move best_move;

	// Stack-allocated scored index array — zero heap allocation per call.
	ScoredMoves scored_idx;
	int n = static_cast<int>(move_list.size());
	const eColor side = td.board.GetCurrentColor();

	const ContinuationRows cont_rows = td.continuation_rows(ply, tuning_.continuation_history_plies);
	const MoveScoringContext scoring = td.scoring_context(ply, cont_rows);
	// Orders only [0]; the loop orders the rest on reaching si == 1, since most nodes never search a
	// second move.
	MoveSorter::ScoreMovesBestFirst(move_list, n, scoring, hash_move, scored_idx);

	// Singular extension: if the transposition table's move is much better than every
	// alternative, search it one ply deeper. The verification runs HERE, before the move
	// loop, because the loop only learns a move is legal from DoMove() returning true --
	// by the time it can name a "first legal move" the board already holds the child, and
	// the verification has to search this position, at this ply.
	//
	// Hoisting costs the exactness of "first legal move", so eligibility instead requires
	// the hash move to be sorted first (ScoreMovesBestFirst guarantees that whenever one exists) and
	// the loop re-checks that it was also the first LEGAL one before applying the extension.
	// A hash move that fails legality wastes one verification and grants nothing.
	int singular_extension = 0;
	// !is_exclusion_frame is defence in depth, not the thing that stops a nested
	// verification: an exclusion frame skipped the TT probe, so it has no hash move and no
	// usable entry and fails the gate on those terms first. Kept so the intent survives a
	// future change to what an exclusion frame is allowed to read.
	const bool singular_eligible = tuning_.singular_extensions_enabled && ply > 0 && !in_check && !is_exclusion_frame &&
	                               depth >= tuning_.singular_min_depth && tt_usable_for_singular && n > 0 &&
	                               move_list[scored_idx[0].second] == hash_move;

	if (singular_eligible) {
		// These two are incremented before the abort guard below, the same exemption the
		// node counters take: they measure work attempted, not results kept.
		// The extensions counter is deliberately below it, because that one IS a result.
		td.telemetry.singular.eligible++;

		const int singular_beta = tt_value_for_singular - tuning_.singular_margin_factor * depth;
		// Clamped, not asserted. A verification that fell through to quiescence() would be
		// worthless and wrong -- quiescence carries no exclusion state, so it would search
		// the excluded move and use the normal transposition table -- and singular_min_depth
		// is a mutable tuning field that a parameter sweep is expected to lower. Leaving
		// this to the default value plus a Debug assert would make a Release sweep binary
		// silently produce garbage extension decisions.
		const int verify_depth = std::max(1, (depth - 1) / 2);

		td.telemetry.singular.verifications++;

		int verify_value;
		{
			// Both trees, because a verification's cost includes the quiescence it reaches.
			const int64_t nodes_before = td.nodes_searched + td.qnodes_searched;
			const ExcludedMoveGuard guard(td, ply, hash_move);
			// Search profile: the verification shares this ply's slot, and is expected to fail low.
			const VerificationNodeTypeGuard type_guard(td, ply);
			// Not a cut node: the extension needs this search to fail low (see pvs()'s cut_node).
			verify_value = pvs(td, verify_depth, singular_beta - 1, singular_beta, ply, false, false, tt);
			td.telemetry.singular.verification_nodes += (td.nodes_searched + td.qnodes_searched) - nodes_before;
		}

		// Unwind invariant: the verification was cut off mid-tree, so its result is not
		// ours to act on. No move has been searched yet, so best_value is still the
		// sentinel -- the board was never touched, and there is nothing to restore.
		if (control_.IsAborted())
			return best_value;

		// Strict fail-low: no alternative reached the margin, so the hash move stands alone.
		if (verify_value < singular_beta) {
			singular_extension = 1;
			td.telemetry.singular.extensions++;
		}

		// Multi-cut. Fail-hard and no store, as reverse futility and for the same reasons: the
		// evidence is a shallower TT bound plus one reduced-depth search, so a stored LOWER bound at
		// this depth would answer later full-depth probes, and a return above beta would let the
		// null-window parent store a tighter bound than any full-depth search supports.
		if (singular_multicut_eligible(verify_value, singular_beta, beta, is_pv_node)) {
			td.telemetry.singular.multicuts++;
			return beta;
		}
	}

	bool move_found = false;

	// LMR's "late" means late among the LEGAL moves. si cannot answer that: the list is
	// pseudo-legal, so illegal moves sorted ahead of a legal one would inflate its index.
	int legal_moves_searched = 0;

	// Frontier futility pruning: at a node within FrontierFutilityMaxDepth, a quiet move is skipped when
	// the parent's static evaluation (pruning_eval()) stands a margin below alpha. Node-level guards here, move-level ones
	// below. Each ply above 1 widens the margin by a pawn; the guard and the floor read the same value.
	const bool frontier_node = frontier_futility_eligible(depth, alpha, is_pv_node, in_check, is_exclusion_frame);
	const int frontier_margin = tuning_.frontier_futility_margin + kFrontierFutilityMarginPerPly * (depth - 1);
	bool frontier_skipped = false;
	const auto frontier_eval = [&] {
		const int eval = pruning_eval();
		if constexpr (kSearchProfileCompiled)
			if (!frontier_read_recorded) {
				record_correction_read(CorrectionStats::FrontierFutility);
				frontier_read_recorded = true;
			}
		return eval;
	};

	// Late move pruning: at a depth-2 null-window node, or depth 3 behind its flag, a late quiet move is
	// skipped outright. Depth is read after IIR's decrement, so a no-hash depth-4 frame searched at 3 counts.
	const bool lmp_node = late_move_pruning_eligible(depth, alpha, beta, is_pv_node, in_check, is_exclusion_frame);
	const int lmp_min_index = depth == kLateMovePruningDepth3 ? tuning_.late_move_pruning_depth3_min_index
	                                                          : tuning_.late_move_pruning_min_index;
	bool lmp_skipped = false;

	// Quiet SEE pruning: a shallow non-PV quiet move that loses material on its destination is skipped.
	const bool quiet_see_node =
	    quiet_see_pruning_eligible(depth, alpha, is_pv_node, in_check, is_exclusion_frame, zugzwang_safe);
	bool quiet_see_skipped = false;

	// Capture SEE pruning: a shallow non-PV capture that SEE says loses more than margin * depth is skipped.
	const bool capture_see_node =
	    capture_see_pruning_eligible(td.board, depth, alpha, is_pv_node, in_check, is_exclusion_frame, zugzwang_safe);
	bool capture_see_skipped = false;

	// History pruning: a shallow non-PV quiet whose history says it rarely works is skipped. Off at
	// HistoryPruningMaxDepth=0, where no frame is eligible and every move-level term below is false.
	const bool history_node =
	    history_pruning_eligible(depth, alpha, beta, is_pv_node, in_check, is_exclusion_frame, zugzwang_safe);
	bool history_skipped = false;

	// Search profile: a late cut's cost is the nodes spent since the loop began up to the cutting
	// move, minus the late-cut nodes already counted by nodes nested in that span.
	const int64_t profile_loop_nodes = td.nodes_searched + td.qnodes_searched;
	const int64_t profile_loop_late = td.telemetry.ordering.late_nodes;
	int64_t profile_move_nodes = 0;
	int64_t profile_move_late = 0;

	// The moves whose child search completed, by sorted index: the quiets among them take a history
	// malus when a later quiet cuts.
	ThreadData::SearchedMoves searched;

	// Iterate by sorted index — no rebuild of move_list needed
	for (int si = 0; si < n || quiets_pending; ++si) {
		// First, before any continue: nothing may read scored_idx beyond [0] until the tail is ordered.
		if (si == 1)
			MoveSorter::OrderRemaining(move_list, scored_idx, 1, n);

		// A staged frame appends its quiets once the next entry is no longer a good capture or
		// promotion. Those outrank both killers and every quiet, so the moves already taken are the
		// unstaged order's prefix; sorting the losing captures together with the quiets gives its
		// suffix, with ties only inside one generator's run, which keeps its relative order.
		if (quiets_pending && (si == n || scored_idx[si].first < MoveSorter::kGoodCaptureTier)) {
			quiets_pending = false;
			const int first_quiet = n;
			MoveGenerator::ComputeQuiets(td.board, move_list);
			n = static_cast<int>(move_list.size());
			MoveSorter::ScoreAppended(move_list, first_quiet, n, scoring, scored_idx);
			// At si == 0 only the front needs ordering; the si == 1 sort above orders the rest.
			if (si == 0)
				MoveSorter::SelectBest(move_list, scored_idx, 0, n);
			else
				MoveSorter::OrderRemaining(move_list, scored_idx, si, n);
			// The captures were spent and there are no quiets either.
			if (si == n)
				break;
		}
		const Move& move = move_list[scored_idx[si].second];

		// The move a verification search is proving the alternatives against is not one of them, and
		// neither is a move excluded at the root. The two kinds never meet in one frame: a
		// verification runs at its parent's ply, singular eligibility requires ply > 0, and a root
		// exclusion frame is ply 0 alone. So one bool gates both, and a plain search pays only for it.
		if (any_exclusion && is_excluded(td, ply, move, is_exclusion_frame))
			continue;

		// Ahead of the frontier guards so their work overlaps the child's bucket miss; a quiet move
		// that a pruning guard then skips wastes the prefetch.
		td.board.PrefetchChild(move);

		// The pre-move half of the frontier guards, tested while td.board still holds this node,
		// so the evaluation read is the parent's. Only a move passing every cheap term pays for it.
		// legal_moves_searched >= 1 keeps the first legal move searched, so a skip can never leave
		// the node without a move and fabricate a mate or stalemate. The hash move sorts first, so
		// excluding it is defence in depth behind that same term. From depth 2 a push to the seventh is
		// kept: below the opponent's reply our quiescence promotes, a gain no margin covers. At depth 1 the
		// opponent's quiescence stands pat first, so nothing is lost. LMP and quiet SEE may still skip such
		// a push; a frame mixing their skips with frontier's then claims their alpha, not this floor.
		const bool frontier_candidate = frontier_node && legal_moves_searched >= 1 && !MoveHelper::IsCapture(move) &&
		                                !MoveHelper::IsPromote(move) && move != td.killers[ply][0] &&
		                                move != td.killers[ply][1] && move != hash_move &&
		                                frontier_eval() + frontier_margin <= alpha &&
		                                !(depth >= 2 && pawn_push_to_seventh(td.board, move, side));

		// The pre-move half of the late-move guards. legal_moves_searched is the index this move takes
		// if DoMove() accepts it: every legal move counts, exempt and skipped ones included, and a
		// rejected pseudo-legal move does not. The hash move sorts first, so its exemption is defence
		// in depth. Unlike quiet SEE pruning, LMP requires neither a non-mated searched score nor
		// two non-pawn pieces.
		const bool lmp_candidate = lmp_node && legal_moves_searched >= lmp_min_index && !MoveHelper::IsCapture(move) &&
		                           !MoveHelper::IsPromote(move) && move != td.killers[ply][0] &&
		                           move != td.killers[ply][1] && move != hash_move;

		// The pre-move half of the history-pruning guards. The score is the ordering score LMR reads; a
		// hash move scores far above any quiet, so the score test excludes it. A killer is compared live:
		// unstaged quiets are scored before singular verification, which can store a new killer at this
		// ply, so a killer may carry a stale negative score; the compares follow the score test, so a
		// non-candidate never pays for them. zugzwang_safe stands in for the late index or eval margin
		// LMP and frontier have and this guard lacks: from index 1 with no eval term, a K+P ending could
		// lose every move but the first. While every searched move is mated, the rescue is often a move
		// history never rewarded. Castling is excluded: at most two moves a node, and often the one move a
		// king needs whatever its history says.
		const bool history_candidate = history_node && !frontier_candidate && !lmp_candidate &&
		                               legal_moves_searched >= 1 && best_value > -GameValues::Mate_Threshold &&
		                               ThreadData::is_quiet(move) && !MoveHelper::IsCastle(move) &&
		                               scored_idx[si].first < -tuning_.history_pruning_threshold &&
		                               move != td.killers[ply][0] && move != td.killers[ply][1];

		// The pre-move half of the quiet-SEE guards; SEE needs the unmade board and is the costliest term,
		// so it runs last. The hash move sorts first, so its exemption is defence in depth behind the
		// legal count. A frontier, late-move or history candidate skips under the same post-move gates, so
		// its SEE call would be wasted. While every searched move has returned a mated score the only rescue
		// is often a sacrificial block, which is exactly what SEE calls losing. best_value starts below that bound, so
		// that term alone also keeps the first legal move; the legal count states the rule outright.
		const bool quiet_see_candidate =
		    quiet_see_node && !frontier_candidate && !lmp_candidate && !history_candidate &&
		    legal_moves_searched >= 1 && best_value > -GameValues::Mate_Threshold && ThreadData::is_quiet(move) &&
		    !MoveHelper::IsCastle(move) && move != td.killers[ply][0] && move != td.killers[ply][1] &&
		    move != hash_move && !See::see_ge(td.board, move, -tuning_.quiet_see_pruning_margin * depth * depth);

		// The pre-move half of the capture-SEE guards; the other guards all exclude captures. A capture landing
		// where the opponent's last move did is kept: such recaptures beat alpha far more often than other
		// SEE-losing captures. Below a null move there is no last move, so nothing is kept for it. The
		// losing-tier read only filters the SEE call: a capture outside it has SEE >= 0 and would pass. The
		// threshold is linear in depth, so a capture skipped here is SEE-losing at every shallower eligible
		// depth, which the fail-low store below relies on.
		const bool capture_see_candidate =
		    capture_see_node && legal_moves_searched >= 1 && best_value > -GameValues::Mate_Threshold &&
		    MoveHelper::IsCapture(move) && !MoveHelper::IsPromote(move) && move != hash_move &&
		    MoveSorter::IsLosingCaptureScore(scored_idx[si].first) &&
		    (td.cont_key[ply] == kNoContinuation || continuation_to(td.cont_key[ply]) != move.to()) &&
		    !See::see_ge(td.board, move, -tuning_.capture_see_pruning_margin * depth);

		// In check the list is ComputeEvasions(), legal by construction, so DoMove() never rejects
		// there. DoMove() tests legality regardless: on the few moves of an in-check node that costs too
		// little to justify a second, unchecked DoMove entry point.
		const bool played = td.board.DoMove(move);
		assert(played || !in_check);
		if (played) {
			const int move_number = legal_moves_searched++; // 0 for the first legal move
			int value;

			// The post-move half: a checking move is never skipped, nor one that draws on the spot
			// by repetition or the fifty-move rule -- the child would return a draw score, which a
			// side the margin calls lost may badly need. The board is restored before the skip,
			// and the skip precedes every PV, killer and history write below.
			if (frontier_candidate && !td.check_draws(ply + 1) && !td.board.InCheck()) {
				td.board.UndoMove(move);
				td.telemetry.frontier.skips++;
				frontier_skipped = true;
				continue;
			}

			// The post-move half, for the same reasons as frontier futility's: no checking move and no
			// immediate draw is skipped. A skip runs no child search, so it needs no abort read of its own.
			if (lmp_candidate && !td.check_draws(ply + 1) && !td.board.InCheck()) {
				td.board.UndoMove(move);
				td.telemetry.lmp.skips++;
				lmp_skipped = true;
				continue;
			}

			// The post-move half, the same as every quiet pruner's. A skipped move takes no malus: its
			// searched bit stays clear, so nothing in this frame updates its history. A malus would
			// compound the evidence that caused the skip, with nothing searched to justify it.
			if (history_candidate && !td.check_draws(ply + 1) && !td.board.InCheck()) {
				td.board.UndoMove(move);
				td.telemetry.history_pruning.skips++;
				history_skipped = true;
				continue;
			}

			// The post-move half, again the same: no checking move and no immediate draw.
			if (quiet_see_candidate && !td.check_draws(ply + 1) && !td.board.InCheck()) {
				td.board.UndoMove(move);
				td.telemetry.quiet_see.skips++;
				quiet_see_skipped = true;
				continue;
			}

			// The post-move half: no checking move, since a losing capture that checks recovers more often. No
			// draw test: a capture resets the halfmove clock, so the child is neither a repetition nor a
			// fifty-move draw.
			if (capture_see_candidate && !td.board.InCheck()) {
				td.board.UndoMove(move);
				td.telemetry.capture_see.skips++;
				capture_see_skipped = true;
				continue;
			}

			// Scratch like the null move's key.
			td.set_child_continuation_key(ply, move);

			if constexpr (kSearchProfileCompiled) {
				profile_move_nodes = td.nodes_searched + td.qnodes_searched;
				profile_move_late = td.telemetry.ordering.late_nodes;
				// The child's expected Knuth-Moore type, one write shared by all of this move's searches.
				td.telemetry.nodetypes.expect_move_child(ply, is_pv_node, move_number);
			}

			// One per legal move edge actually searched, as in quiescence(): a move DoMove
			// rejects or a pruning guard skips above is not a node.
			td.nodes_searched++;

			if (move_number == 0) {
				// The hash-move re-check is the other half of the eligibility test: the
				// verification above only established that this move sorted first, and
				// this is where it is confirmed to be the first move that was also legal.
				const int child_depth = (singular_extension != 0 && move == hash_move) ? depth : depth - 1;

				// Full window search for first move
				// A PV frame's first move is PV, so not cut; any other frame's flips.
				value = -pvs(td, child_depth, -beta, -alpha, ply + 1, is_pv_node, !is_pv_node && !cut_node, tt);
			} else {
				assert(move_number >= 1); // this branch, not the tunable gate, meets lmr_reduction()'s precondition

				const bool is_capture = MoveHelper::IsCapture(move);
				const bool is_promotion = MoveHelper::IsPromote(move);
				// Read live, so a killer stored by a singular verification search at this same
				// ply lands here: it exempts the move from LMR and changes the DEPTH this node
				// searches it at. That is why an enabled build is not "the same tree plus one
				// ply". It cannot make a result wrong -- the killer is a genuine refutation in
				// this position, and the value still comes from a real search at whatever depth
				// it ends up using -- and it is deterministic at Threads=1.
				const bool is_killer = (move == td.killers[ply][0] || move == td.killers[ply][1]);

				// The board still holds the position after DoMove, so the InCheck() below asks whether
				// this move GIVES check. It is last in the chain because it costs an attacker
				// lookup, and every earlier term disqualifies far more moves than it admits.
				//
				// A PV node reduces only behind its option, and by one ply less: the full reduction misses more
				// of the moves that beat alpha at full depth, and here a miss can change the score passed up to
				// the root. The root, in every aspiration retry and MultiPV rank, never reduces: a miss there
				// can change the move played.
				const bool lmr_node = !is_pv_node || (tuning_.lmr_pv_nodes_enabled && ply > 0);
				const bool apply_lmr = tuning_.lmr_enabled && lmr_node && !in_check && !is_capture && !is_promotion &&
				                       !is_killer && move_number >= tuning_.lmr_min_move_index &&
				                       depth >= tuning_.lmr_min_depth && !td.board.InCheck();

				if (apply_lmr) {
					// scored_idx still holds the score ScoreMovesBestFirst gave this move before the loop.
					const int cut_extra = cut_node ? tuning_.lmr_cut_node_extra : 0;
					const int formula_R =
					    lmr_reduction(depth, move_number, scored_idx[si].first, tuning_.lmr_history_divisor,
					                  tuning_.lmr_log_base, tuning_.lmr_log_divisor, tuning_.lmr_cap_slack, cut_extra);
					const int R = is_pv_node ? lmr_pv_reduction(formula_R) : formula_R;
					assert(depth - 1 - R >= 1 - tuning_.lmr_cap_slack || tuning_.lmr_min_depth < 3);
					assert(!is_pv_node || depth - 1 - R >= 1 || tuning_.lmr_min_depth < 3);
					// The formula's R, so a PV node's subtracted ply does not count as a history adjustment.
					record_lmr_reach(td.telemetry.lmr, depth, move_number, scored_idx[si].first, formula_R,
					                 tuning_.lmr_log_base, tuning_.lmr_log_divisor, tuning_.lmr_cap_slack, cut_extra);
					record_lmr_cut_reach(td, ply, is_pv_node, cut_node, depth, move_number, scored_idx[si].first,
					                     tuning_);

					// Search profile: node totals count the outermost search of each kind only. Each
					// nesting depth drops straight after its call, before any abort return.
					auto& lmr_stats = td.telemetry.lmr;
					// Reduced-depth null-window search
					if constexpr (kSearchProfileCompiled) {
						const int64_t reduced_start = td.nodes_searched + td.qnodes_searched;
						lmr_stats.reduced++;
						lmr_stats.reduced_nesting++;
						value = -pvs(td, depth - 1 - R, -alpha - 1, -alpha, ply + 1, false, !cut_node, tt);
						if (--lmr_stats.reduced_nesting == 0)
							lmr_stats.reduced_nodes += td.nodes_searched + td.qnodes_searched - reduced_start;
					} else {
						value = -pvs(td, depth - 1 - R, -alpha - 1, -alpha, ply + 1, false, !cut_node, tt);
					}

					// Re-search at full depth-1 null window if the reduced result beats alpha. A PV node takes
					// this step too: it filters out reduced fail-highs before they cost a full-window search,
					// where no TT cutoff is allowed.
					if (value > alpha && !control_.StopRequested()) {
						if constexpr (kSearchProfileCompiled) {
							const int64_t research_start = td.nodes_searched + td.qnodes_searched;
							lmr_stats.researched++;
							lmr_stats.research_nesting++;
							value = -pvs(td, depth - 1, -alpha - 1, -alpha, ply + 1, false, !cut_node, tt);
							if (--lmr_stats.research_nesting == 0)
								lmr_stats.research_nodes += td.nodes_searched + td.qnodes_searched - research_start;
							if (value > alpha && !control_.IsAborted())
								lmr_stats.confirmed++;
						} else {
							value = -pvs(td, depth - 1, -alpha - 1, -alpha, ply + 1, false, !cut_node, tt);
						}
					}
				} else {
					// Null-window search at full depth
					value = -pvs(td, depth - 1, -alpha - 1, -alpha, ply + 1, false, !cut_node, tt);
				}

				// Re-search with full window at PV node. Unconditional on beta by design: it is
				// what keeps a null-window cutoff, a non-PV mate entry among them, out of the
				// score the root reports.
				if (value > alpha && is_pv_node)
					value = -pvs(td, depth - 1, -beta, -alpha, ply + 1, true, false, tt);
			}

			td.board.UndoMove(move);

			// Unwind invariant: an aborted frame mutates nothing. `value` came from a search
			// that was cut off mid-tree, so everything below — the transposition store, the
			// PV row, the killer and history updates — would record a result no search ever
			// produced, and those writes outlive the search that made them. Returning here,
			// with the board already restored, is what keeps the whole unwinding stack out
			// of them: every parent frame reaches its own copy of this guard immediately
			// after its recursive call returns. best_value is the best score over the
			// children that did complete, which is a valid lower bound for this node and is
			// what the root reports for an interrupted iteration.
			//
			// The node counters are the deliberate exception, with the search profile's work
			// counters: they are incremented before this point and stay incremented, because
			// they measure work done, not results kept.
			if (control_.IsAborted())
				return best_value;

			move_found = true;
			searched.set(static_cast<size_t>(si));

			if (value > best_value) {
				best_value = value;
				best_move = move;

				if (value > alpha) {
					alpha = value;

					// Update PV when alpha improves. The !is_exclusion_frame term mirrors the
					// clear at the top of the function: a verification frame re-enters at its
					// parent's ply, so writing here would overwrite the row that parent is
					// building -- with a move the parent is forbidden to play. Today the only
					// call site passes is_pv_node = false, but that is a caller-side property,
					// and the same reasoning that guarded the clear applies to the write.
					if (is_pv_node && !is_exclusion_frame) {
						td.pv_table.update(ply, move);
					}
				}
			}

			if (beta <= alpha) {
				record_ordering_cut(td, move, hash_move, move_number, depth, ply, is_exclusion_frame,
				                    (profile_move_nodes - profile_loop_nodes) -
				                        (profile_move_late - profile_loop_late));
				td.store_killer(ply, move);
				// Only a quiet cutter penalizes the searched quiets before it: when a capture or promotion
				// cuts, their failure says little about the quiets themselves.
				if (ThreadData::is_quiet(move))
					td.penalize_searched_quiets(side, move_list, scored_idx, searched, si, depth, cont_rows);
				td.update_history(side, move, depth, cont_rows);
				break;
			}
		}
	}

	// A skipped move was not searched, only judged unable to beat pruning_eval() + margin, so the node
	// may claim no less. At depth 1 the children are quiescence, which fails high at exactly its beta,
	// so a fail-low here is usually exactly alpha already; this binds when a searched child returned
	// below alpha -- a draw, or a transposition hit whose stored value lies past the child's bound. At
	// depth 2 a child that refutes by searching hands back our quiescence value after its reply, usually
	// below the floor, so binding is the common case there; it only ever raises the value. A frame that
	// also has an LMP, quiet-SEE, capture-SEE or history skip is raised further, to alpha, by the floor below.
	// Still <= alpha, so the bound stays UPPER. Like null move's stored bound it comes from a
	// selective search and is not reproducible: a skipped move may later be a killer and searched.
	if (frontier_skipped) {
		const int frontier_floor = pruning_eval() + frontier_margin;
		if constexpr (kSearchProfileCompiled)
			if (frontier_floor > best_value)
				td.telemetry.pruning.floor_binds++;
		best_value = std::max(best_value, frontier_floor);
	}

	// A skipped move was judged to lose material, which bounds no score, so the searched subset proves
	// nothing below alpha: the node claims alpha itself. Unlike depth-2 LMP with its store disabled,
	// it still stores UPPER. This guard fires from the second legal move, so withholding the store would
	// cost most shallow fail-lows their entry, and the best move in it that IIR relies on. The claim
	// is selective like null move's. Within the band the threshold only widens with depth, so a move
	// skipped here is also SEE-losing at any shallower eligible depth; a probe below the band and
	// quiescence reuse the bound without that argument. A depth-2 node late move pruning also skipped
	// still takes that return unless its store policy is enabled, since this leaves it at or below alpha.
	//
	// A depth-3 late-move skip claims alpha and stores the same way: quiet SEE pruning already gives most
	// depth-3 fail-lows this entry, and LMP takes over its skips there, so returning without a store
	// would remove the entry and the IIR-blocking best move from nearly all of them. A depth-1 frame or
	// quiescence reuses the bound without a matching skip, the same exposure as quiet SEE pruning's.
	// The optional depth-2 LMP store makes the same selective alpha claim, using the common store.
	//
	// A capture SEE skip claims alpha for the same reason and on the same terms: its linear threshold keeps
	// the depth-monotonic argument, and the bound is reused, without a matching skip, by a visit where the
	// capture is a recapture or the hash move, and by quiescence.
	//
	// A history skip claims alpha and stores the same way, with no monotonic argument: history is not a
	// function of the position. The selective entry is reused where the move would no longer be skipped --
	// after its history changed or it became a killer, by a transposition whose continuation rows score
	// it differently, by another thread's tables, and by quiescence. It skips far more often than quiet
	// SEE, so far more shallow fail-lows rest on unsearched moves, and correction history learns from the
	// raised value.
	if (quiet_see_skipped || capture_see_skipped || history_skipped ||
	    (lmp_skipped && (depth == kLateMovePruningDepth3 ||
	                     (depth == kLateMovePruningDepth && tuning_.late_move_pruning_depth2_store_upper))))
		best_value = std::max(best_value, original_alpha);

	// Terminal node: no legal move could be played, so this position is checkmate or
	// stalemate and best_value is still the -Search_Init sentinel. Resolve the true
	// score before storing — narrowing the sentinel to the TT's int16_t value field
	// would wrap it to +15536 and cache a nonsensical bound for the position.
	// The score is exact and depth-independent, so it is stored as EXACT with an
	// empty move; tt.store() normalises the mate distance by ply.
	//
	// Exempt from the unwind invariant above: !move_found means no child search ran at all,
	// so this value derives from the position, ply and the draw score and is as true after an abort as
	// before one. The guard in the loop cannot have been passed on the way here.
	if (!move_found) {
		// Under exclusion, "no move" means "no move OTHER than the excluded one", which is
		// not checkmate or stalemate -- the position has a legal move, this search was
		// forbidden to play it. Adjudicating here would be a lie about the real position,
		// and storing it would poison the key for every later probe. Failing low is also
		// the answer the caller wants: no alternative reached the margin, so the excluded
		// move is singular.
		// original_alpha, not alpha: they are equal here (alpha only moves inside the
		// move_found branch, three levels down) but saying so explicitly keeps this correct if
		// that update is ever hoisted. It is the singular_beta - 1 the verification asked for.
		//
		// A root exclusion frame cannot get here: the tablebase filter keeps at least one move and the
		// rank count is clamped to the moves it left, so a move always remains. Were it reached, the
		// same return keeps its partial move set out of the table, and its empty PV row makes the rank
		// incomplete.
		if (any_exclusion) {
			assert(!root_exclusion_frame && "a root search with excluded moves found no legal move");
			return original_alpha;
		}

		const int terminal_value = adjust_score_for_game_state(td, move_found, ply, best_value);
		record_tt_store(td, tt.store(key, static_cast<int16_t>(terminal_value), static_cast<int16_t>(depth),
		                             static_cast<int16_t>(ply), Move::EmptyMove(), BoundType::EXACT,
		                             is_pv_node ? NodeType::PV_NODE : NodeType::ALL_NODE, SearchPhase::MAIN,
		                             storable_static_eval(td, static_eval_known, static_eval)));
		return terminal_value;
	}

	// With its store disabled, a completed depth-2 LMP skipped fail-low returns alpha and stores nothing.
	// Fail-hard, because the searched subset proves no fail-soft value below alpha; no UPPER, because
	// the bound would rest on moves never searched. This is a selective result, not a proof. Depth 3
	// stores instead, as does depth 2 with its store policy enabled; see the floor above. A searched
	// cutoff falls through and stores LOWER as usual. An aborted frame returned in the loop.
	if (lmp_skipped && depth == kLateMovePruningDepth && !tuning_.late_move_pruning_depth2_store_upper &&
	    best_value <= original_alpha) {
		if constexpr (kSearchProfileCompiled)
			td.telemetry.nodetypes.record_fail_low(ply, is_pv_node, depth);
		return adjust_score_for_game_state(td, move_found, ply, original_alpha);
	}

	// Classify node and store
	BoundType bound;
	NodeType node_type;

	if (best_value <= original_alpha) {
		if constexpr (kSearchProfileCompiled)
			td.telemetry.nodetypes.record_fail_low(ply, is_pv_node, depth);
		bound = BoundType::UPPER;
		node_type = NodeType::ALL_NODE;
	} else if (best_value >= beta) {
		bound = BoundType::LOWER;
		node_type = NodeType::CUT_NODE;
	} else {
		bound = BoundType::EXACT;
		node_type = is_pv_node ? NodeType::PV_NODE : NodeType::ALL_NODE;
	}

	// Correction history learns here, beside the common store, so it inherits the per-move abort guard
	// and the exclusion test (correction_update_allowed()). An updating frame whose consumers never read
	// the corrected eval computes it now, on the restored board.
	if (tuning_.correction_history_enabled && static_eval_known) {
		const int frame_corrected_eval = pruning_eval();
		if (correction_update_allowed(tuning_.correction_history_enabled, static_eval_known,
		                              is_dead_draw_eval(td, static_eval), in_check, any_exclusion, bound, best_move,
		                              best_value, frame_corrected_eval)) {
			const int residual = best_value - frame_corrected_eval;
			td.correction_history->update(side, td.board.GetBitBoards(), td.cont_key[ply], residual, depth,
			                              correction_weights());
			if constexpr (kSearchProfileCompiled)
				td.telemetry.correction.record_update(residual, best_value - (static_eval + pawn_only_correction));
		}
	}

	// Suppressed under exclusion, the mirror of the skipped probe: this result describes a
	// search that was denied one legal move, and storing it under the position's own key
	// would cache a partial move set as if it were the whole. A root exclusion frame is
	// the same at the root key, though it probed: its best move and score are not the position's.
	// Every frame below it searches its own full move set, so only this store is suppressed.
	if (!any_exclusion) {
		record_tt_store(td, tt.store(key, static_cast<int16_t>(best_value), static_cast<int16_t>(depth),
		                             static_cast<int16_t>(ply), best_move, bound, node_type, SearchPhase::MAIN,
		                             storable_static_eval(td, static_eval_known, static_eval)));
	}

	return adjust_score_for_game_state(td, move_found, ply, best_value);
}

// Not inlined, so the classical path keeps its code.
STRAT_NOINLINE int AIPerplex::evaluate_nnue(ThreadData& td) const noexcept
{
	const int raw = td.nnue->Evaluate(td.board);
#ifdef STRAT_ENABLE_TEST_ACCESS
	if (nnue_observer_)
		nnue_observer_(td, raw);
#endif
	return Evaluator::FromNetwork(td.board, raw, tuning_.nnue_scale, draw_score(td));
}

// Contempt makes a draw a small loss for the side the engine is playing, so it declines one in a
// position it believes equal instead of being indifferent between repeating and playing on. At the
// shipped default of 0 this returns GameValues::Draw.
int AIPerplex::draw_score(const ThreadData& td) const noexcept { return draw_score_for(td.board.GetCurrentColor()); }

void AIPerplex::publish_draw_scores() noexcept
{
	evaluator_.SetDrawScores(draw_score_for(WHITE), draw_score_for(BLACK));
}

int AIPerplex::draw_score_for(eColor side_to_move) const noexcept
{
	return side_to_move == root_color_ ? GameValues::Draw - tuning_.contempt : GameValues::Draw + tuning_.contempt;
}

// A served eval must equal what evaluate() would return, and everything either evaluation reads is in the
// Zobrist key except the dead-draw score: contempt, set per Search() from the root colour. Search()
// and SetTuning() already clear the table when that changes, but the eval's exactness should not
// rest on those clears, so a dead-draw eval is never stored. Every one equals draw_score(td); a real
// eval that happens to equal it only loses a hit.
int16_t AIPerplex::storable_static_eval(const ThreadData& td, bool eval_known, int eval) const noexcept
{
	if (!eval_known || is_dead_draw_eval(td, eval))
		return kNoStaticEval;
	return static_cast<int16_t>(eval);
}

bool AIPerplex::is_dead_draw_eval(const ThreadData& td, int eval) const noexcept { return eval == draw_score(td); }

// A consumer's read of the corrected eval, split by the move that led to the node, with the continuation
// table's share, and at a non-zero non-pawn weight the non-pawn tables' share of it. A dead-draw eval took
// no correction, so its shares are 0. The update's own pruning_eval() call is no read, so it records
// nothing here.
void AIPerplex::record_correction_read_stats(ThreadData& td, CorrectionStats::Consumer consumer, int bin, int raw_eval,
                                             int corrected_eval, int ply) const noexcept
{
	CorrectionStats& stats = td.telemetry.correction;
	const int correction = corrected_eval - raw_eval;
	const bool corrected = !is_dead_draw_eval(td, raw_eval);
	const int grain = tuning_.correction_history_grain;
	const CorrectionWeights weights = correction_weights();
	stats.record_read(consumer, bin, correction);

	const uint16_t cont_key = td.cont_key[ply];
	const auto last_move = cont_key == kNoContinuation                   ? CorrectionStats::NoLastMove
	                       : MoveHelper::IsCapture(td.board.last_move()) ? CorrectionStats::AfterCapture
	                                                                     : CorrectionStats::AfterQuiet;
	stats.record_last_move(last_move, correction,
	                       corrected ? td.correction_history->continuation_part(cont_key, grain, weights.continuation)
	                                 : 0.0);
	if (weights.non_pawn != 0)
		stats.record_non_pawn(corrected ? td.correction_history->non_pawn_part(td.board.GetCurrentColor(),
		                                                                       td.board.GetBitBoards(), grain,
		                                                                       weights.non_pawn)
		                                : 0);
}

CorrectionWeights AIPerplex::correction_weights() const noexcept
{
	return {.non_pawn = tuning_.correction_history_non_pawn_weight,
	        .continuation = tuning_.correction_history_continuation_weight,
	        .minor = tuning_.correction_history_minor_weight};
}

// A dead-draw eval is a settled result, not an estimate, so it takes no correction. The clamp keeps a
// corrected eval out of the table and mate bands.
int AIPerplex::corrected_static_eval(const ThreadData& td, int raw_eval, int ply) const noexcept
{
	// Checked at any weight: at continuation weight 0 a stale key would go unseen.
	assert(td.continuation_key_fits_board(ply));
	if (is_dead_draw_eval(td, raw_eval))
		return raw_eval;
	const int correction =
	    td.correction_history->correction(td.board.GetCurrentColor(), td.board.GetBitBoards(), td.cont_key[ply],
	                                      tuning_.correction_history_grain, correction_weights());
	return std::clamp(raw_eval + correction, -(GameValues::Proven_Threshold - 1), GameValues::Proven_Threshold - 1);
}

int AIPerplex::quiescence_stand_pat(const ThreadData& td, int raw_eval, int ply) const noexcept
{
	return tuning_.correction_history_enabled && tuning_.correction_history_qsearch
	           ? corrected_static_eval(td, raw_eval, ply)
	           : raw_eval;
}

int AIPerplex::adjust_score_for_game_state(ThreadData& td, bool move_found, int ply, int score)
{
	// No legal move: checkmate or stalemate.
	if (!move_found) {
		if (td.board.InCheck()) {
			td.update_game_state(ply,
			                     td.board.GetCurrentColor() == WHITE ? GameStates::BLACK_WON : GameStates::WHITE_WON);
			// Scored by ply so shorter mates are preferred.
			return -GameValues::Mate + ply;
		}
		td.update_game_state(ply, GameStates::DRAW_PAT);
		return draw_score(td);
	}

	td.update_game_state(ply, GameStates::STILL_PLAYING);

	return score;
}

// Orders a quiescence node's move list in place, so the caller simply iterates it.
//
// Out of check the list is captures and promotions only, which is exactly what SortMovesByValue's
// MVV-LVA is for.
//
// In check the list is every legal evasion, so that same sort would score each quiet evasion as
// -piece/16 and sink the heaviest quiet to the bottom. The king is the heaviest piece that can move
// and a king evasion is very often the only legal reply, so that ordering can delay a strong reply.
// ScoreMoves — the scoring pvs() shares — scores quiet moves by history
// instead, so a king evasion rises on measured merit rather than by fiat.
//
// ScoreMoves reports an order rather than permuting, so the scratch arrays that turn it into one
// live here. Keeping this helper out of line releases that scratch before quiescence() recurses;
// the source does not enforce that compiler decision. In-check nodes ignore qsearch_budget,
// so retained scratch could accumulate along a deep line until the MAX_PLY backstop.
//
// The hash move is deliberately EmptyMove(). Quiescence must not mine best_move from the table in
// either phase: store() inherits a same-key entry's move across a phase change, so an entry can hold
// a quiet move this node's generator would never produce (see TranspositionTable.h). Passing a hash
// move here would turn that inheritance from inert into a defect.
//
// Killers and history are read, never written. A quiescence cutoff is measured against a far
// shallower window than the main search's, so feeding it back would let qsearch noise steer tables
// pvs() owns.
void AIPerplex::order_quiescence_moves(ThreadData& td, MoveList& move_list, bool in_check, int ply) const
{
	if (!in_check) {
		MoveSorter::SortMovesByValue(move_list, td.board);
		return;
	}

	const int move_count = static_cast<int>(move_list.size());
	ScoredMoves scored_idx;
	MoveSorter::ScoreMoves(move_list, move_count, td.scoring_context(ply, {}), Move::EmptyMove(), scored_idx);

	MoveList ordered;
	for (int i = 0; i < move_count; ++i)
		ordered.push(move_list[static_cast<size_t>(scored_idx[static_cast<size_t>(i)].second)]);
	move_list = ordered;
}

namespace {

	// The gate on the exact test below, and the only half a quiet node pays for. Material is
	// maintained incrementally, so a side worth exactly its king is one load and a compare; the
	// same question asked of the occupancy bitboard is not, because reaching the bitboards is an
	// out-of-line call. On a hot path entered millions of times per second that spelling costs
	// measurable nps, more than this whole probe is worth.
	bool is_bare_king(const Board& board)
	{
		return board.GetMaterialScore(board.GetCurrentColor()) == PieceHelper::Value(ePiece::WHITE_KING);
	}

	// Deliberately out of line. It owns a MoveList, and inlining puts those 400-odd bytes on the
	// frame of every quiescence node rather than the few that are a bare king. Behind the gate the
	// list is at most eight king steps.
	STRAT_NOINLINE bool has_no_legal_move(Board& board)
	{
		// Out of check this is stalemate; in check it would be checkmate, and the two verdicts are a
		// full point apart. The caller owns that distinction.
		assert(!board.InCheck());

		// ComputeLegalMoves() is pseudo-legal, so DoMove() is what decides -- the same notion of
		// "has a move" the search itself uses.
		MoveList moves;
		MoveGenerator::ComputeLegalMoves(board, moves);
		for (const auto& move : moves) {
			if (board.DoMove(move)) {
				board.UndoMove(move);
				return false;
			}
		}
		return true;
	}

} // namespace

int AIPerplex::quiescence(ThreadData& td, int alpha, int beta, int qsearch_budget, int ply, TranspositionTable& tt)
{
	// Fast early exit: IsAborted() reads only the latched atomic (no clock call).
	// Mirrors pvs() — collapses quiescence chains in O(depth) after latch fires.
	if (control_.IsAborted())
		return GameValues::Draw;

	if (poll_search_limits(td))
		return GameValues::Draw;

	if (ply > td.seldepth)
		td.seldepth = ply;

	if constexpr (kSearchProfileCompiled)
		td.telemetry.qsearch.max_depth =
		    std::max(td.telemetry.qsearch.max_depth, static_cast<int64_t>(QSEARCH_BUDGET - qsearch_budget));

	// A side to move in check may not decline to move, so this node cannot be settled by a
	// static evaluation: no stand-pat, and every legal evasion must be searched, not just
	// captures. Computed before the depth cutoffs because it decides which one applies.
	const bool in_check = td.board.InCheck();

	// Limit quiescence extension by qsearch. In check the budget is deliberately ignored —
	// returning an evaluation of a position whose side to move is still in check is the
	// defect this path exists to remove. What bounds the chain that bypasses the budget is
	// the draw and backstop checks below, not material: a quiet evasion may itself give
	// check, so two sides can go on checking each other without a capture between them.
	if (qsearch_budget < 0 && !in_check) {
		return evaluate(td);
	}

	// Repetition and fifty-move draws. A capture or pawn move resets the fifty-move counter and
	// makes repetition impossible, but quiescence also generates quiet evasions, which reach both.
	//
	// Repetition becomes reachable because a quiet evasion may itself give check, so two
	// sides can go on checking each other with no capture between them — material never
	// falls and the position is free to repeat. Left undetected, such a line runs to the
	// absolute backstop below and is settled by a static evaluation of a position that is
	// still in check, which is the defect this whole path exists to remove.
	//
	// The fifty-move counter becomes reachable the same way but is observed one ply later:
	// a quiet evasion can push the count to the limit, and the node that results need not
	// itself be in check. So this is deliberately not gated on in_check — gating it would
	// leave a genuine fifty-move draw scored by material.
	if (td.check_draws(ply))
		return draw_score(td);

	// Absolute backstop. With the draw check above, a real search should never reach this —
	// but the recursion must terminate on its own rather than on an argument about what
	// positions can arise, and ply indexes fixed-size per-thread arrays elsewhere in the
	// search. This is the one place a position is evaluated while still in check.
	if (ply >= MAX_PLY - 1) {
		return evaluate(td);
	}

	const int original_alpha = alpha;

	const auto key = td.board.get_zobrist_hash();

	// Probe TT for cached info. Between two quiescence entries both sides of the comparison are
	// remaining budget, so an entry is reusable exactly when it was produced with at least as much
	// search left as this node has — the same invariant the main search relies on.
	//
	// A MAIN entry is usable at any depth it can actually carry. pvs() hands depth <= 0 to
	// quiescence before it computes a key, so every main store has depth >= 1 and is a bound pvs()
	// itself cuts off on at that depth. It is not always more search than this node performs: a
	// null-move or ProbCut cutoff, or a fail-low that skipped moves, is a selective claim, and
	// quiescence accepts it on the same terms as pvs(). The depth >= 1 test asserts the depth
	// floor locally rather than importing it from pvs().
	//
	// best_move is deliberately not mined from either phase: store() may inherit a quiet move
	// from a MAIN entry, which is absent from quiescence's out-of-check capture/promotion list.
	//
	// A mate score is refused, sound distance and all: every PV leaf lands here, and
	// iteration continuation stops on a mate score, so one served to a node that
	// searched nothing becomes a claim the search never made. The price is a horizon node
	// re-deriving a mate the table already held. A non-PV pvs() node still cuts off on one --
	// deliberately, since its result is a bound inside a search, not a score the root reports.
	// The value read here is ply-denormalised, so the refusal covers every mate within MAX_PLY of the
	// root (Mate_Threshold = Mate - MAX_PLY). Only a mate pushed past that by a transposition into a
	// deeper ply reads as an ordinary score.
	if constexpr (kTTStatsCompiled)
		++td.telemetry.tt.qs_probes;
	const std::optional<TTEntry> entry = tt.probe(key, ply);
	if (entry) {
		if constexpr (kTTStatsCompiled)
			++td.telemetry.tt.qs_hits;
		const bool usable =
		    (std::abs(static_cast<int>(entry->value)) < GameValues::Mate_Threshold) &&
		    ((entry->phase == SearchPhase::MAIN) ? (entry->depth >= 1) : (entry->depth >= qsearch_budget));
		// Cutoff only: an entry is used when it already resolves this node against the caller's
		// window, and never to narrow alpha or beta. Narrowing is invisible to the classification
		// at the bottom of this function, which measures best_value against the original_alpha
		// captured above, so the node would search under one window and report under another —
		// returning, and storing as EXACT, a value the caller never asked about.
		if (usable && tt_entry_cuts_off(*entry, alpha, beta)) {
			if constexpr (kTTStatsCompiled)
				++td.telemetry.tt.qs_cutoffs;
			return entry->value;
		}
	}

	// A stalemated node is a draw whatever the men on the board say, and static evaluation does not
	// adjudicate terminal positions: mop-up pays the winning king for closing on the loser,
	// including the step that takes the last escape square away. In check the empty survivor set
	// below already carries the terminal verdict; out of check nothing does. Gated on a bare king
	// so a quiet node pays one popcount for it -- widening that gate needs an nps measurement.
	//
	// Exempt from the unwind invariant for the same reason as the checkmate store below: the score
	// follows from the position alone, and no child was searched to produce it.
	if (!in_check && is_bare_king(td.board) && has_no_legal_move(td.board)) {
		const int stalemate_value = draw_score(td);
		record_tt_store(td, tt.store(key, static_cast<int16_t>(stalemate_value), static_cast<int16_t>(qsearch_budget),
		                             static_cast<int16_t>(ply), Move::EmptyMove(), BoundType::EXACT, NodeType::PV_NODE,
		                             SearchPhase::QUIESCENCE, kNoStaticEval));
		return stalemate_value;
	}

	// Stand-pat: the option of making no move at all. Out of check it is the node's baseline
	// and can cut off on its own. In check it does not exist — the side to move is obliged to
	// leave check — so neither the cutoff nor the baseline applies, and the static evaluation
	// backing them is not computed at all (delta pruning, its only other consumer, is likewise
	// disabled below).
	//
	// The cutoff store below is exempt from the unwind invariant: it is reached before this node
	// searches anything, so what it records — that a static evaluation of the position in front
	// of it already beats beta, stored fail-hard as beta itself — owes nothing to a child.
	// Whether the search is about to be aborted does not make a static evaluation any less true.
	int best_value = -GameValues::Search_Init;
	// raw_eval is what every TT store below keeps; stand_pat is what the node reads, the same value unless
	// correction history corrects quiescence too. Quiescence never updates the table: its values are
	// capture-only bounds, not the main-search evidence correction_update_allowed() gates.
	int raw_eval = 0;
	int stand_pat = 0;

	if (!in_check) {
		// The probed entry's eval, from either phase, is the one evaluate() would return here.
		if (entry && entry->static_eval != kNoStaticEval) {
			raw_eval = entry->static_eval;
			if constexpr (kTTStatsCompiled)
				++td.telemetry.tt.eval_served;
		} else {
			raw_eval = evaluate(td);
			if constexpr (kTTStatsCompiled)
				++td.telemetry.tt.eval_computed;
		}
		stand_pat = quiescence_stand_pat(td, raw_eval, ply);
		if constexpr (kSearchProfileCompiled)
			if (tuning_.correction_history_enabled && tuning_.correction_history_qsearch)
				record_correction_read_stats(td, CorrectionStats::QuiescenceStandPat,
				                             QSEARCH_BUDGET - qsearch_budget + 1, raw_eval, stand_pat, ply);
		if (stand_pat >= beta) {
			// Store and cutoff
			record_tt_store(td,
			                tt.store(key, static_cast<int16_t>(beta), static_cast<int16_t>(qsearch_budget),
			                         static_cast<int16_t>(ply), Move::EmptyMove(), BoundType::LOWER, NodeType::CUT_NODE,
			                         SearchPhase::QUIESCENCE, storable_static_eval(td, /*eval_known=*/true, raw_eval)));
			return beta;
		}
		// stand-pat is the baseline (valid option: don't capture)
		best_value = stand_pat;
		if (stand_pat > alpha)
			alpha = stand_pat;
	}

	MoveList move_list;
	if (in_check) {
		// Every evasion counts, including quiet blocks and king walks, so a capture-only
		// generator cannot answer this node. The list is every legal evasion and nothing else,
		// which is what makes an empty survivor set mean checkmate.
		MoveGenerator::ComputeEvasions(td.board, move_list);
	} else {
		// Generate only capture moves and promotions
		MoveGenerator::ComputeCaptures(td.board, move_list);
	}
	order_quiescence_moves(td, move_list, in_check, ply);

	// Whether any legal move was searched here
	bool move_found = false;
	Move best_move = Move::EmptyMove();

	// Neither pruner has a valid bound near an endgame-scaled class, in either direction --
	// see MATERIAL_PRUNING_MIN_PIECES. A pruned move leaves no trace of the doubt: a node whose
	// every move was pruned is stored EXACT or UPPER below, so the fabricated score is served
	// to every later probe.
	//
	// Short-circuited on `!in_check` because both pruners already are, so an evasion node pays
	// nothing for a count it cannot read.
	const bool material_bounds_hold = !in_check && enough_men_for_see_pruning(td.board);

	for (const auto& move : move_list) {
		// Promotions stay: their tactical value is not bounded by immediate material gain.
		if (material_bounds_hold && !MoveHelper::IsPromote(move)) {
			const int delta_bound = delta_pruning_bound(td.board, move, stand_pat, tuning_.delta_pruning_margin);
			if (delta_bound < alpha) {
				// A pruned move is known only to stay below the alpha it was pruned under, so a
				// fail-low may claim no less than delta_bound + 1. The + 1 makes a later UPPER cutoff
				// on this node fire exactly when that visit would prune the move itself: a floor at
				// delta_bound would also cut a visit at alpha == delta_bound, which searches the move,
				// and a checking capture's child cannot stand pat. The return carries the floor as well
				// as the store, because the parent negates it into a bound on its own move.
				// delta_bound + 1 <= alpha, so the node still fails low. SEE-pruned moves need no
				// floor: see_ge() is a function of the position alone, so every quiescence visit to
				// this key prunes the same ones, whatever its window.
				best_value = std::max(best_value, delta_bound + 1);
				if constexpr (kSearchProfileCompiled)
					td.telemetry.qsearch.delta++;
				continue;
			}
		}

		// After delta pruning, so a delta-pruned move never pays for it; before SEE, whose work it
		// overlaps. A SEE-pruned capture wastes one.
		td.board.PrefetchChild(move);

		// Drop captures that lose more than the margin by static exchange. Three guards, all load-bearing:
		// `material_bounds_hold` carries the `!in_check` test, and it must
		// stay outside the tuning flag: in check the list is every legal evasion and an empty
		// survivor set reads as checkmate below — pruning one fabricates a mate score.
		// `IsCapture()` exempts non-capturing promotions, which see_ge scores as losing on a defended
		// square though the pawn was promoting anyway; a capture-promotion's SEE is at least +200, so
		// no margin makes one prunable. And SEE ignores pins, so a pruned move carries no
		// proof it cannot beat alpha; see the store note below.
		// The rest of `material_bounds_hold` is there for the same reason delta pruning carries it:
		// SEE is a pure-material test, so near a scaled class it discards exactly the sacrifices
		// whose value IS the class change -- RxN into a drawn K vs K+N reads as -180 and is the
		// only drawing resource.
		if (material_bounds_hold && tuning_.see_pruning_enabled && MoveHelper::IsCapture(move) &&
		    !See::see_ge(td.board, move, -tuning_.see_pruning_margin)) {
			if constexpr (kSearchProfileCompiled)
				td.telemetry.qsearch.see++;
			continue;
		}

		// An evasion is legal by construction; DoMove() tests it regardless, as in pvs().
		const bool played = td.board.DoMove(move);
		assert(played || !in_check);
		if (!played)
			continue;

		// Per searched edge, matching pvs(): counting entries here instead would re-count
		// every quiescence root, whose incoming move the parent's loop already counted.
		td.qnodes_searched++;

		// Scratch like pvs()'s, for the child's stand-pat correction.
		td.set_child_continuation_key(ply, move);
		const int score = -quiescence(td, -beta, -alpha, qsearch_budget - 1, ply + 1, tt);
		td.board.UndoMove(move);

		// Unwind invariant, as in pvs(): `score` came from a search that was cut off, so the
		// cutoff store below and the final store after the loop are both unearned. Returning
		// here is also what keeps the beta-cutoff store out of reach — it returns from inside
		// the loop, so a check placed after the loop would never run for it.
		if (control_.IsAborted())
			return best_value;

		move_found = true;

		if (score >= beta) {
			record_tt_store(td, tt.store(key, static_cast<int16_t>(beta), static_cast<int16_t>(qsearch_budget),
			                             static_cast<int16_t>(ply), move, BoundType::LOWER, NodeType::CUT_NODE,
			                             SearchPhase::QUIESCENCE, storable_static_eval(td, !in_check, raw_eval)));
			return beta;
		}
		if (score > best_value) {
			best_value = score;
			alpha = std::max(alpha, score);
			best_move = move;
		}
	}
	// In check, the move list was every legal evasion, so no survivor means checkmate — the
	// one terminal state quiescence can identify with certainty. Score it by ply so shorter
	// mates are preferred, and store it exact with an empty move: best_value is still the
	// -Search_Init sentinel here, and narrowing that sentinel into the table hands later
	// probes a score no position ever had.
	//
	// Exempt from the unwind invariant for the same reason as pvs()'s terminal store: no
	// child of this node was searched, so the score follows from InCheck() and ply alone.
	// An abort during the loop returns above rather than arriving here with !move_found.
	if (in_check && !move_found) {
		const int mate_value = -GameValues::Mate + ply;
		record_tt_store(td, tt.store(key, static_cast<int16_t>(mate_value), static_cast<int16_t>(qsearch_budget),
		                             static_cast<int16_t>(ply), Move::EmptyMove(), BoundType::EXACT, NodeType::PV_NODE,
		                             SearchPhase::QUIESCENCE, kNoStaticEval));
		return mate_value;
	}

	// Out of check, no move found means no capture was available — not stalemate. The one
	// stalemate this node can prove was settled by the bare-king probe above; beyond that gate the
	// node keeps its stand-pat evaluation rather than claiming a draw it cannot demonstrate.

	// A delta-pruned fail-low carries its floor from the move loop, which is what makes the UPPER
	// below safe to reuse.
	NodeType node_type;
	BoundType bound;

	if (!move_found) {
		// ALL_NODE regardless of whether stand_pat improved alpha. "No move found" also covers
		// "every move was pruned", where the score is exact for the tree quiescence searches but
		// only a lower bound against an unpruned one. Left EXACT: the alternative weakens every
		// genuinely quiet node to keep one class of pruned node honest.
		node_type = NodeType::ALL_NODE;
		bound = (best_value > original_alpha) ? BoundType::EXACT : BoundType::UPPER;
	} else if (best_value <= original_alpha) {
		node_type = NodeType::ALL_NODE;
		bound = BoundType::UPPER;
	} else {
		// Every fail-high returned above, so a searched node that raised alpha is a PV node.
		assert(best_value < beta);
		node_type = NodeType::PV_NODE;
		bound = BoundType::EXACT;
	}

	record_tt_store(td, tt.store(key, static_cast<int16_t>(best_value), static_cast<int16_t>(qsearch_budget),
	                             static_cast<int16_t>(ply), best_move, bound, node_type, SearchPhase::QUIESCENCE,
	                             storable_static_eval(td, !in_check, raw_eval)));
	return best_value;
}

// ============================================================================
// HELPERS
// ============================================================================
// Killer/history/null-flag maintenance lives on ThreadData (ThreadData.h).

bool AIPerplex::has_two_non_pawn_pieces(const Board& board)
{
	const eColor side = board.GetCurrentColor();
	const auto boards = board.GetBitBoards();
	const BITBOARD non_pawn_material =
	    boards[static_cast<size_t>(KNIGHT) + side] | boards[static_cast<size_t>(BISHOP) + side] |
	    boards[static_cast<size_t>(ROOK) + side] | boards[static_cast<size_t>(QUEEN) + side];
	return std::popcount(non_pawn_material) >= 2;
}

bool AIPerplex::should_try_null_move(const ThreadData& td, int depth, int beta, int ply, bool is_pv_node, bool in_check,
                                     bool zugzwang_safe) const
{
	if (!tuning_.null_move_enabled)
		return false;
	// A verification search is proving that every alternative MOVE fails below a margin.
	// Passing is not one of those alternatives, so a null-move cutoff here would answer a
	// different question and could call a move singular on the strength of a pass.
	// Gates first, for the cold-array reason given at the top of pvs().
	if (tuning_.singular_extensions_enabled && td.excluded_move[ply] != Move::EmptyMove())
		return false;
	if (is_pv_node || in_check)
		return false;
	if (depth < tuning_.null_move_min_depth)
		return false;
	if (std::abs(beta) >= GameValues::Mate_Threshold)
		return false;
	if (td.last_move_was_null[ply])
		return false;

	// Zugzwang guard: refuse to "pass" for a side with fewer than two
	// non-pawn pieces — the null-move assumption ("a free pass is never
	// better than moving") is false in king+pawn endgames AND in
	// single-piece endgames won by domination/zugzwang (KQ vs KR,
	// where the lone rook loses only because its side must move).
	return zugzwang_safe;
}

bool AIPerplex::probcut_eligible(int depth, int beta, bool is_pv_node, bool in_check, bool is_exclusion_frame) const
{
	if (!tuning_.probcut_enabled)
		return false;
	if (is_pv_node || in_check)
		return false;
	// Load-bearing, not defence in depth: a verification frame skipped its TT probe and its captures
	// include the excluded move, so a cut would answer for the full move set and could deny a singular
	// extension on the strength of the very move under test.
	if (is_exclusion_frame)
		return false;
	if (depth < tuning_.probcut_min_depth)
		return false;
	if (std::abs(beta) >= GameValues::Mate_Threshold)
		return false;
	// The shifted window must stay outside the mate band too. Near the top a margin pushes it into the mate band, where an
	// ordinary stand-pat fail-high would be stored as a synthetic mate and rebased by ply; at margin 0 and
	// the lowest finite beta, its lower edge reaches -Mate_Threshold.
	const int probcut_beta = beta + tuning_.probcut_margin;
	return probcut_beta < GameValues::Mate_Threshold && probcut_beta - 1 > -GameValues::Mate_Threshold;
}

bool AIPerplex::frontier_futility_eligible(int depth, int alpha, bool is_pv_node, bool in_check,
                                           bool is_exclusion_frame) const
{
	if (!tuning_.frontier_futility_enabled)
		return false;
	// A verification search's fail-low grants a singular extension, so it must come from a
	// search, not from this margin. Live whenever a verification search runs within
	// FrontierFutilityMaxDepth: at the default SingularMinDepth the shallowest one runs at depth 2.
	if (is_exclusion_frame)
		return false;
	if (is_pv_node || in_check)
		return false;
	if (depth > tuning_.frontier_futility_max_depth)
		return false;
	// The margin arithmetic is meaningless against a mate score.
	return std::abs(alpha) < GameValues::Mate_Threshold;
}

bool AIPerplex::late_move_pruning_eligible(int depth, int alpha, int beta, bool is_pv_node, bool in_check,
                                           bool is_exclusion_frame) const
{
	if (!tuning_.late_move_pruning_enabled)
		return false;
	// A verification search's fail-low grants a singular extension, so it must come from a search.
	if (is_exclusion_frame)
		return false;
	if (is_pv_node || in_check)
		return false;
	if (depth != kLateMovePruningDepth &&
	    !(depth == kLateMovePruningDepth3 && tuning_.late_move_pruning_depth3_enabled))
		return false;
	// Required explicitly: the fail-low return assumes no score lies strictly inside the window.
	if (beta != alpha + 1)
		return false;
	return std::abs(alpha) < GameValues::Mate_Threshold && std::abs(beta) < GameValues::Mate_Threshold;
}

bool AIPerplex::quiet_see_pruning_eligible(int depth, int alpha, bool is_pv_node, bool in_check,
                                           bool is_exclusion_frame, bool zugzwang_safe) const
{
	return tuning_.quiet_see_pruning_enabled && depth >= tuning_.quiet_see_pruning_min_depth &&
	       depth <= tuning_.quiet_see_pruning_max_depth &&
	       unmargined_pruning_node_eligible(alpha, is_pv_node, in_check, is_exclusion_frame, zugzwang_safe);
}

bool AIPerplex::capture_see_pruning_eligible(const Board& board, int depth, int alpha, bool is_pv_node, bool in_check,
                                             bool is_exclusion_frame, bool zugzwang_safe) const
{
	if (!tuning_.capture_see_pruning_enabled || depth < 1 || depth > tuning_.capture_see_pruning_max_depth)
		return false;
	if (!unmargined_pruning_node_eligible(alpha, is_pv_node, in_check, is_exclusion_frame, zugzwang_safe))
		return false;
	// Quiescence's gate, for its reason: SEE discards the sacrifices whose value is an endgame-scale change.
	// zugzwang_safe already excludes most such nodes, so this is insurance; last, as the one popcount here.
	return enough_men_for_see_pruning(board);
}

// SearchTuning.def writes HistoryPruningThreshold's maximum as a literal: the lowest quiet ordering score,
// where the threshold stops skipping anything.
static_assert(3 * ThreadData::HISTORY_MAX == 49152, "HistoryPruningThreshold's maximum must track HISTORY_MAX");

bool AIPerplex::history_pruning_eligible(int depth, int alpha, int beta, bool is_pv_node, bool in_check,
                                         bool is_exclusion_frame, bool zugzwang_safe) const
{
	// HistoryPruningMaxDepth=0 is off: no depth of a pvs() frame is at or below it. Both window ends must
	// be outside the mate range; the shared helper tests alpha.
	return depth >= 1 && depth <= tuning_.history_pruning_max_depth && std::abs(beta) < GameValues::Mate_Threshold &&
	       unmargined_pruning_node_eligible(alpha, is_pv_node, in_check, is_exclusion_frame, zugzwang_safe);
}

// No hash move also covers a MAIN entry stored without one, such as a fail-low, and a quiescence
// entry, whose move pvs() does not take. A PV node is exempt: it almost never lacks a hash move. A verification search keeps the depth its
// caller chose, and an evasion node has too few moves for ordering to be worth a ply.
bool AIPerplex::iir_eligible(int depth, bool is_pv_node, bool in_check, bool is_exclusion_frame,
                             const Move& hash_move) const
{
	return tuning_.iir_enabled && !is_pv_node && !in_check && !is_exclusion_frame && hash_move.is_null() &&
	       depth >= tuning_.iir_min_depth;
}

// Staging must not change the tree, and it delays reading the quiets' scores -- history, continuation
// history, killers -- until the loop reaches them. Those tables change only at a pvs() cut, so the
// delay is safe while no same-side pvs() frame can run below this one before the quiets are scored:
// an opposite-side child writes only the opponent's history and continuation columns. From depth 1
// every child is quiescence; from depth 2 every grandchild is, unless a singular extension keeps a
// depth-1 child's child at depth 1, which singular_min_depth >= 2 rules out. Depth 3 would let a
// grandchild cut and update this frame's quiet scores mid-loop.
//
// No hash move, because a frame with one would have to search it before generating anything, and no
// validator yet checks a hash move's legality cheaply enough to pay for that.
bool AIPerplex::staged_generation_eligible(int depth, bool in_check, const Move& hash_move) const
{
	return tuning_.staged_generation_enabled && !in_check && hash_move.is_null() &&
	       (depth == 1 || (depth == 2 && tuning_.singular_min_depth >= 2));
}

bool AIPerplex::singular_multicut_eligible(int verify_value, int singular_beta, int beta, bool is_pv_node) const
{
	if (!tuning_.singular_multicut_enabled)
		return false;
	// A PV caller would read the bound as a principal-variation score, with an empty PV row.
	if (is_pv_node)
		return false;
	// Only a negative mate-range beta is reachable; returning it would claim a mate distance on
	// reduced-depth evidence.
	if (std::abs(beta) >= GameValues::Mate_Threshold)
		return false;
	return verify_value >= singular_beta && singular_beta >= beta;
}

bool AIPerplex::reverse_futility_eligible(int depth, int beta, bool is_pv_node, bool in_check, bool is_exclusion_frame,
                                          bool zugzwang_safe) const
{
	if (!tuning_.reverse_futility_enabled)
		return false;
	// A verification search's fail-low is what grants a singular extension. Under the fail-hard
	// return above, a cutoff here would yield exactly singular_beta and grant nothing, so this is
	// defence in depth rather than a live bug -- it is what keeps the extension a property of the
	// search if the return value is ever made fail-soft.
	if (is_exclusion_frame)
		return false;
	if (is_pv_node || in_check)
		return false;
	if (depth > tuning_.reverse_futility_max_depth)
		return false;
	// The margin arithmetic is meaningless against a mate score, and a fail-high fabricated near
	// one would claim a mate no search found.
	if (std::abs(beta) >= GameValues::Mate_Threshold)
		return false;
	// Same zugzwang floor as null move, for the same reason: "this side is already doing well
	// enough" is exactly what a side in zugzwang cannot rely on.
	return zugzwang_safe;
}

// No zugzwang guard: being far below alpha and obliged to move only makes the fail-low truer. No material
// guard either: the verification is a real quiescence search, endgame scale included.
bool AIPerplex::razoring_eligible(const Board& board, int depth, int alpha, int beta, bool is_pv_node, bool in_check,
                                  bool is_exclusion_frame) const
{
	if (!tuning_.razoring_enabled)
		return false;
	// Quiescence carries no exclusion state, so the verification would search the excluded move.
	if (is_exclusion_frame || is_pv_node || in_check)
		return false;
	// The fail-hard alpha assumes no score lies strictly inside the window, as LMP's guard does.
	if (beta != alpha + 1 || std::abs(alpha) >= GameValues::Mate_Threshold)
		return false;
	if (depth > kRazoringMaxDepth)
		return false;
	// Frontier futility keeps a quiet push to the 7th from depth 2, because its subtree reaches the
	// promotion; this node's quiescence does not generate that push, so razoring would drop it. At depth 1
	// frontier skips the push too.
	return depth < 2 || !side_to_move_has_pawn_on_sixth(board);
}
