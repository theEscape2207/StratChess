// SearchHistoryPruningTests.cpp — history pruning: a shallow non-PV quiet whose ordering score is
// below -HistoryPruningThreshold is skipped, at depths 1..HistoryPruningMaxDepth.
//
// The eligibility tests move one node-level guard at a time off a passing baseline. The node tests seed
// butterfly maluses, hold the engine's skip count against the fixture's independent tally, and first
// require that the position puts a negative-scored move behind the exemption under test. Every other
// pruner that could take the same moves is off, so the counts are history pruning's alone. Every case sets
// the band it asserts about.

#include <catch2/catch_test_macros.hpp>
#include "SearchTestFixture.h"

namespace {
	// Quiet middlegame position with castling rights, for the guards that never look at the board.
	constexpr const char* kBaselineFen = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";

	// 29 legal moves: captures and promotions sort first; Qd4 and Qh5 are quiet checks. White keeps a queen
	// and a knight, so the node is zugzwang-safe. Verified against python-chess.
	constexpr const char* kMixedFen = "7k/1P6/8/3p4/8/2N5/8/3QK3 w - - 0 1";

	// 18 legal moves, all quiet; Ra8 is the one check. Verified against python-chess.
	constexpr const char* kQuietOnlyFen = "7k/8/8/8/8/8/8/R3K1N1 w - - 0 1";

	// White has one non-pawn piece, so the node is not zugzwang-safe; 14 quiet legal moves.
	constexpr const char* kOnePieceFen = "4k3/8/8/8/8/8/PPP5/R3K3 w - - 0 1";

	// White in check from the e8 rook with 15 legal evasions. Verified against python-chess.
	constexpr const char* kInCheckFen = "1k2r3/8/7R/2NN2B1/Q7/8/1B5R/4K3 w - - 0 1";

	// White a knight, a bishop and a pawn up, one half-move from the fifty-move limit: every piece move
	// draws on the spot, and only the two pawn pushes do not. Verified against python-chess.
	constexpr const char* kFiftyMoveEdgeFen = "k7/8/8/8/3N4/8/P6B/4K3 w - - 99 1";

	// White a queen and a rook for a knight and a bishop down, one half-move from the fifty-move limit: the
	// four pawn moves fail low and every piece move draws. Verified against python-chess.
	constexpr const char* kDownThenDrawFen = "qr5k/8/8/8/8/8/PP6/4KNB1 w - - 99 1";
	constexpr std::array<const char*, 4> kDownThenDrawPawnMoves = {"a2a3", "a2a4", "b2b3", "b2b4"};
	constexpr std::array<const char*, 15> kDownThenDrawPieceMoves = {"g1a7", "g1b6", "g1c5", "g1d4", "g1e3",
	                                                                 "g1h2", "g1f2", "f1g3", "f1e3", "f1h2",
	                                                                 "f1d2", "e1f2", "e1e2", "e1d2", "e1d1"};

	// Far above anything these positions reach and outside the mate range: no searched move fails
	// high, so every legal move is visited.
	constexpr int kHighAlpha = 5000;

	using Tally = AIPerlexTestFixture::HistoryPruneTally;

	// The baseline call: depth 1 in a band of 2, non-PV, not in check, no exclusion, zugzwang-safe, far
	// from mate. Every eligibility case changes exactly one of these.
	bool eligible(const AIPerlexTestFixture& fix, int depth = 1, int alpha = 0, int beta = 1, bool is_pv_node = false,
	              bool in_check = false, bool is_exclusion_frame = false, bool zugzwang_safe = true)
	{
		return fix.history_pruning_eligible(depth, alpha, beta, is_pv_node, in_check, is_exclusion_frame,
		                                    zugzwang_safe);
	}

	// Every other pruner that could skip a quiet at depth 1 or 2 is off, and reverse futility could return
	// before the loop. Band 1 keeps a depth-1 node's skips its own: its children are quiescence.
	AIPerlexTestFixture isolated_fixture(const char* fen, int max_depth = 1, int threshold = 0)
	{
		AIPerlexTestFixture fix(fen);
		fix.set_history_pruning(max_depth, threshold);
		fix.set_frontier_futility(false);
		fix.set_late_move_pruning(false);
		fix.set_quiet_see_pruning(false);
		fix.set_capture_see_pruning(false);
		fix.set_reverse_futility(false);
		fix.arm_clock();
		return fix;
	}

	int search_depth1(const AIPerlexTestFixture& fix, int alpha)
	{
		return fix.search_node(/*depth=*/1, /*ply=*/1, alpha, alpha + 1, /*is_pv_node=*/false);
	}

	// Gives each listed move the same malus.
	template <class Moves> void penalize_all(const AIPerlexTestFixture& fix, const Moves& moves, int depth)
	{
		for (const char* uci : moves)
			fix.penalize_history_uci(uci, depth);
	}
} // namespace

// ============================================================================
// Eligibility
// ============================================================================

TEST_CASE("History pruning: ships at max depth 2, and max depth 0 makes every node ineligible", "[search][histprune]")
{
	AIPerlexTestFixture fix(kBaselineFen);
	CHECK(SearchTuning{}.history_pruning_max_depth == 2);
	CHECK(SearchTuning{}.history_pruning_threshold == 0);

	fix.set_history_pruning(0, /*threshold=*/0);
	for (int depth = 0; depth <= 4; ++depth)
		CHECK_FALSE(eligible(fix, depth));
}

TEST_CASE("History pruning: the depth band is 1 to the inclusive maximum", "[search][histprune]")
{
	AIPerlexTestFixture fix(kBaselineFen);
	fix.set_history_pruning(2);

	CHECK_FALSE(eligible(fix, /*depth=*/0));
	CHECK(eligible(fix, /*depth=*/1));
	CHECK(eligible(fix, /*depth=*/2));
	CHECK_FALSE(eligible(fix, /*depth=*/3));

	fix.set_history_pruning(3);
	CHECK(eligible(fix, /*depth=*/3));
	CHECK_FALSE(eligible(fix, /*depth=*/4));

	fix.set_history_pruning(64);
	CHECK(eligible(fix, /*depth=*/64));
	CHECK_FALSE(eligible(fix, /*depth=*/65));
}

TEST_CASE("History pruning: each node-level guard makes a node ineligible", "[search][histprune]")
{
	AIPerlexTestFixture fix(kBaselineFen);
	fix.set_history_pruning(2);
	REQUIRE(eligible(fix));

	CHECK_FALSE(eligible(fix, 1, 0, 1, /*is_pv_node=*/true));
	CHECK_FALSE(eligible(fix, 1, 0, 1, false, /*in_check=*/true));
	CHECK_FALSE(eligible(fix, 1, 0, 1, false, false, /*is_exclusion_frame=*/true));
	CHECK_FALSE(eligible(fix, 1, 0, 1, false, false, false, /*zugzwang_safe=*/false));
}

TEST_CASE("History pruning: both window endpoints must be outside the mate range", "[search][histprune]")
{
	AIPerlexTestFixture fix(kBaselineFen);
	fix.set_history_pruning(2);
	const int mate = GameValues::Mate_Threshold;

	CHECK(eligible(fix, 1, mate - 2, mate - 1));
	CHECK_FALSE(eligible(fix, 1, mate - 1, mate)); // beta reaches the threshold
	CHECK(eligible(fix, 1, -mate + 1, -mate + 2));
	CHECK_FALSE(eligible(fix, 1, -mate, -mate + 1)); // alpha reaches the threshold
}

// ============================================================================
// The node-level guards as pvs() wires them
// ============================================================================
// Each position has negative-scored candidates, so a node that lost its one excluding property on the way
// into the predicate would skip them.

TEST_CASE("History pruning: an ineligible node skips nothing", "[search][histprune]")
{
	const auto seeded = [](const char* fen, int max_depth) {
		auto fix = isolated_fixture(fen, max_depth);
		penalize_all(fix, std::array{"c3e4", "c3a4", "c3e2", "d1g4", "d1a4", "e1f2"}, 3);
		return fix;
	};
	SECTION("max depth 0")
	{
		auto fix = seeded(kMixedFen, 0);
		REQUIRE(fix.tally_history_pruning(/*ply=*/1, 0).candidates == 6);
		search_depth1(fix, kHighAlpha);
		CHECK(fix.histprune_skips() == 0);
	}
	SECTION("PV node")
	{
		auto fix = seeded(kMixedFen, 1);
		// A null window, so only the PV flag makes the node ineligible.
		fix.search_node(/*depth=*/1, /*ply=*/1, kHighAlpha, kHighAlpha + 1, /*is_pv_node=*/true);
		CHECK(fix.histprune_skips() == 0);
	}
	SECTION("mate-range window")
	{
		auto fix = seeded(kMixedFen, 1);
		search_depth1(fix, GameValues::Mate_Threshold - 1);
		CHECK(fix.histprune_skips() == 0);
	}
	SECTION("exclusion frame")
	{
		auto fix = seeded(kMixedFen, 1);
		fix.search_node_excluding(/*depth=*/1, /*ply=*/1, "c3d5", kHighAlpha, kHighAlpha + 1);
		CHECK(fix.histprune_skips() == 0);
	}
	SECTION("in check")
	{
		auto fix = isolated_fixture(kInCheckFen);
		penalize_all(fix, std::array{"c5e6", "d5e7", "g5e7", "h6e6", "h2e2", "a4e4"}, 3);
		REQUIRE(fix.tally_history_pruning(/*ply=*/1, 0).candidates > 0);
		search_depth1(fix, kHighAlpha);
		CHECK(fix.histprune_skips() == 0);
	}
	SECTION("one non-pawn piece")
	{
		auto fix = isolated_fixture(kOnePieceFen);
		penalize_all(fix, std::array{"a2a3", "b2b3", "c2c3", "a1b1", "e1f2"}, 3);
		REQUIRE(fix.tally_history_pruning(/*ply=*/1, 0).candidates > 0);
		search_depth1(fix, kHighAlpha);
		CHECK(fix.histprune_skips() == 0);
	}
}

// ============================================================================
// Which moves are skipped
// ============================================================================

TEST_CASE("History pruning: skips exactly the quiets scored below minus the threshold", "[search][histprune]")
{
	// Four quiets at -9, one at exactly -4, a quiet check at -9 and the rest unseen at 0. Threshold 4 skips
	// the -9 quiets that do not check; the -4 move and the unseen ones stay.
	auto fix = isolated_fixture(kMixedFen, /*max_depth=*/1, /*threshold=*/4);
	penalize_all(fix, std::array{"c3e4", "c3a4", "c3e2", "d1g4", "d1d4"}, 3);
	fix.penalize_history_uci("e1f2", 2);

	const Tally tally = fix.tally_history_pruning(/*ply=*/1, 4);
	REQUIRE(tally.candidates == 4);
	REQUIRE(tally.at_threshold == 1);
	REQUIRE(tally.negative_checks == 1);
	REQUIRE(tally.unseen > 0);
	// At threshold 0 the -4 move joins them.
	REQUIRE(fix.tally_history_pruning(/*ply=*/1, 0).candidates == tally.candidates + 1);

	search_depth1(fix, kHighAlpha);

	CHECK(fix.histprune_skips() == tally.candidates);
	CHECK(fix.search_board_restored());
}

TEST_CASE("History pruning: threshold 0 skips any negative score but never an unseen move", "[search][histprune]")
{
	auto fix = isolated_fixture(kMixedFen);
	penalize_all(fix, std::array{"c3e4", "c3a4"}, 1);

	const Tally tally = fix.tally_history_pruning(/*ply=*/1, 0);
	REQUIRE(tally.candidates == 2);
	REQUIRE(tally.unseen > 0);

	search_depth1(fix, kHighAlpha);

	CHECK(fix.histprune_skips() == tally.candidates);
}

TEST_CASE("History pruning: a continuation malus alone puts a quiet below the threshold", "[search][histprune]")
{
	// The guard reads the ordering score LMR reads, continuation entries included: here the butterfly entry
	// stays 0, so only the 1-ply continuation entry makes Ne4 negative.
	auto fix = isolated_fixture(kMixedFen);
	fix.set_previous_move_to(/*ply=*/1, "c3d5");
	fix.penalize_continuation_uci(/*ply=*/1, "c3e4", 3);

	const Tally tally = fix.tally_history_pruning(/*ply=*/1, 0);
	REQUIRE(tally.candidates == 1);

	search_depth1(fix, kHighAlpha);

	CHECK(fix.histprune_skips() == 1);
}

TEST_CASE("History pruning: the first legal move is always searched", "[search][histprune]")
{
	// Every move is quiet and negative, so the first in search order is a candidate but for its index. The
	// check takes the deepest malus so it never sorts first.
	auto fix = isolated_fixture(kQuietOnlyFen);
	penalize_all(fix,
	             std::array{"g1h3", "g1f3", "g1e2", "e1f2", "e1e2", "e1d2", "e1f1", "e1d1", "a1a7", "a1a6", "a1a5",
	                        "a1a4", "a1a3", "a1a2", "a1d1", "a1c1", "a1b1"},
	             2);
	fix.penalize_history_uci("a1a8", 3);

	const Tally tally = fix.tally_history_pruning(/*ply=*/1, 0);
	REQUIRE(tally.negative_first == 1);
	REQUIRE(tally.negative_checks == 1);
	REQUIRE(tally.candidates == 16);

	search_depth1(fix, kHighAlpha);

	CHECK(fix.histprune_skips() == tally.candidates);
}

TEST_CASE("History pruning: castling is searched", "[search][histprune]")
{
	auto fix = isolated_fixture(kBaselineFen);
	penalize_all(fix, std::array{"e1g1", "e1c1", "a2a3", "g2g3"}, 3);

	const Tally tally = fix.tally_history_pruning(/*ply=*/1, 0);
	REQUIRE(tally.negative_castles == 2);
	REQUIRE(tally.candidates == 2);

	search_depth1(fix, kHighAlpha);

	CHECK(fix.histprune_skips() == tally.candidates);
}

TEST_CASE("History pruning: a move that repeats the position is searched", "[search][histprune]")
{
	auto fix = isolated_fixture("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
	const std::initializer_list<const char*> line = {"g1f3", "g8f6", "f3g1"};
	const Board after = fix.board_after(line);
	// Black's Ng8 returns to the root position, a repetition inside the search.
	for (const char* uci : {"f6g8", "b8c6", "e7e6", "d7d6"})
		fix.penalize_history_uci(after, uci, 3);

	const Tally tally = fix.tally_history_pruning(after, /*ply=*/3, 0);
	REQUIRE(tally.negative_draws == 1);
	REQUIRE(tally.candidates == 3);

	fix.search_node_after(line, /*depth=*/1, kHighAlpha, kHighAlpha + 1, /*is_pv_node=*/false);

	CHECK(fix.histprune_skips() == tally.candidates);
}

TEST_CASE("History pruning: a killer a singular verification stored after scoring is searched", "[search][histprune]")
{
	// An unstaged frame scores its quiets before singular verification, so a move the verification makes
	// a killer still carries its negative score in this frame's list. The guard must read the live slot.
	// Nf3 is the least negative alternative, so the verification searches it first; singular_beta sits far
	// below anything White reaches, so it cuts there and becomes the killer at this ply.
	constexpr int kPly = 1;
	auto fix = isolated_fixture(kQuietOnlyFen);
	fix.set_singular_enabled(true);
	fix.set_singular_min_depth(1);
	fix.set_singular_multicut(false);
	penalize_all(fix,
	             std::array{"g1h3", "g1e2", "e1f2", "e1e2", "e1d2", "e1f1", "e1d1", "a1a8", "a1a7", "a1a6", "a1a5",
	                        "a1a4", "a1a3", "a1d1", "a1c1", "a1b1"},
	             2);
	fix.penalize_history_uci("g1f3", 1);
	// A shallow LOWER entry below beta: no cutoff, but a singular candidate naming the hash move.
	fix.store_main_entry_with_move(/*value=*/-3000, /*depth=*/1, kPly, BoundType::LOWER, "a1a2");

	// Before the search, Nf3 is one of the candidates; Ra8 checks.
	const Tally tally = fix.tally_history_pruning(kPly, 0);
	REQUIRE(tally.negative_checks == 1);
	REQUIRE(tally.candidates == 16);
	REQUIRE_FALSE(fix.has_killer(kPly));

	fix.search_node(/*depth=*/1, kPly, kHighAlpha, kHighAlpha + 1, /*is_pv_node=*/false);

	REQUIRE(fix.singular_verifications() == 1);
	REQUIRE(fix.first_killer_uci(kPly) == "g1f3");
	CHECK(fix.histprune_skips() == tally.candidates - 1);
	CHECK(fix.search_board_restored());
}

// ============================================================================
// What a node that skipped a move may return and store
// ============================================================================

TEST_CASE("History pruning: a skipped fail-low returns alpha and stores UPPER at alpha", "[search][histprune][tt]")
{
	// Every searched move draws, below alpha; the two pawn pushes, skipped on their seeded history, would
	// have failed high. The node may claim alpha, not the draw it searched.
	constexpr int kAlpha = 100;

	auto fix = isolated_fixture(kFiftyMoveEdgeFen, /*max_depth=*/2);
	penalize_all(fix, std::array{"a2a3", "a2a4"}, 1);
	// Shallower than the node, so it supplies no cutoff and the store replaces it.
	fix.store_main_entry(1234, /*depth=*/1, /*ply=*/1, BoundType::EXACT);

	const Tally tally = fix.tally_history_pruning(/*ply=*/1, 0);
	REQUIRE(tally.candidates == 2);
	REQUIRE(tally.negative_draws == 0);
	// The pawn pushes are the only quiets that do not draw, so every searched child returns the draw, which
	// is below alpha.
	REQUIRE(fix.tally_late_moves(/*ply=*/1, 0).candidates == 2);

	const int score = fix.search_node(/*depth=*/2, /*ply=*/1, kAlpha, kAlpha + 1, /*is_pv_node=*/false);

	REQUIRE(fix.histprune_skips() == tally.candidates);
	CHECK(score == kAlpha);
	const auto entry = fix.probe_tt(/*ply=*/1);
	REQUIRE(entry.has_value());
	CHECK(entry->value == kAlpha);
	CHECK(entry->depth == 2);
	CHECK(entry->phase == SearchPhase::MAIN);
	CHECK(entry->bound == BoundType::UPPER);
	CHECK(entry->node_type == NodeType::ALL_NODE);
	// A searched move, never one of the skipped pawn pushes.
	REQUIRE_FALSE(entry->best_move.is_null());
	const std::string best_move = MoveFormatter::ToUCI(entry->best_move);
	CHECK(best_move != "a2a3");
	CHECK(best_move != "a2a4");
	CHECK(fix.search_board_restored());
}

TEST_CASE("History pruning: the same node without a skip fails high", "[search][histprune][tt]")
{
	// With the band at 0 a pawn push is searched and fails high, so the case above returns alpha because
	// of its skips, not because the position is a fail-low.
	constexpr int kAlpha = 100;

	auto fix = isolated_fixture(kFiftyMoveEdgeFen, /*max_depth=*/0);
	penalize_all(fix, std::array{"a2a3", "a2a4"}, 1);

	const int score = fix.search_node(/*depth=*/2, /*ply=*/1, kAlpha, kAlpha + 1, /*is_pv_node=*/false);

	CHECK(fix.histprune_skips() == 0);
	CHECK(score > kAlpha);
	const auto entry = fix.probe_tt(/*ply=*/1);
	REQUIRE(entry.has_value());
	CHECK(entry->bound == BoundType::LOWER);
}

TEST_CASE("History pruning: a searched cutoff after a skip stores LOWER", "[search][histprune][tt]")
{
	// The pawn moves sort first at -1 and fail low; the piece moves sort after them at -9 and draw, which
	// is above this window. The first pawn move is searched, the other three skipped, then a draw cuts.
	constexpr int kAlpha = -300;

	auto fix = isolated_fixture(kDownThenDrawFen, /*max_depth=*/2);
	penalize_all(fix, kDownThenDrawPawnMoves, 1);
	penalize_all(fix, kDownThenDrawPieceMoves, 3);

	const Tally tally = fix.tally_history_pruning(/*ply=*/1, 0);
	REQUIRE(tally.negative_first == 1);
	REQUIRE(tally.candidates == 3);
	REQUIRE(tally.negative_draws == static_cast<int>(kDownThenDrawPieceMoves.size()) - tally.negative_checks);

	const int score = fix.search_node(/*depth=*/2, /*ply=*/1, kAlpha, kAlpha + 1, /*is_pv_node=*/false);

	REQUIRE(fix.histprune_skips() == tally.candidates);
	CHECK(score == GameValues::Draw);
	const auto entry = fix.probe_tt(/*ply=*/1);
	REQUIRE(entry.has_value());
	CHECK(entry->depth == 2);
	CHECK(entry->bound == BoundType::LOWER);
	CHECK(entry->value == GameValues::Draw);
	CHECK(entry->node_type == NodeType::CUT_NODE);
	CHECK(fix.search_board_restored());
}

// ============================================================================
// Whole searches
// ============================================================================

TEST_CASE("History pruning: max depth 0 searches the same tree whatever the threshold", "[search][histprune][nodes]")
{
	AIPerlexTestFixture base(kBaselineFen);
	base.set_history_pruning(0, /*threshold=*/0);
	const SearchResult base_result = base.result_to_depth(6);

	AIPerlexTestFixture off(kBaselineFen);
	off.set_history_pruning(0, /*threshold=*/1000);
	const SearchResult off_result = off.result_to_depth(6);

	CHECK(off.histprune_skips() == 0);
	CHECK(off.mainnodes() == base.mainnodes());
	CHECK(off.qnodes() == base.qnodes());
	CHECK(MoveFormatter::ToUCI(off_result.best_move) == MoveFormatter::ToUCI(base_result.best_move));
}

TEST_CASE("History pruning: the search result reports the skip count", "[search][histprune]")
{
	AIPerlexTestFixture fix(kBaselineFen);
	fix.set_history_pruning(2);

	const SearchResult result = fix.result_to_depth(6);

	REQUIRE(fix.histprune_skips() > 0);
	CHECK(result.telemetry.history_pruning.skips == fix.histprune_skips());
}

TEST_CASE("History pruning: an aborted search unwinds to the root board, deterministically",
          "[search][histprune][nodes]")
{
	const std::string fen = "rnbqkbnr/pppp1ppp/8/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R b KQkq - 1 2";
	constexpr int64_t node_budget = 20000;

	AIPerlexTestFixture first(fen, /*max_depth=*/8);
	first.set_history_pruning(2);
	const Move first_move = first.search_with_nodes(node_budget);

	REQUIRE_FALSE(first_move.is_null());
	REQUIRE(first.search_is_aborted());
	REQUIRE(first.histprune_skips() > 0);
	CHECK(first.search_board_restored());

	AIPerlexTestFixture second(fen, /*max_depth=*/8);
	second.set_history_pruning(2);
	const Move second_move = second.search_with_nodes(node_budget);

	CHECK(MoveFormatter::ToUCI(first_move) == MoveFormatter::ToUCI(second_move));
	CHECK(first.histprune_skips() == second.histprune_skips());
	CHECK(first.mainnodes() + first.qnodes() == second.mainnodes() + second.qnodes());
}
