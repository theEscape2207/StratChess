// QuiescenceTests.cpp — Catch2 tests for quiescence(): the bound delta pruning is allowed to
// use, the legal evasions a node in check has to consider, the terminal states it can and cannot
// prove, the unit its TT depth field is expressed in, and the order it searches its moves in.

#include "SearchTestFixture.h"
#include <catch2/catch_test_macros.hpp>
#include "MoveFormatter.h"
#include "MoveHelper.h"
#include "TranspositionTable.h"
#include "defines.h"
#include <cstdint>
#include <string>
#include <vector>

// ============================================================================
// Delta pruning bound
// ============================================================================
// Delta pruning needs an OPTIMISTIC bound on what a move can win. MoveHelper::Value
// is MVV-LVA — an ordering heuristic that subtracts a sixteenth of the moving piece —
// so it understates the gain and is not usable as a bound. For a king (10 000) that
// subtraction is 625, which turns a won pawn into -525 and discards the capture.
// Quiescence generates officer and king captures, so this is reachable.

TEST_CASE("Qsearch - delta pruning keeps a king capture that wins a pawn", "[search][qsearch]")
{
	// Kxd2 wins an undefended pawn. It is the only capture available, and the rooks
	// keep the position clear of insufficient-material handling so the gain shows up.
	// The four flank pawns bring each side to exactly MATERIAL_PRUNING_MIN_PIECES, which is
	// what keeps delta pruning switched on and this case discriminating. They stand on
	// the kingside because the a4 rook would answer Kxd2 with Rxa2, making the line
	// material-neutral and leaving the assertion resting on a PST remainder.
	AIPerlexTestFixture fix("7k/6pp/8/8/r7/8/3p1PP1/3KR3 w - - 0 1");
	REQUIRE_FALSE(fix.board_.InCheck());

	const int stand_pat = fix.evaluate();
	const int score = fix.quiesce_node(-GameValues::Search_Init, GameValues::Search_Init,
	                                   AIPerlexTestFixture::QSEARCH_BUDGET, /*ply=*/0);

	// Standing pat is always available, so the node can never score below it. Scoring
	// exactly it means the only capture was pruned before it was ever searched.
	INFO("stand_pat = " << stand_pat << ", qsearch = " << score);
	CHECK(score > stand_pat);
}

// ============================================================================
// Material bounds near an endgame-scaled class
// ============================================================================
// Delta and SEE pruning both assume a child's value is this node's score plus the
// material the move wins. An endgame scale multiplies the score instead, so a
// capture that ENTERS or LEAVES a scaled class moves the child by a fraction of the
// position's value and both pruners lose their bound. Each case below places alpha
// where the bound would discard the move, and asserts the move survives.

namespace {
	// Alpha one centipawn above the bound delta pruning would use: high enough to
	// discard the capture, low enough that the capture genuinely beats it.
	int pruning_threshold_alpha(const AIPerlexTestFixture& fix, ePiece captured)
	{
		return fix.evaluate() + g_iPieceValues[captured >> 1] + fix.delta_pruning_margin() + 1;
	}

	// The capture's static value from the CAPTURING side's point of view, read off the
	// position it leads to. The scaled cases assert this exceeds alpha before asserting
	// anything about pruning: both scale magnitudes are tuning parameters Eval.h reserves
	// the right to change, and a retune that erased the discontinuity would otherwise fail
	// in the pruning assertion and read as a search bug.
	int capture_value(const char* resulting_fen)
	{
		const AIPerlexTestFixture after(resulting_fen);
		// A FEN Board rejects -- an illegal one included -- leaves an empty board, which scores
		// zero and so satisfies every premise these are used for. Release does not assert on the
		// rejection, so without this the case passes while testing nothing.
		REQUIRE(after.board_.GetMaterialScore(WHITE) + after.board_.GetMaterialScore(BLACK) >
		        2 * g_iPieceValues[ePiece::WHITE_KING >> 1]);
		return -after.evaluate();
	}
} // namespace

TEST_CASE("Qsearch - a capture that leaves a scaled endgame class is not pruned", "[search][qsearch]")
{
	// K+R+N vs K+R is scaled to a quarter, so the stand-pat is a fraction of the material.
	// Nxh4 takes the defender's rook and leaves the class, restoring the full multiplier.
	AIPerlexTestFixture fix("4k3/8/8/8/7r/5N2/8/R3K3 w - - 0 1");
	REQUIRE_FALSE(fix.board_.InCheck());

	const int alpha = pruning_threshold_alpha(fix, ePiece::WHITE_ROOK);
	INFO("stand_pat = " << fix.evaluate() << ", alpha = " << alpha);
	REQUIRE(capture_value("4k3/8/8/8/7N/8/8/R3K3 b - - 0 1") > alpha); // premise: Nxh4 beats the bound

	const int score = fix.quiesce_node(alpha, GameValues::Search_Init, AIPerlexTestFixture::QSEARCH_BUDGET,
	                                   /*ply=*/0);
	CHECK(score > alpha);
}

TEST_CASE("Qsearch - a capture that enters a scaled endgame class is not pruned", "[search][qsearch]")
{
	// The mirror direction, and the one a pawn-based guard cannot catch: the parent still
	// HAS a pawn. Rxa2 kills Black's last pawn and lands in the scaled K+R vs K+R+N class,
	// and because scaling pulls a score toward zero, that is a large gain for the side
	// behind.
	AIPerlexTestFixture fix("8/8/8/3k4/7r/5n2/p7/R1K5 w - - 0 1");
	REQUIRE_FALSE(fix.board_.InCheck());

	const int alpha = pruning_threshold_alpha(fix, ePiece::WHITE_PAWN);
	INFO("stand_pat = " << fix.evaluate() << ", alpha = " << alpha);
	REQUIRE(capture_value("8/8/8/3k4/7r/5n2/R7/2K5 b - - 0 1") > alpha); // premise: Rxa2 beats the bound

	const int score = fix.quiesce_node(alpha, GameValues::Search_Init, AIPerlexTestFixture::QSEARCH_BUDGET,
	                                   /*ply=*/0);
	CHECK(score > alpha);
}

TEST_CASE("Qsearch - a capture that enters the wrong-bishop fortress is not pruned", "[search][qsearch]")
{
	// Kxb7 takes the knight and leaves White with the wrong-coloured bishop and a rook pawn
	// against a bare king -- a dead draw, and Black's only way to avoid losing. Pawns are on
	// the board here too.
	AIPerlexTestFixture fix("k7/1N6/8/P1K1B3/8/8/8/8 b - - 0 1");
	REQUIRE_FALSE(fix.board_.InCheck());

	const int alpha = pruning_threshold_alpha(fix, ePiece::WHITE_KNIGHT);
	INFO("stand_pat = " << fix.evaluate() << ", alpha = " << alpha);
	REQUIRE(capture_value("8/1k6/8/P1K1B3/8/8/8/8 w - - 0 1") > alpha); // premise: Kxb7 beats the bound

	const int score = fix.quiesce_node(alpha, GameValues::Search_Init, AIPerlexTestFixture::QSEARCH_BUDGET,
	                                   /*ply=*/0);
	CHECK(score > alpha);
}

TEST_CASE("Qsearch - the fortress is guarded however many rook pawns it has", "[search][qsearch]")
{
	// Same transition as the case above, with four rook pawns and a spare bishop. Those put
	// eight men on the board while leaving the defender a bare king, which is why the guard
	// counts the smaller side rather than the men: a man count admits this position and then
	// prunes Kxb7, whose true value is the draw.
	AIPerlexTestFixture fix("8/kB6/8/P1K5/P7/P7/P2B4/8 b - - 0 1");
	REQUIRE_FALSE(fix.board_.InCheck());

	const int alpha = pruning_threshold_alpha(fix, ePiece::WHITE_BISHOP);
	INFO("stand_pat = " << fix.evaluate() << ", alpha = " << alpha);
	REQUIRE(capture_value("8/1k6/8/P1K5/P7/P7/P2B4/8 w - - 0 1") > alpha); // premise: Kxb7 beats the bound

	const int score = fix.quiesce_node(alpha, GameValues::Search_Init, AIPerlexTestFixture::QSEARCH_BUDGET,
	                                   /*ply=*/0);
	CHECK(score > alpha);
}

TEST_CASE("Qsearch - delta pruning is still enabled at the guard's boundary", "[search][qsearch]")
{
	// The complement of the cases above, and asserted BEHAVIOURALLY -- by the edges the pruner
	// stops the search visiting -- rather than by counting men in a fixture. At exactly
	// MATERIAL_PRUNING_MIN_PIECES a side the pruner must still fire, or the guard has quietly
	// switched quiescence pruning off across the endgame.
	//
	// A move surviving cannot show this: in an unscaled position the delta bound is an
	// over-estimate by construction, so no capture ever beats it and the score is the same
	// either way. The node count is the only visible difference.
	//
	// Four men a side, Rxd8 available and undefended. Alpha sits above its delta bound, so the
	// pruner discards it; a margin large enough to make the bound unreachable is the off switch.
	const char* fen = "3r2k1/5pp1/8/8/8/8/5PP1/3R2K1 w - - 0 1";
	const int alpha = 800;

	AIPerlexTestFixture on(fen);
	REQUIRE_FALSE(on.board_.InCheck());
	on.quiesce_node(alpha, GameValues::Search_Init, AIPerlexTestFixture::QSEARCH_BUDGET, /*ply=*/0);

	AIPerlexTestFixture off(fen);
	off.set_delta_pruning_margin(100000);
	off.quiesce_node(alpha, GameValues::Search_Init, AIPerlexTestFixture::QSEARCH_BUDGET, /*ply=*/0);

	INFO("qnodes with pruning = " << on.qnodes() << ", without = " << off.qnodes());
	CHECK(on.qnodes() < off.qnodes());
}

TEST_CASE("Qsearch - the guard is still off one man below its boundary", "[search][qsearch]")
{
	// Pins MATERIAL_PRUNING_MIN_PIECES from BELOW. Every other case here has a smaller side of
	// one or two men, so lowering the constant to three would leave the whole suite green while
	// breaking the margin the proof relies on.
	//
	// Three men a side, and Nxh4 reaches K+R+N vs K+R -- a scaled class one capture away, which
	// is exactly the configuration the threshold exists to keep pruning away from. Alpha sits
	// above the delta bound, so a node that prunes returns its stand-pat untouched.
	//
	// Nxh4 must be the ONLY capture: any second one whose gain clears the bound is searched
	// whatever the guard does, and the case stops discriminating. Black's rook sits on c8 for
	// that reason, out of reach of both white pieces.
	AIPerlexTestFixture fix("2r1k3/8/8/8/7b/5N2/8/R2K4 w - - 0 1");
	REQUIRE_FALSE(fix.board_.InCheck());

	const int stand_pat = fix.evaluate();
	const int alpha = pruning_threshold_alpha(fix, ePiece::WHITE_BISHOP);
	const int score = fix.quiesce_node(alpha, GameValues::Search_Init, AIPerlexTestFixture::QSEARCH_BUDGET,
	                                   /*ply=*/0);

	INFO("stand_pat = " << stand_pat << ", alpha = " << alpha << ", qsearch = " << score);
	CHECK(score > stand_pat);
}

TEST_CASE("Qsearch - SEE does not discard a sacrifice into a drawn class", "[search][qsearch]")
{
	// Rxd3 is SEE-negative -- a rook for a knight -- and is the only drawing resource: after
	// Nxd3 the position is K vs K+N, which cannot mate. SEE is a pure-material test, so near
	// a scaled class it discards exactly the sacrifices whose value IS the class change.
	// This case needs no scale factors; the exact-draw classes alone produce it.
	AIPerlexTestFixture fix("4k3/8/8/8/1n6/3n4/8/3R2K1 w - - 0 1");
	REQUIRE_FALSE(fix.board_.InCheck());

	const int stand_pat = fix.evaluate();
	const int score = fix.quiesce_node(-GameValues::Search_Init, GameValues::Search_Init,
	                                   AIPerlexTestFixture::QSEARCH_BUDGET, /*ply=*/0);

	INFO("stand_pat = " << stand_pat << ", qsearch = " << score);
	REQUIRE(stand_pat < 0); // premise: standing pat loses, so reaching the draw is an improvement
	CHECK(score >= 0);
}

// ============================================================================
// SEE pruning margin
// ============================================================================
// Each position has exactly one capture, with a hand-computed SEE of -margin. Delta pruning cannot
// fire: alpha only rises to the stand-pat, and the capture wins material. A capture kept is searched
// and counted; a pruned one leaves the node with no searched edge at all.

namespace {
	int64_t qnodes_at_see_margin(const char* fen, int margin)
	{
		AIPerlexTestFixture fix(fen);
		REQUIRE_FALSE(fix.board_.InCheck());
		fix.set_see_pruning_margin(margin);
		fix.quiesce_node(-GameValues::Search_Init, GameValues::Search_Init, AIPerlexTestFixture::QSEARCH_BUDGET,
		                 /*ply=*/0);
		return fix.qnodes();
	}
} // namespace

TEST_CASE("Qsearch - SEE pruning keeps a capture losing exactly the margin", "[search][qsearch]")
{
	SECTION("SEE -100: Rxd5 exd5 Qxd5, the queen x-raying through the rook")
	{
		const char* fen = "6k1/5ppp/4p3/3n4/8/3R4/3Q1PPP/6K1 w - - 0 1";
		CHECK(qnodes_at_see_margin(fen, 100) > 0);
		CHECK(qnodes_at_see_margin(fen, 99) == 0);
	}
	SECTION("SEE -200: Rxd5 cxd5, the exchange lost")
	{
		const char* fen = "6k1/5ppp/2p5/3n4/8/8/5PPP/3R2K1 w - - 0 1";
		CHECK(qnodes_at_see_margin(fen, 200) > 0);
		CHECK(qnodes_at_see_margin(fen, 199) == 0);
	}
}

TEST_CASE("Qsearch - SEE pruning never drops a capture-promotion", "[search][qsearch]")
{
	// b7xa8 is the only move: Bb8 blocks the push, and Ra2 retakes on a8. Every promotion piece
	// still clears SEE +200, so the node searches at least one edge at any margin.
	const char* fen = "nb6/1P3ppk/8/8/8/8/r4PPP/4K3 w - - 0 1";
	for (const int margin : {0, 100, 200}) {
		INFO("margin = " << margin);
		CHECK(qnodes_at_see_margin(fen, margin) > 0);
	}
}

TEST_CASE("MoveHelper - DeltaGain bounds the material a move can win", "[search][qsearch]")
{
	Board board("7k/8/8/8/r7/8/3p4/3KR3 w - - 0 1");
	const Move kingTakesPawn = MoveFormatter::FromUCI("d1d2", board);
	// The bound is the pawn itself, not the pawn minus a sixteenth of the king.
	CHECK(MoveHelper::DeltaGain(kingTakesPawn, board.GetEffectiveMovPiece(kingTakesPawn),
	                            board.GetCapturedPiece(kingTakesPawn)) == 100);

	// A promotion is worth the piece it becomes less the pawn it consumes, and a
	// capture-promotion adds the captured piece on top.
	Board promo("r3k3/1P6/8/8/8/8/8/4K3 w - - 0 1");
	const Move queenPromo = MoveFormatter::FromUCI("b7b8q", promo);
	CHECK(MoveHelper::DeltaGain(queenPromo, promo.GetEffectiveMovPiece(queenPromo),
	                            promo.GetCapturedPiece(queenPromo)) == 800);

	// 200, not the ">= 800" the old delta-pruning comment claimed for all promotions.
	const Move knightPromo = MoveFormatter::FromUCI("b7b8n", promo);
	CHECK(MoveHelper::DeltaGain(knightPromo, promo.GetEffectiveMovPiece(knightPromo),
	                            promo.GetCapturedPiece(knightPromo)) == 200);

	const Move queenPromoCapture = MoveFormatter::FromUCI("b7a8q", promo);
	CHECK(MoveHelper::DeltaGain(queenPromoCapture, promo.GetEffectiveMovPiece(queenPromoCapture),
	                            promo.GetCapturedPiece(queenPromoCapture)) == 800 + 500);

	// A quiet move wins nothing.
	const Move quiet = MoveFormatter::FromUCI("e1e2", promo);
	CHECK(MoveHelper::DeltaGain(quiet, promo.GetEffectiveMovPiece(quiet), promo.GetCapturedPiece(quiet)) == 0);
}

// ============================================================================
// Delta pruning fail-low bound
// ============================================================================
// A delta-pruned move is known only to stay below the alpha it was pruned under, so a node that
// pruned one and failed low may claim no less than that move's optimistic bound plus one. A claim
// down at the stand-pat is taken as a cutoff by a later visit at a lower alpha, one that would
// search the move: #1138, where it hid WAC-004's hxg6#.

namespace {
	// WAC-004 after Qxh7+ Kxh7. White's only captures are hxg6# and Bxg6+, both taking a pawn, so
	// one delta bound covers both.
	constexpr const char* kWac004AfterKxh7 = "r1bq2r1/pp3pbk/2p1p1p1/7P/3P4/2PB1N2/PP3PPR/2KR4 w - - 0 2";

	// The optimistic bound delta pruning compares with alpha for a pawn capture. Valid only with
	// quiescence correction off, so that the stand-pat the search reads is evaluate().
	int pawn_capture_delta_bound(const AIPerlexTestFixture& fix)
	{
		return fix.evaluate() + g_iPieceValues[ePiece::WHITE_PAWN >> 1] + fix.delta_pruning_margin();
	}
} // namespace

TEST_CASE("Qsearch - a delta-pruned fail-low claims one above the pruned move's bound", "[search][qsearch][tt]")
{
	AIPerlexTestFixture fix(kWac004AfterKxh7);
	REQUIRE_FALSE(fix.board_.InCheck());
	fix.set_correction_history_qsearch(false);

	const int bound = pawn_capture_delta_bound(fix);
	const int alpha = bound + 300; // far enough above the bound to prune both captures
	const int64_t qnodes_before = fix.qnodes();
	const int score = fix.quiesce_node(alpha, alpha + 1, AIPerlexTestFixture::QSEARCH_BUDGET, /*ply=*/0);

	INFO("stand_pat = " << fix.evaluate() << ", bound = " << bound << ", qsearch = " << score);
	REQUIRE(fix.qnodes() == qnodes_before); // premise: both captures were pruned, none searched
	CHECK(score == bound + 1);
	CHECK(score <= alpha); // still a fail low

	// Checked apart from the return, so a fix that floors one but not the other fails here.
	const auto entry = fix.probe_tt(/*ply=*/0);
	REQUIRE(entry.has_value());
	CHECK(entry->phase == SearchPhase::QUIESCENCE);
	CHECK(entry->bound == BoundType::UPPER);
	CHECK(entry->depth == AIPerlexTestFixture::QSEARCH_BUDGET);
	CHECK(entry->value == bound + 1);
}

TEST_CASE("Qsearch - a lower-alpha revisit searches a move the first visit delta-pruned", "[search][qsearch][tt]")
{
	// The cross-window reuse #1138 hit, in one thread. At alpha == bound the delta test no longer
	// prunes hxg6#, so the revisit must search it rather than cut on the first visit's UPPER. A
	// floor at the bound itself, without the + 1, would still cut here.
	AIPerlexTestFixture fix(kWac004AfterKxh7);
	REQUIRE_FALSE(fix.board_.InCheck());
	fix.set_correction_history_qsearch(false);

	const int bound = pawn_capture_delta_bound(fix);
	fix.quiesce_node(bound + 300, bound + 301, AIPerlexTestFixture::QSEARCH_BUDGET, /*ply=*/0);
	const int64_t qnodes_after_first = fix.qnodes();

	const int score = fix.quiesce_node(bound, bound + 1, AIPerlexTestFixture::QSEARCH_BUDGET, /*ply=*/0);

	INFO("stand_pat = " << fix.evaluate() << ", bound = " << bound << ", qsearch = " << score);
	CHECK(fix.qnodes() > qnodes_after_first);
	CHECK(score == bound + 1); // beta: hxg6# fails high, and qsearch fails hard
}

// ============================================================================
// Legal quiescence while in check
// ============================================================================
// A side to move in check may not decline to move, so quiescence cannot settle
// such a node by standing pat, and a capture-only move list cannot answer it:
// blocks and king walks are evasions too. Each case below is a position where
// the capture-only, stand-pat-first version returns a different answer.

TEST_CASE("Qsearch - in check, stand-pat cannot cut off and mate is seen", "[search][qsearch]")
{
	// White is two knights up and in check from Ra1; f2/g2/h2 are its own pawns and
	// f1/h1 are covered along the rank, so it is mate. Neither knight can reach the
	// first rank. Standing pat here returns a winning score for a lost position.
	AIPerlexTestFixture fix("7k/8/8/NN6/8/8/5PPP/r5K1 w - - 0 1");
	REQUIRE(fix.board_.InCheck());
	REQUIRE(fix.count_legal_moves() == 0);

	constexpr int beta = 100;
	// The precondition that makes this test meaningful: stand-pat would have cut off.
	REQUIRE(fix.evaluate() >= beta);

	const int ply = 3;
	CHECK(fix.quiesce_node(-GameValues::Search_Init, beta, AIPerlexTestFixture::QSEARCH_BUDGET, ply) ==
	      -GameValues::Mate + ply);
}

// The assertion that carries these three is the TT's stored best move: it names the
// evasion the node actually searched. "Not mate" alone is not enough — the capture-only
// version returns stand-pat here, which is also not mate, so such a test passes on the
// very behaviour it is meant to reject.

TEST_CASE("Qsearch - in check, a quiet king evasion is found", "[search][qsearch]")
{
	// Ra1 checks along the rank; every escape is a quiet king step off it, and no
	// capture exists. A capture-only generator sees an empty list here.
	AIPerlexTestFixture fix("7k/8/8/8/8/8/8/r5K1 w - - 0 1");
	REQUIRE(fix.board_.InCheck());
	REQUIRE(fix.count_legal_moves() > 0);

	const int ply = 2;
	const int score =
	    fix.quiesce_node(-GameValues::Search_Init, GameValues::Search_Init, AIPerlexTestFixture::QSEARCH_BUDGET, ply);
	CHECK(score > -GameValues::Mate_Threshold);

	const auto entry = fix.probe_tt(ply);
	REQUIRE(entry.has_value());
	REQUIRE_FALSE(entry->best_move.is_null());
	// Only the king can move, so whichever escape was chosen must start on g1.
	CHECK(entry->best_move.from() == g1);
}

TEST_CASE("Qsearch - in check, a quiet blocking evasion is found and refuted", "[search][qsearch]")
{
	// Ra1 checks along the rank, the king is walled in by its own pawns, and the only
	// legal reply is the quiet interposition Rd7-d1 — a move no capture-only generator
	// produces. The block does not save the game: Rxd1 renews the check with nothing left
	// to interpose. Both halves of that line are needed to see it, so this case fails
	// under either change alone — a capture-only evasion list never finds Rd1, and a
	// pawn-only capture list never finds the officer recapture that mates.
	AIPerlexTestFixture fix("7k/3R4/8/8/8/8/5PPP/r5K1 w - - 0 1");
	REQUIRE(fix.board_.InCheck());
	REQUIRE(fix.count_legal_moves() == 1);

	const int ply = 2;
	const int score =
	    fix.quiesce_node(-GameValues::Search_Init, GameValues::Search_Init, AIPerlexTestFixture::QSEARCH_BUDGET, ply);
	CHECK(score == -GameValues::Mate + ply + 2);

	const auto entry = fix.probe_tt(ply);
	REQUIRE(entry.has_value());
	REQUIRE_FALSE(entry->best_move.is_null());
	CHECK(MoveFormatter::ToUCI(entry->best_move) == "d7d1");
}

TEST_CASE("Qsearch - in check, a capturing evasion is still found", "[search][qsearch]")
{
	// Ne2 checks the boxed-in king and a knight check cannot be blocked, so Re7xe2 is
	// the only legal reply. This is the one evasion shape the old generator could see;
	// it must survive the switch to a full evasion list.
	AIPerlexTestFixture fix("7k/4R3/8/8/8/8/4nPPP/5RKR w - - 0 1");
	REQUIRE(fix.board_.InCheck());
	REQUIRE(fix.count_legal_moves() == 1);

	const int ply = 2;
	const int score =
	    fix.quiesce_node(-GameValues::Search_Init, GameValues::Search_Init, AIPerlexTestFixture::QSEARCH_BUDGET, ply);
	CHECK(score > -GameValues::Mate_Threshold);

	const auto entry = fix.probe_tt(ply);
	REQUIRE(entry.has_value());
	REQUIRE_FALSE(entry->best_move.is_null());
	CHECK(MoveFormatter::ToUCI(entry->best_move) == "e7e2");
}

TEST_CASE("Qsearch - an in-check line that repeats the root scores as a draw", "[search][qsearch][repetition]")
{
	// The termination case the in-check path introduced. White's king is checked along the
	// rank, steps off it, and the rook re-checks on the next rank — a quiet evasion answered
	// by a quiet check, with no capture anywhere. Four plies later the position is the root
	// again, and nothing about the material has changed, so this can go on forever.
	//
	// Removing either the FEN-setup seeding of the repetition history or quiescence's
	// check_draws call makes this return -572 — the static evaluation of a position that is
	// still in check, which is exactly the failure mode being guarded against.
	//
	// It does NOT pin the third part, widening the in-search bound to admit the root: with
	// that reverted the same draw is found one cycle deeper, between two in-search
	// positions, and the score is still 0. That half is covered by the tactical suite
	// instead, where without it the engine shuffles a knight rather than winning a queen
	// (WAC-008, 35/36).
	AIPerlexTestFixture fix("7k/8/8/8/8/8/8/r6K w - - 0 1");
	REQUIRE(fix.board_.InCheck());

	const int score =
	    fix.quiesce_after({"h1h2", "a1a2", "h2h1", "a2a1"}, -GameValues::Search_Init, GameValues::Search_Init);
	CHECK(score == GameValues::Draw);
}

TEST_CASE("Qsearch - out of check, the stand-pat cutoff is unchanged", "[search][qsearch]")
{
	// The untouched path: quiet position, evaluation above beta, so the node stands pat
	// and returns beta without generating anything. The queen sits on b1, not a1: from a1
	// it would check the black king on h8, and a FEN whose side-not-to-move is in check is
	// rejected outright by Board::setup_from_fen_impl, leaving an empty board behind.
	AIPerlexTestFixture fix("7k/8/8/8/8/8/8/1Q4K1 w - - 0 1");
	REQUIRE_FALSE(fix.board_.InCheck());

	constexpr int beta = 100;
	REQUIRE(fix.evaluate() >= beta);

	CHECK(fix.quiesce_node(-GameValues::Search_Init, beta, AIPerlexTestFixture::QSEARCH_BUDGET, /*ply=*/0) == beta);
}

// ============================================================================
// Quiescence TT depth: remaining budget, not plies consumed
// ============================================================================
// The transposition table's depth field means "search still to come" on the main
// path, and quiescence now writes the same unit. Both tests enter through pvs() so
// that the budget is the one the search hands out: with plies counted as consumed
// instead, the first would see 0 stored at a fresh node, and the second would reuse
// an entry produced with almost no search left.

TEST_CASE("Qsearch - a fresh node stores its remaining budget as the entry depth", "[search][qsearch][tt]")
{
	// A quiet position, so the node stands pat and stores without recursing: the entry's
	// depth is then exactly the budget pvs() handed the node.
	AIPerlexTestFixture fix("7k/8/8/8/8/8/8/1Q4K1 w - - 0 1");

	fix.quiesce_via_pvs(-GameValues::Search_Init, GameValues::Search_Init, /*ply=*/0);

	const auto entry = fix.probe_tt(/*ply=*/0);
	REQUIRE(entry.has_value());
	CHECK(entry->phase == SearchPhase::QUIESCENCE);
	CHECK(entry->depth == AIPerlexTestFixture::QSEARCH_BUDGET);
}

TEST_CASE("Qsearch - an entry with less remaining budget does not satisfy a fresh node", "[search][qsearch][tt]")
{
	// A value no evaluation of this position could produce, so returning it proves the entry
	// was reused rather than the node re-searched.
	constexpr int16_t planted = 12'345;
	const std::string quiet_position = "7k/8/8/8/8/8/8/1Q4K1 w - - 0 1";

	SECTION("insufficient entry is ignored")
	{
		AIPerlexTestFixture fix(quiet_position);
		fix.store_qsearch_entry(planted, /*qsearch_budget=*/1, /*ply=*/0);

		const int score = fix.quiesce_via_pvs(-GameValues::Search_Init, GameValues::Search_Init, /*ply=*/0);

		CHECK(score != planted);
	}

	SECTION("sufficient entry is reused")
	{
		AIPerlexTestFixture fix(quiet_position);
		fix.store_qsearch_entry(planted, AIPerlexTestFixture::QSEARCH_BUDGET, /*ply=*/0);

		const int score = fix.quiesce_via_pvs(-GameValues::Search_Init, GameValues::Search_Init, /*ply=*/0);

		CHECK(score == planted);
	}

	SECTION("an entry from an exhausted in-check chain is ignored")
	{
		// In check the budget is bypassed, so a chain of evasions drives it negative and the
		// entries it stores carry negative depths. This pins the contract for that range
		// rather than reproducing a past defect: under plies-consumed those entries carried
		// the *largest* depths in the table, so the situation this rules out could not arise
		// in the same shape, and reverting the unit does not fail this section.
		AIPerlexTestFixture fix(quiet_position);
		fix.store_qsearch_entry(planted, /*qsearch_budget=*/-5, /*ply=*/0);

		const int score = fix.quiesce_via_pvs(-GameValues::Search_Init, GameValues::Search_Init, /*ply=*/0);

		CHECK(score != planted);
	}
}

TEST_CASE("Qsearch - the root of a check chain records its full budget", "[search][qsearch][tt]")
{
	// A lone rook checking a cornered king: every evasion is quiet, so the chain runs on the
	// in-check path that ignores the budget. The chain's own entries carry negative budgets;
	// this pins the root, which is the only one of them reachable by key from here.
	AIPerlexTestFixture fix("7k/8/8/8/8/8/8/r6K w - - 0 1");
	REQUIRE(fix.board_.InCheck());

	fix.quiesce_via_pvs(-GameValues::Search_Init, GameValues::Search_Init, /*ply=*/0);

	const auto entry = fix.probe_tt(/*ply=*/0);
	REQUIRE(entry.has_value());
	CHECK(entry->phase == SearchPhase::QUIESCENCE);
	// The root of the chain still holds its full budget; the entries below it are the negative
	// ones, and they are unreachable from here without walking the tree. What this pins is that
	// the root is not itself recorded as exhausted.
	CHECK(entry->depth == AIPerlexTestFixture::QSEARCH_BUDGET);
}

// --- Quiescence in-check ordering --------------------------------------------------------
//
// Position: black to move, in check from Re1 down the open e-file. The evasions are
//   Qa5xe1          — a capture of the attacker
//   Qa5-e5          — an interposition, quiet
//   Ke8-d8/f8/d7/f7 — king evasions, quiet
//
// Under the capture-only MVV-LVA sort these tests replaced, a quiet move scored
// -PieceHelper::Value(mover) / 16. The king is worth 10000 (defines.h) against the queen's
// 900, so every king evasion scored -625 to the queen's -56 and sorted below it — the move
// most likely to be best searched last.
static constexpr const char* kRookChecksAlongOpenFile = "4k3/8/8/q7/8/8/8/4R1K1 b - - 0 1";

TEST_CASE("Search - in check, a king evasion with history outranks a quiet interposition", "[search][qsearch]")
{
	AIPerlexTestFixture fix(kRookChecksAlongOpenFile);
	REQUIRE(fix.board_.InCheck());

	// What a real beta cutoff on the king walk would have left in the history table.
	fix.seed_history("e8f7", /*depth=*/4);

	const std::vector<std::string> order = fix.quiescence_order();
	const auto king_walk = std::find(order.begin(), order.end(), "e8f7");
	const auto interposition = std::find(order.begin(), order.end(), "a5e5");

	REQUIRE(king_walk != order.end());
	REQUIRE(interposition != order.end());

	// The point: history decides between two quiet evasions, so the king walk
	// is no longer sunk below the queen purely for being the heavier piece.
	CHECK(king_walk < interposition);
}

TEST_CASE("Search - in check, capturing the attacker is still ordered first", "[search][qsearch]")
{
	AIPerlexTestFixture fix(kRookChecksAlongOpenFile);
	REQUIRE(fix.board_.InCheck());

	// Seeded hard enough that a scorer consulting history for captures too would be caught.
	fix.seed_history("e8f7", /*depth=*/64);

	const std::vector<std::string> order = fix.quiescence_order();
	REQUIRE_FALSE(order.empty());

	// Winning captures outrank every quiet regardless of history — ScoreMoves scores them in
	// a tier above it, and history is only consulted on the quiet branch.
	CHECK(order.front() == "a5e1");
}

// A contact check: the checking piece stands next to the king, so the king can take it. A knight
// checker never can — a knight does not attack the squares adjacent to it — so this class is
// rook, bishop, queen and pawn only.
//
// Kxe2 wins a whole rook and is plainly best. It is also the case that exposes what the LVA proxy
// does to a king capture: MoveHelper::Value scores a capture as victim - mover/16, and the king is
// worth 10000, so Kxe2 scores 500 - 625 = -125 and lands in ScoreMoves' *losing* capture tier,
// below every quiet evasion (history is capped non-negative).
TEST_CASE("Search - in check, capturing a contact checker outranks fleeing", "[search][qsearch]")
{
	AIPerlexTestFixture fix("4k3/8/8/8/8/8/4r3/4K3 w - - 0 1");
	REQUIRE(fix.board_.InCheck());

	const std::vector<std::string> order = fix.quiescence_order();
	const auto capture = std::find(order.begin(), order.end(), "e1e2");
	REQUIRE(capture != order.end());

	// Taking the rook must be searched before walking away from it.
	CHECK(capture == order.begin());
}

// Move generation is pseudo-legal: GenerateOfficerMoves masks the king's destinations against own
// pieces only, so a king capture of a DEFENDED piece reaches the sorter and is rejected later by
// DoMove. Ordering it first would put a move that cannot be played at the head of every such node.
//
// Ke1 is in check from Re2, which the d3 pawn defends, so Kxe2 is illegal. Rxe2 is legal and is the
// move to search first. Capped, Kxe2 scores 500 - 56 = 444 against Rxe2's 500 - 31 = 469; uncapped
// it would score 500 and displace it. Together with the contact-check test above this pins the cap
// from both sides: that test fails if the king's LVA weight is left at 10000, this one fails if it
// is dropped to nothing.
TEST_CASE("Search - in check, a legal capture outranks an illegal king capture", "[search][qsearch]")
{
	AIPerlexTestFixture fix("4k3/8/8/8/8/3p4/R3r3/4K3 w - - 0 1");
	REQUIRE(fix.board_.InCheck());

	const std::vector<std::string> order = fix.quiescence_order();

	// The illegal king capture really is in the list — otherwise this test proves nothing.
	REQUIRE(std::find(order.begin(), order.end(), "e1e2") != order.end());

	CHECK(order.front() == "a2e2");
}

TEST_CASE("Search - in check, SEE pruning cannot prune the only evasion", "[search][qsearch][see]")
{
	// White is in check from Ng3 and Rxg3 is the ONLY legal move. It is also a losing capture --
	// hxg3 recaptures, so SEE is 300 - 500 = -200 -- which is exactly the shape the out-of-check
	// prune discards. Pruning it here would leave no survivor, and an empty survivor set is what
	// quiescence reads as checkmate: the node would store a fabricated mate score EXACT into the
	// table. The `!in_check` term at the pruning site is the only thing preventing that, which is
	// why it is not behind see_pruning_enabled.
	AIPerlexTestFixture fix("1k6/8/8/8/3b3p/6n1/r7/6RK w - - 0 1");
	REQUIRE(fix.board_.InCheck());
	REQUIRE(fix.count_legal_moves() == 1);
	fix.set_see_pruning(true);

	const int score = fix.quiesce_node(-GameValues::Mate, GameValues::Mate, AIPerlexTestFixture::QSEARCH_BUDGET, 0);

	CHECK(score > -GameValues::Mate_Threshold);
}

TEST_CASE("Search - see_pruning_enabled actually reaches the quiescence loop", "[search][qsearch][see]")
{
	// Guards against the flag becoming dead code: a position whose only capture plainly loses
	// material must search fewer quiescence edges with pruning on. Rxd5 takes a defended knight
	// and exd5 recaptures, so SEE is 300 - 500 = -200. The defender has to be the e6 pawn: from
	// e7 it attacks d6 and f6, and the knight would be hanging rather than defended. The four
	// flank pawns bring White to exactly MATERIAL_PRUNING_MIN_PIECES, where SEE pruning runs; none
	// of them is reachable by a black piece, so White's only capture is still Rxd5.
	const char* fen = "4k3/6pp/4p3/3n4/8/8/PP6/3RK3 w - - 0 1";

	AIPerlexTestFixture off(fen);
	off.set_see_pruning(false);
	off.quiesce_node(-GameValues::Mate, GameValues::Mate, AIPerlexTestFixture::QSEARCH_BUDGET, 0);

	AIPerlexTestFixture on(fen);
	on.set_see_pruning(true);
	on.quiesce_node(-GameValues::Mate, GameValues::Mate, AIPerlexTestFixture::QSEARCH_BUDGET, 0);

	CHECK(on.qnodes() < off.qnodes());
}

TEST_CASE("Search - out of check, quiescence still orders captures by MVV-LVA", "[search][qsearch]")
{
	// White to move, not in check. Two captures of the d5 pawn are available: exd5 takes with
	// a pawn, Qxd5 with the queen. MVV-LVA prefers the cheaper attacker for the same victim.
	AIPerlexTestFixture fix("4k3/8/8/3p4/4P3/8/8/3QK3 w - - 0 1");
	REQUIRE_FALSE(fix.board_.InCheck());

	const std::vector<std::string> order = fix.quiescence_order();
	REQUIRE(order.size() >= 2);
	CHECK(order.front() == "e4d5");
}

// ============================================================================
// Terminal states at the quiescence horizon
// ============================================================================
// In check, the node generates every evasion, so an empty survivor set is checkmate and the node
// says so. Out of check it generates captures only: an empty list carries no information about
// legality, and a stalemate at the horizon keeps the static score of a position that is a draw.
// Mop-up makes that concrete -- it pays the winning king for closing on the loser, including the
// step that takes the last escape square away.

// Whether the side to move has a move that survives DoMove(). ComputeLegalMoves() is
// pseudo-legal at the edges, so DoMove() is what decides, exactly as the search does.
static bool has_legal_move(const Board& position)
{
	Board copy = position;
	MoveList ml;
	MoveGenerator::ComputeLegalMoves(copy, ml);

	for (const auto& move : ml) {
		if (copy.DoMove(move)) {
			copy.UndoMove(move);
			return true;
		}
	}
	return false;
}

TEST_CASE("Qsearch - a stalemated quiet node is a draw, not a static win", "[search][qsearch]")
{
	// KQ vs K with the black king on a1: Kc1 covers b1 and b2, Qf2 covers the second rank.
	// Black is not in check and has no move, and no capture exists for the node to generate.
	AIPerlexTestFixture fix("8/8/8/8/8/8/5Q2/k1K5 b - - 1 1");
	REQUIRE_FALSE(fix.board_.InCheck());
	REQUIRE(fix.count_legal_moves() == 0);

	const int stand_pat = fix.evaluate();
	const int score = fix.quiesce_node(-GameValues::Search_Init, GameValues::Search_Init,
	                                   AIPerlexTestFixture::QSEARCH_BUDGET, /*ply=*/0);

	INFO("stand_pat = " << stand_pat << ", qsearch = " << score);
	REQUIRE(stand_pat < -500); // premise: the static score is a lost queen, not a draw
	CHECK(score == GameValues::Draw);
}

TEST_CASE("Qsearch - a mated bare king is a mate, not a stalemate draw", "[search][qsearch]")
{
	// The gate's negative case: a bare king with no legal move is stalemate only out of check.
	// Qg7 mates -- it is defended by Kg6, and it covers g8 and h7 -- so a probe that ran here, or a
	// caller that dropped the !in_check guard, would turn a won game into a draw.
	AIPerlexTestFixture fix("7k/6Q1/6K1/8/8/8/8/8 b - - 0 1");
	REQUIRE(fix.board_.InCheck());
	REQUIRE(fix.count_legal_moves() == 0);

	const int score = fix.quiesce_node(-GameValues::Search_Init, GameValues::Search_Init,
	                                   AIPerlexTestFixture::QSEARCH_BUDGET, /*ply=*/0);

	INFO("qsearch = " << score);
	CHECK(score == -GameValues::Mate);
}

TEST_CASE("Qsearch - a quiet node one escape square short of stalemate keeps its score", "[search][qsearch]")
{
	// The control for the case above, and the reason the probe has to be exact rather than a
	// material heuristic: the same men, the black king one file across, and b1 still free.
	// A node that answered "bare king, close to the enemy king, no captures" with a draw would
	// throw away a won queen here.
	AIPerlexTestFixture fix("8/8/8/8/8/8/5Q2/k2K4 b - - 1 1");
	REQUIRE_FALSE(fix.board_.InCheck());
	REQUIRE(fix.count_legal_moves() > 0);

	const int score = fix.quiesce_node(-GameValues::Search_Init, GameValues::Search_Init,
	                                   AIPerlexTestFixture::QSEARCH_BUDGET, /*ply=*/0);

	INFO("qsearch = " << score);
	CHECK(score < -500);
}

TEST_CASE("Qsearch - a depth-1 search does not play into stalemate", "[search][qsearch]")
{
	// The end-to-end case: at depth 1 every root move is settled by quiescence, so a horizon
	// that cannot see stalemate makes Kd1-c1 -- which throws the win away -- the best-scoring
	// move on the board, three centipawns of mop-up ahead of the alternatives.
	AIPerlexTestFixture fix("8/8/8/8/8/8/5Q2/k2K4 w - - 0 1");

	const Move best = fix.search_to_depth(1);
	REQUIRE_FALSE(best.is_null());

	Board after = fix.board_;
	REQUIRE(after.DoMove(best));

	INFO("depth-1 best move = " << MoveFormatter::ToUCI(best));
	CHECK((after.InCheck() || has_legal_move(after)));
}

// ============================================================================
// Static evaluation in the TT entry
// ============================================================================

TEST_CASE("Qsearch - a stand-pat node stores its static eval", "[search][qsearch][tt]")
{
	AIPerlexTestFixture fix("7k/8/8/8/8/8/8/1Q4K1 w - - 0 1");

	fix.quiesce_via_pvs(-GameValues::Search_Init, GameValues::Search_Init, /*ply=*/0);

	const auto entry = fix.probe_tt(/*ply=*/0);
	REQUIRE(entry.has_value());
	CHECK(entry->static_eval == fix.evaluate());
}

TEST_CASE("Qsearch - a dead-draw node stores no static eval", "[search][qsearch][tt]")
{
	// The dead-draw score is contempt, which the key does not carry, so it is never stored.
	AIPerlexTestFixture fix("7k/8/8/8/8/8/8/1N4K1 w - - 0 1");
	REQUIRE(fix.evaluate() == GameValues::Draw);

	fix.quiesce_via_pvs(-GameValues::Search_Init, GameValues::Search_Init, /*ply=*/0);

	const auto entry = fix.probe_tt(/*ply=*/0);
	REQUIRE(entry.has_value());
	CHECK(entry->static_eval == kNoStaticEval);
}

TEST_CASE("Qsearch - stand-pat is served from the probed entry's eval", "[search][qsearch][tt]")
{
	// No captures, so the node returns its stand-pat; a value no evaluation of this position gives
	// proves it came from the entry. The entry's budget is too low for its bound to be used.
	constexpr int16_t planted = 1'234;
	AIPerlexTestFixture fix("7k/8/8/8/8/8/8/1Q4K1 w - - 0 1");
	REQUIRE(fix.evaluate() != planted);
	fix.store_eval_only_entry(planted);

	CHECK(fix.quiesce_via_pvs(-GameValues::Search_Init, GameValues::Search_Init, /*ply=*/0) == planted);
}
