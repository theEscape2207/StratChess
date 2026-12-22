// RepetitionTests.cpp — Catch2 test suite for Board::is_repetition()
//
// Each TEST_CASE calls SetupFromFEN() for Board isolation.

#include <catch2/catch_test_macros.hpp>
#include "Board.h"
#include "MoveFactory.h"
#include "defines.h"
#include <initializer_list>
#include <utility>

// ── FEN constants ─────────────────────────────────────────────────────────────

static constexpr const char* FEN_ROOK = "8/8/3k4/8/8/3K4/8/R7 w - - 0 1";

static constexpr const char* FEN_ROOK_PAWN = "8/8/3k4/8/8/3K4/P7/R7 w - - 0 1";

static constexpr const char* FEN_ROOK_CAPTURE = "8/8/5k2/p7/8/3K4/8/R7 w - - 0 1";

static constexpr const char* FEN_CASTLING = "r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1";

// ── Local helpers ─────────────────────────────────────────────────────────────

namespace {

	void apply_quiet(Board& board, eSquare from, eSquare to)
	{
		auto m = MoveFactory::MakeQuiet(from, to);
		REQUIRE(board.DoMove(m)); // fail fast on bad setup move
	}

	// One oscillation cycle starting with WHITE. Ra1<->h1, Kd6<->e6.
	void oscillate_cycle(Board& board)
	{
		apply_quiet(board, a1, h1);
		apply_quiet(board, d6, e6);
		apply_quiet(board, h1, a1);
		apply_quiet(board, e6, d6);
	}

	// One oscillation cycle starting with BLACK (used after an irreversible white move).
	void oscillate_cycle_black_first(Board& board)
	{
		apply_quiet(board, d6, e6);
		apply_quiet(board, a1, h1);
		apply_quiet(board, e6, d6);
		apply_quiet(board, h1, a1);
	}

	// Plays `moves` as game moves: each one is committed, as a UCI replay does.
	void commit_quiets(Board& board, std::initializer_list<std::pair<eSquare, eSquare>> moves)
	{
		for (const auto& [from, to] : moves) {
			apply_quiet(board, from, to);
			board.CommitPosition();
		}
	}

	void commit_double_push(Board& board, eSquare from, eSquare to)
	{
		REQUIRE(board.DoMove(MoveFactory::MakeMove(from, to, MoveType::DOUBLE_PAWN_PUSH)));
		board.CommitPosition();
	}

} // anonymous namespace

// ── Tests ─────────────────────────────────────────────────────────────────────

TEST_CASE("TC1 - Small history: history_size < 4 always returns false", "[repetition]")
{
	Board board(FEN_ROOK);

	apply_quiet(board, a1, h1);
	REQUIRE_FALSE(board.is_repetition(1));

	apply_quiet(board, d6, e6);
	REQUIRE_FALSE(board.is_repetition(1));

	apply_quiet(board, h1, a1);
	REQUIRE_FALSE(board.is_repetition(1));
}

TEST_CASE("TC2 - Twofold from game history is not a draw", "[repetition]")
{
	Board board(FEN_ROOK);

	oscillate_cycle(board); // position seen twice: initial + after cycle

	REQUIRE_FALSE(board.is_repetition(1));
}

TEST_CASE("TC3 - Threefold repetition is detected", "[repetition]")
{
	Board board(FEN_ROOK);

	oscillate_cycle(board); // 1st copy of starting state in history
	oscillate_cycle(board); // 2nd copy
	oscillate_cycle(board); // 3rd copy — threefold

	REQUIRE(board.is_repetition(1));
}

TEST_CASE("TC4 - Post-pawn threefold is detected; pawn move resets scan boundary", "[repetition]")
{
	Board board(FEN_ROOK_PAWN);

	apply_quiet(board, a2, a3); // irreversible — black to move next

	oscillate_cycle_black_first(board); // 1st copy of post-pawn position in history
	oscillate_cycle_black_first(board); // 2nd copy
	oscillate_cycle_black_first(board); // 3rd copy — threefold

	REQUIRE(board.is_repetition(1));
}

TEST_CASE("TC5 - Post-capture threefold is detected; capture resets scan boundary", "[repetition]")
{
	Board board(FEN_ROOK_CAPTURE);

	auto capture = MoveFactory::MakeCapture(a1, a5);
	REQUIRE(board.DoMove(capture)); // irreversible — black to move next

	for (int i = 0; i < 3; ++i) {
		apply_quiet(board, f6, e6);
		apply_quiet(board, a5, h5);
		apply_quiet(board, e6, f6);
		apply_quiet(board, h5, a5);
	}

	REQUIRE(board.is_repetition(1));
}

TEST_CASE("TC6 - Castling rights change prevents false positive", "[repetition]")
{
	Board board(FEN_CASTLING);

	// Move a-rooks off home squares — both sides lose queenside castling rights.
	apply_quiet(board, a1, a2);
	apply_quiet(board, a8, a7);
	apply_quiet(board, a2, a1); // pieces return, rights permanently gone
	apply_quiet(board, a7, a8);

	// Second cycle: post-rights-loss position repeats (twofold only, not threefold).
	apply_quiet(board, a1, a2);
	apply_quiet(board, a8, a7);
	apply_quiet(board, a2, a1);
	apply_quiet(board, a7, a8);

	REQUIRE_FALSE(board.is_repetition(1)); // no false positive
}

TEST_CASE("TC7 - UndoMove fully restores repetition state", "[repetition]")
{
	Board board(FEN_ROOK);

	auto m1 = MoveFactory::MakeQuiet(a1, h1);
	auto m2 = MoveFactory::MakeQuiet(d6, e6);
	auto m3 = MoveFactory::MakeQuiet(h1, a1);
	auto m4 = MoveFactory::MakeQuiet(e6, d6);

	board.DoMove(m1);
	board.DoMove(m2);
	board.DoMove(m3);
	board.DoMove(m4);
	board.UndoMove(m4);
	board.UndoMove(m3);
	board.UndoMove(m2);
	board.UndoMove(m1);

	REQUIRE_FALSE(board.is_repetition(1)); // must match freshly set-up board
}

TEST_CASE("TC9 - Twofold repetition within search tree is a draw", "[repetition]")
{
	Board board(FEN_ROOK);

	// All 5 moves are search moves (no game history).
	apply_quiet(board, a1, h1); // ply 1 — hash stored at index 0
	apply_quiet(board, d6, e6); // ply 2
	apply_quiet(board, h1, a1); // ply 3
	apply_quiet(board, e6, d6); // ply 4 — back to root position
	apply_quiet(board, a1, h1); // ply 5 — same hash as ply 1

	// ply=5: search_root_index = history_size(5) - ply(5) = 0.
	// Index 0 satisfies i >= 0 (in-search), repetitions==1 → returns true.
	REQUIRE(board.is_repetition(5));
}

// A double push sets an en-passant square even when nothing can capture there. By FIDE 9.2.3 only a
// possible capture makes the position a different one.

TEST_CASE("TC10 - A double push nobody can capture counts as the first occurrence", "[repetition]")
{
	Board board("6qk/8/8/8/8/8/P7/K7 w - - 0 1");
	commit_double_push(board, a2, a4);

	commit_quiets(board, {{h8, h7}, {a1, b2}, {h7, h8}, {b2, a1}});
	REQUIRE_FALSE(board.is_repetition(1));

	commit_quiets(board, {{h8, h7}, {a1, b2}, {h7, h8}});
	apply_quiet(board, b2, a1);
	REQUIRE(board.is_repetition(1));
}

TEST_CASE("TC11 - A double push that could be captured is a different position", "[repetition]")
{
	Board board("6qk/8/8/8/1p6/8/P7/K7 w - - 0 1");
	commit_double_push(board, a2, a4);

	commit_quiets(board, {{h8, h7}, {a1, b2}, {h7, h8}, {b2, a1}});
	commit_quiets(board, {{h8, h7}, {a1, b2}, {h7, h8}, {b2, a1}});
	REQUIRE_FALSE(board.is_repetition(1)); // the second occurrence without the capture

	commit_quiets(board, {{h8, h7}, {a1, b2}, {h7, h8}, {b2, a1}});
	REQUIRE(board.is_repetition(1));
}

TEST_CASE("TC12 - A capturable en-passant square in a FEN makes the position different", "[repetition]")
{
	Board board("6qk/8/8/8/Pp6/8/8/K7 b - a3 0 1");

	commit_quiets(board, {{h8, h7}, {a1, b2}, {h7, h8}, {b2, a1}});
	commit_quiets(board, {{h8, h7}, {a1, b2}, {h7, h8}, {b2, a1}});
	REQUIRE_FALSE(board.is_repetition(1));
}

TEST_CASE("TC13 - An en-passant capture ruled out by a pin does not make the position different", "[repetition]")
{
	Board board("1k6/8/8/8/1p6/8/P7/1R5K w - - 0 1"); // b4xa3 would expose the king on b8 to the rook
	commit_double_push(board, a2, a4);

	commit_quiets(board, {{b8, a8}, {h1, h2}, {a8, b8}, {h2, h1}});
	commit_quiets(board, {{b8, a8}, {h1, h2}, {a8, b8}, {h2, h1}});
	REQUIRE(board.is_repetition(1));
}

TEST_CASE("TC14 - An uncapturable en-passant square in a FEN does not hide the first occurrence", "[repetition]")
{
	Board board("6qk/8/8/8/P7/8/8/K7 b - a3 0 1");

	commit_quiets(board, {{h8, h7}, {a1, b2}, {h7, h8}, {b2, a1}});
	commit_quiets(board, {{h8, h7}, {a1, b2}, {h7, h8}, {b2, a1}});
	REQUIRE(board.is_repetition(1));
}

TEST_CASE("TC15 - A search line back to a root after an uncapturable double push is a twofold draw", "[repetition]")
{
	Board board("6qk/8/8/8/8/8/P7/K7 w - - 0 1");
	commit_double_push(board, a2, a4);

	apply_quiet(board, h8, h7);
	apply_quiet(board, a1, b2);
	apply_quiet(board, h7, h8);
	apply_quiet(board, b2, a1);
	REQUIRE(board.is_repetition(4));
}
