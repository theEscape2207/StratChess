// SearchTelemetryTests.cpp — Catch2 tests for what a search reports rather than what it finds:
// the SetThreads clamp and the post-join aggregate, the terminal verdict a root with no move
// hands back, the per-call reset of that verdict carrier, the main/quiescence node counters and
// the fixed_nodes poll gate.

#include "SearchTestFixture.h"
#include <catch2/catch_test_macros.hpp>
#include "MoveFormatter.h"
#include "defines.h"
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

static constexpr const char* KIWIPETE_FEN = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";

// ============================================================================
// SetThreads clamp tests
// ============================================================================
// Verifies the [1, 32] clamp on threads_ in isolation.

TEST_CASE("SMP - SetThreads(0) clamps to 1", "[smp]")
{
	AIPerlexTestFixture fix;
	fix.ai->SetThreads(0);
	REQUIRE(fix.threads() == 1u);
}

TEST_CASE("SMP - SetThreads(64) clamps to 32", "[smp]")
{
	AIPerlexTestFixture fix;
	fix.ai->SetThreads(64);
	REQUIRE(fix.threads() == 32u);
}

TEST_CASE("SMP - SetThreads(4) passes through unchanged", "[smp]")
{
	AIPerlexTestFixture fix;
	fix.ai->SetThreads(4);
	REQUIRE(fix.threads() == 4u);
}

TEST_CASE("SMP - SetThreads default is 1", "[smp]")
{
	AIPerlexTestFixture fix;
	REQUIRE(fix.threads() == 1u);
}

// Search() returns the result AFTER helper threads are joined and their node counts folded in.
TEST_CASE("SMP - Search returns post-join aggregate telemetry at Threads > 1", "[smp]")
{
	AIPerlexTestFixture fix("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 6);

	const SearchResult returned = fix.get_move_at_threads(4, 6);

	REQUIRE_FALSE(returned.best_move.is_null());

	// Stated as the exact sum rather than an inequality:
	// a helper whose thread starts after the main search has already finished contributes a
	// legitimate zero, so "greater than the main thread's count" is not guaranteed on a loaded
	// or single-core machine. Without this, the equality checks above would pass on a pre-join
	// result.
	CHECK(returned.nodes_searched == fix.mainnodes() + fix.helper_nodes());
	CHECK(returned.qnodes_searched == fix.qnodes() + fix.helper_qnodes());
}

// Summed like the node counters: exactly the main thread plus every helper this search ran.
TEST_CASE("SMP - Search returns post-join aggregate trigger counters at Threads > 1", "[smp][telemetry]")
{
	AIPerlexTestFixture fix(KIWIPETE_FEN, 6);

	const SearchResult returned = fix.get_move_at_threads(3, 6);
	REQUIRE_FALSE(returned.best_move.is_null());
	REQUIRE(fix.helper_count() == 2);

	const SearchTelemetry helpers = fix.all_helper_telemetry();
	REQUIRE(fix.frontier_skips() > 0);
	REQUIRE(fix.lmp_skips() > 0);
	CHECK(returned.telemetry.frontier.skips == fix.frontier_skips() + helpers.frontier.skips);
	CHECK(returned.telemetry.lmp.skips == fix.lmp_skips() + helpers.lmp.skips);
}

// helper_tds_ is not shrunk when Threads drops, so idle helpers still hold an earlier search's
// counters. Both the reset and the sum must stop at the current Threads, not at every allocated
// helper: at Threads=2 the first helper runs and the second stays stale.
TEST_CASE("SMP - trigger counters exclude helpers the current Threads leaves idle", "[smp][telemetry]")
{
	AIPerlexTestFixture fix(KIWIPETE_FEN, 6);

	constexpr int64_t kStale = 1'000'000'000;
	SearchTelemetry stale;
	stale.frontier.skips = kStale;
	stale.lmp.skips = kStale;
	fix.add_stale_helper(stale, kStale);
	fix.add_stale_helper(stale, kStale);

	const SearchResult returned = fix.get_move_at_threads(2, 6);
	REQUIRE_FALSE(returned.best_move.is_null());
	REQUIRE(fix.helper_count() == 2);

	CHECK(fix.helper_telemetry(0).frontier.skips < kStale);
	CHECK(fix.helper_telemetry(1).frontier.skips == kStale);
	CHECK(fix.helper_telemetry(1).lmp.skips == kStale);
	CHECK(returned.telemetry.frontier.skips == fix.frontier_skips() + fix.helper_telemetry(0).frontier.skips);
	CHECK(returned.telemetry.lmp.skips == fix.lmp_skips() + fix.helper_telemetry(0).lmp.skips);

	CHECK(fix.helper_nodes(0) < kStale);
	CHECK(fix.helper_qnodes(0) < kStale);
	CHECK(fix.helper_nodes(1) == kStale);
	CHECK(fix.helper_qnodes(1) == kStale);
	CHECK(returned.nodes_searched == fix.mainnodes() + fix.helper_nodes(0));
	CHECK(returned.qnodes_searched == fix.qnodes() + fix.helper_qnodes(0));
}

// Run-Bench.ps1 parses the frontier line and measure_tt_capacity.py the ttstats line.
TEST_CASE("SearchTelemetry - info string payloads keep their parsed wording and order", "[search][telemetry]")
{
	// The test binary compiles both measurement builds' counters in, so every payload is reachable here.
	STATIC_REQUIRE(kTTStatsCompiled);
	STATIC_REQUIRE(kSearchProfileCompiled);

	const auto payloads_of = [](const SearchTelemetry& telemetry) {
		std::vector<std::string> payloads;
		telemetry.append_info([&payloads](const std::string& payload) { payloads.push_back(payload); });
		return payloads;
	};

	SearchTelemetry fired;
	fired.singular = {.eligible = 1, .verifications = 2, .extensions = 3, .verification_nodes = 4, .multicuts = 9};
	fired.frontier.skips = 5;
	fired.lmp.skips = 6;
	fired.quiet_see.skips = 8;
	fired.capture_see.skips = 10;
	fired.history_pruning.skips = 11;
	fired.aspiration = {.iterations = 1, .fail_lows = 2, .fail_highs = 3, .full_windows = 4, .fail_nodes = 5};
	fired.tt = {.main_probes = 1,
	            .main_hits = 2,
	            .main_cutoffs = 3,
	            .qs_probes = 4,
	            .qs_hits = 5,
	            .qs_cutoffs = 6,
	            .stores_declined = 7,
	            .stores_filled = 8,
	            .stores_refreshed = 9,
	            .evicted_stale = 10,
	            .evicted_current = 11,
	            .eval_served = 12,
	            .eval_computed = 13};
	fired.ordering = {.cuts = 1,
	                  .index = {2, 3, 4, 5, 6},
	                  .late_cut = {7, 8, 9, 10},
	                  .hash_nodes = 11,
	                  .hash_cuts = 12,
	                  .late_nodes = 13,
	                  .late_bands = {14, 15, 16}};
	fired.lmr = {.reduced = 1,
	             .reduced_nodes = 2,
	             .researched = 3,
	             .confirmed = 4,
	             .research_nodes = 5,
	             .capped = 6,
	             .adjusted_less = 7,
	             .adjusted_more = 8,
	             .killer_adjusted = 9,
	             .cut_raised = 10,
	             .cut_alternation_only = 11,
	             .cut_knuth_moore_only = 12};
	fired.nodetypes.frames = {{{1, 2, 3}, {4, 5, 6}, {7, 8, 9}}};
	fired.nodetypes.cut_fail_low = {10, 11, 12};
	fired.nullmove = {.tried = 1, .cutoffs = 2, .failed = 3, .fail_nodes = 4};
	fired.pruning = {.rfp = {1, 2, 3, 4, 5, 6}, .floor_binds = 7};
	fired.qsearch = {.roots = 1, .delta = 2, .see = 3, .max_depth = 4};
	fired.probcut = {.eligible = 1,
	                 .tt_skips = 2,
	                 .tried = 3,
	                 .qsearches = 4,
	                 .later = 5,
	                 .probes = 6,
	                 .cutoffs = 7,
	                 .fail_nodes = 8};

	const std::string fired_tt = "ttstats mainprobes 1 mainhits 2 maincutoffs 3 qsprobes 4 qshits 5 qscutoffs 6 "
	                             "stores 45 declined 7 filled 8 refreshed 9 evictstale 10 evictcurrent 11 "
	                             "evalserved 12 evalcomputed 13";
	const std::string fired_ordering = "ordering cuts 1 index 2/3/4/5/6 latecut 7/8/9/10 hashnodes 11 hashcuts 12 "
	                                   "latenodes 13 latebands 14/15/16";
	const std::string fired_nodetypes = "nodetypes pv 1/2/3 cut 4/5/6 all 7/8/9 cutfaillow 10/11/12";
	CHECK(payloads_of(fired) ==
	      std::vector<std::string>{
	          "singular eligible 1 verified 2 extended 3 verifynodes 4", "singular multicut 9", "frontier skips 5",
	          "lmp skips 6", "quietsee skips 8", "capturesee skips 10", "histprune skips 11", fired_tt,
	          "aspiration iterations 1 faillow 2 failhigh 3 fullwindow 4 failnodes 5", fired_ordering,
	          "lmr reduced 1 reducednodes 2 researched 3 confirmed 4 researchnodes 5",
	          "lmrhistory capped 6 less 7 more 8 killer 9", "lmrcut raised 10 altonly 11 kmonly 12", fired_nodetypes,
	          "nullmove tried 1 cutoffs 2 failed 3 failnodes 4", "pruning rfp 1/2/3/4/5/6 floorbinds 7",
	          "qsearch roots 1 delta 2 see 3 maxdepth 4",
	          "probcut eligible 1 ttskips 2 tried 3 qsearches 4 later 5 probes 6 cutoffs 7 failnodes 8"});

	// Singular, frontier, lmp, quietsee and capturesee stay silent when they did not fire; ttstats prints whenever compiled.
	const std::string zero_tt = "ttstats mainprobes 0 mainhits 0 maincutoffs 0 qsprobes 0 qshits 0 qscutoffs 0 "
	                            "stores 0 declined 0 filled 0 refreshed 0 evictstale 0 evictcurrent 0 "
	                            "evalserved 0 evalcomputed 0";
	CHECK(payloads_of(SearchTelemetry{}) == std::vector<std::string>{zero_tt});

	// Each line keys off its own counter: one feature firing alone prints only its line.
	SearchTelemetry frontier_only;
	frontier_only.frontier.skips = 5;
	CHECK(payloads_of(frontier_only) == std::vector<std::string>{"frontier skips 5", zero_tt});

	SearchTelemetry lmp_only;
	lmp_only.lmp.skips = 6;
	CHECK(payloads_of(lmp_only) == std::vector<std::string>{"lmp skips 6", zero_tt});

	SearchTelemetry quiet_see_only;
	quiet_see_only.quiet_see.skips = 8;
	CHECK(payloads_of(quiet_see_only) == std::vector<std::string>{"quietsee skips 8", zero_tt});

	SearchTelemetry capture_see_only;
	capture_see_only.capture_see.skips = 10;
	CHECK(payloads_of(capture_see_only) == std::vector<std::string>{"capturesee skips 10", zero_tt});

	SearchTelemetry history_only;
	history_only.history_pruning.skips = 11;
	CHECK(payloads_of(history_only) == std::vector<std::string>{"histprune skips 11", zero_tt});

	// Singular prints on eligibility, even with no verification run.
	SearchTelemetry singular_eligible_only;
	singular_eligible_only.singular.eligible = 7;
	CHECK(payloads_of(singular_eligible_only) ==
	      std::vector<std::string>{"singular eligible 7 verified 0 extended 0 verifynodes 0", zero_tt});
	SearchTelemetry singular_verified_only;
	singular_verified_only.singular.verifications = 8;
	CHECK(payloads_of(singular_verified_only) == std::vector<std::string>{zero_tt});
	SearchTelemetry singular_multicut_only;
	singular_multicut_only.singular.multicuts = 3;
	CHECK(payloads_of(singular_multicut_only) == std::vector<std::string>{"singular multicut 3", zero_tt});

	// Aspiration prints on an aspirated iteration, even one that never failed its window.
	SearchTelemetry aspiration_only;
	aspiration_only.aspiration.iterations = 9;
	CHECK(payloads_of(aspiration_only) ==
	      std::vector<std::string>{zero_tt, "aspiration iterations 9 faillow 0 failhigh 0 fullwindow 0 failnodes 0"});
	SearchTelemetry aspiration_fail_only;
	aspiration_fail_only.aspiration.fail_lows = 1;
	CHECK(payloads_of(aspiration_fail_only) == std::vector<std::string>{zero_tt});

	// The profile lines key off cuts and reduced searches.
	SearchTelemetry ordering_only;
	ordering_only.ordering.cuts = 1;
	const std::string cuts_only_ordering = "ordering cuts 1 index 0/0/0/0/0 latecut 0/0/0/0 hashnodes 0 hashcuts 0 "
	                                       "latenodes 0 latebands 0/0/0";
	CHECK(payloads_of(ordering_only) == std::vector<std::string>{zero_tt, cuts_only_ordering});
	SearchTelemetry ordering_uncut;
	ordering_uncut.ordering.index = {1, 1, 1, 1, 1};
	ordering_uncut.ordering.late_nodes = 1;
	CHECK(payloads_of(ordering_uncut) == std::vector<std::string>{zero_tt});

	SearchTelemetry lmr_only;
	lmr_only.lmr.reduced = 2;
	CHECK(payloads_of(lmr_only) ==
	      std::vector<std::string>{zero_tt, "lmr reduced 2 reducednodes 0 researched 0 confirmed 0 researchnodes 0",
	                               "lmrhistory capped 0 less 0 more 0 killer 0", "lmrcut raised 0 altonly 0 kmonly 0"});
	SearchTelemetry lmr_unreduced;
	lmr_unreduced.lmr.researched = 3;
	lmr_unreduced.lmr.capped = 4;
	lmr_unreduced.lmr.cut_raised = 5;
	CHECK(payloads_of(lmr_unreduced) == std::vector<std::string>{zero_tt});

	// ... node types on any PV frame, null move on attempts, pruning on either pruner, quiescence on
	// roots.
	SearchTelemetry pv_only;
	pv_only.nodetypes.frames[NodeTypeStats::Pv] = {0, 0, 1};
	CHECK(payloads_of(pv_only) ==
	      std::vector<std::string>{zero_tt, "nodetypes pv 0/0/1 cut 0/0/0 all 0/0/0 cutfaillow 0/0/0"});
	SearchTelemetry no_pv;
	no_pv.nodetypes.frames[NodeTypeStats::Cut] = {1, 1, 1};
	no_pv.nodetypes.frames[NodeTypeStats::All] = {1, 1, 1};
	no_pv.nodetypes.cut_fail_low = {1, 1, 1};
	CHECK(payloads_of(no_pv) == std::vector<std::string>{zero_tt});

	SearchTelemetry nullmove_only;
	nullmove_only.nullmove.tried = 2;
	CHECK(payloads_of(nullmove_only) ==
	      std::vector<std::string>{zero_tt, "nullmove tried 2 cutoffs 0 failed 0 failnodes 0"});
	SearchTelemetry nullmove_untried;
	nullmove_untried.nullmove = {.tried = 0, .cutoffs = 1, .failed = 1, .fail_nodes = 1};
	CHECK(payloads_of(nullmove_untried) == std::vector<std::string>{zero_tt});

	// ProbCut prints on eligibility, so a transcript with the option off is unchanged.
	SearchTelemetry probcut_only;
	probcut_only.probcut.eligible = 2;
	CHECK(payloads_of(probcut_only) ==
	      std::vector<std::string>{zero_tt, "probcut eligible 2 ttskips 0 tried 0 qsearches 0 later 0 probes 0 "
	                                        "cutoffs 0 failnodes 0"});
	SearchTelemetry probcut_ineligible;
	probcut_ineligible.probcut = {.eligible = 0,
	                              .tt_skips = 1,
	                              .tried = 1,
	                              .qsearches = 1,
	                              .later = 1,
	                              .probes = 1,
	                              .cutoffs = 1,
	                              .fail_nodes = 1};
	CHECK(payloads_of(probcut_ineligible) == std::vector<std::string>{zero_tt});

	SearchTelemetry rfp_only;
	rfp_only.pruning.rfp[5] = 3;
	CHECK(payloads_of(rfp_only) == std::vector<std::string>{zero_tt, "pruning rfp 0/0/0/0/0/3 floorbinds 0"});
	SearchTelemetry floor_only;
	floor_only.pruning.floor_binds = 4;
	CHECK(payloads_of(floor_only) == std::vector<std::string>{zero_tt, "pruning rfp 0/0/0/0/0/0 floorbinds 4"});

	SearchTelemetry qsearch_only;
	qsearch_only.qsearch.roots = 5;
	CHECK(payloads_of(qsearch_only) == std::vector<std::string>{zero_tt, "qsearch roots 5 delta 0 see 0 maxdepth 0"});
	SearchTelemetry qsearch_rootless;
	qsearch_rootless.qsearch = {.roots = 0, .delta = 1, .see = 1, .max_depth = 1};
	CHECK(payloads_of(qsearch_rootless) == std::vector<std::string>{zero_tt});
}

// maxdepth is a high-water mark: threads combine by max, while every other field adds.
TEST_CASE("SearchTelemetry - quiescence maxdepth combines by max", "[search][telemetry]")
{
	QSearchStats total{.roots = 1, .delta = 2, .see = 3, .max_depth = 9};
	total.add({.roots = 10, .delta = 20, .see = 30, .max_depth = 4});
	CHECK(total.roots == 11);
	CHECK(total.delta == 22);
	CHECK(total.see == 33);
	CHECK(total.max_depth == 9);
	total.add({.roots = 0, .delta = 0, .see = 0, .max_depth = 12});
	CHECK(total.max_depth == 12);
}

TEST_CASE("SearchTelemetry - singular counters sum across threads", "[search][telemetry]")
{
	SingularStats total{.eligible = 1, .verifications = 2, .extensions = 3, .verification_nodes = 4, .multicuts = 5};
	total.add({.eligible = 10, .verifications = 20, .extensions = 30, .verification_nodes = 40, .multicuts = 50});
	CHECK(total.eligible == 11);
	CHECK(total.verifications == 22);
	CHECK(total.extensions == 33);
	CHECK(total.verification_nodes == 44);
	CHECK(total.multicuts == 55);
}

TEST_CASE("SearchTelemetry - probcut counters sum across threads and reset", "[search][telemetry][probcut]")
{
	SearchTelemetry total;
	total.probcut = {.eligible = 1,
	                 .tt_skips = 2,
	                 .tried = 3,
	                 .qsearches = 4,
	                 .later = 5,
	                 .probes = 6,
	                 .cutoffs = 7,
	                 .fail_nodes = 8};
	SearchTelemetry helper;
	helper.probcut = {.eligible = 10,
	                  .tt_skips = 20,
	                  .tried = 30,
	                  .qsearches = 40,
	                  .later = 50,
	                  .probes = 60,
	                  .cutoffs = 70,
	                  .fail_nodes = 80};
	total.add(helper);
	const ProbCutStats& sum = total.probcut;
	CHECK(sum.eligible == 11);
	CHECK(sum.tt_skips == 22);
	CHECK(sum.tried == 33);
	CHECK(sum.qsearches == 44);
	CHECK(sum.later == 55);
	CHECK(sum.probes == 66);
	CHECK(sum.cutoffs == 77);
	CHECK(sum.fail_nodes == 88);

	total.reset();
	CHECK(total.probcut.eligible == 0);
	CHECK(total.probcut.fail_nodes == 0);
}

// The profile counters' bookkeeping identities, on a search large enough to fill every bin.
TEST_CASE("SearchTelemetry - ordering and LMR profile counters are consistent", "[search][telemetry]")
{
	STATIC_REQUIRE(kSearchProfileCompiled);
	AIPerlexTestFixture fix(KIWIPETE_FEN, 8);

	const SearchResult result = fix.get_move_at_threads(1, 8);
	REQUIRE(result.depth_completed == 8);
	const int64_t nodes = result.nodes_searched + result.qnodes_searched;
	const OrderingStats& ord = result.telemetry.ordering;
	const LmrStats& lmr = result.telemetry.lmr;

	const auto sum = [](const auto& bins) {
		int64_t total = 0;
		for (const int64_t bin : bins)
			total += bin;
		return total;
	};

	REQUIRE(ord.cuts > 0);
	for (const int64_t bin : ord.index)
		CHECK(bin > 0);
	CHECK(sum(ord.index) == ord.cuts);
	CHECK(sum(ord.late_cut) == ord.cuts - ord.index[0]);
	CHECK(ord.hash_cuts > 0);
	CHECK(ord.hash_cuts <= ord.hash_nodes);
	CHECK(ord.hash_nodes <= ord.cuts);
	CHECK(sum(ord.late_bands) == ord.late_nodes);
	CHECK(ord.late_nodes > 0);
	CHECK(ord.late_nodes <= nodes);

	REQUIRE(lmr.reduced > 0);
	CHECK(lmr.researched > 0);
	CHECK(lmr.confirmed <= lmr.researched);
	CHECK(lmr.researched <= lmr.reduced);
	CHECK(lmr.reduced_nodes > 0);
	CHECK(lmr.reduced_nodes <= nodes);
	CHECK(lmr.research_nodes <= nodes);
}

// A node limit aborts mid-tree, with reduced searches on the stack; each nesting depth must still
// unwind to zero, or the next outermost search's nodes would go uncounted.
TEST_CASE("SearchTelemetry - an aborted search leaves the LMR nesting depths balanced", "[search][telemetry]")
{
	STATIC_REQUIRE(kSearchProfileCompiled);
	AIPerlexTestFixture fix(KIWIPETE_FEN, 12);

	REQUIRE_FALSE(fix.search_with_nodes(200'000).is_null());
	REQUIRE(fix.search_is_aborted());
	REQUIRE(fix.lmr_profile().reduced > 0);
	CHECK(fix.lmr_profile().reduced_nesting == 0);
	CHECK(fix.lmr_profile().research_nesting == 0);
}

TEST_CASE("SearchTelemetry - node type, null move, pruning and quiescence profile counters are consistent",
          "[search][telemetry]")
{
	STATIC_REQUIRE(kSearchProfileCompiled);
	AIPerlexTestFixture fix(KIWIPETE_FEN, 8);

	const SearchResult result = fix.get_move_at_threads(1, 8);
	REQUIRE(result.depth_completed == 8);
	const int64_t nodes = result.nodes_searched + result.qnodes_searched;
	const NodeTypeStats& types = result.telemetry.nodetypes;
	const NullMoveStats& null_move = result.telemetry.nullmove;
	const PruningStats& pruning = result.telemetry.pruning;
	const QSearchStats& qsearch = result.telemetry.qsearch;

	int64_t cut_frames = 0;
	int64_t cut_fail_lows = 0;
	for (size_t band = 0; band < kDepthBands; ++band) {
		CHECK(types.frames[NodeTypeStats::Pv][band] > 0);
		CHECK(types.cut_fail_low[band] <= types.frames[NodeTypeStats::Cut][band]);
		cut_frames += types.frames[NodeTypeStats::Cut][band];
		cut_fail_lows += types.cut_fail_low[band];
	}
	// The shallowest all-node of a depth-8 search is at ply 2, depth 6 or less.
	CHECK(types.frames[NodeTypeStats::All][0] > 0);
	// Plausibility, not bookkeeping: with a usable move order most expected-cut frames do cut.
	CHECK(cut_fail_lows > 0);
	CHECK(cut_fail_lows * 2 < cut_frames);

	REQUIRE(null_move.tried > 0);
	CHECK(null_move.cutoffs > 0);
	CHECK(null_move.failed > 0);
	CHECK(null_move.cutoffs + null_move.failed <= null_move.tried);
	CHECK(null_move.fail_nodes > 0);
	CHECK(null_move.fail_nodes <= nodes);

	CHECK(pruning.rfp[0] > 0);

	CHECK(qsearch.roots > 0);
	CHECK(qsearch.delta > 0);
	CHECK(qsearch.see > 0);
	CHECK(qsearch.max_depth > 0);
	CHECK(qsearch.max_depth <= MAX_PLY);
}

// Floors rarely bind; this endgame is a search where some do.
TEST_CASE("SearchTelemetry - frontier floor binds are a subset of frontier skips", "[search][telemetry]")
{
	STATIC_REQUIRE(kSearchProfileCompiled);
	AIPerlexTestFixture fix("2r3k1/pp3pp1/4p2p/3n4/3P4/P1NBP3/1P3PPP/2R3K1 w - - 0 1", 10);

	const SearchResult result = fix.get_move_at_threads(1, 10);
	REQUIRE(result.depth_completed == 10);
	REQUIRE(result.telemetry.pruning.floor_binds > 0);
	CHECK(result.telemetry.pruning.floor_binds <= result.telemetry.frontier.skips);
}

// The Knuth-Moore rules, and cutfaillow's type filter, frame by frame.
TEST_CASE("SearchTelemetry - expected node types follow Knuth-Moore", "[search][telemetry]")
{
	NodeTypeStats types;
	using enum NodeTypeStats::Expected;

	// A PV frame is PV whatever its slot says; its null-window moves are expected to cut.
	types.expected[1] = All;
	CHECK(types.type_of(1, /*is_pv_node=*/true) == Pv);
	types.expect_move_child(1, true, 0);
	CHECK(types.expected[2] == Cut);
	types.expect_move_child(1, true, 3);
	CHECK(types.expected[2] == Cut);

	// A cut node's first move is expected to fail low, its later moves to cut.
	types.expected[1] = Cut;
	types.expect_move_child(1, false, 0);
	CHECK(types.expected[2] == All);
	types.expect_move_child(1, false, 1);
	CHECK(types.expected[2] == Cut);

	// Every move of an all-node is expected to cut.
	types.expected[1] = All;
	types.expect_move_child(1, false, 0);
	CHECK(types.expected[2] == Cut);

	// Only expected-cut frames count a fail-low.
	types.record_fail_low(1, false, 4);
	types.record_fail_low(1, true, 4);
	CHECK(types.cut_fail_low == std::array<int64_t, 3>{});
	types.expected[1] = Cut;
	types.record_fail_low(1, false, 4);
	CHECK(types.cut_fail_low == std::array<int64_t, 3>{0, 1, 0});
}

// A verification search shares its parent's ply, so the guard must hand the parent its own type back.
TEST_CASE("SearchTelemetry - the verification guard marks its ply all-node and restores it", "[search][telemetry]")
{
	STATIC_REQUIRE(kSearchProfileCompiled);
	AIPerlexTestFixture fix(KIWIPETE_FEN);
	auto& expected = fix.thread_data().telemetry.nodetypes.expected;

	expected[3] = NodeTypeStats::Cut;
	{
		const VerificationNodeTypeGuard guard(fix.thread_data(), 3);
		CHECK(expected[3] == NodeTypeStats::All);
	}
	CHECK(expected[3] == NodeTypeStats::Cut);
}

// Every iteration after the first is aspirated at Threads=1; depth 1 has no seed score.
TEST_CASE("SearchTelemetry - aspiration counts one iteration per aspirated depth", "[search][telemetry]")
{
	AIPerlexTestFixture fix(KIWIPETE_FEN, 7);

	const SearchResult result = fix.get_move_at_threads(1, 7);
	REQUIRE(result.depth_completed == 7);
	const AspirationStats& stats = result.telemetry.aspiration;
	CHECK(stats.iterations == 6);
	CHECK(stats.full_windows <= stats.fail_lows + stats.fail_highs);
	CHECK(stats.fail_nodes <= result.nodes_searched + result.qnodes_searched);

	fix.set_aspiration(false);
	const SearchResult full = fix.get_move_at_threads(1, 7);
	CHECK(full.telemetry.aspiration.iterations == 0);
	CHECK(full.telemetry.aspiration.fail_nodes == 0);
}

// A 1 cp window with no retries fails on almost every iteration, and every fail falls straight to
// the full window, so each counter is exercised and they must agree.
TEST_CASE("SearchTelemetry - aspiration fails are counted with their nodes", "[search][telemetry]")
{
	AIPerlexTestFixture fix(KIWIPETE_FEN, 7);
	fix.set_aspiration_initial_delta(1);
	fix.set_aspiration_max_retries(0);

	const SearchResult result = fix.get_move_at_threads(1, 7);
	REQUIRE(result.depth_completed == 7);
	const AspirationStats& stats = result.telemetry.aspiration;
	CHECK(stats.iterations == 6);
	CHECK(stats.fail_lows + stats.fail_highs > 0);
	CHECK(stats.full_windows == stats.fail_lows + stats.fail_highs);
	CHECK(stats.fail_nodes > 0);
	CHECK(stats.fail_nodes < result.nodes_searched + result.qnodes_searched);
}

// A 1 cp window misses often enough that the growth per retry decides which windows are searched.
TEST_CASE("AIPerplex - the aspiration widen factor changes the retried windows", "[search]")
{
	const auto search_at = [](int factor) {
		AIPerlexTestFixture fix(KIWIPETE_FEN, 7);
		fix.set_aspiration_initial_delta(1);
		fix.set_aspiration_widen_factor(factor);
		const SearchResult result = fix.get_move_at_threads(1, 7);
		REQUIRE(result.depth_completed == 7);
		const AspirationStats& stats = result.telemetry.aspiration;
		REQUIRE(stats.fail_lows + stats.fail_highs > 0);
		return result.nodes_searched + result.qnodes_searched;
	};

	const auto doubled = search_at(2);
	CHECK(search_at(2) == doubled); // the search is deterministic, so a difference is the factor's
	CHECK(search_at(4) != doubled);
}

// Replacement charges a penalty per TT generation, so a per-depth advance would make earlier depths
// of the same search look stale and wrap the 8-bit age within a game.
TEST_CASE("AIPerplex - one Search() advances the TT age by exactly one generation", "[search][tt][smp]")
{
	AIPerlexTestFixture fix("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 64);

	SearchResult result;
	const auto advance_of = [&fix, &result](unsigned threads, const SearchLimits& limits) {
		fix.ai->SetThreads(threads);
		const uint8_t before = fix.tt_age();
		result = fix.ai->Search(fix.board_, limits);
		REQUIRE_FALSE(result.best_move.is_null());
		return static_cast<uint8_t>(fix.tt_age() - before);
	};

	CHECK(advance_of(1, SearchLimits::fixed_depth(6)) == 1);
	CHECK(advance_of(4, SearchLimits::fixed_depth(6)) == 1);
	// Stopped by the node poll partway through an iteration, after several completed depths.
	CHECK(advance_of(1, SearchLimits::fixed_nodes(20'000)) == 1);
	CHECK(result.nodes_searched + result.qnodes_searched >= 20'000);
	CHECK(result.depth_completed > 1);
}

TEST_CASE("AIPerplex - a completed result reports non-negative elapsed time", "[search]")
{
	// Catches GetMove() dropping the elapsed value from its completed SearchControl session.
	AIPerlexTestFixture fix;

	const SearchResult result = fix.get_move_at_threads(1, 1);

	CHECK(result.elapsed >= std::chrono::milliseconds::zero());
}

// ============================================================================
// Terminal results at the root
// ============================================================================
// The producer half of the contract GameLoopTests.cpp exercises from the consumer side: asked
// for a move in a position that has none, a real player returns a null move and names the
// outcome in game_state. That is the only channel left — the state-changed event is gone — so
// nothing else reports the end of a game, and scripted players cannot prove a real one supplies
// it.

TEST_CASE("AIPerplex - a mated root returns no move and names the winner", "[search]")
{
	// Black to move and mated: Ra8 covers the back rank, f7/g7/h7 block every escape.
	AIPerlexTestFixture fix("R5k1/5ppp/8/8/8/8/8/6K1 b - - 0 1");

	const SearchResult result = fix.get_move_at_threads(1, 3);

	CHECK(result.best_move.is_null());
	CHECK(result.game_state == GameStates::WHITE_WON);
}

TEST_CASE("AIPerplex - a stalemated root returns no move and DRAW_PAT", "[search]")
{
	// Black to move, not in check, and every king move is covered: Qf7 takes g8, g7 and h7,
	// with Kg6 covering the last two a second time.
	AIPerlexTestFixture fix("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1");
	REQUIRE(fix.count_legal_moves() == 0);

	const SearchResult result = fix.get_move_at_threads(1, 3);

	CHECK(result.best_move.is_null());
	CHECK(result.game_state == GameStates::DRAW_PAT);
}

TEST_CASE("AIPerplex - a position with a move reports STILL_PLAYING", "[search]")
{
	// The control for both cases above: without it, a GetMove() that reported a terminal state
	// unconditionally would pass them.
	AIPerlexTestFixture fix("4k3/8/8/8/8/8/1R6/4K3 w - - 5 60");

	const SearchResult result = fix.get_move_at_threads(1, 3);

	CHECK_FALSE(result.best_move.is_null());
	CHECK(result.game_state == GameStates::STILL_PLAYING);
}

// The root verdict carrier is reset per GetMove() call, and an aborted search never writes it.
// Both halves matter: any search that completes a root frame overwrites the carrier anyway, so an
// abort is the only way a previous call's terminal verdict reaches the caller -- and a terminal
// verdict makes handle_empty_move_emergency() return no move at all.

// What one complete iteration at `depth` costs the poll gate on `fen`, with SEE pruning off for
// the reason given at BUSY_FEN.
static int64_t poll_ticks_at_depth(const std::string& fen, int depth)
{
	AIPerlexTestFixture probe(fen, static_cast<unsigned>(depth));
	probe.set_see_pruning(false);
	probe.search_to_depth(depth);
	return probe.poll_ticks();
}

// Kiwipete: 48 root moves, and enough hanging material that quiescence keeps going under most of
// them. Chosen because its depth-1 iteration costs more than one poll interval -- the only shape of
// position where a node limit can abort before any root frame has adjudicated.
//
// The tests below pin see_pruning_enabled off, because with it on this iteration costs 1008 ticks
// and no legal position in the repository's corpora is dearer. The flag is irrelevant to what they
// assert -- they are about the verdict carrier, not about pruning -- so pinning it stops a search
// that gets cheaper from silently converting these into tests of something else.
static constexpr const char* BUSY_FEN = KIWIPETE_FEN;
static constexpr int64_t POLL_INTERVAL = 1024; // poll_search_limits(): (++nodes_since_check & 1023)

TEST_CASE("AIPerplex - init_search resets the root verdict before any node runs", "[search]")
{
	AIPerlexTestFixture fix("4k3/8/8/8/8/8/1R6/4K3 w - - 5 60");

	fix.set_root_game_state(GameStates::BLACK_WON);
	fix.call_init_search();

	CHECK(fix.root_game_state() == GameStates::STILL_PLAYING);
}

TEST_CASE("AIPerplex - a search aborted inside its first root frame drops the previous verdict", "[search]")
{
	// Black to move and mated: this call leaves WHITE_WON in the carrier.
	AIPerlexTestFixture fix("R5k1/5ppp/8/8/8/8/8/6K1 b - - 0 1", /*max_depth=*/8);
	REQUIRE(fix.get_move_at_threads(1, 3).game_state == GameStates::WHITE_WON);

	// Asserted, not assumed: if depth 1 ever gets cheap enough to finish inside one poll interval,
	// the abort below would land after a root frame adjudicated and this test would pass for the
	// wrong reason. It goes red here instead.
	REQUIRE(poll_ticks_at_depth(BUSY_FEN, 1) > POLL_INTERVAL);

	REQUIRE(fix.board_.SetupFromFEN(BUSY_FEN));
	fix.set_see_pruning(false);
	const SearchResult aborted = fix.result_with_nodes(1);

	CHECK(aborted.game_state == GameStates::STILL_PLAYING);
	// The behaviour that depends on it: handle_empty_move_emergency() refuses to supply a move
	// when the carrier names a finished game, so a stale WHITE_WON here costs the engine its move.
	CHECK_FALSE(aborted.best_move.is_null());
}

// ============================================================================
// Quiescence node accounting
// ============================================================================
// Both counters count legal move edges actually searched: nodes_searched in pvs(), qnodes_searched
// in quiescence(). These pin the split and the unit.

TEST_CASE("Search - quiescence nodes are counted separately from main-tree nodes", "[search][nodes]")
{
	AIPerlexTestFixture fix(KIWIPETE_FEN);

	const SearchResult result = fix.result_to_depth(6);
	REQUIRE_FALSE(result.best_move.is_null());

	// A zero on either side means a counter stopped being incremented — silent
	// in every other test.
	CHECK(fix.mainnodes() > 0);
	CHECK(fix.qnodes() > 0);

	// At Threads=1 there are no helper counts to add, so the result's fields are exactly
	// the main thread's, and the two are reported separately rather than pre-summed.
	CHECK(result.nodes_searched == fix.mainnodes());
	CHECK(result.qnodes_searched == fix.qnodes());
}

TEST_CASE("Search - node counters reset between searches", "[search][nodes]")
{
	AIPerlexTestFixture fix(KIWIPETE_FEN);

	REQUIRE_FALSE(fix.search_to_depth(5).is_null());
	const int64_t first_main = fix.mainnodes();
	const int64_t first_q = fix.qnodes();
	REQUIRE(first_main > 0);
	REQUIRE(first_q > 0);

	// A second search on the SAME fixture reuses a warm TT, so its count is not comparable
	// with the first. The sentinel makes the reset provable anyway: a counter that
	// accumulated instead of resetting can only report back at least this much.
	constexpr int64_t sentinel = 1'000'000'000;
	fix.poison_node_counters(sentinel);

	REQUIRE_FALSE(fix.search_to_depth(5).is_null());
	CHECK(fix.mainnodes() < sentinel);
	CHECK(fix.qnodes() < sentinel);
	CHECK(fix.mainnodes() > 0);

	// No qnodes lower bound here, deliberately. quiescence() may take a bound from a MAIN entry,
	// so against a warm table every quiescence call can be served at the probe and the second
	// search legitimately searches zero quiescence edges. The fresh fixture below still pins a
	// non-zero count, on a cold table where the work has to happen.

	// The exact-equality form of the same property, with the table taken out of it:
	// an independent fixture is a fresh AI and a fresh TT, so a correctly reset
	// counter must reproduce the first search's count exactly.
	AIPerlexTestFixture fresh(KIWIPETE_FEN);
	REQUIRE_FALSE(fresh.search_to_depth(5).is_null());
	CHECK(fresh.mainnodes() == first_main);
	CHECK(fresh.qnodes() == first_q);
}

// A depth-1 node's children are quiescence roots, which add no main node of their own, and a
// window no move can fail high against searches every move. So its main count is its edge count.
// Both cases assume nothing returns before the move loop at such a node; a depth-1 node-level
// pruning step would break that assumption, not the counter.
TEST_CASE("Search - a main node is a legal move, not a pseudo-legal one DoMove rejects", "[search][nodes]")
{
	// The e7 rook pins the e2 knight: six knight moves the generator emits and DoMove rejects,
	// four legal king moves. Verified against python-chess.
	AIPerlexTestFixture fix("7k/4r3/8/8/8/8/4N3/4K3 w - - 0 1");
	fix.set_frontier_futility(false);
	fix.arm_clock();
	REQUIRE(fix.count_legal_moves() == 4);

	constexpr int kHighAlpha = 5000;
	fix.search_node(/*depth=*/1, /*ply=*/1, kHighAlpha, kHighAlpha + 1, /*is_pv_node=*/false);

	REQUIRE(fix.frontier_skips() == 0);
	CHECK(fix.mainnodes() == 4);
}

TEST_CASE("Search - a move frontier futility skips is not a main node", "[search][nodes][futility]")
{
	// Two captures, four promotions, two quiet checks and 21 plain quiet moves; the guard skips
	// the 21 at this window.
	AIPerlexTestFixture fix("7k/1P6/8/3p4/8/2N5/8/3QK3 w - - 0 1");
	fix.set_frontier_futility(true);
	fix.arm_clock();

	constexpr int kHighAlpha = 5000;
	fix.search_node(/*depth=*/1, /*ply=*/1, kHighAlpha, kHighAlpha + 1, /*is_pv_node=*/false);

	REQUIRE(fix.frontier_skips() > 0);
	CHECK(fix.mainnodes() == fix.count_legal_moves() - fix.frontier_skips());
}

// ============================================================================
// go nodes — node-limit poll (SearchLimits::fixed_nodes)
// ============================================================================
// The poll in pvs()/quiescence() fires only every 1024 nodes on thread 0, so
// the search cannot stop exactly at the budget — these pin the observable
// contract instead: it stops within one poll interval, and it does so the
// same way every time.

TEST_CASE("Search - fixed_nodes stops within one poll interval past the budget", "[search][nodes][search_control]")
{
	// After 1.e4 e5 2.Nf3, black to move. max_depth=8 is chosen so that this test
	// fails rather than hangs if the poll ever stops firing: a full depth-8 search
	// here costs far more than the budget, so a broken limit overshoots the upper
	// bound below and goes red in about a second — while with a working limit the
	// search still stops on nodes, mid-iteration, well before depth 8.
	AIPerlexTestFixture fix("rnbqkbnr/pppp1ppp/8/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R b KQkq - 1 2", /*max_depth=*/8);

	constexpr int64_t node_budget = 20000;
	const Move move = fix.search_with_nodes(node_budget);
	REQUIRE_FALSE(move.is_null());

	const int64_t total_nodes = fix.mainnodes() + fix.qnodes();
	CHECK(total_nodes >= node_budget);
	CHECK(fix.search_is_aborted());
	// Loose on purpose: the limit is observed only at multiples of 1024, and during
	// the abort collapse the parent pvs()/quiescence() frames each add their own
	// nodes before unwinding. Do not tighten without re-deriving the bound.
	CHECK(total_nodes <= node_budget + 8192);
}

TEST_CASE("Search - fixed_nodes is deterministic across repeated searches", "[search][nodes]")
{
	// This is the property the abort-collapse strategy depends on: a fresh search
	// hitting the same node budget from the same position must behave identically
	// every time, not just land in a range.
	const std::string fen = "rnbqkbnr/pppp1ppp/8/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R b KQkq - 1 2";
	constexpr int64_t node_budget = 20000;

	AIPerlexTestFixture first(fen, /*max_depth=*/8);
	const Move first_move = first.search_with_nodes(node_budget);
	REQUIRE_FALSE(first_move.is_null());
	const int64_t first_total = first.mainnodes() + first.qnodes();

	AIPerlexTestFixture second(fen, /*max_depth=*/8);
	const Move second_move = second.search_with_nodes(node_budget);
	REQUIRE_FALSE(second_move.is_null());
	const int64_t second_total = second.mainnodes() + second.qnodes();

	CHECK(MoveFormatter::ToUCI(first_move) == MoveFormatter::ToUCI(second_move));
	CHECK(first_total == second_total);
}

TEST_CASE("Search - a pvs frame that aborts at entry leaves an empty pv row", "[search][pv]")
{
	// The one abort the unwind guard cannot cover, because it happens before the frame searches
	// anything: the entry exit returns a fabricated GameValues::Draw. A parent frame discards
	// that at its own guard, but the root's caller is search_with_aspiration(), which hands it to
	// iterative_deepening() as this iteration's score. Row 0 is what decides whether that score
	// is believed — a populated row (here, a completed aspiration retry's line) would make
	// metrics.current_move plausible and let the fabricated draw be accepted as a real result.
	// Clearing the row before the exit is what turns it into the INCOMPLETE rejection instead,
	// and it is the only thing that does: assess_iteration_quality() carries no
	// test against drawn scores, so this clear is load-bearing on its own.
	AIPerlexTestFixture fix;
	fix.seed_pv_row(0, AnyLegalMove());
	REQUIRE(fix.pv_length(0) == 1); // the earlier retry's line, still standing

	fix.ai->Stop(); // latch the abort flag, as UCI 'stop' or an expired clock would

	const int score = fix.search_node(/*depth=*/4, /*ply=*/0);

	REQUIRE(score == GameValues::Draw); // fabricated: nothing was searched
	REQUIRE(fix.pv_length(0) == 0);     // ... and nothing is published alongside it
	REQUIRE(fix.pv_move(0).is_null());
}

TEST_CASE("Search - TT stats are internally consistent", "[search][telemetry][tt]")
{
	// The test binary compiles the TT stats in, so a search here does the counting.
	REQUIRE(kTTStatsCompiled);
	AIPerlexTestFixture fix;
	const SearchResult result = fix.result_to_depth(6);
	REQUIRE_FALSE(result.best_move.is_null());
	const TTStats& tt = result.telemetry.tt;

	CHECK(tt.main_probes > 0);
	CHECK(tt.main_hits > 0);
	CHECK(tt.main_hits <= tt.main_probes);
	CHECK(tt.main_cutoffs <= tt.main_hits);
	CHECK(tt.qs_probes > 0);
	CHECK(tt.qs_hits <= tt.qs_probes);
	CHECK(tt.qs_cutoffs <= tt.qs_hits);
	CHECK(tt.stores_filled > 0);
	// Every search node probes before it can store, so stores cannot outnumber probes.
	CHECK(tt.stores() <= tt.main_probes + tt.qs_probes);

	// Per search, not per game: a depth-1 search on the same service reports only its own few probes.
	const SearchResult shallow = fix.result_to_depth(1);
	CHECK(shallow.telemetry.tt.main_probes > 0);
	CHECK(shallow.telemetry.tt.main_probes < tt.main_probes);
}
