// SearchLmrTests.cpp — the late move reduction, its sqrt and log bases and its history adjustment.
//
// lmr_reduction() is pure, so the bounds and the placement of the adjustment are asserted on it
// directly; the search cases prove pvs() actually feeds it each option, and that the moves it exempts
// are not reduced.

#include <catch2/catch_test_macros.hpp>
#include "SearchTestFixture.h"

namespace {
	// The base formula alone, restated independently of lmr_reduction().
	int base_reduction(int depth, int move_number)
	{
		const int raw = static_cast<int>(std::sqrt(static_cast<double>(depth - 1)) *
		                                 std::sqrt(static_cast<double>(move_number - 1)));
		return std::min(std::max(1, raw), std::max(1, depth - 2));
	}

	// The widest ordinary quiet score: butterfly history plus two continuation rows.
	constexpr int kOrdinaryMax = 3 * ThreadData::HISTORY_MAX;
	constexpr int kKillerScore = 900'000;
	// Divisors small against the ordinary score range, the default among them.
	constexpr int kSmallDivisors[] = {64, 256, 512};

	// 29 legal moves: two captures and four promotions sort first, and two quiet checks land late.
	// Verified against python-chess.
	constexpr const char* kMixedFen = "7k/1P6/8/3p4/8/2N5/8/3QK3 w - - 0 1";

	// White in check from the e8 rook with seven legal evasions, all quiet. Verified against python-chess.
	constexpr const char* kInCheckFen = "4r1k1/5ppp/8/8/8/2N5/5P2/2BQKBN1 w - - 0 1";

	// One depth-3 frame that reaches LMR with every move: nothing prunes the frame or its moves, and its
	// depth-2 children are below lmr_min_depth, so lmr_profile().reduced counts this frame's moves alone.
	AIPerlexTestFixture unpruned_fixture(const char* fen)
	{
		AIPerlexTestFixture fix(fen);
		fix.set_reverse_futility(false);
		fix.set_razoring(false);
		fix.set_null_move_enabled(false);
		fix.set_late_move_pruning(false);
		fix.set_quiet_see_pruning(false);
		fix.set_capture_see_pruning(false);
		fix.arm_clock();
		return fix;
	}

	// Alpha is far above anything these positions reach, so no move cuts and every one is visited.
	constexpr int kHighAlpha = 5000;

	int64_t reduced_moves(const AIPerlexTestFixture& fix, bool is_pv_node = false, int ply = 1)
	{
		REQUIRE(fix.search_node(/*depth=*/3, ply, kHighAlpha, kHighAlpha + 1, is_pv_node) <= kHighAlpha);
		return fix.lmr_profile().reduced;
	}

	// unpruned_fixture() with LMR at PV nodes on, whatever the default is.
	AIPerlexTestFixture pv_lmr_fixture(const char* fen)
	{
		AIPerlexTestFixture fix = unpruned_fixture(fen);
		fix.set_lmr_pv_nodes(true);
		return fix;
	}

	// The fixture's independent count of the late moves LMR may reduce.
	AIPerlexTestFixture::LateMoveTally late_moves(const AIPerlexTestFixture& fix)
	{
		return fix.tally_late_moves(/*ply=*/1, SearchTuning{}.lmr_min_move_index);
	}
} // namespace

TEST_CASE("LMR: divisor 0 is the base formula, whatever the score", "[search][lmr]")
{
	for (int depth = 1; depth <= MAX_PLY; ++depth)
		for (int move = 1; move <= 64; ++move)
			for (const int score : {-kOrdinaryMax, 0, kOrdinaryMax, kKillerScore})
				REQUIRE(lmr_reduction(depth, move, score, 0, 0, 0, 0, 0) == base_reduction(depth, move));
}

TEST_CASE("LMR: the adjustment never leaves [1, depth - 2]", "[search][lmr]")
{
	for (int depth = 3; depth <= 40; ++depth)
		for (int move = 1; move <= 64; ++move)
			for (const int divisor : {1, 64, 4096, 8192, 16384, 1'000'000})
				for (const int score : {-kOrdinaryMax, -1, 0, 1, kOrdinaryMax, kKillerScore}) {
					const int r = lmr_reduction(depth, move, score, divisor, 0, 0, 0, 0);
					REQUIRE(r >= 1);
					REQUIRE(depth - 1 - r >= 1);
				}
}

TEST_CASE("LMR: below depth 3 R is always 1", "[search][lmr]")
{
	for (const int depth : {1, 2})
		for (const int score : {-kOrdinaryMax, 0, kOrdinaryMax})
			CHECK(lmr_reduction(depth, 10, score, 1, 0, 0, 0, 0) == 1);
}

TEST_CASE("LMR: a positive score reduces less even where the base sits on the cap", "[search][lmr]")
{
	// d = 6, m = 20: the raw product is 9.7 against a cap of 4. An adjustment applied before the
	// cap would leave R at 4.
	REQUIRE(base_reduction(6, 20) == 4);
	CHECK(lmr_reduction(6, 20, 8192, 8192, 0, 0, 0, 0) == 3);
	CHECK(lmr_reduction(6, 20, 2 * 8192, 8192, 0, 0, 0, 0) == 2);
}

TEST_CASE("LMR: a negative score reduces more only up to the cap", "[search][lmr]")
{
	// d = 10, m = 3: base 4, cap 8.
	REQUIRE(base_reduction(10, 3) == 4);
	CHECK(lmr_reduction(10, 3, -8192, 8192, 0, 0, 0, 0) == 5);
	CHECK(lmr_reduction(10, 3, -kOrdinaryMax, 4096, 0, 0, 0, 0) == 8);
	// Already at the cap: nothing further.
	CHECK(lmr_reduction(6, 20, -kOrdinaryMax, 4096, 0, 0, 0, 0) == 4);
}

TEST_CASE("LMR: the quotient truncates toward zero in both directions", "[search][lmr]")
{
	// d = 10, m = 3: base 4.
	constexpr int d = 8192;
	CHECK(lmr_reduction(10, 3, d - 1, d, 0, 0, 0, 0) == 4);
	CHECK(lmr_reduction(10, 3, d, d, 0, 0, 0, 0) == 3);
	CHECK(lmr_reduction(10, 3, -(d - 1), d, 0, 0, 0, 0) == 4);
	CHECK(lmr_reduction(10, 3, -d, d, 0, 0, 0, 0) == 5);
	// Divisor 1 shifts by the whole score, within the bounds.
	CHECK(lmr_reduction(10, 3, 2, 1, 0, 0, 0, 0) == 2);
	CHECK(lmr_reduction(10, 3, -3, 1, 0, 0, 0, 0) == 7);
}

TEST_CASE("LMR: a small divisor acts almost as a sign switch", "[search][lmr]")
{
	// d = 10, m = 20: base 8 at the cap. At divisor 64 a score of 64 * (cap - 1) is already R = 1.
	REQUIRE(base_reduction(10, 20) == 8);
	CHECK(lmr_reduction(10, 20, 63, 64, 0, 0, 0, 0) == 8);
	CHECK(lmr_reduction(10, 20, 64, 64, 0, 0, 0, 0) == 7);
	CHECK(lmr_reduction(10, 20, 7 * 64, 64, 0, 0, 0, 0) == 1);
	CHECK(lmr_reduction(10, 20, kOrdinaryMax, 64, 0, 0, 0, 0) == 1);
}

TEST_CASE("LMR: a displaced killer's score reduces it least at small divisors", "[search][lmr]")
{
	for (const int divisor : kSmallDivisors)
		for (int depth = 3; depth <= 40; ++depth)
			REQUIRE(lmr_reduction(depth, 20, kKillerScore, divisor, 0, 0, 0, 0) == 1);
	// At the largest divisor the quotient is 0 and the base stands.
	CHECK(lmr_reduction(6, 3, kKillerScore, 1'000'000, 0, 0, 0, 0) == base_reduction(6, 3));
}

TEST_CASE("LMR: log divisor 0 is the sqrt reduction, whatever the log base", "[search][lmr]")
{
	for (int depth = 1; depth <= MAX_PLY; ++depth)
		for (int move = 1; move <= 64; ++move)
			for (const int log_base : {75, 1000})
				for (const int divisor : {0, 64, 8192})
					for (const int score : {-kOrdinaryMax, 0, kOrdinaryMax, kKillerScore})
						REQUIRE(lmr_reduction(depth, move, score, divisor, log_base, 0, 0, 0) ==
						        lmr_reduction(depth, move, score, divisor, 0, 0, 0, 0));
}

TEST_CASE("LMR: the screened log bases stay inside [1, depth - 2]", "[search][lmr]")
{
	// Base / divisor pairs in hundredths: 0.75 / 2.25, 1.00 / 1.75 and 1.00 / 1.50.
	for (const auto& [log_base, log_divisor] : {std::pair{75, 225}, std::pair{100, 175}, std::pair{100, 150}})
		for (int depth = 3; depth < MAX_PLY; ++depth)
			for (int move = 1; move <= static_cast<int>(MoveList::MAX_MOVES); ++move)
				for (const int divisor : {0, 64})
					for (const int score : {-kOrdinaryMax, 0, kOrdinaryMax, kKillerScore}) {
						const int r = lmr_reduction(depth, move, score, divisor, log_base, log_divisor, 0, 0);
						REQUIRE(r >= 1);
						REQUIRE(depth - 1 - r >= 1);
					}
}

TEST_CASE("LMR: log base 0.75 / 2.25 reduces less than the cap at depth 10 and 4", "[search][lmr]")
{
	// d = 10, m = 5/10/20/40: R = 2/3/3/4, so the reduced child searches at 7/6/6/5.
	const auto child_depth = [](int move) { return 10 - 1 - lmr_reduction(10, move, 0, 0, 75, 225, 0, 0); };
	CHECK(child_depth(5) == 7);
	CHECK(child_depth(10) == 6);
	CHECK(child_depth(20) == 6);
	CHECK(child_depth(40) == 5);
	// Depth 4 is not always capped: m = 3 gives 0.75 + 1.52 / 2.25 = 1.43, so R = 1 against the
	// sqrt base's capped 2.
	CHECK(lmr_reduction(4, 3, 0, 0, 75, 225, 0, 0) == 1);
	CHECK(lmr_reduction(4, 3, 0, 0, 0, 0, 0, 0) == 2);
}

TEST_CASE("LMR: cap slack 1 lets a capped quiet's reduced search reach quiescence", "[search][lmr]")
{
	// m = 20 puts both bases far above the cap at depth 3 and 4, so R is the cap: depth - 2 at
	// slack 0, depth - 1 at slack 1, whose reduced child depth - 1 - R is 0.
	for (const int log_divisor : {0, 150})
		for (const int depth : {3, 4}) {
			CHECK(lmr_reduction(depth, 20, 0, 0, 100, log_divisor, 0, 0) == depth - 2);
			CHECK(lmr_reduction(depth, 20, 0, 0, 100, log_divisor, 1, 0) == depth - 1);
		}
	// The history adjustment clamps to the same raised cap.
	CHECK(lmr_reduction(4, 20, -kOrdinaryMax, 64, 100, 150, 1, 0) == 3);
	CHECK(lmr_reduction(4, 20, kOrdinaryMax, 64, 100, 150, 1, 0) == 1);
	// Slack moves only the cap: an uncapped base is unchanged. d = 10, m = 3: 1 + ln 10 * ln 3 / 1.5
	// = 2.69, so R = 2 either way.
	CHECK(lmr_reduction(10, 3, 0, 0, 100, 150, 0, 0) == 2);
	CHECK(lmr_reduction(10, 3, 0, 0, 100, 150, 1, 0) == 2);
}

TEST_CASE("LMR: at cap slack 1 the reduced child never goes below depth 0", "[search][lmr]")
{
	for (const int log_divisor : {0, 150})
		for (int depth = 3; depth < MAX_PLY; ++depth)
			for (int move = 1; move <= static_cast<int>(MoveList::MAX_MOVES); ++move)
				for (const int score : {-kOrdinaryMax, 0, kOrdinaryMax, kKillerScore}) {
					const int r = lmr_reduction(depth, move, score, 64, 100, log_divisor, 1, 0);
					REQUIRE(r >= 1);
					REQUIRE(depth - 1 - r >= 0);
				}
}

TEST_CASE("LMR: cap slack reaches the search", "[search][lmr][nodes]")
{
	constexpr const char* fen = "r1bqkb1r/pppp1ppp/2n2n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4";
	AIPerlexTestFixture capped(fen);
	capped.set_lmr_cap_slack(0);
	capped.get_move_at_threads(1, 8);

	AIPerlexTestFixture slack(fen);
	slack.get_move_at_threads(1, 8);

	CHECK(slack.mainnodes() != capped.mainnodes());
}

TEST_CASE("LMR: a nonzero log divisor reaches the search", "[search][lmr][nodes]")
{
	constexpr const char* fen = "r1bqkb1r/pppp1ppp/2n2n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4";
	AIPerlexTestFixture sqrt_base(fen);
	sqrt_base.set_lmr_log(0, 0);
	sqrt_base.get_move_at_threads(1, 8);

	AIPerlexTestFixture log_base(fen);
	log_base.set_lmr_log(75, 225);
	log_base.get_move_at_threads(1, 8);

	CHECK(log_base.mainnodes() != sqrt_base.mainnodes());
}

TEST_CASE("LMR: a nonzero divisor reaches the search", "[search][lmr][nodes]")
{
	constexpr const char* fen = "r1bqkb1r/pppp1ppp/2n2n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4";
	AIPerlexTestFixture off(fen);
	off.set_lmr_history_divisor(0);
	off.get_move_at_threads(1, 8);

	AIPerlexTestFixture on(fen);
	on.set_lmr_history_divisor(64);
	on.get_move_at_threads(1, 8);

	CHECK(on.mainnodes() != off.mainnodes());
}

TEST_CASE("LMR: the cut-node ply goes on the floored base, under the cap", "[search][lmr]")
{
	// d = 6, m = 3: 1 + ln 6 * ln 3 / 1.5 = 2.31, base 2 under a cap of 5; the ply makes it 3.
	CHECK(lmr_reduction(6, 3, 0, 0, 100, 150, 1, 0) == 2);
	CHECK(lmr_reduction(6, 3, 0, 0, 100, 150, 1, 1) == 3);
	// d = 4, m = 20: the base already sits on the cap of 3, so the ply has no room.
	CHECK(lmr_reduction(4, 20, 0, 0, 100, 150, 1, 0) == 3);
	CHECK(lmr_reduction(4, 20, 0, 0, 100, 150, 1, 1) == 3);
	// Log base 0, m = 1: ln 1 = 0 truncates to 0, floored to 1 before the ply adds to it.
	CHECK(lmr_reduction(5, 1, 0, 0, 0, 150, 1, 0) == 1);
	CHECK(lmr_reduction(5, 1, 0, 0, 0, 150, 1, 1) == 2);
}

TEST_CASE("LMR: the cut-node ply comes before the history shift", "[search][lmr]")
{
	// d = 4, m = 4: 1 + ln 4 * ln 4 / 1.5 = 2.28, base 2. A marginal +64 shifts one ply off either base.
	CHECK(lmr_reduction(4, 4, 64, 64, 100, 150, 1, 0) == 1);
	CHECK(lmr_reduction(4, 4, 64, 64, 100, 150, 1, 1) == 2);
	// A clearly positive score still reaches R = 1, which a ply added after the shift would override.
	CHECK(lmr_reduction(4, 4, kOrdinaryMax, 64, 100, 150, 1, 1) == 1);
	CHECK(lmr_reduction(10, 20, kOrdinaryMax, 64, 100, 150, 1, 1) == 1);
}

TEST_CASE("LMR: the cut-node ply raises R by at most one, inside [1, cap]", "[search][lmr]")
{
	for (const int log_divisor : {0, 150})
		for (const int slack : {0, 1})
			for (int depth = 1; depth < MAX_PLY; ++depth)
				for (int move = 1; move <= static_cast<int>(MoveList::MAX_MOVES); ++move)
					for (const int score : {-kOrdinaryMax, -64, 0, 64, kOrdinaryMax, kKillerScore}) {
						const int r0 = lmr_reduction(depth, move, score, 64, 100, log_divisor, slack, 0);
						const int r1 = lmr_reduction(depth, move, score, 64, 100, log_divisor, slack, 1);
						REQUIRE(r1 >= r0);
						REQUIRE(r1 <= r0 + 1);
						REQUIRE(r1 >= 1);
						REQUIRE(r1 <= lmr_cap(depth, slack));
					}
}

TEST_CASE("LMR: the cut-node option reaches the search", "[search][lmr][nodes]")
{
	constexpr const char* fen = "r1bqkb1r/pppp1ppp/2n2n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4";
	AIPerlexTestFixture off(fen);
	off.set_lmr_cut_node_extra(0);
	off.get_move_at_threads(1, 8);

	AIPerlexTestFixture on(fen);
	on.set_lmr_cut_node_extra(1);
	on.get_move_at_threads(1, 8);

	CHECK(on.mainnodes() != off.mainnodes());
}

TEST_CASE("LMR: a late move that gives check is not reduced", "[search][lmr]")
{
	const auto fix = unpruned_fixture(kMixedFen);
	const auto tally = late_moves(fix);
	REQUIRE(tally.late_checks > 0);
	REQUIRE(tally.late_draws == 0);

	CHECK(reduced_moves(fix) == tally.candidates);
}

TEST_CASE("LMR: a late killer is not reduced", "[search][lmr]")
{
	const auto fix = unpruned_fixture(kMixedFen);
	fix.store_killer_uci(1, "c3a2");
	fix.store_killer_uci(1, "e1f2");
	const auto tally = late_moves(fix);
	REQUIRE(tally.late_killers == 2);
	REQUIRE(tally.late_draws == 0);

	CHECK(reduced_moves(fix) == tally.candidates);
}

TEST_CASE("LMR: no evasion is reduced while in check", "[search][lmr]")
{
	const auto fix = unpruned_fixture(kInCheckFen);
	REQUIRE(late_moves(fix).candidates > 0);

	CHECK(reduced_moves(fix) == 0);
}

TEST_CASE("LMR: a PV node's reduction is one ply less, at least 1", "[search][lmr]")
{
	CHECK(lmr_pv_reduction(1) == 1);
	CHECK(lmr_pv_reduction(2) == 1);
	CHECK(lmr_pv_reduction(4) == 3);
}

TEST_CASE("LMR: from depth 3 a PV node's reduced child keeps a main-tree ply", "[search][lmr]")
{
	for (const int log_divisor : {0, 150})
		for (const int slack : {0, 1})
			for (int depth = 3; depth < MAX_PLY; ++depth)
				for (int move = 1; move <= static_cast<int>(MoveList::MAX_MOVES); ++move)
					for (const int score : {-kOrdinaryMax, 0, kOrdinaryMax, kKillerScore}) {
						const int r =
						    lmr_pv_reduction(lmr_reduction(depth, move, score, 64, 100, log_divisor, slack, 0));
						REQUIRE(r >= 1);
						REQUIRE(depth - 1 - r >= 1);
					}
}

TEST_CASE("LMR: a PV node below the root reduces the late quiets a non-PV node does", "[search][lmr]")
{
	const auto fix = pv_lmr_fixture(kMixedFen);
	const auto tally = late_moves(fix);
	REQUIRE(tally.candidates > 0);
	REQUIRE(tally.late_checks > 0);
	REQUIRE(tally.late_draws == 0);

	CHECK(reduced_moves(fix, /*is_pv_node=*/true) == tally.candidates);
	CHECK(reduced_moves(pv_lmr_fixture(kMixedFen), /*is_pv_node=*/false) == tally.candidates);
}

TEST_CASE("LMR: the root reduces nothing", "[search][lmr]")
{
	const auto fix = pv_lmr_fixture(kMixedFen);
	REQUIRE(fix.tally_late_moves(/*ply=*/0, SearchTuning{}.lmr_min_move_index).candidates > 0);

	CHECK(reduced_moves(fix, /*is_pv_node=*/true, /*ply=*/0) == 0);
}

TEST_CASE("LMR: with the option off a PV node reduces nothing", "[search][lmr]")
{
	const auto fix = unpruned_fixture(kMixedFen);
	fix.set_lmr_pv_nodes(false);

	CHECK(reduced_moves(fix, /*is_pv_node=*/true) == 0);
}

TEST_CASE("LMR: a PV node exempts late killers and evasions too", "[search][lmr]")
{
	const auto killers = pv_lmr_fixture(kMixedFen);
	killers.store_killer_uci(1, "c3a2");
	killers.store_killer_uci(1, "e1f2");
	const auto tally = late_moves(killers);
	REQUIRE(tally.late_killers == 2);
	CHECK(reduced_moves(killers, /*is_pv_node=*/true) == tally.candidates);

	const auto evasions = pv_lmr_fixture(kInCheckFen);
	REQUIRE(late_moves(evasions).candidates > 0);
	CHECK(reduced_moves(evasions, /*is_pv_node=*/true) == 0);
}

TEST_CASE("LMR: a PV node searches a late quiet one ply deeper than a non-PV node", "[search][lmr]")
{
	// A flat formula R of 3 at depth 7: log base 3, a slope too small to add a ply, and no history shift.
	// The entry a reduced child stores then names the R that reached it.
	const auto child_depth = [](bool is_pv_node) {
		// No forced mate, so no move cuts before the late quiet is reached.
		const auto fix = pv_lmr_fixture("r1bqkb1r/pppp1ppp/2n2n2/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - 4 4");
		fix.set_lmr_log(300, 10'000);
		fix.set_lmr_history_divisor(0);
		fix.set_iir(false);
		REQUIRE(fix.search_node(/*depth=*/7, /*ply=*/1, kHighAlpha, kHighAlpha + 1, is_pv_node) <= kHighAlpha);
		const auto entry = fix.probe_tt(fix.board_after({"h2h4"}).get_zobrist_hash(), /*ply=*/2);
		REQUIRE(entry.has_value());
		REQUIRE(entry->phase == SearchPhase::MAIN);
		return static_cast<int>(entry->depth);
	};
	CHECK(child_depth(/*is_pv_node=*/true) == 7 - 1 - 2);
	CHECK(child_depth(/*is_pv_node=*/false) == 7 - 1 - 3);
}

TEST_CASE("LMR: a PV node's subtracted ply is not counted as a history adjustment", "[search][lmr]")
{
	const auto fix = pv_lmr_fixture(kMixedFen);
	fix.set_lmr_history_divisor(0);
	REQUIRE(reduced_moves(fix, /*is_pv_node=*/true) > 0);

	CHECK(fix.lmr_profile().adjusted_less == 0);
}

TEST_CASE("LMR: a PV node counts no cut-node reach, whatever its parent expected", "[search][lmr]")
{
	const auto fix = pv_lmr_fixture(kMixedFen);
	// What a PV parent leaves for its later children. At depth 3 the base sits on the cap, where the
	// cut-node ply has no room and the count would be 0 anyway.
	fix.thread_data().telemetry.nodetypes.expected[1] = NodeTypeStats::Cut;
	REQUIRE(fix.search_node(/*depth=*/4, /*ply=*/1, kHighAlpha, kHighAlpha + 1, /*is_pv_node=*/true) <= kHighAlpha);
	REQUIRE(fix.lmr_profile().reduced > 0);

	CHECK(fix.lmr_profile().cut_knuth_moore_only == 0);
}
