// SearchProbCutTests.cpp — ProbCut: at a non-PV frame, a capture that clears beta + margin in
// quiescence and then at depth - 4 cuts the frame, storing LOWER at depth - 3 and returning beta.
//
// The eligibility tests move one guard at a time off a passing baseline. The node tests drive one pvs() frame
// with null move off, which would otherwise cut first, and an empty table, so ProbCut is the first thing the
// frame searches.

#include <catch2/catch_test_macros.hpp>
#include "SearchTestFixture.h"

namespace {
	// White's d2 rook takes the undefended d5 queen; it is the position's only capture. Verified against
	// python-chess: legal, not in check, 15 legal moves.
	constexpr const char* kHangingQueenFen = "4k3/8/8/3q4/8/8/3R4/4K3 w - - 0 1";
	constexpr const char* kCapture = "d2d5";
	constexpr const char* kKiwipeteFen = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";

	// IIR takes this no-hash non-PV frame to depth 5, ProbCut's floor, so the probe runs at depth 1 and a
	// cut stores at depth 2.
	constexpr int kFrameDepth = 6;
	constexpr int kSearchedDepth = kFrameDepth - 1;
	constexpr int kPly = 1;

	constexpr int kMargin = 200;
	constexpr int kMate = GameValues::Mate_Threshold;

	// The baseline call: depth 5, non-PV, not in check, no exclusion, beta 0.
	bool eligible(const AIPerlexTestFixture& fix, int depth = 5, int beta = 0, bool is_pv_node = false,
	              bool in_check = false, bool is_exclusion_frame = false)
	{
		return fix.probcut_eligible(depth, beta, is_pv_node, in_check, is_exclusion_frame);
	}

	TTEntry main_entry(int depth, int value, BoundType bound)
	{
		TTEntry entry;
		entry.value = static_cast<int16_t>(value);
		entry.depth = static_cast<int16_t>(depth);
		entry.phase = SearchPhase::MAIN;
		entry.bound = bound;
		return entry;
	}

	AIPerlexTestFixture cut_fixture()
	{
		AIPerlexTestFixture fix(kHangingQueenFen);
		fix.set_null_move_enabled(false);
		fix.set_probcut(true, kMargin);
		return fix;
	}

	// The classical evaluation scores K+R v K far above the bar; the network leaves it near +200, so there
	// the capture that wins the queen does not cut.
	AIPerlexTestFixture classical_cut_fixture()
	{
		AIPerlexTestFixture fix = cut_fixture();
		fix.use_classical_evaluation();
		return fix;
	}
} // namespace

TEST_CASE("ProbCut: each guard refuses a frame on its own", "[search][probcut]")
{
	AIPerlexTestFixture fix(kKiwipeteFen);
	fix.set_probcut(true);
	REQUIRE(eligible(fix));

	CHECK_FALSE(eligible(fix, 5, 0, /*is_pv_node=*/true));
	CHECK_FALSE(eligible(fix, 5, 0, false, /*in_check=*/true));
	CHECK_FALSE(eligible(fix, 5, 0, false, false, /*is_exclusion_frame=*/true));
	CHECK_FALSE(eligible(fix, /*depth=*/4));

	fix.set_probcut_min_depth(6);
	CHECK_FALSE(eligible(fix, 5));
	CHECK(eligible(fix, 6));
	fix.set_probcut_min_depth(5);

	fix.set_probcut(false);
	CHECK_FALSE(eligible(fix));
}

TEST_CASE("ProbCut: beta and both edges of the shifted window stay out of mate range", "[search][probcut]")
{
	AIPerlexTestFixture fix(kKiwipeteFen);

	fix.set_probcut(true, kMargin);
	CHECK_FALSE(eligible(fix, 5, kMate - 1));
	CHECK_FALSE(eligible(fix, 5, kMate - kMargin));
	CHECK(eligible(fix, 5, kMate - kMargin - 1));

	// At margin 0 the lowest finite beta puts probcut_beta - 1 at -Mate_Threshold.
	fix.set_probcut(true, 0);
	CHECK_FALSE(eligible(fix, 5, -kMate + 1));
	CHECK(eligible(fix, 5, -kMate + 2));

	// A mate-range beta the shifted window alone would admit.
	fix.set_probcut(true, 1000);
	CHECK_FALSE(eligible(fix, 5, -kMate));
	CHECK(eligible(fix, 5, -kMate + 1));
}

TEST_CASE("ProbCut: the TT skips a MAIN entry as deep as the store and below the bar", "[search][probcut]")
{
	constexpr int depth = 8;
	constexpr int probcut_beta = 250;

	for (const bool proven_only : {false, true}) {
		CAPTURE(proven_only);
		const auto skips = [proven_only](const std::optional<TTEntry>& entry) {
			return AIPerlexTestFixture::probcut_tt_skips(entry, depth, probcut_beta, proven_only);
		};

		CHECK_FALSE(skips(std::nullopt));
		CHECK(skips(main_entry(depth - 3, probcut_beta - 1, BoundType::UPPER)));
		CHECK(skips(main_entry(depth - 3, probcut_beta - 1, BoundType::EXACT)));
		CHECK(skips(main_entry(depth - 3, probcut_beta - 1, BoundType::LOWER)) == !proven_only);
		CHECK_FALSE(skips(main_entry(depth - 4, probcut_beta - 1, BoundType::UPPER)));
		CHECK_FALSE(skips(main_entry(depth - 3, probcut_beta, BoundType::UPPER)));

		TTEntry qsearch = main_entry(depth, probcut_beta - 1, BoundType::UPPER);
		qsearch.phase = SearchPhase::QUIESCENCE;
		CHECK_FALSE(skips(qsearch));
	}
}

TEST_CASE("ProbCut: a cut returns beta and stores LOWER at depth - 3 with the capture", "[search][probcut]")
{
	const AIPerlexTestFixture fix = classical_cut_fixture();
	fix.arm_clock();

	constexpr int beta = 1;
	CHECK(fix.search_node(kFrameDepth, kPly, beta - 1, beta, /*is_pv_node=*/false) == beta);
	CHECK(fix.probcut_stats().cutoffs == 1);
	CHECK(fix.probcut_stats().probes == 1);
	CHECK(fix.search_board_restored());

	const auto entry = fix.probe_tt(kPly);
	REQUIRE(entry.has_value());
	CHECK(entry->bound == BoundType::LOWER);
	CHECK(entry->depth == kSearchedDepth - 3);
	CHECK(entry->value >= beta + kMargin);
	CHECK(MoveFormatter::ToUCI(entry->best_move) == kCapture);
}

// The frame's own call of the TT skip: the entry is at the post-IIR depth - 3 (2) or one below, and valued
// between beta and probcut_beta, so passing beta or the pre-IIR depth would change the verdict.
TEST_CASE("ProbCut: the frame applies the TT skip at its own depth, bar and option", "[search][probcut]")
{
	constexpr int beta = 1;
	constexpr int16_t between = beta + kMargin / 2;

	SECTION("an UPPER or EXACT entry at depth - 3 skips the attempt")
	{
		for (const BoundType bound : {BoundType::UPPER, BoundType::EXACT}) {
			CAPTURE(bound);
			const AIPerlexTestFixture fix = classical_cut_fixture();
			fix.store_main_entry(between, kSearchedDepth - 3, kPly, bound);
			fix.arm_clock();
			fix.search_node(kFrameDepth, kPly, beta - 1, beta, false);
			CHECK(fix.probcut_stats().eligible == 1);
			CHECK(fix.probcut_stats().tt_skips == 1);
			CHECK(fix.probcut_stats().qsearches == 0);
		}
	}
	SECTION("an UPPER entry one shallower does not")
	{
		const AIPerlexTestFixture fix = classical_cut_fixture();
		fix.store_main_entry(between, kSearchedDepth - 4, kPly, BoundType::UPPER);
		fix.arm_clock();
		CHECK(fix.search_node(kFrameDepth, kPly, beta - 1, beta, false) == beta);
		CHECK(fix.probcut_stats().tt_skips == 0);
		CHECK(fix.probcut_stats().cutoffs == 1);
	}
	SECTION("a LOWER entry at depth - 3 does not")
	{
		const AIPerlexTestFixture fix = classical_cut_fixture();
		fix.store_main_entry(between, kSearchedDepth - 3, kPly, BoundType::LOWER);
		fix.arm_clock();
		CHECK(fix.search_node(kFrameDepth, kPly, beta - 1, beta, false) == beta);
		CHECK(fix.probcut_stats().eligible == 1);
		CHECK(fix.probcut_stats().tt_skips == 0);
		CHECK(fix.probcut_stats().cutoffs == 1);
	}
	SECTION("with ProbCutTtSkipProvenOnly off a LOWER entry at depth - 3 skips it too")
	{
		const AIPerlexTestFixture fix = classical_cut_fixture();
		fix.set_probcut_tt_skip_proven_only(false);
		fix.store_main_entry(between, kSearchedDepth - 3, kPly, BoundType::LOWER);
		fix.arm_clock();
		fix.search_node(kFrameDepth, kPly, beta - 1, beta, false);
		CHECK(fix.probcut_stats().eligible == 1);
		CHECK(fix.probcut_stats().tt_skips == 1);
		CHECK(fix.probcut_stats().qsearches == 0);
	}
}

// Rxd5 wins a queen, about 900 on SEE's scale; from an eval near -400 a bar of 1100 needs some 1500.
TEST_CASE("ProbCut: a capture SEE says cannot reach the bar gets no pre-test", "[search][probcut]")
{
	constexpr int beta = 900;
	const AIPerlexTestFixture fix = cut_fixture();
	fix.arm_clock();
	fix.search_node(kFrameDepth, kPly, beta - 1, beta, false);
	CHECK(fix.probcut_stats().eligible == 1);
	CHECK(fix.probcut_stats().tt_skips == 0);
	CHECK(fix.probcut_stats().qsearches == 0);
}

TEST_CASE("ProbCut: an aborted attempt keeps nothing", "[search][probcut]")
{
	// At this beta, probcut_beta is 0, so an aborted child's Draw would pass the bar without the guards.
	constexpr int beta = -kMargin;

	const AIPerlexTestFixture cuts = cut_fixture();
	cuts.arm_clock();
	REQUIRE(cuts.search_node(kFrameDepth, kPly, beta - 1, beta, false) == beta);
	REQUIRE(cuts.probcut_stats().cutoffs == 1);

	// Polls run in order: the frame's own, the quiescence pre-test's entry, then the probe's entry. Black
	// holds a bare king after the capture, so the pre-test searches no move and polls once.
	const auto aborted_at = [](int polls) {
		AIPerlexTestFixture fix = cut_fixture();
		fix.arm_abort_after_polls(polls);
		fix.search_node(kFrameDepth, kPly, beta - 1, beta, false);
		CHECK(fix.search_is_aborted());
		CHECK(fix.search_board_restored());
		CHECK(fix.probcut_stats().qsearches == 1);
		CHECK(fix.probcut_stats().cutoffs == 0);
		CHECK_FALSE(fix.probe_tt(kPly).has_value());
		return fix.probcut_stats().probes;
	};

	SECTION("inside the pre-test, which then launches no probe") { CHECK(aborted_at(2) == 0); }
	SECTION("inside the probe") { CHECK(aborted_at(3) == 1); }
}

TEST_CASE("ProbCut: off is silent", "[search][probcut]")
{
	AIPerlexTestFixture fix(kKiwipeteFen);
	fix.set_probcut(false);
	const SearchResult result = fix.result_to_depth(7);

	REQUIRE_FALSE(result.best_move.is_null());
	CHECK(fix.probcut_stats().eligible == 0);
	CHECK(result.telemetry.probcut.eligible == 0);
}

TEST_CASE("ProbCut: a search with it on cuts, and its counters are consistent", "[search][probcut][telemetry]")
{
	AIPerlexTestFixture fix(kKiwipeteFen, 9);
	fix.set_probcut(true);
	const SearchResult result = fix.result_to_depth(9);

	REQUIRE_FALSE(result.best_move.is_null());
	const ProbCutStats& stats = result.telemetry.probcut;
	CHECK(stats.eligible == fix.probcut_stats().eligible);
	REQUIRE(stats.cutoffs > 0);
	CHECK(stats.tt_skips + stats.tried <= stats.eligible);
	CHECK(stats.tried <= stats.qsearches);
	CHECK(stats.later == stats.qsearches - stats.tried);
	CHECK(stats.probes <= stats.qsearches);
	CHECK(stats.cutoffs <= stats.probes);
	CHECK(stats.cutoffs <= stats.tried);
	CHECK(stats.fail_nodes > 0);
}

TEST_CASE("ProbCut: an aborted search unwinds to the root board, deterministically", "[search][probcut][nodes]")
{
	constexpr int64_t node_budget = 200000;

	AIPerlexTestFixture first(kKiwipeteFen, /*max_depth=*/12);
	first.set_probcut(true);
	const Move first_move = first.search_with_nodes(node_budget);

	REQUIRE_FALSE(first_move.is_null());
	REQUIRE(first.spent_node_budget(node_budget));
	REQUIRE(first.probcut_stats().cutoffs > 0);
	CHECK(first.search_board_restored());

	AIPerlexTestFixture second(kKiwipeteFen, /*max_depth=*/12);
	second.set_probcut(true);
	const Move second_move = second.search_with_nodes(node_budget);

	CHECK(MoveFormatter::ToUCI(first_move) == MoveFormatter::ToUCI(second_move));
	CHECK(first.probcut_stats().cutoffs == second.probcut_stats().cutoffs);
	CHECK(first.mainnodes() + first.qnodes() == second.mainnodes() + second.qnodes());
}
