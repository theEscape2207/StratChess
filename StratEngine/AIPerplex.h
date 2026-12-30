#pragma once
#include "defines.h"
#include "Eval.h"
#include "Move.h"
#include "IterationPolicy.h"
#include "TranspositionTable.h"
#include "PVTable.h"
#include "ThreadData.h"
#include "SearchResult.h"
#include "SearchControl.h"
#include "SearchTuning.h"
#include "Syzygy.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <vector>

namespace SearchTuningSchema {
	struct TuningError;
}

// Snapshot of one accepted iterative-deepening iteration, handed to the
// per-call iteration observer supplied to AIPerplex::Search(). `nodes` is the
// CUMULATIVE main-search-thread node count at the end of this accepted
// iteration, both trees summed (td.nodes_searched + td.qnodes_searched) — the
// standard UCI convention for a per-iteration "nodes so far" figure, not the
// per-iteration delta IterationPolicy tracks. It is NOT guaranteed to equal the final
// info/bestmove line's node count: on a clocked search the loop typically
// starts one more iteration, gets interrupted, and has that iteration
// rejected by IterationPolicy (REJECTED emits nothing —
// see iterative_deepening()), but the rejected iteration's nodes are already
// in both counters by the time Search() reports the final total, so
// that total is typically strictly greater than this field at Threads=1.
// Under Lazy SMP the two also diverge because the final total sums helper
// threads' nodes, which are never visible here. `pv` is a copy of the PV
// table's root line, taken at emit time before the next iteration
// overwrites it. `elapsed` shares SearchResult's SearchControl origin, so a
// caller can report iteration and final times on one monotonic timeline.
// `alternatives` is SearchResult::alternatives for this depth: ranks 2..N at MultiPV N > 1, sized
// the ranked root moves less one except for the first-depth fallback, which emits rank 1 alone.
// Scores and `tbhits` follow the tablebase result as SearchResult's do.
struct IterationInfo {
	int depth = 0;
	int seldepth = 0;
	int score = 0;
	int64_t nodes = 0;
	int hashfull = 0;
	int64_t tbhits = 0; // main thread only, like nodes
	std::chrono::milliseconds elapsed{0};
	std::vector<Move> pv;
	std::vector<RootLine> alternatives;
};

using IterationObserver = std::function<void(const IterationInfo&)>;
// Receives the finished search on the launch thread, after IsSearching() has turned false; for an
// `infinite` launch, only once Stop() has also been called. It must
// not call StartAsync, Wait, StopAndWait, StartNewGame or a configuration setter, or destroy the service
// (Debug-asserted): a join from the launch thread throws, and the rest race the controlling thread.
using CompletionHandler = std::function<void(const SearchResult&)>;

inline constexpr unsigned DEFAULT_AIPERPLEX_HASH_MB = 192;

// Late move pruning's parent depths, deliberately not tunable: two always, three behind
// SearchTuning::late_move_pruning_depth3_enabled. Each has its own move index, *_min_index.
inline constexpr int kLateMovePruningDepth = 2;
inline constexpr int kLateMovePruningDepth3 = 3;

// Frontier futility's margin grows by this per ply above depth 1, deliberately not tunable.
inline constexpr int kFrontierFutilityMarginPerPly = 100;

// The most null-move pruning's depth term adds to R, deliberately not tunable: the divisor alone
// shapes the term.
inline constexpr int kNullMoveDepthReductionMax = 3;

// ln(i) for i in [1, MAX_PLY); slot 0 is unused. It covers every move number (MoveList::MAX_MOVES <
// MAX_PLY) and every search depth, which resolve_limits() clamps to MAX_PLY - 1. Cached so the log
// base pays no library call on the reduction path, where the sqrt base's calls are single instructions.
inline const std::array<double, MAX_PLY> kLmrLn = [] {
	std::array<double, MAX_PLY> table{};
	for (int i = 1; i < MAX_PLY; ++i)
		table[i] = std::log(static_cast<double>(i));
	return table;
}();
static_assert(MoveList::MAX_MOVES < MAX_PLY);

// The unrounded LMR base. log_divisor 0 selects sqrt(depth - 1) * sqrt(move index); otherwise it is
// log_base / 100 + ln(depth) * ln(move_number) * 100 / log_divisor, both constants in hundredths.
inline double lmr_raw_base(int depth, int move_number, int log_base, int log_divisor) noexcept
{
	if (log_divisor == 0)
		return std::sqrt(static_cast<double>(depth - 1)) * std::sqrt(static_cast<double>(move_number - 1));
	assert(depth >= 1 && depth < MAX_PLY && move_number < MAX_PLY);
	return log_base / 100.0 + kLmrLn[depth] * kLmrLn[move_number] * 100.0 / log_divisor;
}

// The LMR cap: depth - 2, raised by cap_slack, never below 1.
inline int lmr_cap(int depth, int cap_slack) noexcept { return std::max(1, depth - 2 + cap_slack); }

// The LMR reduction for a quiet at move_number (>= 1) searched from depth: lmr_raw_base() truncated,
// then capped. At cap_slack 0 the cap keeps one main-tree ply below the reduced search; cap_slack 1
// lets a capped quiet's reduced search drop into quiescence. The cap's own max(1, ...) keeps R >= 1
// (R == 0 would make the re-search an identical repeat).
//
// A nonzero history_divisor shifts R by the move's ordering score / history_divisor, positive
// reducing less. It is applied AFTER the cap: the sqrt base usually overshoots the cap by several
// plies, so an adjustment applied before it would be swallowed. A negative score can raise R only
// where the base sits below the cap. A divisor small against the +-3 * HISTORY_MAX score range, the
// default among them, makes this nearly a sign switch: a score of history_divisor * (cap - 1) already
// gives R = 1. A displaced killer's killer-tier score follows the same formula, so it gets R = 1 too.
//
// cut_extra (LmrCutNodeExtra at an expected cut node, else 0) adds a ply to the floored base, before
// the history shift and under the cap. Before the shift so a clearly good-history quiet still reaches
// R = 1: after it, the ply would override the relief the near sign switch gives. Under the cap because
// at cap slack 1 a capped reduced search already lands in quiescence, so a deeper R gains nothing.
inline int lmr_reduction(int depth, int move_number, int ordering_score, int history_divisor, int log_base,
                         int log_divisor, int cap_slack, int cut_extra) noexcept
{
	assert(move_number >= 1 && history_divisor >= 0 && log_divisor >= 0 && cap_slack >= 0);
	assert(cut_extra == 0 || cut_extra == 1);
	const int cap = lmr_cap(depth, cap_slack);
	const int base = std::min(
	    std::max(1, static_cast<int>(lmr_raw_base(depth, move_number, log_base, log_divisor))) + cut_extra, cap);
	if (history_divisor == 0)
		return base;
	return std::clamp(base - ordering_score / history_divisor, 1, cap);
}

// The LMR reduction at a PV node, from what lmr_reduction() returns: one ply less, at least 1. Taken off
// last, after the cap and the history shift, so from depth 3 the reduced search keeps a main-tree ply at
// either cap slack.
inline int lmr_pv_reduction(int reduction) noexcept { return std::max(1, reduction - 1); }

// The null-move reduction at depth: base plus depth / depth_divisor, the term capped at
// kNullMoveDepthReductionMax; a divisor of 0 leaves R at base. The child searches depth - 1 - R and
// pvs() hands any child depth <= 0 to quiescence, so a larger R only moves that hand-off up and needs
// no clamp: at divisor 4, depth 5's child goes from 1 to 0.
inline int null_move_reduction(int depth, int base, int depth_divisor) noexcept
{
	assert(depth >= 0 && base >= 1 && base <= MAX_PLY && depth_divisor >= 0);
	if (depth_divisor == 0)
		return base;
	return base + std::min(depth / depth_divisor, kNullMoveDepthReductionMax);
}

struct AIPerplexConfig {
	unsigned default_depth{4};
	std::chrono::milliseconds default_time{15000};
	unsigned hash_mb{DEFAULT_AIPERPLEX_HASH_MB};
	unsigned threads{1};
	SearchTuning tuning{};
	bool verbose_logging{false};
};

class AIPerplex final {
  public:
	struct HashConfigurationResult {
		bool success{false};
		unsigned requested_mb{0};
		size_t entry_mb{0};
		size_t bucket_count{0};
	};

	// Concrete search-service constructor. Search roots are supplied per call.
	explicit AIPerplex(AIPerplexConfig config = {});
	SearchResult Search(const Board& root, const SearchLimits& limits, IterationObserver observer = {});

	// Configuration/lifecycle methods SetThreads(), SetHash(), SetTuning() and
	// StartNewGame() must not overlap Search(). Stop() is the only method that
	// may be called concurrently with Search().
	static constexpr unsigned MAX_THREADS = 32;
	// Configure the number of Lazy SMP search threads; clamps to [1, MAX_THREADS].
	// Search() spawns threads_ - 1 helper std::jthreads sharing the
	// transposition table with the main search.
	void SetThreads(unsigned n) noexcept
	{
		assert_not_in_completion_handler();
		threads_ = std::clamp(n, 1u, MAX_THREADS);
	}
	// The number of best root moves one search ranks, each with an exact score and its own line
	// (SearchResult::alternatives); clamps to [1, MAX_MULTIPV]. Idle-only like SetThreads(); kept by
	// StartNewGame(). A search ranks min(N, legal root moves), counting only the moves a tablebase probe
	// kept. N = 1, the default, is the plain search.
	static constexpr unsigned MAX_MULTIPV = static_cast<unsigned>(MoveList::MAX_MOVES);
	void SetMultiPV(unsigned n) noexcept
	{
		assert_not_in_completion_handler();
		multipv_ = std::clamp(n, 1u, MAX_MULTIPV);
	}
	unsigned MultiPV() const noexcept { return multipv_; }
	// Whether a search probes the Syzygy tables (Syzygy::SetPath), at its root or below it; on by default, and
	// without a table path it changes nothing. Idle-only like SetThreads().
	void SetUseTablebases(bool use) noexcept
	{
		assert_not_in_completion_handler();
		use_tablebases_ = use;
	}
	// MAX_HASH_MB = 1536 is a deliberate policy cap, not an exact fit: 64-byte buckets make the
	// exact fits powers of two, so 1536 rounds down to 2^24 buckets and allocates 1024 MiB.
	// Steady-state total is about 1152 MiB on Windows or 1920 MiB on Linux including locks;
	// construct-before-replace briefly holds old and new tables, roughly doubling the peak.
	static constexpr unsigned DEFAULT_HASH_MB = DEFAULT_AIPERPLEX_HASH_MB;
	static constexpr unsigned MIN_HASH_MB = 1;
	static constexpr unsigned MAX_HASH_MB = 1536;

	HashConfigurationResult SetHash(unsigned mb) noexcept;
	// Validates, then replaces the tuning; an invalid tuning leaves everything unchanged. A changed
	// tuning clears the transposition table, whose scores the old pruning produced. StartNewGame()
	// keeps the tuning.
	std::optional<SearchTuningSchema::TuningError> SetTuning(const SearchTuning& tuning);
	const SearchTuning& Tuning() const noexcept { return tuning_; }
	void StartNewGame();
	void Stop() noexcept;

	// StartAsync, StopAndWait and Wait come from one controlling thread; Stop() and IsSearching()
	// from any.
	// Runs Search() on a launch thread owned by this service and returns at once. Stops and joins
	// any previous launch first; the root is copied, so the caller's board may change afterwards.
	// A Stop() made after this returns stops the launched search, even before it initialises.
	// An `infinite` launch that ends on its own (depth, mate, no legal move) holds on_done until
	// Stop(), because UCI forbids bestmove before 'stop'; Wait() on it returns only after a Stop().
	void StartAsync(const Board& root, const SearchLimits& limits, IterationObserver observer,
	                CompletionHandler on_done);
	void StopAndWait(); // Stop(), then join the launch thread
	void Wait();        // join the launch thread without stopping it
	// True from StartAsync() (or a direct Search()) until Search() returns; false before on_done.
	bool IsSearching() const noexcept;
	~AIPerplex();

	// Neither copyable nor movable: the launch thread captures `this`.
	AIPerplex(const AIPerplex&) = delete;
	AIPerplex& operator=(const AIPerplex&) = delete;
	AIPerplex(AIPerplex&&) = delete;
	AIPerplex& operator=(AIPerplex&&) = delete;

  private:
	// SEARCH METHODS
	// --------------
	// ThreadData is always the first parameter: the search runs entirely on the
	// per-thread state it carries, while the TranspositionTable stays a separate
	// explicit parameter because it is shared across threads under Lazy SMP.
	void init_search(const Board& root);
	// The first ply below root a search may probe the tables at, or MAX_PLY for never.
	int first_probe_ply(const Board& root) const noexcept;
	void clear_tt();
	void reset_prefetch_targets() noexcept;
	SearchResult iterative_deepening(ThreadData& td, int max_depth, TranspositionTable& tt, uint8_t search_start_age,
	                                 const IterationObserver& observer = {});
	int search_with_aspiration(ThreadData& td, int depth, int seed_score, TranspositionTable& tt);
	// How many root moves this search ranks: min(multipv_, legal root moves not excluded), and 1 when either is.
	int root_rank_count(ThreadData& td) const;
	// One multi-PV depth: rank k searches the root with ranks 1..k-1 excluded too. True when every rank
	// completed; `set` is then sorted best first and PV row 0 holds its rank 1. Otherwise `set` holds
	// the ranks that completed, in search order.
	bool search_root_set(ThreadData& td, int depth, int rank_count, const std::vector<RootLine>& previous_set,
	                     std::vector<RootLine>& set, TranspositionTable& tt);
	// cut_node: the frame is expected to fail high, by alternation. The root and PV frames are not; a
	// null-window child is the opposite of its parent; a PV frame's first move stays PV. Null-move and
	// singular-verification children are not: both run to prove a fail-low. Alternation rather than
	// Knuth-Moore (a cut frame's later moves cut too, as NodeTypeStats labels them) because it is the
	// rule in outside use; the profile's lmrcut line counts where the two would reduce differently.
	// Only LMR reads it (LmrCutNodeExtra), and it never reaches the TT.
	int pvs(ThreadData& td, int depth, int alpha, int beta, int ply, bool is_pv_node, bool cut_node,
	        TranspositionTable& tt);
	std::optional<int> probe_tables_at_node(ThreadData& td, std::uint64_t key, int ply, TranspositionTable& tt);
	int adjust_score_for_game_state(ThreadData& td, bool move_found, int ply, int score);

	// The score of a draw this search DETECTED — repetition, the fifty-move rule, stalemate — in
	// the negamax perspective of the node reporting it. Never the value an aborted or
	// time-limited frame unwinds with: those are fabricated, and stay at GameValues::Draw.
	//
	// The sign comes from the board's side to move against the root colour, which is the contract
	// itself: a draw is bad for the side we are playing. Ply parity is equivalent — every
	// construct that advances a ply also flips the side to move, null moves included
	// (Board::DoNullMove calls change_player(), and pvs() recurses at ply + 1) — but that
	// equivalence is an unstated invariant of the whole search, not a property of this function.
	// Reading the board costs one member access on a cold path and cannot drift from the contract;
	// parity would invert silently if any future construct ever advanced ply without flipping the
	// side, or flipped without advancing.
	int draw_score(const ThreadData& td) const noexcept;
	// The same value for a side to move named directly, which is what Search() needs to hand the
	// evaluator: there is no ThreadData to read a colour from at that point. The one place the
	// contempt sign is expressed; draw_score() is a thin caller of it.
	int draw_score_for(eColor side_to_move) const noexcept;

	// The static evaluation every search frame reads, uncorrected: the network when nnue_enabled, else the
	// classical evaluator.
	STRAT_FORCEINLINE int evaluate(ThreadData& td) const noexcept
	{
		return tuning_.nnue_enabled ? evaluate_nnue(td) : evaluator_.Evaluate(td.board, *td.pawn_cache);
	}
	int evaluate_nnue(ThreadData& td) const noexcept;
	// The static_eval a TT store carries: the frame's evaluation if it has one, else kNoStaticEval.
	int16_t storable_static_eval(const ThreadData& td, bool eval_known, int eval) const noexcept;
	// Whether eval is what either evaluation returns for a dead draw. A real eval equal to the draw score
	// reads the same, which only costs it a TT eval and its correction.
	bool is_dead_draw_eval(const ThreadData& td, int eval) const noexcept;
	// The tuned weight of each correction table beside the pawn one.
	CorrectionWeights correction_weights() const noexcept;
	// raw_eval plus td's correction history at td.board, the node at ply: the eval razoring, ProbCut, reverse
	// futility and frontier futility (and with correction_history_qsearch quiescence's stand-pat) read while
	// correction_history_enabled. Never stored as the TT's static_eval: that stays raw.
	int corrected_static_eval(const ThreadData& td, int raw_eval, int ply) const noexcept;
	// The stand-pat quiescence reads at td.board, the node at ply: corrected only with correction_history_qsearch.
	int quiescence_stand_pat(const ThreadData& td, int raw_eval, int ply) const noexcept;
	// Search-profile builds only: one consumer's read at ply, plus the non-pawn and continuation
	// tables' shares.
	void record_correction_read_stats(ThreadData& td, CorrectionStats::Consumer consumer, int bin, int raw_eval,
	                                  int corrected_eval, int ply) const noexcept;
	// Hands the evaluator the drawn value for each side to move. Search() is the only production
	// caller and calls it before any helper thread exists, which is the whole of the argument that
	// Evaluator stays safe to share unsynchronized — see the contract in Eval.h.
	void publish_draw_scores() noexcept;
	// Budget a node entering quiescence from pvs() starts with. quiescence() spends it
	// downwards and stops when it goes negative, so 16 ply levels run out of check; the value
	// it carries is always search still to come — the same unit pvs() uses for depth and both
	// phases write to the transposition table.
	static constexpr int QSEARCH_BUDGET = 15;

	// qsearch_budget is the quiescence plies still to come, counted down towards zero, so it
	// carries the same "remaining search" unit as pvs()'s depth and the TT entries both store.
	int quiescence(ThreadData& td, int alpha, int beta, int qsearch_budget, int ply, TranspositionTable& tt);

	// Orders a quiescence node's moves in place. The two phases order on different criteria and
	// keep their scratch buffers off the caller's frame — see the definition.
	void order_quiescence_moves(ThreadData& td, MoveList& move_list, bool in_check, int ply) const;

	// The per-node limit poll shared by pvs() and quiescence(): true means this search must
	// stop now. Only thread 0 polls, and only every 1024 node entries, so the chrono::now()
	// behind the clock check is amortised; a helper thread returns false without even
	// touching the counter. Whichever limit fires latches the abort flag, after which the
	// IsAborted() fast path at the top of both functions answers for free.
	//
	// The two counters are in different units, which matters when reasoning about how far
	// past the budget a node-limited search can run: nodes_since_check counts node
	// *entries*, while the budget is compared against nodes_searched plus qnodes_searched
	// (one per legal move edge searched, in each tree). So the stop lands at the first poll
	// at or past the budget, not at the first multiple of 1024 of the budget's own counter.
	bool poll_search_limits(ThreadData& td);
	// Lazy SMP helper thread entry point: plain iterative-deepening loop with
	// no iteration policy or emergency handling,
	// no game-state/root propagation, no logging). Result is discarded —
	// the helper's only contribution is the TT entries it writes along the
	// way and its node count (aggregated by Search() after join). Exits on
	// IsAborted() or when max_depth is reached.
	void helper_loop(ThreadData& td, int max_depth, TranspositionTable& tt);

	// HELPER METHODS
	// --------------
	bool handle_empty_move_emergency(ThreadData& td, Engine::IterationState& state);
	// The zugzwang floor null-move pruning and reverse futility share: below two non-pawn pieces,
	// "the side to move is not obliged to worsen its position" stops being true, and both
	// heuristics rest on it. pvs() establishes it once per node and hands it to both guards.
	static bool has_two_non_pawn_pieces(const Board& board);
	bool should_try_null_move(const ThreadData& td, int depth, int beta, int ply, bool is_pv_node, bool in_check,
	                          bool zugzwang_safe) const;
	// Every ProbCut guard but the TT skip, flag first, so a search with ProbCut off pays one test.
	bool probcut_eligible(int depth, int beta, bool is_pv_node, bool in_check, bool is_exclusion_frame) const;
	// ProbCut's TT skip; static so the tests can hand it entries directly. See the definition.
	static bool probcut_tt_skips(const std::optional<TTEntry>& entry, int depth, int probcut_beta,
	                             bool proven_only) noexcept;
	enum class ProbCutOutcome : uint8_t { NoCut, Cut, Aborted };
	struct ProbCutResult {
		ProbCutOutcome outcome = ProbCutOutcome::NoCut;
		int value = 0; // the probe's fail-soft value, on a cut
		Move move;     // the capture that cut
	};
	// ProbCut's capture loop: the pre-tests and probes, not the frame's store or return. PruningEval is
	// pvs()'s cached pruning_eval(), read once a capture exists.
	template <class PruningEval>
	ProbCutResult probcut(ThreadData& td, int depth, int probcut_beta, int ply, const Move& hash_move,
	                      const PruningEval& pruning_eval, TranspositionTable& tt);
	// Every reverse-futility guard except the static evaluation itself, so pvs() only pays for
	// that evaluation on a node a cutoff could actually apply to.
	bool reverse_futility_eligible(int depth, int beta, bool is_pv_node, bool in_check, bool is_exclusion_frame,
	                               bool zugzwang_safe) const;
	// Every razoring guard except the eval margin, flag first, so pvs() reads no eval while it is off.
	bool razoring_eligible(const Board& board, int depth, int alpha, int beta, bool is_pv_node, bool in_check,
	                       bool is_exclusion_frame) const;
	// Whether a safe check the frame's verification left unsearched beats alpha in quiescence, so that razoring
	// must not cut: a quiet check, or a capture quiescence delta-prunes at stand_pat. False on an abort, which
	// the caller tests before it reads the answer.
	bool safe_check_beats_alpha(ThreadData& td, int alpha, int beta, int ply, int stand_pat, TranspositionTable& tt);
	// Singular multi-cut: the verification failed high, so an alternative also reaches singular_beta,
	// and singular_beta >= beta makes that two moves at the cutoff. It can only fire where the TT
	// entry itself could not cut: one that deep would have returned at the probe, so a cut always
	// rests on a shallower entry plus one reduced-depth alternative. Excludes PV nodes and a mate-score beta.
	bool singular_multicut_eligible(int verify_value, int singular_beta, int beta, bool is_pv_node) const;
	// The node-level frontier-futility guards. The move-level ones live in the pvs() move loop,
	// where the move, the live killers and the made move's check status are at hand.
	bool frontier_futility_eligible(int depth, int alpha, bool is_pv_node, bool in_check,
	                                bool is_exclusion_frame) const;
	// The node-level late-move-pruning guards, runtime flag included. The legal-index and move-level
	// guards live in the move loop.
	bool late_move_pruning_eligible(int depth, int alpha, int beta, bool is_pv_node, bool in_check,
	                                bool is_exclusion_frame) const;
	// The node-level quiet-SEE-pruning guards, runtime flag included. The move-level ones live in the
	// move loop.
	bool quiet_see_pruning_eligible(int depth, int alpha, bool is_pv_node, bool in_check, bool is_exclusion_frame,
	                                bool zugzwang_safe) const;
	// The node-level capture-SEE-pruning guards, runtime flag and sparse-material gate included. The
	// move-level ones live in the move loop.
	bool capture_see_pruning_eligible(const Board& board, int depth, int alpha, bool is_pv_node, bool in_check,
	                                  bool is_exclusion_frame, bool zugzwang_safe) const;
	// The node-level history-pruning guards, the depth band (0 = off) included. The move-level ones live in
	// the move loop.
	bool history_pruning_eligible(int depth, int alpha, int beta, bool is_pv_node, bool in_check,
	                              bool is_exclusion_frame, bool zugzwang_safe) const;
	// Whether pvs() searches this node one ply shallower for want of a hash move, runtime flag included.
	bool iir_eligible(int depth, bool is_pv_node, bool in_check, bool is_exclusion_frame, const Move& hash_move) const;
	// Whether pvs() generates captures first and quiets only when its loop reaches them. Bounded so the
	// deferred quiet scores equal frame-start ones; see the definition.
	bool staged_generation_eligible(int depth, bool in_check, const Move& hash_move) const;

	// Logging helpers, in AIPerplexTelemetry.cpp, which owns the logger. Each is a no-op unless
	// verbose_logging_ is set. init_logger() creates the logger for the constructor, best effort.
	void init_logger() noexcept;
	void log_search_result(const SearchResult& result) const;
	void log_mate_stop(int depth) const;
	void log_iteration_eval(const Engine::IterationMetrics& metrics, const PVTable& pv_table) const;
	void log_rejection(int depth, Engine::RejectionReason reason, const Engine::IterationMetrics& metrics,
	                   const Engine::IterationState& state) const;
	void log_acceptance(const Engine::IterationMetrics& metrics) const;
	void log_search_complete(const Engine::IterationState& state, const PVTable& pv_table) const;
	void log_completed_iteration(const Engine::IterationMetrics& metrics, const PVTable& pv_table) const;
	void log_aspiration_retry(int depth, int retry, int score, int alpha, int beta, bool fail_low) const;
	void log_aspiration_full_window(int depth, int max_retries) const;

	// Builds an IterationInfo snapshot (copying the PV out of td before the next
	// iteration mutates it) and forwards it to the current call's observer. No-op
	// when no observer was supplied. Called from both accept branches of
	// iterative_deepening(), after `state` is updated for that iteration. Scores come in as the search's
	// and leave as the ones to report under `tablebase`.
	void emit_iteration_info(const ThreadData& td, int depth, int score, uint8_t search_start_age,
	                         std::span<const RootLine> alternatives,
	                         const std::optional<Syzygy::RootVerdict>& tablebase,
	                         const IterationObserver& observer) const;
	// The immediate go/stop handshake. StartAsync() arms it before the launch thread exists, so a
	// Stop() arriving before Search() initialises is kept rather than reset.
	void arm_search_launch() noexcept;
	void finish_search_launch() noexcept;
	// Blocks the launch thread until Stop() has been called since arm_search_launch().
	void await_release() noexcept;

	// Set on the launch thread while on_done runs; the entry points on_done must not call assert it
	// is clear. Per thread, not per service, so it also flags a call into any other service.
	static inline thread_local bool in_completion_handler_ = false;
	static void assert_not_in_completion_handler() noexcept { assert(!in_completion_handler_); }

	// MEMBER VARIABLES
	std::unique_ptr<TranspositionTable> tt_; // persistent transposition table
	Evaluator evaluator_;                    // safe to share unsynchronized across threads; see Eval.h
	SearchControl control_;                  // owned limits, timer and abort latch
	SearchTuning tuning_;
	mutable std::mutex stop_mutex_;
	bool search_launch_active_{false};
	bool stop_pending_{false};
	// Unlike stop_pending_, survives finish_search_launch(): an infinite launch's hold reads it after
	// Search() has returned. Armed with the launch; set by every Stop().
	bool release_requested_{false};
	std::condition_variable release_cv_;
	uint64_t game_generation_{0};

	// The side to move at the root of the CURRENT search. Written in Search() before any helper
	// thread starts and read-only for the rest of it, the same discipline tuning_ follows.
	// Defaulted rather than left indeterminate because pvs() is reachable without Search() in the
	// test build; a test that cares sets it explicitly.
	eColor root_color_{WHITE};

	// The (root colour, contempt) pair the transposition table's contents were produced under.
	// A contempt-derived draw score propagates into parent entries, so a stored bound depends on
	// which side the search was favouring and by how much — context the Zobrist key does not
	// carry. Search() clears the table when the incoming pair differs. Empty until the first
	// search of a game; StartNewGame() empties it again along with the table itself.
	//
	// Unreachable in normal play, where a UCI engine only ever searches its own moves and the
	// root colour is constant for a whole game. It is analysis, the tactical runner and tests —
	// one service searching both colours, or under a changed contempt — that can hit it.
	std::optional<std::pair<eColor, int>> tt_contempt_context_;

	// Written in Search() before any helper starts and read-only for the rest of it, like root_color_.
	// MAX_PLY, which no node reaches, switches the probe off. See first_probe_ply().
	int first_probe_ply_{MAX_PLY};

	// Whether the transposition table may hold table scores, which only a search that probes may read: they
	// are true at a clock of zero, and once the root itself is a table position they would hide the way to mate.
	// Only a clear lowers it, or a search that raised it and got no table answer.
	bool tt_may_hold_table_scores_{false};

	// Per-thread search state (board copy, node counter, PV, killers, history, ...).
	// Persistent member — history is aged between moves, never cleared — used by the
	// main search thread; Lazy SMP helpers each own one in helper_tds_. See ThreadData.h.
	ThreadData td_;

	// Lazy SMP helper threads' per-thread state, one per helper (threads_ - 1
	// entries). Sized lazily on first use in Search() and never shrunk, so
	// history/killers age across moves per helper the same way td_'s does.
	// Empty and untouched whenever threads_ == 1.
	std::vector<std::unique_ptr<ThreadData>> helper_tds_;

	// Declared after td_ and helper_tds_ so td_ stays ahead of the cold members and the launch thread
	// is destroyed before the state it searches; the destructor still joins it explicitly.
	std::jthread launch_thread_;
#ifdef STRAT_ENABLE_TEST_ACCESS
	// Called on the launch thread before Search(), so a test can deliver Stop() before the search
	// initialises instead of relying on scheduling.
	std::function<void()> launch_barrier_;
	// Called on the searching thread with every raw network score, so a test can check it against
	// Nnue::EvaluateReference().
	std::function<void(const ThreadData&, int)> nnue_observer_;
#endif

	// Configured number of search threads (Lazy SMP). Clamped to [1, MAX_THREADS] by
	// SetThreads(). threads_ == 1 (the default) runs Search() without
	// helper_tds_ construction or thread spawning.
	unsigned threads_{1};

	// Configured MultiPV; clamped to [1, MAX_MULTIPV] by SetMultiPV().
	unsigned multipv_{1};

	bool use_tablebases_{true};
#ifdef STRAT_ENABLE_TEST_ACCESS
	// Completed multi-PV depths whose sorted rank 1 is not the move rank 1's search chose, for the
	// [.multipv-cost] characterisation test.
	int64_t multipv_rank1_resorted_{0};
#endif

	// Per-service logging policy. The shared logger is only a sink; every
	// AIPerplex instance decides independently whether to emit diagnostics.
	bool verbose_logging_{false};

#ifdef STRAT_ENABLE_TEST_ACCESS
	// Enable fine-grained unit tests for private search helpers.
	// Activated by defining STRAT_ENABLE_TEST_ACCESS in the test project
	// build (CMakeLists.txt) — never in production.
	// See Docs/TestDesign.md §"AIPerplex Test Access" and §Phase 1 [search] tests.
	friend class AIPerlexTestFixture;
#endif
};
