// SearchMateDistanceTests.cpp — mate-distance pruning.
//
// The edge tests drive one pvs() frame at a chosen ply with a window one point either side of the cut. The
// transposition tests let a parent store a bound built on cut frames and read it at other plies, against a
// mate distance known in advance. The last test is the purpose: a search that found a mate ends sooner.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "SearchTestFixture.h"

namespace {
	constexpr int kMate = GameValues::Mate;

	constexpr const char* kKiwipeteFen = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";

	// White mates in 2 with Qh6 and Qg7, so White scores Mate - 3 from here.
	constexpr const char* kMateInTwoFen = "5rk1/5p2/pn3Pp1/q1p1p1Q1/P3P3/2P4P/2P3P1/3R3K w - - 0 40";
	// The same after Qh6: Black is mated in two plies and scores -Mate + 2.
	constexpr const char* kMatedInTwoPliesFen = "5rk1/5p2/pn3PpQ/q1p1p3/P3P3/2P4P/2P3P1/3R3K b - - 1 40";

	struct Frame {
		int value;
		bool searched; // a child was searched
		bool stored;
	};

	Frame null_window_frame(const AIPerlexTestFixture& fix, int ply, int alpha)
	{
		fix.arm_clock();
		const int64_t before = fix.mainnodes() + fix.qnodes();
		const int value = fix.search_node(/*depth=*/2, ply, alpha, alpha + 1, /*is_pv_node=*/false);
		return {value, fix.mainnodes() + fix.qnodes() > before, fix.probe_tt(ply).has_value()};
	}
} // namespace

TEST_CASE("Mate distance: an alpha no mate from here can beat is returned unsearched", "[search][mate_distance]")
{
	const int ply = GENERATE(1, 2, 11, 200);
	CAPTURE(ply);
	const int mate_with_this_move = kMate - ply - 1;

	AIPerlexTestFixture fix(kKiwipeteFen);
	fix.set_mate_distance_pruning(true);
	const Frame cut = null_window_frame(fix, ply, mate_with_this_move);
	CHECK(cut.value == mate_with_this_move);
	CHECK_FALSE(cut.searched);
	CHECK_FALSE(cut.stored);

	CHECK(null_window_frame(fix, ply, mate_with_this_move - 1).searched);
}

TEST_CASE("Mate distance: a beta that being mated here already reaches is cut", "[search][mate_distance]")
{
	const int ply = GENERATE(1, 2, 11, 200);
	CAPTURE(ply);
	const int mated_here = -kMate + ply;

	AIPerlexTestFixture fix(kKiwipeteFen);
	fix.set_mate_distance_pruning(true);
	const Frame cut = null_window_frame(fix, ply, mated_here - 1);
	CHECK(cut.value == mated_here);
	CHECK_FALSE(cut.searched);
	CHECK_FALSE(cut.stored);

	CHECK(null_window_frame(fix, ply, mated_here).searched);
}

TEST_CASE("Mate distance: the root and the flag off are never cut", "[search][mate_distance]")
{
	AIPerlexTestFixture root(kKiwipeteFen);
	root.set_mate_distance_pruning(true);
	CHECK(null_window_frame(root, /*ply=*/0, kMate - 1).searched);

	AIPerlexTestFixture off(kKiwipeteFen);
	off.set_mate_distance_pruning(false);
	CHECK(null_window_frame(off, /*ply=*/1, kMate - 2).searched);
}

TEST_CASE("Mate distance: a drawn node scores the draw, not the window edge", "[search][mate_distance]")
{
	AIPerlexTestFixture fix("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 100 80");
	fix.set_mate_distance_pruning(true);
	CHECK(null_window_frame(fix, /*ply=*/3, kMate - 4).value == GameValues::Draw);
}

TEST_CASE("Mate distance: a stored upper bound holds at every ply it is read at", "[search][tt][mate_distance]")
{
	AIPerlexTestFixture fix(kMateInTwoFen);
	fix.set_mate_distance_pruning(true);
	fix.arm_clock();

	// "Faster than mate in 2?" at ply 5: no. Depth 8, because at 7 and below the stored value does not depend on
	// what the cut frames return.
	constexpr int kPly = 5;
	constexpr int kAlpha = kMate - 3 - kPly;
	REQUIRE(fix.search_node(/*depth=*/8, kPly, kAlpha, kAlpha + 1, /*is_pv_node=*/false) <= kAlpha);

	const int read_ply = GENERATE(0, 2, 5, 9, 60);
	CAPTURE(read_ply);
	const auto entry = fix.probe_tt(read_ply);
	REQUIRE(entry.has_value());
	CHECK(entry->bound == BoundType::UPPER);
	CHECK(entry->value >= kMate - 3 - read_ply);
}

TEST_CASE("Mate distance: a stored lower bound holds at every ply it is read at", "[search][tt][mate_distance]")
{
	AIPerlexTestFixture fix(kMatedInTwoPliesFen);
	fix.set_mate_distance_pruning(true);
	fix.arm_clock();

	// "Mated no sooner than in two plies?" at ply 5: yes, by the first legal move.
	constexpr int kPly = 5;
	constexpr int kBeta = -kMate + kPly + 2;
	REQUIRE(fix.search_node(/*depth=*/4, kPly, kBeta - 1, kBeta, /*is_pv_node=*/false) >= kBeta);

	const int read_ply = GENERATE(0, 2, 5, 9, 60);
	CAPTURE(read_ply);
	const auto entry = fix.probe_tt(read_ply);
	REQUIRE(entry.has_value());
	CHECK(entry->bound == BoundType::LOWER);
	CHECK(entry->value <= -kMate + 2 + read_ply);
}

TEST_CASE("Mate distance: the depth that finds a mate ends in under half the nodes", "[search][mate_distance]")
{
	const auto nodes_to_mate = [](bool enabled) {
		AIPerlexTestFixture fix(kMateInTwoFen);
		fix.set_mate_distance_pruning(enabled);
		const SearchResult result = fix.result_to_depth(8);
		CHECK(result.best_score == kMate - 3);
		CHECK(MoveFormatter::ToUCI(result.best_move) == "g5h6");
		return fix.mainnodes() + fix.qnodes();
	};
	const int64_t with = nodes_to_mate(true);
	const int64_t without = nodes_to_mate(false);
	CAPTURE(with, without);
	CHECK(with * 2 < without);
}
