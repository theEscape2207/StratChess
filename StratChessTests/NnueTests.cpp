// NnueTests.cpp — the network evaluation: its scores, its accumulators over random play and inside a search,
// the bounds its integer arithmetic rests on, and the conversion to the search's centipawns.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "Board.h"
#include "Eval.h"
#include "MoveGenerator.h"
#include "MoveHelper.h"
#include "Nnue.h"
#include "SearchTestFixture.h"
#include "SearchTuningSchema.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <random>
#include <span>
#include <vector>

namespace {
	constexpr const char* kKiwipete = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";
	// White's pawns are stuck: the bishop does not cover their promotion square.
	constexpr const char* kFortress = "7k/8/8/7P/7P/7P/5K1P/1B6 w - - 0 1";

	bool is_castle(const Move& move)
	{
		return move.flags() == MoveFlags::KING_CASTLE || move.flags() == MoveFlags::QUEEN_CASTLE;
	}

	bool is_special(const Move& move)
	{
		return MoveHelper::IsPromote(move) || MoveHelper::IsEnPassant(move) || is_castle(move);
	}

	// Largest magnitude among count weights starting at index first of the embedded file.
	int max_magnitude(size_t first, size_t count)
	{
		const auto bytes = Nnue::NetworkBytes();
		int largest = 0;
		for (size_t i = first; i < first + count; ++i) {
			int16_t weight = 0;
			std::memcpy(&weight, &bytes[i * sizeof(weight)], sizeof(weight));
			largest = std::max(largest, std::abs(int{weight}));
		}
		return largest;
	}
} // namespace

TEST_CASE("Network scores match an independent reading of the file", "[nnue]")
{
	// Expected scores come from two separate Python readers of the network file.
	struct Row {
		const char* fen;
		int score;
	};
	static constexpr Row rows[] = {
	    {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 100},
	    {"rnb1kbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 1362},
	    {"rnb1kbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR b KQkq - 0 1", -1155},
	    {"r1bqkbnr/pppp1ppp/2n5/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R w KQkq - 2 3", 88},
	    {"8/5k2/8/8/8/2Q5/1K6/8 b - - 0 1", -1198},
	    {"8/5k2/8/8/8/2R5/1K6/8 b - - 0 1", -383},
	    {"8/5k2/8/8/8/2B5/1K6/3N4 b - - 0 1", -201},
	    {kFortress, 861},
	};
	Nnue::State state;
	for (const Row& row : rows) {
		INFO(row.fen);
		const Board board(row.fen);
		CHECK(Nnue::EvaluateReference(board) == row.score);
		CHECK(state.Evaluate(board) == row.score);
	}
}

TEST_CASE("Incremental accumulators equal a full recomputation over random play", "[nnue]")
{
	static constexpr const char* fens[] = {
	    "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
	    kKiwipete,
	    "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
	    "n1n5/PPPk4/8/8/8/8/4Kppp/5N1N b - - 0 1",
	    "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
	    "r3k2r/1P4P1/8/8/8/8/8/4K3 w kq - 0 1",
	};
	std::mt19937 rng(856); // NOLINT(bugprone-random-generator-seed): reproducible
	const auto chance = [&](unsigned percent) { return rng() % 100 < percent; };
	Nnue::State state; // one across every root: stale slots must never be served
	int compared = 0, castles = 0, en_passants = 0, promotions = 0, nulls = 0, rejected = 0, special_undos = 0;

	for (int game = 0; game < 60; ++game) {
		Board board(fens[static_cast<size_t>(game) % std::size(fens)]);
		std::vector<Move> played; // EmptyMove for a null move
		for (int step = 0; step < 200; ++step) {
			bool must_compare = false;
			if (!played.empty() && chance(35)) {
				const Move last = played.back();
				played.pop_back();
				must_compare = last == Move::EmptyMove() || is_special(last);
				special_undos += must_compare;
				if (last == Move::EmptyMove())
					board.UndoNullMove();
				else
					board.UndoMove(last);
			} else if (played.size() < 100 && !board.InCheck() && chance(8)) {
				board.DoNullMove();
				played.push_back(Move::EmptyMove());
				++nulls;
				must_compare = true;
			} else if (played.size() < 100) {
				MoveList moves;
				MoveGenerator::ComputeLegalMoves(board, moves);
				if (moves.size() == 0)
					continue;
				// Special moves are rare, so half the picks take one when there is one.
				Move move = moves[rng() % moves.size()];
				if (chance(50))
					for (const Move& m : moves)
						if (is_special(m))
							move = m;
				if (!board.DoMove(move)) {
					++rejected;
					must_compare = true;
				} else {
					played.push_back(move);
					castles += is_castle(move);
					en_passants += MoveHelper::IsEnPassant(move);
					promotions += MoveHelper::IsPromote(move);
					must_compare = is_special(move);
				}
			}
			// Otherwise not every step, so some evaluations replay several plies.
			if (must_compare || chance(30)) {
				INFO(board.ExtractFEN());
				REQUIRE(state.Evaluate(board) == Nnue::EvaluateReference(board));
				++compared;
			}
		}
	}

	// Guard against a vacuous pass.
	CHECK(compared > 3000);
	CHECK(castles > 10);
	CHECK(en_passants > 10);
	CHECK(promotions > 10);
	CHECK(nulls > 100);
	CHECK(rejected > 10);
	CHECK(special_undos > 50);
}

TEST_CASE("An accumulator slot overwritten at the same ply still patches correctly", "[nnue]")
{
	Nnue::State state;
	Board board(kKiwipete);
	MoveList moves;
	MoveGenerator::ComputeLegalMoves(board, moves);
	int siblings = 0;
	for (const Move& move : moves) {
		if (!board.DoMove(move))
			continue;
		// Slot 1 is overwritten by each sibling, and its child is then patched from it.
		REQUIRE(state.Evaluate(board) == Nnue::EvaluateReference(board));
		MoveList replies;
		MoveGenerator::ComputeLegalMoves(board, replies);
		for (const Move& reply : replies) {
			if (!board.DoMove(reply))
				continue;
			REQUIRE(state.Evaluate(board) == Nnue::EvaluateReference(board));
			board.UndoMove(reply);
			break;
		}
		board.UndoMove(move);
		++siblings;
	}
	CHECK(siblings > 40);
}

TEST_CASE("Every network score inside a search equals the full recomputation", "[nnue][search][smp]")
{
	const unsigned threads = GENERATE(1U, 4U);
	CAPTURE(threads);
	AIPerlexTestFixture fix(kKiwipete);
	SearchTuning tuning;
	tuning.nnue_enabled = true;
	REQUIRE_FALSE(fix.ai->SetTuning(tuning).has_value());
	fix.ai->SetThreads(threads);

	std::array<std::atomic<int64_t>, 4> compared{};
	std::atomic<int64_t> mismatches = 0;
	AIPerlexTestFixture::set_nnue_observer(*fix.ai, [&](const ThreadData& td, int raw) {
		compared.at(static_cast<size_t>(td.thread_id)).fetch_add(1);
		if (raw != Nnue::EvaluateReference(td.board))
			mismatches.fetch_add(1);
	});
	// Search() joins the helpers before it returns.
	const auto result = fix.result_to_depth(5);

	CHECK_FALSE(result.best_move.is_null());
	CHECK(mismatches == 0);
	CHECK(compared[0] > 0);
	if (threads > 1)
		CHECK(compared[1] + compared[2] + compared[3] > 0);
}

TEST_CASE("Network weights stay inside the bounds the integer arithmetic needs", "[nnue]")
{
	constexpr size_t kHidden = Nnue::kHidden;
	constexpr size_t kFeatureWeights = 768 * kHidden;
	constexpr size_t kOutputWeights = kFeatureWeights + kHidden;

	// forward(): 181 * weight must fit int16_t, and 192 pairs of 181 * 181 * weight an int32_t lane.
	CHECK(max_magnitude(kOutputWeights, 2 * kHidden) <= 126);
	// A finished sum is a bias plus at most 32 feature weights.
	CHECK(max_magnitude(kFeatureWeights, kHidden) + 32 * max_magnitude(0, kFeatureWeights) <= INT16_MAX);
}

TEST_CASE("Network scores stay inside the finite band and dead draws take the draw score", "[nnue][contempt]")
{
	SECTION("the largest scale clamps")
	{
		// Not a many-queens position: the network's score falls past three of them.
		const Board board("4k3/8/8/8/8/8/PPPPPPPP/RNBQKBNR w KQ - 0 1");
		const int raw = Nnue::EvaluateReference(board);
		CHECK(Evaluator::FromNetwork(board, raw, 4000, 0) == GameValues::Proven_Threshold - 1);
		CHECK(Evaluator::FromNetwork(board, -raw, 4000, 0) == -(GameValues::Proven_Threshold - 1));
	}
	SECTION("a dead draw ignores the network")
	{
		const Board board(kFortress);
		CHECK(Evaluator::FromNetwork(board, Nnue::EvaluateReference(board), 460, -20) == -20);
	}
	SECTION("in the search a dead draw carries contempt")
	{
		AIPerlexTestFixture fix(kFortress);
		SearchTuning tuning;
		tuning.nnue_enabled = true;
		REQUIRE_FALSE(fix.ai->SetTuning(tuning).has_value());
		fix.set_contempt(20);
		fix.set_root_color(WHITE);
		CHECK(fix.search_evaluation() == -20);
		fix.set_root_color(BLACK);
		CHECK(fix.search_evaluation() == 20);
	}
}
