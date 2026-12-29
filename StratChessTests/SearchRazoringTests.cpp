// SearchRazoringTests.cpp — razoring.
//
// The eligibility tests move one guard at a time off a baseline known to pass, so removing any single
// guard from razoring_eligible() fails exactly one of them. The node tests then drive a whole pvs() frame:
// a firing razor returns alpha, searches no child and stores no main-search entry, and the passer guard
// keeps the quiet push quiescence cannot see. The last group turns RazoringChecks on: a safe check that beats
// alpha, quiet or a capture quiescence delta-prunes, reopens the frame, and nothing else does.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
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

TEST_CASE("Razoring: the shipped configuration razors the baseline node", "[search][razoring]")
{
	AIPerlexTestFixture fix(kBaselineFen);

	CHECK(eligible(fix));
}

TEST_CASE("Razoring: the flag off never razors", "[search][razoring]")
{
	AIPerlexTestFixture fix(kBaselineFen);
	fix.set_razoring(false);

	CHECK_FALSE(eligible(fix));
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

TEST_CASE("Razoring: the depth band is 1 to 3", "[search][razoring]")
{
	AIPerlexTestFixture fix(kBaselineFen);
	fix.set_razoring(true);

	CHECK(eligible(fix, /*depth=*/1));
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

// ============================================================================
// RazoringChecks
// ============================================================================

namespace {
	// White, a rook against queen and three pawns, mates with the quiet Ra8.
	constexpr const char* kMateFen = "6k1/5ppp/8/7q/8/8/8/R5K1 w - - 0 1";
	// The same, but Black's bishop guards a8, so the only quiet check loses the rook.
	constexpr const char* kGuardedFen = "6k1/1b3ppp/8/7q/8/8/8/R5K1 w - - 0 1";
	// White, a queen against two rooks, bishop, knight and pawn, has perpetual check from e8 and h5.
	constexpr const char* kPerpetualFen = "6k1/6p1/8/7Q/8/8/rrb5/n6K w - - 0 1";
	// The position its Qe8+ reaches.
	constexpr const char* kPerpetualCheckFen = "4Q1k1/6p1/8/8/8/8/rrb5/n6K b - - 0 1";
	constexpr int kCheckAlpha = -100;

	struct CheckFixture : AIPerlexTestFixture {
		CheckFixture(const char* fen, bool checks) : AIPerlexTestFixture(fen)
		{
			set_razoring(true);
			set_razoring_checks(checks);
			arm_clock();
		}
		int search(int depth) const { return search_node(depth, /*ply=*/1, kCheckAlpha, kCheckAlpha + 1, false); }
	};
} // namespace

TEST_CASE("RazoringChecks: a safe quiet check that beats alpha reopens the frame", "[search][razoring]")
{
	const int depth = GENERATE(1, 2, 3);
	CAPTURE(depth);

	const CheckFixture off(kMateFen, false);
	CHECK(off.search(depth) == kCheckAlpha);
	CHECK(off.razor_cuts(depth) == 1);

	const CheckFixture on(kMateFen, true);
	CHECK(on.search(depth) > kCheckAlpha);
	CHECK(on.razor_cuts(depth) == 0);
	CHECK(on.search_board_restored());
	// The reopened frame is an ordinary one, stores included.
	const auto entry = on.probe_tt(/*ply=*/1);
	REQUIRE(entry);
	CHECK(entry->phase == SearchPhase::MAIN);
}

TEST_CASE("RazoringChecks: a check that loses material is not searched, and the frame is cut", "[search][razoring]")
{
	const CheckFixture off(kGuardedFen, false);
	REQUIRE(off.search(1) == kCheckAlpha);

	const CheckFixture on(kGuardedFen, true);
	CHECK(on.search(1) == kCheckAlpha);
	CHECK(on.qnodes() == off.qnodes());
	CHECK(on.razor_cuts(1) == 1);
	const auto entry = on.probe_tt(/*ply=*/1);
	CHECK((!entry || entry->phase != SearchPhase::MAIN));
}

TEST_CASE("RazoringChecks: a check that repeats the position reopens the frame as a draw", "[search][razoring]")
{
	// Reaches kPerpetualFen from kPerpetualCheckFen, so that Qe8+ there repeats the first position.
	const auto search_with_history = [](bool checks) {
		const CheckFixture fix(kPerpetualCheckFen, checks);
		return fix.search_node_after({"g8h7", "e8h5", "h7g8"}, /*depth=*/1, kCheckAlpha, kCheckAlpha + 1, false);
	};
	CHECK(search_with_history(false) == kCheckAlpha);
	CHECK(search_with_history(true) > kCheckAlpha);
	// Without the history the check wins nothing, and the frame is cut.
	CHECK(CheckFixture(kPerpetualFen, true).search(1) == kCheckAlpha);
}

namespace {
	// WAC-004 after Qxh7+ Kxh7. White is far behind and mates with hxg6; its other checks lose material.
	constexpr const char* kCaptureMateFen = "r1bq2r1/pp3pbk/2p1p1p1/7P/3P4/2PB1N2/PP3PPR/2KR4 w - - 0 2";
	// White's only check, Bxh7+, gives a bishop for a pawn.
	constexpr const char* kLosingCaptureFen = "q5k1/5ppp/8/8/8/3B4/5PPP/6K1 w - - 0 1";
	// White's only check, Rxe8+, trades rooks and leaves White as far behind as before.
	constexpr const char* kRookTradeFen = "3qr1k1/5ppp/8/8/8/8/PP3PPP/4R1K1 w - - 0 1";

	// Quiescence's delta bound for a capture of this piece type at a stand-pat.
	int capture_bound(const CheckFixture& fix, int stand_pat, ePiece captured)
	{
		return stand_pat + PieceHelper::Value(captured) + fix.delta_pruning_margin();
	}
} // namespace

TEST_CASE("RazoringChecks: a delta-pruned capture that mates reopens the frame", "[search][razoring]")
{
	const int depth = GENERATE(1, 2, 3);
	CAPTURE(depth);

	const CheckFixture off(kCaptureMateFen, false);
	REQUIRE(capture_bound(off, off.evaluate(), ePiece::BLACK_PAWN) < kCheckAlpha);
	CHECK(off.search(depth) == kCheckAlpha);
	CHECK(off.razor_cuts(depth) == 1);

	const CheckFixture on(kCaptureMateFen, true);
	CHECK(on.search(depth) > kCheckAlpha);
	CHECK(on.razor_cuts(depth) == 0);
	CHECK(on.search_board_restored());
}

TEST_CASE("RazoringChecks: the mating capture is found when the verification cuts on a stored bound",
          "[search][razoring][tt]")
{
	const CheckFixture fix(kCaptureMateFen, false);
	REQUIRE(fix.search(1) == kCheckAlpha);
	const auto entry = fix.probe_tt(/*ply=*/1);
	REQUIRE(entry);
	REQUIRE(entry->phase == SearchPhase::QUIESCENCE);
	REQUIRE(entry->bound == BoundType::UPPER);
	REQUIRE(entry->value <= kCheckAlpha);

	fix.set_razoring_checks(true);
	CHECK(fix.search(1) > kCheckAlpha);
}

TEST_CASE("RazoringChecks: a delta-pruned checking capture that loses material is not searched", "[search][razoring]")
{
	const CheckFixture off(kLosingCaptureFen, false);
	REQUIRE(capture_bound(off, off.evaluate(), ePiece::BLACK_PAWN) < kCheckAlpha);
	REQUIRE(off.search(1) == kCheckAlpha);

	const CheckFixture on(kLosingCaptureFen, true);
	CHECK(on.search(1) == kCheckAlpha);
	CHECK(on.qnodes() == off.qnodes());
	CHECK(on.razor_cuts(1) == 1);
}

TEST_CASE("RazoringChecks: a checking capture the verification searched is not searched again", "[search][razoring]")
{
	const CheckFixture off(kRookTradeFen, false);
	REQUIRE(capture_bound(off, off.evaluate(), ePiece::BLACK_ROOK) >= kCheckAlpha);
	REQUIRE(off.search(1) == kCheckAlpha);
	REQUIRE(off.razor_cuts(1) == 1);

	const CheckFixture on(kRookTradeFen, true);
	CHECK(on.search(1) == kCheckAlpha);
	CHECK(on.qnodes() == off.qnodes());
}

TEST_CASE("RazoringChecks: the delta test reads quiescence's stand-pat, not the corrected eval", "[search][razoring]")
{
	const auto qnodes = [](bool checks) {
		const CheckFixture fix(kRookTradeFen, checks);
		fix.set_correction_history(true);
		fix.set_correction_history_qsearch(false);
		fix.saturate_correction(-1);
		// The verification searches Rxe8+ at the raw eval; at the corrected one it would have been pruned.
		REQUIRE(capture_bound(fix, fix.evaluate(), ePiece::BLACK_ROOK) >= kCheckAlpha);
		REQUIRE(capture_bound(fix, fix.evaluate() + fix.correction(), ePiece::BLACK_ROOK) < kCheckAlpha);
		REQUIRE(fix.search(1) == kCheckAlpha);
		REQUIRE(fix.razor_cuts(1) == 1);
		return fix.qnodes();
	};
	CHECK(qnodes(true) == qnodes(false));
}

TEST_CASE("RazoringChecks: an abort inside the capture's search keeps nothing", "[search][razoring]")
{
	const CheckFixture fix(kCaptureMateFen, true);
	// The frame and its verification are the first two polls; the third, in hxg6's child, stops.
	fix.arm_abort_after_polls(3);

	CHECK(fix.search(1) == -GameValues::Search_Init);
	CHECK(fix.search_board_restored());
	CHECK(fix.razor_cuts(1) == 0);
	const auto entry = fix.probe_tt(/*ply=*/1);
	CHECK((!entry || entry->phase != SearchPhase::MAIN));
}

TEST_CASE("RazoringChecks: an abort inside the check search keeps nothing", "[search][razoring]")
{
	const CheckFixture fix(kMateFen, true);
	// The frame and its verification are the first two polls; the third, in the check's child, stops.
	fix.arm_abort_after_polls(3);

	CHECK(fix.search(1) == -GameValues::Search_Init);
	CHECK(fix.search_board_restored());
	CHECK(fix.razor_cuts(1) == 0);
	const auto entry = fix.probe_tt(/*ply=*/1);
	CHECK((!entry || entry->phase != SearchPhase::MAIN));
}
