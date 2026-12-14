#include "EvalTestFixture.h"

// The side-to-move term, off by default: every case here configures it.

namespace {
	constexpr int kTempo = 20;

	// The same position with the other side to move.
	std::string FlipSideToMove(std::string fen)
	{
		const auto side = fen.find(' ') + 1;
		fen[side] = (fen[side] == 'w') ? 'b' : 'w';
		return fen;
	}
} // namespace

TEST_CASE("Eval - tempo: full at maximum phase, nothing at phase 0, blended between", "[eval]")
{
	struct PhaseCase {
		const char* fen;
		int phase;
		int bonus;
	};
	const PhaseCase c = GENERATE(PhaseCase{FEN_START, MAX_GAME_PHASE, kTempo},
	                             // A queen each is phase 8: 20 * 8 / 24 truncates to 6.
	                             PhaseCase{"3qk3/pppppppp/8/8/8/8/PPPPPPPP/3QK3 w - - 0 1", 8, 6},
	                             PhaseCase{"4k3/pppppppp/8/8/8/8/PPPPPPPP/4K3 w - - 0 1", 0, 0});
	CAPTURE(c.fen);

	const Evaluator off;
	const Evaluator on(kTempo);
	for (const std::string& fen : {std::string(c.fen), FlipSideToMove(c.fen)}) {
		CAPTURE(fen);
		const Board board(fen);
		REQUIRE(EvaluatorTestFixture::Phase(board) == c.phase);
		// Each score is relative to the mover, so the bonus raises it whichever side that is.
		CHECK(on.Evaluate(board) == off.Evaluate(board) + c.bonus);
	}
}

TEST_CASE("Eval - tempo: a position and its mirror still score equally", "[eval]")
{
	const char* fen = GENERATE(from_range(kSymmetryFens));
	CAPTURE(fen);

	const Evaluator eval(kTempo);
	CHECK(eval.Evaluate(Board(fen)) == eval.Evaluate(Board(MirrorFen(fen))));
}

TEST_CASE("Eval - tempo: the breakdown rows still reproduce the score", "[eval]")
{
	const char* fen = GENERATE(from_range(kSymmetryFens));
	const Evaluator eval(kTempo);

	for (const std::string& oriented : {std::string(fen), MirrorFen(fen)}) {
		CAPTURE(oriented);
		const Board board(oriented);
		const EvalBreakdown terms = eval.Breakdown(board);
		const bool white_to_move = board.GetCurrentColor() == WHITE;

		CHECK(terms.total == eval.Evaluate(board));
		CHECK(terms.total == (white_to_move ? terms.white_pov() : -terms.white_pov()));
		CHECK(terms.at(EvalTerm::Tempo, white_to_move ? BLACK : WHITE) == 0);
	}
}

TEST_CASE("Eval - tempo: the endgame scale shrinks it, and a dead draw ignores it", "[eval]")
{
	// Every scaled class is at a low phase, so only the largest bonus leaves enough to tell the orders apart.
	const Evaluator off;
	const Evaluator on(Evaluator::MAX_TEMPO_BONUS);

	SECTION("scaled")
	{
		const Board board(FEN_ROOK_AND_MINOR_VS_ROOK);
		const int scale = on.Breakdown(board).endgame_scale;
		REQUIRE(scale == EvaluatorTestFixture::RookAndMinorVsRookScale);
		const int bonus = on.Breakdown(board).at(EvalTerm::Tempo, board.GetCurrentColor());
		REQUIRE(bonus == Evaluator::MAX_TEMPO_BONUS * 5 / MAX_GAME_PHASE); // two rooks and a minor are phase 5

		// Within one centipawn, because the scale truncates the whole score, not each term.
		const int gained = on.Evaluate(board) - off.Evaluate(board);
		CHECK(std::abs(gained - bonus * scale / ENDGAME_SCALE_MAX) <= 1);
		CHECK(gained < bonus);
	}

	SECTION("dead draw")
	{
		// The REQUIRE keeps this honest: at phase 0 the term would be 0 and the CHECK would prove nothing.
		for (const char* fen : {"8/8/8/3k4/8/8/2NN4/3K4 w - - 0 1", "8/8/8/3k4/8/8/2NN4/3K4 b - - 0 1"}) {
			CAPTURE(fen);
			const Board board(fen);
			REQUIRE(on.Breakdown(board).at(EvalTerm::Tempo, board.GetCurrentColor()) > 0);
			CHECK(on.Evaluate(board) == GameValues::Draw);
		}
	}
}
