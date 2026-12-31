// SearchCorrectionHistoryTests.cpp — correction history (CorrectionHistory.h).
//
// The table's bound, grain and lifetime, correction_update_allowed()'s gate one term at a time, pvs()
// cases (a seeded correction moving each consumer, the frame's own frontier floor kept out of the table,
// an abort keeping a qualifying frame's update out), quiescence's corrected stand-pat, and the sub-options
// inert while the flag is off. Flag-off node identity is Compare-SearchEquivalence's job, not a unit test's.

#include <catch2/catch_test_macros.hpp>
#include "CorrectionHistory.h"
#include "SearchTestFixture.h"
#include "SearchTuningSchema.h"

namespace {
	// Two captures, four promotions and plenty of quiet moves (SearchFrontierFutilityTests.cpp).
	constexpr const char* kMixedFen = "7k/1P6/8/3p4/8/2N5/8/3QK3 w - - 0 1";

	// A rook and a pawn up, one half-move from the fifty-move limit: every king and rook move draws, and
	// the two pawn pushes are frontier's only candidates (SearchFrontierFutilityTests.cpp).
	constexpr const char* kFiftyMoveEdgeFen = "7k/8/8/8/8/8/P7/R3K3 w - - 99 1";

	// Bare kings: Evaluate() returns the dead-draw score.
	constexpr const char* kBareKingsFen = "8/8/8/4k3/8/8/8/4K3 w - - 0 1";

	// White's only capture, exd5, wins the rook and leaves Black no capture.
	constexpr const char* kOneCaptureFen = "4k3/pp6/8/3r4/4P3/8/PP6/4K3 w - - 0 1";

	// Quiet middlegame position with two non-pawn pieces a side, so reverse futility is eligible.
	constexpr const char* kQuietFen = "r1bqkbnr/pppp1ppp/2n5/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R w KQkq - 2 3";

	Move move_from(const char* fen, const char* uci)
	{
		const Board board(fen);
		const Move move = MoveFormatter::FromUCI(uci, board);
		REQUIRE_FALSE(move.is_null());
		return move;
	}

	// The baseline gate call: an EXACT frame with a quiet best move, every other term passing. Each case
	// changes exactly one argument.
	struct Gate {
		bool enabled = true;
		bool eval_known = true;
		bool raw_is_draw_score = false;
		bool in_check = false;
		bool any_exclusion = false;
		BoundType bound = BoundType::EXACT;
		Move best_move = move_from(kMixedFen, "e1f2");
		int best_value = 50;
		int corrected_eval = 0;

		bool allowed() const
		{
			return correction_update_allowed(enabled, eval_known, raw_is_draw_score, in_check, any_exclusion, bound,
			                                 best_move, best_value, corrected_eval);
		}
	};

	// The default grain, at which a correction is at most 256 cp.
	const int kDefaultGrain = SearchTuning{}.correction_history_grain;
	const int kDefaultMaxCorrection = CorrectionHistory::kLimit / kDefaultGrain;

	using Boards = std::array<BITBOARD, ALL_BITBOARDS>;

	// A board holding only these pawns: the pawn slot's key.
	Boards pawns(BITBOARD white, BITBOARD black)
	{
		Boards boards{};
		boards[ePiece::WHITE_PAWN] = white;
		boards[ePiece::BLACK_PAWN] = black;
		return boards;
	}

	// Every piece but a knight or bishop, for both sides.
	constexpr const char* kNoMinorsFen = "r2qk2r/ppp2ppp/8/8/8/8/PPP2PPP/R2QK2R w KQkq - 0 1";

	Boards boards_of(const Board& board)
	{
		Boards boards{};
		std::ranges::copy(board.GetBitBoards(), boards.begin());
		return boards;
	}

	// Only the board's knights and bishops: the minor slot's key.
	Boards minors_of(const Board& board)
	{
		const Boards boards = boards_of(board);
		Boards minors{};
		for (const int piece : {WHITE_KNIGHT, BLACK_KNIGHT, WHITE_BISHOP, BLACK_BISHOP})
			minors[piece] = boards[piece];
		return minors;
	}

	// The correction one bonus, residual * depth / 8, leaves at the position that taught it, at grain 4.
	int one_bonus_step(const char* fen, uint16_t cont_key, int residual, int depth, CorrectionWeights weights)
	{
		const Board board(fen);
		const auto table = std::make_unique<CorrectionHistory>();
		table->update(WHITE, board.GetBitBoards(), cont_key, residual, depth, weights);
		return table->correction(WHITE, board.GetBitBoards(), cont_key, 4, weights);
	}

	constexpr uint16_t kRookOnD5 = continuation_index(BLACK_ROOK, d5);

	bool table_is_zero(const CorrectionHistory& table)
	{
		const auto zero = std::make_unique<CorrectionHistory>();
		return table == *zero;
	}
} // namespace

// ============================================================================
// The table
// ============================================================================

TEST_CASE("Correction history: repeated maximal bonuses stay within the limit and the default grain's cap",
          "[search][correction]")
{
	const auto table = std::make_unique<CorrectionHistory>();
	const BITBOARD wp = 0x0000'0000'0000'FF00ULL;
	const BITBOARD bp = 0x00FF'0000'0000'0000ULL;

	for (const int sign : {+1, -1}) {
		for (int i = 0; i < 200; ++i) {
			table->update(WHITE, pawns(wp, bp), kNoContinuation, sign * 10'000, MAX_PLY, {});
			REQUIRE(std::abs(table->pawn_entry(WHITE, pawns(wp, bp))) <= CorrectionHistory::kLimit);
			REQUIRE(std::abs(table->correction(WHITE, pawns(wp, bp), kNoContinuation, kDefaultGrain, {})) <=
			        kDefaultMaxCorrection);
		}
		// Gravity reaches the bound rather than stopping short of it.
		CHECK(table->pawn_entry(WHITE, pawns(wp, bp)) == sign * CorrectionHistory::kLimit);
		CHECK(table->correction(WHITE, pawns(wp, bp), kNoContinuation, kDefaultGrain, {}) ==
		      sign * kDefaultMaxCorrection);
	}
	// Indexed by side to move: the other side's slot never moved.
	CHECK(table->pawn_entry(BLACK, pawns(wp, bp)) == 0);
}

TEST_CASE("Correction history: the grain sets the cap", "[search][correction]")
{
	const auto table = std::make_unique<CorrectionHistory>();
	for (int i = 0; i < 200; ++i)
		table->update(WHITE, pawns(0, 0), kNoContinuation, 10'000, MAX_PLY, {});
	REQUIRE(table->pawn_entry(WHITE, pawns(0, 0)) == CorrectionHistory::kLimit);
	CHECK(table->correction(WHITE, pawns(0, 0), kNoContinuation, 2, {}) == 512);
	CHECK(table->correction(WHITE, pawns(0, 0), kNoContinuation, 4, {}) == 256);
	CHECK(table->correction(WHITE, pawns(0, 0), kNoContinuation, 8, {}) == 128);
	CHECK(table->correction(WHITE, pawns(0, 0), kNoContinuation, 16, {}) == 64);
	CHECK(table->correction(WHITE, pawns(0, 0), kNoContinuation, 64, {}) == 16);

	// corrected_static_eval() reads the tuned grain.
	AIPerlexTestFixture fix(kQuietFen);
	fix.saturate_correction(+1);
	fix.set_correction_history_grain(8);
	CHECK(fix.corrected_static_eval(100) == 100 + 128);
}

TEST_CASE("Correction history: the bonus is the depth-weighted residual over 8, clipped at 256", "[search][correction]")
{
	const auto table = std::make_unique<CorrectionHistory>();
	table->update(WHITE, pawns(0, 0), kNoContinuation, 100, 3, {});
	CHECK(table->pawn_entry(WHITE, pawns(0, 0)) == 37);
	table->clear();
	table->update(WHITE, pawns(0, 0), kNoContinuation, -10'000, 1, {});
	CHECK(table->pawn_entry(WHITE, pawns(0, 0)) == -CorrectionHistory::kBonusMax);
	// A small residual at depth 1 truncates to no bonus at all.
	table->clear();
	table->update(WHITE, pawns(0, 0), kNoContinuation, 7, 1, {});
	CHECK(table->pawn_entry(WHITE, pawns(0, 0)) == 0);
}

TEST_CASE("Correction history: a non-pawn key reads only its own colour's pieces", "[search][correction]")
{
	const auto keys = [](const char* fen) {
		const Board board(fen);
		const auto boards = board.GetBitBoards();
		return std::pair{CorrectionHistory::non_pawn_key(boards, WHITE),
		                 CorrectionHistory::non_pawn_key(boards, BLACK)};
	};
	const auto start = keys(kQuietFen);
	// A pawn move changes neither key.
	const auto pawn_moved = keys("r1bqkbnr/pppp1ppp/2n5/4p3/3PP3/5N2/PPP2PPP/RNBQKB1R b KQkq - 0 3");
	CHECK(pawn_moved == start);
	// A white knight move changes white's key only.
	const auto knight_moved = keys("r1bqkbnr/pppp1ppp/2n5/4p3/4P3/8/PPPPNPPP/RNBQKB1R b KQkq - 4 3");
	CHECK(knight_moved.first != start.first);
	CHECK(knight_moved.second == start.second);
	// A black bishop move changes black's key only.
	const auto bishop_moved = keys("r1bqk1nr/pppp1ppp/2n5/2b1p3/4P3/5N2/PPPP1PPP/RNBQKB1R w KQkq - 4 4");
	CHECK(bishop_moved.first == start.first);
	CHECK(bishop_moved.second != start.second);
}

TEST_CASE("Correction history: at non-pawn weight 0 only the pawn table is read or written", "[search][correction]")
{
	const auto table = std::make_unique<CorrectionHistory>();
	const Board board(kQuietFen);
	const auto boards = board.GetBitBoards();
	table->update(WHITE, boards, kNoContinuation, 100, 3, {});
	CHECK(table->pawn_entry(WHITE, boards) == 37);
	CHECK(table->non_pawn_entry(WHITE, WHITE, boards) == 0);
	CHECK(table->non_pawn_entry(WHITE, BLACK, boards) == 0);
	CHECK(table->correction(WHITE, boards, kNoContinuation, 8, {}) == 37 / 8);
}

TEST_CASE("Correction history: a non-zero weight moves every table by one bonus and keeps the cap",
          "[search][correction]")
{
	const auto table = std::make_unique<CorrectionHistory>();
	const Board board(kQuietFen);
	const auto boards = board.GetBitBoards();
	table->update(WHITE, boards, kNoContinuation, 100, 3, {.non_pawn = 64});
	CHECK(table->pawn_entry(WHITE, boards) == 37);
	CHECK(table->non_pawn_entry(WHITE, WHITE, boards) == 37);
	CHECK(table->non_pawn_entry(WHITE, BLACK, boards) == 37);

	// Saturated together, the sum is clamped to the pawn-only cap at every weight.
	for (int i = 0; i < 200; ++i)
		table->update(WHITE, boards, kNoContinuation, 10'000, MAX_PLY, {.non_pawn = 64});
	for (const int weight : {1, 64, CorrectionHistory::kMaxNonPawnWeight})
		CHECK(table->correction(WHITE, boards, kNoContinuation, kDefaultGrain, {.non_pawn = weight}) ==
		      kDefaultMaxCorrection);

	table->clear();
	CHECK(table_is_zero(*table));
}

TEST_CASE("Correction history: the non-pawn entries add to the pawn entry, clamped to the cap", "[search][correction]")
{
	const auto table = std::make_unique<CorrectionHistory>();
	const Board board(kQuietFen);
	const auto boards = board.GetBitBoards();
	// Pawn entry at +kLimit, both non-pawn entries empty: an empty slot leaves the pawn correction whole.
	for (int i = 0; i < 200; ++i)
		table->update(WHITE, boards, kNoContinuation, 10'000, MAX_PLY, {});
	REQUIRE(table->pawn_entry(WHITE, boards) == CorrectionHistory::kLimit);
	for (const int weight : {0, 64, CorrectionHistory::kMaxNonPawnWeight})
		CHECK(table->correction(WHITE, boards, kNoContinuation, 8, {.non_pawn = weight}) == 128);
	CHECK(table->non_pawn_part(WHITE, boards, 8, 64) == 0);

	// All three at +kLimit, then the pawn entry alone driven to -kLimit.
	for (int i = 0; i < 200; ++i)
		table->update(WHITE, boards, kNoContinuation, 10'000, MAX_PLY, {.non_pawn = 64});
	for (int i = 0; i < 200; ++i)
		table->update(WHITE, boards, kNoContinuation, -10'000, MAX_PLY, {});
	REQUIRE(table->pawn_entry(WHITE, boards) == -CorrectionHistory::kLimit);
	REQUIRE(table->non_pawn_entry(WHITE, WHITE, boards) == CorrectionHistory::kLimit);
	REQUIRE(table->non_pawn_entry(WHITE, BLACK, boards) == CorrectionHistory::kLimit);
	// (128 * -1024 + w * 2048) / (128 * 8)
	CHECK(table->correction(WHITE, boards, kNoContinuation, 8, {.non_pawn = 32}) == -64);
	CHECK(table->correction(WHITE, boards, kNoContinuation, 8, {.non_pawn = 64}) == 0);
	CHECK(table->correction(WHITE, boards, kNoContinuation, 8, {.non_pawn = 128}) == 128);
	CHECK(table->non_pawn_part(WHITE, boards, 8, 64) == 128);

	// corrected_static_eval() reads the tuned weight: here the non-pawn tables are empty.
	AIPerlexTestFixture fix(kQuietFen);
	fix.saturate_correction(+1);
	fix.set_correction_history_grain(8);
	fix.set_correction_history_non_pawn_weight(64);
	CHECK(fix.corrected_static_eval(100) == 100 + 128);
}

TEST_CASE("Correction history: at continuation weight 0 no continuation entry is read or written",
          "[search][correction]")
{
	const auto with_key = std::make_unique<CorrectionHistory>();
	const auto without_key = std::make_unique<CorrectionHistory>();
	const Board board(kQuietFen);
	const auto boards = board.GetBitBoards();
	with_key->update(WHITE, boards, kRookOnD5, 100, 3, {.non_pawn = 64});
	without_key->update(WHITE, boards, kNoContinuation, 100, 3, {.non_pawn = 64});
	CHECK(with_key->continuation_entry(kRookOnD5) == 0);
	CHECK(*with_key == *without_key);

	// A learnt entry stays unread at weight 0.
	with_key->update(WHITE, pawns(0, 0), kRookOnD5, 10'000, 8, {.continuation = 128});
	REQUIRE(with_key->continuation_entry(kRookOnD5) != 0);
	CHECK(with_key->correction(WHITE, boards, kRookOnD5, 4, {.non_pawn = 64}) ==
	      without_key->correction(WHITE, boards, kNoContinuation, 4, {.non_pawn = 64}));
}

TEST_CASE("Correction history: one bonus moves the correction by the sum of the weights over the grain",
          "[search][correction]")
{
	const CorrectionWeights weights{.non_pawn = 256, .continuation = 128};
	// A residual of 80 at depth 4 is a bonus of 40; at grain 4 that is 10 cp per unit of weight sum.
	CHECK(one_bonus_step(kQuietFen, kRookOnD5, 80, 4, weights) == 60);
	CHECK(one_bonus_step(kQuietFen, kNoContinuation, 80, 4, weights) == 50);
}

TEST_CASE("Correction history: the continuation entry is keyed on the last move alone and clamped with the rest",
          "[search][correction]")
{
	const auto table = std::make_unique<CorrectionHistory>();
	const Board board(kQuietFen);
	const auto boards = board.GetBitBoards();
	const CorrectionWeights max_weights{.non_pawn = CorrectionHistory::kMaxNonPawnWeight,
	                                    .continuation = CorrectionHistory::kMaxContinuationWeight,
	                                    .minor = CorrectionHistory::kMaxMinorWeight};
	for (const int sign : {+1, -1}) {
		for (int i = 0; i < 200; ++i)
			table->update(WHITE, boards, kRookOnD5, sign * 10'000, MAX_PLY, max_weights);
		REQUIRE(table->continuation_entry(kRookOnD5) == sign * CorrectionHistory::kLimit);
		REQUIRE(table->minor_entry(WHITE, boards) == sign * CorrectionHistory::kLimit);
		CHECK(table->correction(WHITE, boards, kRookOnD5, kDefaultGrain, max_weights) == sign * kDefaultMaxCorrection);
	}
	// Another position after the same last move reads the entry; after another last move it does not.
	const CorrectionWeights continuation_only{.continuation = 128};
	CHECK(table->correction(WHITE, pawns(1, 2), kRookOnD5, 4, continuation_only) == -256);
	CHECK(table->continuation_part(kRookOnD5, 4, continuation_only.continuation) == -256.0);
	const uint16_t other_key = continuation_index(BLACK_ROOK, d4);
	CHECK(table->correction(WHITE, pawns(1, 2), other_key, 4, continuation_only) == 0);
	CHECK(table->correction(WHITE, pawns(1, 2), kNoContinuation, 4, continuation_only) == 0);

	table->clear();
	CHECK(table_is_zero(*table));
}

TEST_CASE("Correction history: the minor key reads both colours' knights and bishops only", "[search][correction]")
{
	const auto key_after = [](const char* fen, const char* uci) {
		Board board(fen);
		REQUIRE(board.DoMove(move_from(fen, uci)));
		return CorrectionHistory::minor_key(board.GetBitBoards());
	};
	constexpr const char* black_to_move = "r1bqkbnr/pppp1ppp/2n5/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R b KQkq - 2 3";
	const Boards start = boards_of(Board(kQuietFen));
	const uint64_t start_key = CorrectionHistory::minor_key(start);
	CHECK(key_after(kQuietFen, "f3d4") != start_key);
	CHECK(key_after(kQuietFen, "f1c4") != start_key);
	CHECK(key_after(black_to_move, "g8f6") != start_key);
	CHECK(key_after(black_to_move, "f8c5") != start_key);

	for (const int piece :
	     {WHITE_PAWN, BLACK_PAWN, WHITE_ROOK, BLACK_ROOK, WHITE_QUEEN, BLACK_QUEEN, WHITE_KING, BLACK_KING}) {
		Boards changed = start;
		changed[piece] ^= g_bbMask[d4];
		CHECK(CorrectionHistory::minor_key(changed) == start_key);
	}
}

TEST_CASE("Correction history: the minor key tells the colours apart", "[search][correction]")
{
	// A placement whose key a rotation of 32 leaves unchanged when the colours are swapped.
	Boards boards{};
	boards[WHITE_KNIGHT] = g_bbMask[a6] | g_bbMask[g5];
	boards[WHITE_BISHOP] = g_bbMask[f6];
	boards[BLACK_KNIGHT] = g_bbMask[c5];
	boards[BLACK_BISHOP] = g_bbMask[a7] | g_bbMask[f7];
	Boards swapped = boards;
	std::swap(swapped[WHITE_KNIGHT], swapped[BLACK_KNIGHT]);
	std::swap(swapped[WHITE_BISHOP], swapped[BLACK_BISHOP]);
	CHECK(CorrectionHistory::minor_key(swapped) != CorrectionHistory::minor_key(boards));
}

TEST_CASE("Correction history: at minor weight 0 no minor entry is read or written", "[search][correction]")
{
	const auto table = std::make_unique<CorrectionHistory>();
	const Board board(kQuietFen);
	const auto boards = board.GetBitBoards();
	const CorrectionWeights without{.non_pawn = 256, .continuation = 128};
	table->update(WHITE, boards, kRookOnD5, 80, 4, without);
	CHECK(table->minor_entry(WHITE, boards) == 0);
	const int correction = table->correction(WHITE, boards, kRookOnD5, 4, without);

	// A learnt entry, taught on another pawn structure, stays unread at weight 0.
	table->update(WHITE, minors_of(board), kNoContinuation, 10'000, 8, {.minor = 128});
	REQUIRE(table->minor_entry(WHITE, boards) != 0);
	CHECK(table->correction(WHITE, boards, kRookOnD5, 4, without) == correction);
}

TEST_CASE("Correction history: without a minor piece the minor table is neither read nor taught",
          "[search][correction]")
{
	const CorrectionWeights without{.non_pawn = 256, .continuation = 128};
	const CorrectionWeights with{.non_pawn = 256, .continuation = 128, .minor = 128};
	const Board board(kNoMinorsFen);
	const auto boards = board.GetBitBoards();
	const auto baseline = std::make_unique<CorrectionHistory>();
	const auto candidate = std::make_unique<CorrectionHistory>();
	baseline->update(WHITE, boards, kRookOnD5, 80, 4, without);
	candidate->update(WHITE, boards, kRookOnD5, 80, 4, with);
	CHECK(*candidate == *baseline);

	// Fill the slot key 0 selects, through a placement that shares it, so that a read would show.
	const auto in_slot_zero = [] {
		for (int n1 = 0; n1 < 64; ++n1)
			for (int n2 = n1 + 1; n2 < 64; ++n2)
				for (int b = 0; b < 64; ++b) {
					Boards minors{};
					minors[WHITE_KNIGHT] = g_bbMask[n1] | g_bbMask[n2];
					minors[BLACK_BISHOP] = g_bbMask[b];
					if (CorrectionHistory::minor_key(minors) >> (64 - CorrectionHistory::kSlotBits) == 0)
						return minors;
				}
		return Boards{};
	}();
	REQUIRE(in_slot_zero[WHITE_KNIGHT] != 0);
	candidate->update(WHITE, in_slot_zero, kNoContinuation, 10'000, 8, {.minor = 128});
	REQUIRE(candidate->minor_entry(WHITE, boards) != 0);
	CHECK(candidate->correction(WHITE, boards, kRookOnD5, 4, with) ==
	      baseline->correction(WHITE, boards, kRookOnD5, 4, without));
}

TEST_CASE("Correction history: the minor table adds its weight to one bonus's step", "[search][correction]")
{
	const CorrectionWeights weights{.non_pawn = 256, .continuation = 128, .minor = 128};
	// A residual of 64 at depth 1 is a bonus of 8: at grain 4, 2 cp per unit of weight sum.
	CHECK(one_bonus_step(kQuietFen, kRookOnD5, 64, 1, weights) == 14);
	CHECK(one_bonus_step(kQuietFen, kNoContinuation, 64, 1, weights) == 12);
	CHECK(one_bonus_step(kNoMinorsFen, kRookOnD5, 64, 1, weights) == 12);
	CHECK(one_bonus_step(kNoMinorsFen, kNoContinuation, 64, 1, weights) == 10);
}

TEST_CASE("Correction history: the search reads the minor table at its tuned weight", "[search][correction]")
{
	AIPerlexTestFixture fix(kQuietFen);
	// Taught on a board with the fixture's minor pieces alone, so no other table the search reads here has an entry.
	const Boards minors = minors_of(fix.board_);
	for (int i = 0; i < 64; ++i)
		fix.correction_history().update(WHITE, minors, kNoContinuation, 10'000, 8, {.minor = 128});
	fix.set_correction_history_grain(8);
	fix.set_correction_history_minor_weight(0);
	CHECK(fix.corrected_static_eval(100) == 100);
	fix.set_correction_history_minor_weight(128);
	CHECK(fix.corrected_static_eval(100) == 100 + 128);
}

TEST_CASE("Correction history: zero after a new game and after a tuning change", "[search][correction]")
{
	AIPerlexTestFixture fix(kQuietFen);

	fix.saturate_correction(+1);
	REQUIRE(fix.correction_entry() == CorrectionHistory::kLimit);
	fix.thread_data().reset_for_new_game();
	CHECK(table_is_zero(fix.correction_history()));

	fix.saturate_correction(+1);
	fix.ai->StartNewGame();
	CHECK(table_is_zero(fix.correction_history()));

	// Its samples are bounds the old pruning produced, so a tuning change clears it like the TT.
	fix.saturate_correction(-1);
	SearchTuning changed = AIPerlexTestFixture::tuning(*fix.ai);
	changed.correction_history_enabled = !changed.correction_history_enabled;
	REQUIRE_FALSE(fix.ai->SetTuning(changed).has_value());
	CHECK(table_is_zero(fix.correction_history()));
}

TEST_CASE("Correction history: a tuning change clears every Lazy SMP helper's table too", "[search][correction][smp]")
{
	AIPerlexTestFixture fix(kQuietFen);
	fix.ai->SetThreads(2);
	(void)fix.search_to_depth(1); // allocates the helper
	const auto helpers = fix.helper_correction_tables();
	REQUIRE_FALSE(helpers.empty());
	const Board board(kQuietFen);
	const auto boards = board.GetBitBoards();
	for (CorrectionHistory* table : helpers)
		table->update(WHITE, boards, kRookOnD5, 10'000, 8, {.continuation = 128, .minor = 128});
	REQUIRE(helpers.front()->continuation_entry(kRookOnD5) != 0);
	REQUIRE(helpers.front()->minor_entry(WHITE, boards) != 0);

	SearchTuning changed = AIPerlexTestFixture::tuning(*fix.ai);
	changed.correction_history_enabled = !changed.correction_history_enabled;
	REQUIRE_FALSE(fix.ai->SetTuning(changed).has_value());
	for (CorrectionHistory* table : helpers)
		CHECK(table_is_zero(*table));
}

// ============================================================================
// The update gate
// ============================================================================

TEST_CASE("Correction history gate: the baseline EXACT frame updates", "[search][correction]")
{
	CHECK(Gate{}.allowed());
	// EXACT updates whichever side of the corrected eval the value lies.
	CHECK(Gate{.best_value = -50}.allowed());
}

TEST_CASE("Correction history gate: each frame-level term refuses alone", "[search][correction]")
{
	CHECK_FALSE(Gate{.enabled = false}.allowed());
	CHECK_FALSE(Gate{.eval_known = false}.allowed());
	CHECK_FALSE(Gate{.raw_is_draw_score = true}.allowed());
	CHECK_FALSE(Gate{.in_check = true}.allowed());
	CHECK_FALSE(Gate{.any_exclusion = true}.allowed());
	CHECK_FALSE(Gate{.best_value = GameValues::Proven_Threshold}.allowed());
	CHECK_FALSE(Gate{.best_value = -GameValues::Proven_Threshold}.allowed());
	CHECK(Gate{.best_value = GameValues::Proven_Threshold - 1}.allowed());
}

TEST_CASE("Correction history gate: LOWER updates only above the corrected eval", "[search][correction]")
{
	CHECK(Gate{.bound = BoundType::LOWER, .best_value = 1}.allowed());
	CHECK_FALSE(Gate{.bound = BoundType::LOWER, .best_value = 0}.allowed());
	CHECK_FALSE(Gate{.bound = BoundType::LOWER, .best_value = -1}.allowed());
}

TEST_CASE("Correction history gate: UPPER updates only below the corrected eval", "[search][correction]")
{
	CHECK(Gate{.bound = BoundType::UPPER, .best_value = -1}.allowed());
	CHECK_FALSE(Gate{.bound = BoundType::UPPER, .best_value = 0}.allowed());
	CHECK_FALSE(Gate{.bound = BoundType::UPPER, .best_value = 1}.allowed());
}

TEST_CASE("Correction history gate: a capture or promotion best move refuses only above alpha", "[search][correction]")
{
	const Move capture = move_from(kMixedFen, "c3d5");
	const Move promotion = move_from(kMixedFen, "b7b8q");
	REQUIRE(MoveHelper::IsCapture(capture));
	REQUIRE(MoveHelper::IsPromote(promotion));

	CHECK_FALSE(Gate{.best_move = capture}.allowed());
	CHECK_FALSE(Gate{.best_move = promotion}.allowed());
	CHECK_FALSE(Gate{.bound = BoundType::LOWER, .best_move = capture, .best_value = 50}.allowed());
	// At a fail-low the best move is only the first one searched, often the hash move or a capture,
	// and proved nothing: the frame still updates.
	CHECK(Gate{.bound = BoundType::UPPER, .best_move = capture, .best_value = -50}.allowed());
	CHECK(Gate{.bound = BoundType::UPPER, .best_move = promotion, .best_value = -50}.allowed());
}

// ============================================================================
// pvs()
// ============================================================================

TEST_CASE("Correction history: a seeded correction moves reverse futility's comparison", "[search][correction]")
{
	// The raw eval stands 40 cp short of the depth-1 cut (eval - 100 >= beta); a saturated correction clears it.
	AIPerlexTestFixture fix(kQuietFen);
	fix.arm_clock();
	fix.set_reverse_futility(true);
	fix.set_reverse_futility_margin(100);
	fix.set_correction_history(true);
	const int beta = fix.static_eval() - 60;

	fix.saturate_correction(+1);
	const int score = fix.search_node(/*depth=*/1, /*ply=*/1, beta - 1, beta, /*is_pv_node=*/false);

	CHECK(score == beta);
	CHECK(fix.mainnodes() == 0); // cut before any move was searched
	// Off, the same node with the same table searches.
	AIPerlexTestFixture off(kQuietFen);
	off.set_correction_history(false);
	off.arm_clock();
	off.set_reverse_futility(true);
	off.set_reverse_futility_margin(100);
	off.saturate_correction(+1);
	(void)off.search_node(/*depth=*/1, /*ply=*/1, beta - 1, beta, /*is_pv_node=*/false);
	CHECK(off.mainnodes() > 0);
}

TEST_CASE("Correction history: the frontier floor reads the corrected eval; the TT keeps the raw one",
          "[search][correction]")
{
	// As frontier futility's own floor case: every searched move draws and both pawn pushes are skipped,
	// so the node reports its floor. Seeded below the bound at this node's own slot, the floor carries the
	// correction. Below the bound, so a positive update would move the entry.
	AIPerlexTestFixture fix(kFiftyMoveEdgeFen);
	fix.set_frontier_futility(true);
	fix.set_correction_history(true);
	fix.set_razoring(false);
	fix.arm_clock();
	fix.seed_correction(+1, 2);
	const int seeded = fix.correction_entry();
	REQUIRE(seeded > 0);
	REQUIRE(seeded < CorrectionHistory::kLimit);
	const int raw = fix.static_eval();
	const int floor = raw + fix.correction() + fix.frontier_futility_margin();
	REQUIRE(fix.correction() > 0);
	REQUIRE(raw != fix.draw_score());
	fix.store_killer_uci(/*ply=*/1, "e1e2");

	const int score = fix.search_node(/*depth=*/1, /*ply=*/1, floor + 100, floor + 101, /*is_pv_node=*/false);

	REQUIRE(fix.frontier_skips() == 2);
	CHECK(score == floor);
	const auto entry = fix.probe_tt(/*ply=*/1);
	REQUIRE(entry.has_value());
	CHECK(entry->bound == BoundType::UPPER);
	CHECK(entry->value == floor);
	CHECK(entry->static_eval == raw);
	// The floor lies above the corrected eval under UPPER, so the sign gate kept the frame's own claim
	// out of its slot; its children are quiescence, which never writes the table.
	CHECK(fix.correction_entry() == seeded);
}

TEST_CASE("Correction history: frontier's skip test reads the corrected eval", "[search][correction]")
{
	// alpha sits between raw + margin and corrected + margin: the raw eval would skip both pawn pushes, the
	// corrected one skips neither. A skip test on the raw eval with a floor on the corrected one would
	// report a floor above the alpha it skipped under.
	AIPerlexTestFixture fix(kFiftyMoveEdgeFen);
	fix.set_frontier_futility(true);
	fix.set_correction_history(true);
	fix.set_razoring(false);
	fix.arm_clock();
	fix.seed_correction(+1, 2);
	const int raw = fix.static_eval();
	const int alpha = raw + fix.frontier_futility_margin() + fix.correction() / 2;
	REQUIRE(raw + fix.frontier_futility_margin() <= alpha);
	REQUIRE(raw + fix.correction() + fix.frontier_futility_margin() > alpha);
	fix.store_killer_uci(/*ply=*/1, "e1e2");

	(void)fix.search_node(/*depth=*/1, /*ply=*/1, alpha, alpha + 1, /*is_pv_node=*/false);

	CHECK(fix.frontier_skips() == 0);
}

TEST_CASE(
    "Correction history: a dead-draw eval takes no correction; a corrected eval stays out of the table and mate bands",
    "[search][correction]")
{
	// Pawnless, so every bare-king ending shares the (0, 0) slot that is saturated here.
	AIPerlexTestFixture fix(kBareKingsFen);
	fix.saturate_correction(+1);
	REQUIRE(fix.correction() == kDefaultMaxCorrection);

	CHECK(fix.corrected_static_eval(fix.draw_score()) == fix.draw_score());
	CHECK(fix.corrected_static_eval(100) == 100 + kDefaultMaxCorrection);
	CHECK(fix.corrected_static_eval(GameValues::Proven_Threshold - 10) == GameValues::Proven_Threshold - 1);
	fix.saturate_correction(-1);
	fix.saturate_correction(-1);
	REQUIRE(fix.correction() == -kDefaultMaxCorrection);
	CHECK(fix.corrected_static_eval(-(GameValues::Proven_Threshold - 10)) == -(GameValues::Proven_Threshold - 1));
}

TEST_CASE("Correction history: an aborted frame writes nothing, a completed one does", "[search][correction]")
{
	// A depth-1 PV frame whose children are all quiescence, so the frame itself is the only possible
	// writer and a whole-table assertion is valid. Its eval is served from a planted entry 200 cp below
	// the real one, so the EXACT result's residual is large enough to move the entry at depth 1.
	const auto run = [](bool abort) {
		AIPerlexTestFixture fix(kQuietFen);
		fix.set_correction_history(true);
		fix.store_eval_only_entry(static_cast<int16_t>(fix.static_eval() - 200));
		fix.arm_clock();
		if (abort)
			fix.arm_abort_after_polls(2); // the frame's own poll, then its first child's
		(void)fix.search_node(/*depth=*/1, /*ply=*/1);
		REQUIRE(fix.search_is_aborted() == abort);
		return table_is_zero(fix.correction_history());
	};

	CHECK_FALSE(run(/*abort=*/false));
	CHECK(run(/*abort=*/true));
}

TEST_CASE("Correction history: a completed frame teaches the entry of the move that led to it", "[search][correction]")
{
	// The frame of the case above: its children are all quiescence, so it alone can update. By the end
	// cont_key[ply + 1] names its last child's move, which must learn nothing.
	constexpr int ply = 1;
	AIPerlexTestFixture fix(kQuietFen);
	fix.set_correction_history(true);
	fix.set_correction_history_continuation_weight(128);
	fix.store_eval_only_entry(static_cast<int16_t>(fix.static_eval() - 200));
	fix.arm_clock();
	const uint16_t last_move = continuation_index(BLACK_KNIGHT, c6);
	fix.cont_key(ply) = last_move;

	(void)fix.search_node(/*depth=*/1, ply);

	CHECK(fix.correction_history().continuation_entry(last_move) != 0);
	const uint16_t last_child = fix.cont_key(ply + 1);
	REQUIRE(last_child != kNoContinuation);
	REQUIRE(last_child != last_move);
	CHECK(fix.correction_history().continuation_entry(last_child) == 0);
}

// ============================================================================
// Quiescence stand-pat, sub-options
// ============================================================================

TEST_CASE("Correction history: quiescence's stand-pat reads the corrected eval; the TT keeps the raw one",
          "[search][correction]")
{
	// The raw eval stands 30 cp short of beta and a saturated correction clears it, so the node cuts on its
	// stand-pat. White's only capture, Nxe5, loses the knight, so the uncorrected node fails low.
	const auto run = [](bool qsearch) {
		AIPerlexTestFixture fix(kQuietFen);
		fix.set_correction_history(true);
		fix.set_correction_history_qsearch(qsearch);
		fix.saturate_correction(+1);
		const int raw = fix.static_eval();
		const int beta = raw + 30;
		const int score = fix.quiesce_node(beta - 1, beta, AIPerlexTestFixture::QSEARCH_BUDGET, /*ply=*/1);
		const auto entry = fix.probe_tt(/*ply=*/1);
		REQUIRE(entry.has_value());
		CHECK(entry->static_eval == raw);
		// Quiescence reads the table and never writes it.
		CHECK(fix.correction_entry() == CorrectionHistory::kLimit);
		return score < beta ? -1 : score == beta ? 0 : +1;
	};

	CHECK(run(/*qsearch=*/true) == 0);
	CHECK(run(/*qsearch=*/false) == -1);
}

TEST_CASE("Correction history: quiescence's best-move and end-of-node stores keep the raw eval", "[search][correction]")
{
	// Beta stands above the corrected stand-pat. In kMixedFen b8=Q clears it, so the node stores at the
	// best-move cutoff; with beta out of reach it fails low and stores at the end of the node.
	for (const int above_corrected : {50, 5'000}) {
		AIPerlexTestFixture fix(kMixedFen);
		fix.use_classical_evaluation(); // the network counts b8=Q in the stand-pat already
		fix.set_correction_history(true);
		fix.set_correction_history_qsearch(true);
		fix.saturate_correction(+1);
		const int raw = fix.static_eval();
		const int beta = raw + fix.correction() + above_corrected;
		const int score = fix.quiesce_node(beta - 1, beta, AIPerlexTestFixture::QSEARCH_BUDGET, /*ply=*/1);
		CHECK((score >= beta) == (above_corrected == 50));
		const auto entry = fix.probe_tt(/*ply=*/1);
		REQUIRE(entry.has_value());
		CHECK(entry->static_eval == raw);
	}
}

TEST_CASE("Correction history: quiescence corrects a child's stand-pat by the capture that led to it",
          "[search][correction]")
{
	// The capture leaves Black no reply but to stand pat, so the node scores the child's stand-pat. The key
	// an earlier branch left for the child has a saturated slot; the capture's own slot holds a small
	// opposite entry. The stale key is a knight's, which no board here has.
	AIPerlexTestFixture fix(kOneCaptureFen);
	fix.set_correction_history(true);
	fix.set_correction_history_qsearch(true);
	fix.set_correction_history_non_pawn_weight(0);
	fix.set_correction_history_continuation_weight(128);
	const uint16_t stale_key = continuation_index(WHITE_KNIGHT, f3);
	const uint16_t capture_key = continuation_index(WHITE_PAWN, d5);
	constexpr int ply = 1;
	fix.cont_key(ply + 1) = stale_key;
	// Taught on a pawn structure neither node has, so only the continuation entries reach them.
	for (int i = 0; i < 64; ++i)
		fix.correction_history().update(WHITE, pawns(1, 2), stale_key, 10'000, 8, {.continuation = 128});
	fix.correction_history().update(WHITE, pawns(1, 2), capture_key, -10'000, 8, {.continuation = 128});

	Board child = fix.board_;
	REQUIRE(child.DoMove(move_from(kOneCaptureFen, "e4d5")));
	const int correction = CorrectionHistory::kBonusMax / kDefaultGrain;

	const int score =
	    fix.quiesce_node(-GameValues::Search_Init, GameValues::Search_Init, AIPerlexTestFixture::QSEARCH_BUDGET, ply);

	CHECK(fix.cont_key(ply + 1) == capture_key);
	CHECK(score == -(fix.evaluate(child) - correction));
}

TEST_CASE("Correction history: the sub-options do nothing while CorrectionHistory is false", "[search][correction]")
{
	const auto nodes = [](bool sub_options) {
		AIPerlexTestFixture fix(kQuietFen);
		fix.set_correction_history(false);
		fix.set_correction_history_qsearch(sub_options);
		fix.set_correction_history_grain(sub_options ? 4 : 16);
		(void)fix.search_to_depth(6);
		return std::pair{fix.mainnodes(), fix.qnodes()};
	};

	CHECK(nodes(/*sub_options=*/true) == nodes(/*sub_options=*/false));
}
