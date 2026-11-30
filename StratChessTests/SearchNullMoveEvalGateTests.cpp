// SearchNullMoveEvalGateTests.cpp -- NullMoveEvalGate: a null move only where the node's corrected static
// eval reaches beta.
//
// Each case drives one non-PV null-window frame at depth 3 with an empty TT on a fresh fixture. Reverse
// futility, frontier futility and CorrectionHistoryQsearch are off, so the gate is the frame's only eval
// reader before its move loop. The nullmove counters exist only in profile builds, so an attempt shows as a
// node count different from the same frame with null move off. R is pinned to 1 so the null child is a
// depth-1 main-search node, counted even when it fails low at once; a quiescence child that stands pat
// adds no node, and a failed attempt would be invisible. Neither that child (a null move just played) nor
// the depth-2 move children (below null_move_min_depth) can try one of their own, so a node delta is this
// frame's attempt. Flag-off node identity is Compare-SearchEquivalence's job.

#include <catch2/catch_test_macros.hpp>
#include "SearchTestFixture.h"

namespace {
	// Quiet middlegame position with two non-pawn pieces a side (SearchCorrectionHistoryTests.cpp).
	constexpr const char* kQuietFen = "r1bqkbnr/pppp1ppp/2n5/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R w KQkq - 2 3";
	constexpr int kDepth = 3;
	constexpr int kPly = 1;

	struct Frame {
		bool gate = true;
		bool null_move = true;
		bool correction = true;
		bool force_eval = true;
		int seed_sign = 0; // saturates the frame's correction slot in this direction when nonzero
	};

	void configure(const AIPerlexTestFixture& fix, const Frame& frame)
	{
		fix.arm_clock();
		fix.set_reverse_futility(false);
		fix.set_frontier_futility(false);
		fix.set_correction_history_qsearch(false);
		fix.set_correction_history(frame.correction);
		fix.set_correction_history_force_eval(frame.force_eval);
		fix.set_null_move_enabled(frame.null_move);
		fix.set_null_move_reduction(1);
		fix.set_null_move_depth_divisor(0);
		fix.set_null_move_eval_gate(frame.gate);
		if (frame.seed_sign != 0)
			fix.saturate_correction(frame.seed_sign);
	}

	int64_t frame_nodes(const Frame& frame, int beta)
	{
		AIPerlexTestFixture fix(kQuietFen);
		configure(fix, frame);
		(void)fix.search_node(kDepth, kPly, beta - 1, beta, /*is_pv_node=*/false);
		return fix.mainnodes() + fix.qnodes();
	}

	bool null_tried(Frame frame, int beta)
	{
		const int64_t nodes = frame_nodes(frame, beta);
		frame.null_move = false;
		return nodes != frame_nodes(frame, beta);
	}

	int raw_eval()
	{
		const AIPerlexTestFixture fix(kQuietFen);
		return fix.static_eval();
	}

	// The correction a saturated seed in this direction gives the frame's slot.
	int saturated_correction(int sign)
	{
		const AIPerlexTestFixture fix(kQuietFen);
		fix.saturate_correction(sign);
		return fix.correction();
	}
} // namespace

TEST_CASE("Null-move eval gate: an off gate reads no eval", "[search][nullmove]")
{
	// Forced eval off and an empty TT leave the frame's eval unknown unless something reads it, and an
	// unknown eval is stored as kNoStaticEval. A gate that read before testing its option would store it.
	const int raw = raw_eval();
	const auto stored_eval = [&](bool gate) {
		AIPerlexTestFixture fix(kQuietFen);
		configure(fix, Frame{.gate = gate, .force_eval = false});
		(void)fix.search_node(kDepth, kPly, raw - 51, raw - 50, /*is_pv_node=*/false);
		const auto entry = fix.probe_tt(kPly);
		REQUIRE(entry.has_value());
		return entry->static_eval;
	};
	CHECK(stored_eval(false) == kNoStaticEval);
	// The same frame with the gate on does read it, so the check above can see a read.
	CHECK(stored_eval(true) == raw);
}

TEST_CASE("Null-move eval gate: the corrected eval decides, from beta up", "[search][nullmove][correction]")
{
	const int raw = raw_eval();
	const int up = saturated_correction(+1);
	const int down = saturated_correction(-1);
	REQUIRE(up > 0);
	REQUIRE(down < 0);

	// raw < beta == corrected: tried, though the raw eval stands below beta.
	CHECK(null_tried(Frame{.seed_sign = +1}, raw + up));
	CHECK_FALSE(null_tried(Frame{.seed_sign = +1}, raw + up + 1));
	// corrected < beta == raw: refused, though the raw eval reaches beta.
	CHECK_FALSE(null_tried(Frame{.seed_sign = -1}, raw));
	CHECK(null_tried(Frame{.seed_sign = -1}, raw + down));
}

TEST_CASE("Null-move eval gate: with correction history off the raw eval decides", "[search][nullmove][correction]")
{
	const int raw = raw_eval();
	REQUIRE(saturated_correction(+1) > 0);
	CHECK(null_tried(Frame{.correction = false, .seed_sign = +1}, raw));
	CHECK_FALSE(null_tried(Frame{.correction = false, .seed_sign = +1}, raw + 1));
}

TEST_CASE("Null-move eval gate: off, the attempt runs below beta", "[search][nullmove]")
{
	CHECK(null_tried(Frame{.gate = false, .seed_sign = -1}, raw_eval() + 200));
}
