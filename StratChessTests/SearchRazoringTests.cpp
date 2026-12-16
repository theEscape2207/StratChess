// SearchRazoringTests.cpp — razoring (#1014).
//
// The eligibility tests move one guard at a time off a baseline known to pass, so removing any single
// guard from razoring_eligible() fails exactly one of them. The node tests then drive a whole pvs() frame:
// a firing razor returns alpha, searches no child and stores no main-search entry, and the passer guard
// keeps the quiet push quiescence cannot see.

#include <catch2/catch_test_macros.hpp>
#include "SearchTestFixture.h"

namespace {
	// Quiet middlegame, White to move, no White pawn on the 6th rank. Black's h3 pawn is on Black's
	// relative 6th, which the Black-to-move variant uses.
	constexpr const char* kBaselineFen = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";
	constexpr const char* kBaselineBlackFen = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R b KQkq - 0 1";

	// The baseline call: depth 2, non-PV, not in check, no exclusion, a null window far from mate.
	bool eligible(const AIPerlexTestFixture& fix, int depth = 2, int alpha = 0, int beta = 1, bool is_pv_node = false,
	              bool in_check = false, bool is_exclusion_frame = false)
	{
		return fix.razoring_eligible(depth, alpha, beta, is_pv_node, in_check, is_exclusion_frame);
	}
} // namespace

// ============================================================================
// Eligibility
// ============================================================================

TEST_CASE("Razoring: the shipped configuration never razors", "[search][razoring]")
{
	AIPerlexTestFixture fix(kBaselineFen);

	CHECK_FALSE(eligible(fix));
}

TEST_CASE("Razoring: baseline node is eligible", "[search][razoring]")
{
	AIPerlexTestFixture fix(kBaselineFen);
	fix.set_razoring(true);

	CHECK(eligible(fix));
}

TEST_CASE("Razoring: PV nodes, nodes in check and exclusion frames are never razored", "[search][razoring]")
{
	AIPerlexTestFixture fix(kBaselineFen);
	fix.set_razoring(true);

	CHECK_FALSE(eligible(fix, 2, 0, 1, /*is_pv_node=*/true));
	CHECK_FALSE(eligible(fix, 2, 0, 1, false, /*in_check=*/true));
	// Quiescence carries no exclusion state, so the verification would search the excluded move.
	CHECK_FALSE(eligible(fix, 2, 0, 1, false, false, /*is_exclusion_frame=*/true));
}

TEST_CASE("Razoring: only a null window is razored", "[search][razoring]")
{
	AIPerlexTestFixture fix(kBaselineFen);
	fix.set_razoring(true);

	// The fail-hard alpha claims no score lies strictly inside the window.
	CHECK_FALSE(eligible(fix, 2, /*alpha=*/0, /*beta=*/2));
}

TEST_CASE("Razoring: a mate-range alpha is never razored", "[search][razoring]")
{
	AIPerlexTestFixture fix(kBaselineFen);
	fix.set_razoring(true);

	constexpr int kMate = GameValues::Mate_Threshold;
	CHECK_FALSE(eligible(fix, 2, kMate, kMate + 1));
	CHECK_FALSE(eligible(fix, 2, -kMate, -kMate + 1));
	CHECK(eligible(fix, 2, kMate - 1, kMate));
}

TEST_CASE("Razoring: the depth band is a closed interval", "[search][razoring]")
{
	AIPerlexTestFixture fix(kBaselineFen);
	fix.set_razoring(true, SearchTuning{}.razoring_margin, /*min_depth=*/2, /*max_depth=*/3);

	CHECK_FALSE(eligible(fix, /*depth=*/1));
	CHECK(eligible(fix, /*depth=*/2));
	CHECK(eligible(fix, /*depth=*/3));
	CHECK_FALSE(eligible(fix, /*depth=*/4));
}

TEST_CASE("Razoring: a pawn on the relative 6th rank blocks depth 2 and up, not depth 1", "[search][razoring]")
{
	// Black to move with its h3 pawn one push from the 7th rank it promotes from.
	AIPerlexTestFixture fix(kBaselineBlackFen);
	fix.set_razoring(true);

	CHECK(eligible(fix, /*depth=*/1));
	CHECK_FALSE(eligible(fix, /*depth=*/2));
	CHECK_FALSE(eligible(fix, /*depth=*/3));
}

// ============================================================================
// The razor itself
// ============================================================================

TEST_CASE("Razoring: a firing razor returns alpha, searches no child and stores no main entry", "[search][razoring]")
{
	// Black, a bare king against queen and bishop: far below any small alpha, and quiescence agrees.
	AIPerlexTestFixture fix("4k3/8/8/8/8/8/8/3QKB2 b - - 0 1");
	fix.set_razoring(true);
	fix.arm_clock();

	constexpr int kAlpha = 0;
	REQUIRE(fix.static_eval() + SearchTuning{}.razoring_margin * 2 < kAlpha);

	const int64_t before = fix.mainnodes();
	CHECK(fix.search_node(/*depth=*/2, /*ply=*/1, kAlpha, kAlpha + 1, /*is_pv_node=*/false) == kAlpha);
	CHECK(fix.mainnodes() == before);
	// Only the verification's own quiescence entry may sit at this key.
	const auto entry = fix.probe_tt(/*ply=*/1);
	CHECK((!entry || entry->phase != SearchPhase::MAIN));
}

TEST_CASE("Razoring: the same node is searched normally with the flag off", "[search][razoring]")
{
	AIPerlexTestFixture fix("4k3/8/8/8/8/8/8/3QKB2 b - - 0 1");
	fix.set_razoring(false);
	fix.arm_clock();

	const int64_t before = fix.mainnodes();
	fix.search_node(/*depth=*/2, /*ply=*/1, /*alpha=*/0, /*beta=*/1, /*is_pv_node=*/false);

	CHECK(fix.mainnodes() > before);
}

TEST_CASE("Razoring: the passer guard keeps a quiet push to the 7th that wins", "[search][razoring]")
{
	// White, two knights down, wins with b7 and b8=Q: the push is quiet, so the node's quiescence never
	// sees it. Reverse futility and null move are off so the full search reaches the promotion.
	constexpr const char* kPasserFen = "7k/8/1P6/8/8/8/7n/K6n w - - 0 1";
	constexpr int kDepth = 3;
	constexpr int kMargin = 50;
	constexpr int kAlpha = -150;

	const auto search = [&](bool razoring) {
		AIPerlexTestFixture fix(kPasserFen);
		fix.set_razoring(razoring, kMargin);
		fix.set_reverse_futility(false);
		fix.set_null_move_enabled(false);
		fix.arm_clock();
		REQUIRE(fix.static_eval() + kMargin * kDepth < kAlpha);
		return fix.search_node(kDepth, /*ply=*/1, kAlpha, kAlpha + 1, /*is_pv_node=*/false);
	};

	const int off = search(false);
	REQUIRE(off > kAlpha);
	CHECK(search(true) == off);
}
