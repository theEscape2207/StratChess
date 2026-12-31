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
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {
	constexpr const char* kKiwipete = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";
	// White's pawns are stuck: the bishop does not cover their promotion square.
	constexpr const char* kFortress = "7k/8/8/7P/7P/7P/5K1P/1B6 w - - 0 1";

	bool is_special(const Move& move)
	{
		return MoveHelper::IsPromote(move) || MoveHelper::IsEnPassant(move) || MoveHelper::IsCastle(move);
	}

	int weight(size_t index)
	{
		int16_t value = 0;
		std::memcpy(&value, &Nnue::NetworkBytes()[index * sizeof(value)], sizeof(value));
		return value;
	}

	// Largest magnitude among count weights starting at index first of the embedded file.
	int max_magnitude(size_t first, size_t count)
	{
		int largest = 0;
		for (size_t i = first; i < first + count; ++i)
			largest = std::max(largest, std::abs(weight(i)));
		return largest;
	}

	// The position with its files reversed. Castling rights and en passant are not translated.
	std::string mirror_files(const std::string& fen)
	{
		const size_t placement = fen.find(' ');
		std::string mirrored;
		for (size_t begin = 0; begin < placement;) {
			const size_t end = std::min(fen.find('/', begin), placement);
			std::string rank = fen.substr(begin, end - begin);
			std::ranges::reverse(rank);
			mirrored += (begin == 0 ? "" : "/") + rank;
			begin = end + 1;
		}
		return mirrored + fen.substr(placement);
	}
} // namespace

TEST_CASE("Network scores match an independent reading of the file", "[nnue]")
{
	// Expected scores come from a separate Python reader of the network file. The second group is real
	// game positions chosen to cover every king bucket, mirrored and not, for both sides, and every
	// output bucket.
	struct Row {
		const char* fen;
		int score;
	};
	static constexpr Row rows[] = {
	    {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 95},
	    {"rnb1kbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 1609},
	    {"rnb1kbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR b KQkq - 0 1", -1437},
	    {"r1bqkbnr/pppp1ppp/2n5/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R w KQkq - 2 3", 91},
	    {"8/5k2/8/8/8/2Q5/1K6/8 b - - 0 1", -1028},
	    {"8/5k2/8/8/8/2R5/1K6/8 b - - 0 1", -320},
	    {"8/5k2/8/8/8/2B5/1K6/3N4 b - - 0 1", -146},
	    {kFortress, 324},

	    {"8/8/8/5B2/5kP1/4p3/4K3/8 b - - 1 63", -623},
	    {"8/7p/3p1p2/3Pp1pP/1k2P1P1/5P2/2P5/3K4 b - - 0 57", -93},
	    {"8/p2k4/3p1p2/BPpP1Pp1/2P3P1/8/1bK5/8 b - - 5 41", -166},
	    {"1k6/3R4/1P3b2/5Bp1/1K4P1/4r3/8/8 w - - 5 82", 445},
	    {"8/4r3/p1p2p2/1pP2kpp/1PbP3P/2P1BPP1/6K1/4R3 w - - 0 45", 56},
	    {"2r2r1k/1p3p1p/p1nq1p2/2P1pP1Q/1P1p3N/P2P2P1/7P/R4RK1 b - - 0 24", -242},
	    {"5rk1/1prbppbp/p4np1/P1pPp3/2P1P3/2NBB2P/1P3PP1/R3K2R w KQ - 0 16", 412},
	    {"rn1qk2r/pp3ppb/4pn1p/2bp4/5BP1/2N2P1N/PPPQP2P/2KR1B1R w kq - 0 10", -69},
	    {"8/pk6/3p1p2/BPpP1Pp1/2P1K1P1/8/1b6/8 w - - 40 59", 111},
	    {"8/4k3/3p1p2/B1pPbPp1/2P3P1/5K2/8/8 b - - 39 115", -4},
	    {"8/8/7k/4b3/8/3K4/1p6/4R3 w - - 28 90", -31},
	    {"8/8/1n2K3/1k6/8/1p6/1R6/3r4 b - - 1 93", 880},
	    {"8/p2B2p1/1k1P3p/7P/8/B2r2P1/P7/5K2 w - - 1 50", 680},
	    {"8/7k/3BBp2/p1p1n1p1/1b2P3/7P/6P1/7K b - - 1 45", 259},
	    {"2k5/ppp4p/8/5N2/4nP1P/P2r2P1/1K6/6R1 b - - 0 34", 181},
	    {"5k2/8/2KP3r/p7/P1p5/8/8/4R3 b - - 9 56", -734},
	    {"3k4/2n1r3/p4R2/1pp2p2/7p/P4B1P/1PP3P1/1K6 b - - 3 48", -273},
	    {"8/8/p7/P7/4b3/2k5/8/K7 b - - 53 98", 20},
	    {"k7/1p6/4pN2/2r3PP/P7/5PB1/2b3K1/8 w - - 1 49", 699},
	};
	Nnue::State state;
	for (const Row& row : rows) {
		INFO(row.fen);
		const Board board(row.fen);
		CHECK(Nnue::EvaluateReference(board) == row.score);
		CHECK(state.Evaluate(board) == row.score);
	}
}

TEST_CASE("Reversing the files leaves the network score unchanged", "[nnue]")
{
	const char* fen = GENERATE("2r2r1k/1p3p1p/p1nq1p2/2P1pP1Q/1P1p3N/P2P2P1/7P/R4RK1 b - - 0 24",
	                           "8/pk6/3p1p2/BPpP1Pp1/2P1K1P1/8/1b6/8 w - - 40 59",
	                           "3k4/2n1r3/p4R2/1pp2p2/7p/P4B1P/1PP3P1/1K6 b - - 3 48");
	const std::string mirrored = mirror_files(fen);
	CAPTURE(fen, mirrored);
	REQUIRE(mirrored != fen);
	const Board board(fen);
	const Board reversed(mirrored);
	CHECK(Nnue::EvaluateReference(board) == Nnue::EvaluateReference(reversed));
	Nnue::State state;
	CHECK(state.Evaluate(reversed) == Nnue::EvaluateReference(board));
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
	    // Both kings free to walk.
	    "8/8/3k4/3p4/3P4/3K4/8/8 w - - 0 1",
	    "8/1r3k2/8/8/8/8/2K3R1/8 w - - 0 1",
	};
	std::mt19937 rng(856); // NOLINT(bugprone-random-generator-seed): reproducible
	const auto chance = [&](unsigned percent) { return rng() % 100 < percent; };
	Nnue::State state; // one across every root: stale slots must never be served
	std::array<int, NUM_COLORS> bucket_changes{}, file_crossings{}, key_returns{};
	int one_side_cached = 0;
	int compared = 0, castles = 0, en_passants = 0, promotions = 0, nulls = 0, rejected = 0, special_undos = 0;

	for (int game = 0; game < 80; ++game) {
		Board board(fens[static_cast<size_t>(game) % std::size(fens)]);
		std::vector<Move> played; // EmptyMove for a null move
		std::array<std::set<int>, NUM_COLORS> seen_keys;
		std::array<int, NUM_COLORS> last_key{-1, -1};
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
					castles += MoveHelper::IsCastle(move);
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
				const auto& sources = state.last_sources();
				one_side_cached += sources[WHITE].from_cache != sources[BLACK].from_cache;
				for (const size_t side : {size_t{WHITE}, size_t{BLACK}}) {
					const int key = sources[side].key;
					const int before = std::exchange(last_key[side], key);
					const bool seen = !seen_keys[side].insert(key).second;
					if (before == -1 || before == key)
						continue;
					bucket_changes[side] += before % Nnue::kKingBuckets != key % Nnue::kKingBuckets;
					file_crossings[side] += before / Nnue::kKingBuckets != key / Nnue::kKingBuckets;
					key_returns[side] += seen;
				}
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
	for (const size_t side : {size_t{WHITE}, size_t{BLACK}}) {
		CAPTURE(side);
		CHECK(bucket_changes[side] > 50);
		CHECK(file_crossings[side] > 50);
		CHECK(key_returns[side] > 50);
	}
	CHECK(one_side_cached > 50);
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
	// The second is a king-and-pawn ending, where the kings change view key often.
	const char* fen = GENERATE(kKiwipete, "8/2p2k2/3p4/1p1P1p2/1P3P2/3P4/2K5/8 w - - 0 1");
	CAPTURE(threads, fen);
	AIPerlexTestFixture fix(fen);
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
	constexpr size_t kBiases = size_t{Nnue::kKingBuckets} * 768 * kHidden;
	constexpr size_t kOutputWeights = kBiases + kHidden;
	constexpr size_t kPerBucket = 2 * kHidden;

	for (size_t bucket = 0; bucket < Nnue::kOutputBuckets; ++bucket) {
		CAPTURE(bucket);
		const size_t first = kOutputWeights + bucket * kPerBucket;
		// forward(): 255 * weight must fit int16_t.
		CHECK(max_magnitude(first, kPerBucket) <= INT16_MAX / 255);
		// Its 32-bit lane k adds the products of weights 2k and 2k + 1 of every 16. Each is at most
		// 255 * 255 * |weight|, so those sums must fit int32_t.
		std::array<int64_t, 8> lanes{};
		for (size_t i = 0; i < kPerBucket; ++i)
			lanes[i % 16 / 2] += std::abs(weight(first + i));
		CHECK(*std::ranges::max_element(lanes) * 255 * 255 <= INT32_MAX);
	}
	// A finished sum is a bias plus at most 32 feature weights, in any king bucket.
	CHECK(max_magnitude(kBiases, kHidden) + 32 * max_magnitude(0, kBiases) <= INT16_MAX);
}

TEST_CASE("Network scores stay inside the finite band and dead draws take the draw score", "[nnue][contempt]")
{
	SECTION("the largest scale clamps")
	{
		const Board board("4k3/8/8/8/8/8/PPPPPPPP/RNBQKBNR w KQ - 0 1");
		constexpr int raw = GameValues::Proven_Threshold; // no position needs to reach it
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
		CHECK(fix.evaluate() == -20);
		fix.set_root_color(BLACK);
		CHECK(fix.evaluate() == 20);
	}
}
