// SearchNullMoveReductionTests.cpp -- null-move pruning's depth-dependent reduction.
//
// null_move_reduction() is pure, so its bound and kill switch are asserted on it directly; one whole
// search pins that pvs() reads the option.

#include <catch2/catch_test_macros.hpp>
#include "SearchTestFixture.h"

TEST_CASE("Null-move reduction: divisor 0 leaves R at the base", "[search][nullmove]")
{
	for (int depth = 0; depth < MAX_PLY; ++depth)
		for (const int base : {1, 3, MAX_PLY})
			REQUIRE(null_move_reduction(depth, base, 0) == base);
}

TEST_CASE("Null-move reduction: R stays within the cap of the base and never shrinks with depth", "[search][nullmove]")
{
	for (int divisor = 1; divisor <= MAX_PLY; ++divisor) {
		int previous = null_move_reduction(0, 3, divisor);
		for (int depth = 0; depth < MAX_PLY; ++depth) {
			const int r = null_move_reduction(depth, 3, divisor);
			REQUIRE(r >= previous);
			REQUIRE(r <= 3 + kNullMoveDepthReductionMax);
			previous = r;
		}
		REQUIRE(null_move_reduction(0, 3, divisor) == 3);
	}
	// The largest base takes the whole term without overflow.
	CHECK(null_move_reduction(MAX_PLY - 1, MAX_PLY, 1) == MAX_PLY + kNullMoveDepthReductionMax);
}

TEST_CASE("Null-move reduction: R is base plus depth / divisor, capped", "[search][nullmove]")
{
	// Restated without std::min, so a wrong breakpoint in the helper cannot also be in the oracle.
	for (int divisor = 1; divisor <= MAX_PLY; ++divisor)
		for (int depth = 0; depth < MAX_PLY; ++depth) {
			const int term = depth / divisor;
			const int expected = 3 + (term > kNullMoveDepthReductionMax ? kNullMoveDepthReductionMax : term);
			REQUIRE(null_move_reduction(depth, 3, divisor) == expected);
		}
}

TEST_CASE("Null-move reduction: R by depth at divisors 4 and 6", "[search][nullmove]")
{
	struct Row {
		int depth;
		int r4;
		int r6;
	};
	for (const auto [depth, r4, r6] :
	     {Row{3, 3, 3}, Row{4, 4, 3}, Row{5, 4, 3}, Row{6, 4, 4}, Row{7, 4, 4}, Row{8, 5, 4}, Row{11, 5, 4},
	      Row{12, 6, 5}, Row{17, 6, 5}, Row{18, 6, 6}, Row{40, 6, 6}}) {
		INFO("depth " << depth);
		CHECK(null_move_reduction(depth, 3, 4) == r4);
		CHECK(null_move_reduction(depth, 3, 6) == r6);
	}
	// Depth 5 is the one depth whose child moves from the main search to quiescence.
	CHECK(5 - 1 - null_move_reduction(5, 3, 0) == 1);
	CHECK(5 - 1 - null_move_reduction(5, 3, 4) == 0);
}

TEST_CASE("Null-move reduction: pvs() reads the divisor option", "[search][nullmove][nodes]")
{
	constexpr const char* kFen = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";
	const auto nodes_at = [](int divisor) {
		AIPerlexTestFixture fix(kFen);
		fix.set_null_move_depth_divisor(divisor);
		const SearchResult result = fix.result_to_depth(7);
		REQUIRE_FALSE(result.best_move.is_null());
		return fix.mainnodes() + fix.qnodes();
	};
	CHECK(nodes_at(0) != nodes_at(1));
}
