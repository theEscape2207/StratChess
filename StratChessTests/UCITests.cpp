// UCITests.cpp — Catch2 [uci] tests for the session/administrative commands:
// parse_go() parameter parsing, search-limit translation, cmd_position, cmd_setoption, cmd_ucinewgame,
// dispatch() and the received-command log. cmd_go/cmd_eval/cmd_perft (the
// commands that run search and report on it) are in the UCIEval, UCIPerft and UCIGo*Tests.cpp files.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "UCITestFixture.h"
#include "AIPerplex.h"
#include "Board.h"
#include "MoveFactory.h"
#include "MoveFormatter.h"
#include "Version.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

using P = UciHandler::GoParams;

TEST_CASE("UciHandler: a fresh handler starts at the standard position", "[uci]")
{
	UciHandlerTestFixture fix;
	REQUIRE(fix.board().ExtractFEN() == "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
}

// ---------------------------------------------------------------------------
// parse_go — standard clock params
// ---------------------------------------------------------------------------

TEST_CASE("parse_go: wtime/btime/winc/binc", "[uci]")
{
	auto p = UciHandler::parse_go("go wtime 120000 btime 90000 winc 2000 binc 1000");
	REQUIRE(p.wtime == 120000);
	REQUIRE(p.btime == 90000);
	REQUIRE(p.winc == 2000);
	REQUIRE(p.binc == 1000);
	REQUIRE(p.movestogo == 0);
	REQUIRE(p.depth == 0);
	REQUIRE(p.movetime == 0);
	REQUIRE(p.infinite == false);
}

TEST_CASE("parse_go: movestogo", "[uci]")
{
	auto p = UciHandler::parse_go("go wtime 60000 btime 60000 movestogo 20");
	REQUIRE(p.wtime == 60000);
	REQUIRE(p.movestogo == 20);
}

TEST_CASE("parse_go: movetime", "[uci]")
{
	auto p = UciHandler::parse_go("go movetime 5000");
	REQUIRE(p.movetime == 5000);
	REQUIRE(p.wtime == 0);
	REQUIRE(p.infinite == false);
}

TEST_CASE("parse_go: depth", "[uci]")
{
	auto p = UciHandler::parse_go("go depth 8");
	REQUIRE(p.depth == 8);
	REQUIRE(p.movetime == 0);
	REQUIRE(p.infinite == false);
}

TEST_CASE("parse_go: infinite", "[uci]")
{
	auto p = UciHandler::parse_go("go infinite");
	REQUIRE(p.infinite == true);
	REQUIRE(p.wtime == 0);
	REQUIRE(p.movetime == 0);
	REQUIRE(p.depth == 0);
}

TEST_CASE("parse_go: depth + infinite", "[uci]")
{
	// Analysis mode: fixed depth, no time pressure
	auto p = UciHandler::parse_go("go infinite depth 10");
	REQUIRE(p.infinite == true);
	REQUIRE(p.depth == 10);
}

TEST_CASE("parse_go: nodes", "[uci]")
{
	auto p = UciHandler::parse_go("go nodes 20000");
	REQUIRE(p.nodes == 20000);
	REQUIRE(p.movetime == 0);
	REQUIRE(p.depth == 0);
	REQUIRE(p.infinite == false);
}

TEST_CASE("parse_go: no nodes token — p.nodes stays 0", "[uci]")
{
	auto p = UciHandler::parse_go("go wtime 60000 btime 60000");
	REQUIRE(p.nodes == 0);
}

// ---------------------------------------------------------------------------
// parse_go — robustness
// ---------------------------------------------------------------------------

TEST_CASE("parse_go: unknown tokens are silently skipped", "[uci]")
{
	// GUI may send tokens the engine doesn't know; must not crash or misparse.
	auto p = UciHandler::parse_go("go wtime 5000 ponder searchmoves e2e4 btime 4000");
	REQUIRE(p.wtime == 5000);
	REQUIRE(p.btime == 4000);
	// Unknown tokens ('ponder', 'searchmoves', 'e2e4') produce no field changes
	REQUIRE(p.depth == 0);
	REQUIRE(p.movetime == 0);
	REQUIRE(p.infinite == false);
}

TEST_CASE("parse_go: bare 'go' with no params — all fields default", "[uci]")
{
	auto p = UciHandler::parse_go("go");
	REQUIRE(p.wtime == 0);
	REQUIRE(p.btime == 0);
	REQUIRE(p.winc == 0);
	REQUIRE(p.binc == 0);
	REQUIRE(p.movestogo == 0);
	REQUIRE(p.depth == 0);
	REQUIRE(p.movetime == 0);
	REQUIRE(p.infinite == false);
}

TEST_CASE("parse_go: params in non-standard order", "[uci]")
{
	// UCI spec does not guarantee ordering — engine must handle any order.
	auto p = UciHandler::parse_go("go binc 500 btime 30000 movestogo 10 winc 1000 wtime 45000");
	REQUIRE(p.wtime == 45000);
	REQUIRE(p.btime == 30000);
	REQUIRE(p.winc == 1000);
	REQUIRE(p.binc == 500);
	REQUIRE(p.movestogo == 10);
}

// ---------------------------------------------------------------------------
// search_limits_for — parsed UCI parameters to search policy
// ---------------------------------------------------------------------------

TEST_CASE("search_limits_for: time policy", "[uci]")
{
	const P params{.wtime = 60000, .btime = 30000, .winc = 1000, .binc = 500, .movestogo = 20};

	SECTION("movetime takes precedence over clock")
	{
		P with_movetime = params;
		with_movetime.movetime = 2500;
		const SearchLimits limits = UciHandler::search_limits_for(with_movetime, WHITE);
		REQUIRE(limits.movetime == std::chrono::milliseconds(2500));
		REQUIRE_FALSE(limits.clock.has_value());
	}

	SECTION("clock follows the side to move")
	{
		const SearchLimits white = UciHandler::search_limits_for(params, WHITE);
		const SearchLimits black = UciHandler::search_limits_for(params, BLACK);
		REQUIRE(white.clock.has_value());
		REQUIRE(black.clock.has_value());
		REQUIRE(white.clock->remaining == std::chrono::milliseconds(60000));
		REQUIRE(white.clock->increment == std::chrono::milliseconds(1000));
		REQUIRE(black.clock->remaining == std::chrono::milliseconds(30000));
		REQUIRE(black.clock->increment == std::chrono::milliseconds(500));
		REQUIRE(black.clock->moves_to_go == 20);
	}
}

TEST_CASE("search_limits_for: fallback and depth policy", "[uci]")
{
	SECTION("unconstrained go gets the safe fallback")
	{
		const SearchLimits limits = UciHandler::search_limits_for(P{}, WHITE);
		REQUIRE(limits.movetime == std::chrono::seconds(10));
		REQUIRE(limits.depth == 20);
	}

	SECTION("node and infinite searches get the generous depth cap")
	{
		const SearchLimits nodes = UciHandler::search_limits_for(P{.nodes = 20000}, WHITE);
		const SearchLimits infinite = UciHandler::search_limits_for(P{.infinite = true}, WHITE);
		REQUIRE(nodes.depth == 50);
		REQUIRE(infinite.depth == 50);
		REQUIRE_FALSE(nodes.movetime.has_value());
		REQUIRE_FALSE(infinite.movetime.has_value());
	}

	SECTION("explicit depth overrides node and infinite caps")
	{
		const SearchLimits limits =
		    UciHandler::search_limits_for(P{.depth = 12, .nodes = 20000, .infinite = true}, WHITE);
		REQUIRE(limits.depth == 12);
		REQUIRE(limits.nodes == 20000);
		REQUIRE(limits.infinite);
	}
}

// ---------------------------------------------------------------------------
// cmd_position — game-length replay
// ---------------------------------------------------------------------------

TEST_CASE("cmd_position: replay longer than MAX_PLY does not overflow ply history", "[uci]")
{
	// Every replayed move resets search depth before the next move can index
	// the MAX_PLY-sized undo history. Compare the resulting depth and hash.
	const std::string moves = long_game_moves(300);

	UciHandlerTestFixture fix;
	fix.position("position startpos moves " + moves);

	// Search-depth invariant: every replayed move is permanent, so the
	// undo cursor must be back at 0 when the replay finishes.
	REQUIRE(fix.board().GetSearchDepth() == 0);

	// Ground truth: the same sequence applied with a reset after every move
	// (the known-good permanent-move pattern) must yield the same hash.
	Board truth("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
	std::istringstream ss(moves);
	std::string tok;
	int plies = 0;
	while (ss >> tok) {
		Move m = MoveFormatter::FromUCI(tok, truth);
		REQUIRE(!m.is_null());
		REQUIRE(truth.DoMove(m));
		truth.CommitPosition();
		++plies;
	}
	REQUIRE(plies >= 300); // the scenario really is longer than MAX_PLY
	REQUIRE(fix.board().get_zobrist_hash() == truth.get_zobrist_hash());
}

// ---------------------------------------------------------------------------
// cmd_setoption Threads — survives cmd_ucinewgame()
// ---------------------------------------------------------------------------

TEST_CASE("cmd_setoption: Threads value survives cmd_ucinewgame()", "[uci][smp]")
{
	// Standard UCI usage is setoption once at session start, then ucinewgame before every game,
	// so a ucinewgame that reset the thread count would make Threads non-functional.
	UciHandlerTestFixture fix;
	fix.setoption("setoption name Threads value 4");

	fix.ucinewgame();

	REQUIRE(fix.ai_threads() == 4);
}

TEST_CASE("cmd_setoption: a Threads value past unsigned saturates to the cap, never wraps to 1", "[uci][smp]")
{
	UciHandlerTestFixture fix;
	fix.setoption("setoption name Threads value 4294967296");
	REQUIRE(fix.ai_threads() == AIPerplex::MAX_THREADS);
}

TEST_CASE("cmd_setoption: Threads takes effect immediately on the live ai_", "[uci][smp]")
{
	// A client may send setoption mid-session without an intervening ucinewgame.
	UciHandlerTestFixture fix;
	fix.ucinewgame();
	REQUIRE(fix.ai_threads() == 1);

	fix.setoption("setoption name Threads value 4");
	REQUIRE(fix.ai_threads() == 4);
}

// ---------------------------------------------------------------------------
// cmd_ucinewgame — StartNewGame() lifecycle, not a rebuild
// ---------------------------------------------------------------------------

TEST_CASE("cmd_ucinewgame: does not rebuild the AIPerplex instance", "[uci]")
{
	UciHandlerTestFixture fix;
	const void* first = fix.ai_identity();

	fix.ucinewgame();
	fix.ucinewgame();

	REQUIRE(fix.ai_identity() == first);
}

TEST_CASE("cmd_ucinewgame: a TT entry does not survive into the next game", "[uci][tt]")
{
	UciHandlerTestFixture fix;
	fix.ucinewgame();
	fix.store_tt_marker();
	REQUIRE(fix.has_tt_marker());

	fix.ucinewgame();

	REQUIRE_FALSE(fix.has_tt_marker());
}

TEST_CASE("cmd_uci: advertises the Hash default and policy bounds", "[uci][tt]")
{
	UciHandlerTestFixture fix;
	const std::string output = fix.capture([&] { fix.uci(); });

	REQUIRE(output.find("option name Hash type spin default 192 min 1 max 1536\n") != std::string::npos);
}

// No assertion on the '+' suffix: the release workflow runs this suite on a STRAT_RELEASE build.
TEST_CASE("cmd_uci: id name carries the engine version", "[uci]")
{
	const std::string version(EngineVersion());
	REQUIRE(std::regex_match(version, std::regex(R"(^\d+\.\d+\.\d+(\+([0-9a-f]{8,}|unknown))?$)")));
	REQUIRE(version.substr(0, version.find('+')) == STRAT_PROJECT_VERSION);

	UciHandlerTestFixture fix;
	const auto lines = split_lines(fix.capture([&] { fix.uci(); }));
	REQUIRE_FALSE(lines.empty());
	REQUIRE(lines.front() == "id name StratChess " + version);
}

TEST_CASE("AIPerplex default Hash reports its packed geometry", "[uci][tt]")
{
	// The real default table: this test pins its geometry.
	UciHandlerTestFixture fix{UciHandler::DefaultSearchConfig()};
	fix.ucinewgame();

	REQUIRE(fix.ai_hash_requested_mb() == AIPerplex::DEFAULT_HASH_MB);
	REQUIRE(fix.ai_hash_bucket_count() == 2097152u);
	REQUIRE(fix.ai_hash_memory_mb() == 128);
}

TEST_CASE("cmd_setoption: Hash replaces and reports the live table, then survives ucinewgame", "[uci][tt]")
{
	UciHandlerTestFixture fix;
	fix.ucinewgame();
	const void* original = fix.tt_identity();
	fix.store_tt_marker();

	const std::string output = fix.capture([&] { fix.setoption("setoption name Hash value 6"); });

	REQUIRE(output == "info string hash 4 MiB (65536 buckets)\n");
	REQUIRE(fix.tt_identity() != original);
	REQUIRE_FALSE(fix.has_tt_marker());
	REQUIRE(fix.ai_hash_requested_mb() == 6);
	REQUIRE(fix.ai_hash_memory_mb() == 4);
	REQUIRE(fix.ai_hash_bucket_count() == 65536u);

	const void* configured = fix.tt_identity();
	fix.ucinewgame();
	REQUIRE(fix.tt_identity() == configured);
	REQUIRE(fix.ai_hash_requested_mb() == 6);
	REQUIRE(fix.ai_hash_memory_mb() == 4);
}

TEST_CASE("cmd_setoption: Hash reports round-down and the clamped minimum", "[uci][tt]")
{
	UciHandlerTestFixture fix;
	fix.ucinewgame();

	const std::string rounded = fix.capture([&] { fix.setoption("setoption name Hash value 5"); });
	REQUIRE(rounded == "info string hash 4 MiB (65536 buckets)\n");
	REQUIRE(fix.ai_hash_requested_mb() == 5);
	REQUIRE(fix.ai_hash_memory_mb() == 4);
	REQUIRE(fix.ai_hash_bucket_count() == 65536u);

	const std::string minimum = fix.capture([&] { fix.setoption("setoption name Hash value 0"); });
	REQUIRE(minimum == "info string hash 1 MiB (16384 buckets)\n");
	REQUIRE(fix.ai_hash_requested_mb() == 1);
	REQUIRE(fix.ai_hash_memory_mb() == 1);
	REQUIRE(fix.ai_hash_bucket_count() == 16384u);
}

TEST_CASE("cmd_setoption: malformed Hash leaves the live table unchanged", "[uci][tt]")
{
	UciHandlerTestFixture fix;
	fix.ucinewgame();
	const void* original = fix.tt_identity();

	const std::string output = fix.capture([&] { fix.setoption("setoption name Hash value nope"); });

	REQUIRE(output.empty());
	REQUIRE(fix.tt_identity() == original);
}

TEST_CASE("cmd_setoption: Hash replacement is refused while a search is running", "[uci][tt]")
{
	UciHandlerTestFixture fix;
	fix.ucinewgame();
	fix.setoption("setoption name Hash value 6");
	const void* configured = fix.tt_identity();

	fix.start_silent_search();
	const std::string output = fix.capture([&] { fix.setoption("setoption name Hash value 12"); });
	fix.stop();

	REQUIRE(output == "info string setoption: ignored, a search is in progress -- send 'stop' first\n");
	REQUIRE(fix.tt_identity() == configured);
	REQUIRE(fix.ai_hash_requested_mb() == 6);
}

// The board never carries DRAW_50_MOVES: Game::Run adjudicates the fifty-move rule.
// A high clock therefore has to be handled by the search itself, not by the seed.
TEST_CASE("UCI: a high halfmove clock still yields a searched move", "[uci]")
{
	const int clock = GENERATE(50, 99, 100);
	INFO("halfmove clock: " << clock);

	UciHandlerTestFixture fx;
	fx.ucinewgame();
	fx.position("position fen r1bqkbnr/pppp1ppp/2n5/4p3/2B1P3/5N2/PPPP1PPP/RNBQK2R w KQkq - " + std::to_string(clock) +
	            " 4");
	REQUIRE(fx.board().halfmove_clock() == clock);

	const SearchResult result = fx.run_search_directly(4);

	CHECK_FALSE(result.best_move.is_null());
	CHECK(result.nodes_searched > 0);
}

// ---------------------------------------------------------------------------
// Board::SetupFromFEN failure reporting, and cmd_position's response to it
// ---------------------------------------------------------------------------

TEST_CASE("cmd_position: malformed FEN resets to the start position and reports it", "[uci]")
{
	UciHandlerTestFixture fx;
	fx.position("position startpos moves e2e4");

	REQUIRE(fx.board().GetPiece(e4) == WHITE_PAWN);
	REQUIRE(fx.board().GetCurrentColor() == BLACK);

	const std::string output = fx.capture([&] { fx.position("position fen this-is-not-a-fen"); });

	// The e2e4 position is gone: keeping it would make the engine answer for a
	// position the caller never sent, and the answer would depend on session
	// history.
	CHECK(fx.board().GetPiece(e4) == NO_PIECE);
	CHECK(fx.board().GetPiece(e2) == WHITE_PAWN);
	CHECK(fx.board().GetCurrentColor() == WHITE);
	CHECK(output.find("info string") != std::string::npos);
}

// A FEN without the side-to-move field is rejected and resets the board to
// the starting position, which this test also uses as its prior position.
TEST_CASE("cmd_position: FEN missing the side-to-move field is declined", "[uci]")
{
	UciHandlerTestFixture fx;
	fx.position("position startpos");

	const std::string before = fx.board().ExtractFEN();

	fx.position("position fen 6k1/5ppp/8/8/8/8/5PPP/R5K1");

	CHECK(fx.board().ExtractFEN() == before);
	CHECK(fx.board().GetCurrentColor() == WHITE);
}

// The move list is parsed after the position block, so a declined FEN must abandon the whole
// command — the moves describe a position that was never established.
TEST_CASE("cmd_position: malformed FEN does not replay its move list", "[uci]")
{
	UciHandlerTestFixture fx;
	fx.position("position startpos");

	const std::string before = fx.board().ExtractFEN();

	fx.position("position fen 6k1/5ppp/8/8/8/8/5PPP/R5K1 moves e2e4 e7e5");

	CHECK(fx.board().ExtractFEN() == before);
	CHECK(fx.board().GetPiece(e2) == WHITE_PAWN);
	CHECK(fx.board().GetPiece(e4) == NO_PIECE);
}

TEST_CASE("cmd_position: an illegal move rejects the entire replay", "[uci]")
{
	UciHandlerTestFixture fx;
	const std::string output = fx.capture([&] { fx.position("position startpos moves e2e4 e7e8"); });

	// e7e8 is coordinate-shaped but illegal: it targets Black's own king. The valid
	// prefix must not remain applied when a later token invalidates the whole replay.
	CHECK(output.find("illegal move 'e7e8'") != std::string::npos);
	CHECK(fx.board().GetPiece(e2) == WHITE_PAWN);
	CHECK(fx.board().GetPiece(e4) == NO_PIECE);
	CHECK(fx.board().GetPiece(e7) == BLACK_PAWN);
	CHECK(fx.board().GetPiece(e8) == BLACK_KING);
}

TEST_CASE("cmd_position: an oversized move token rejects the entire replay", "[uci]")
{
	UciHandlerTestFixture fx;
	// "e2e4xx" is a well-formed 4-char prefix with trailing garbage — FromUCI must
	// reject the whole token rather than silently parsing just the prefix.
	const std::string output = fx.capture([&] { fx.position("position startpos moves e2e4xx"); });

	CHECK(output.find("illegal move 'e2e4xx'") != std::string::npos);
	CHECK(fx.board().GetPiece(e2) == WHITE_PAWN);
	CHECK(fx.board().GetPiece(e4) == NO_PIECE);
}

TEST_CASE("cmd_position: legal promotion replay preserves the requested piece", "[uci]")
{
	UciHandlerTestFixture fx;
	const std::string output =
	    fx.capture([&] { fx.position("position fen 4k3/1P6/8/8/8/8/8/4K3 w - - 0 1 moves b7b8n"); });

	CHECK(output.find("illegal move") == std::string::npos);
	CHECK(fx.board().GetPiece(b7) == NO_PIECE);
	CHECK(fx.board().GetPiece(b8) == WHITE_KNIGHT);
}

// A move list past the longest possible game (GameState.h's MAX_UCI_REPLAY_PLIES) describes no
// real game and is refused whole, exactly like an illegal token: "position startpos" itself still
// applies (same as the oversized-token and illegal-move cases above), but none of the move list
// does -- the board is left at plain startpos, not partway through the (uncountably long) list.
TEST_CASE("cmd_position: a move list longer than MAX_UCI_REPLAY_PLIES is refused whole", "[uci]")
{
	UciHandlerTestFixture fx;

	const std::string tooLong = long_game_moves(static_cast<int>(MAX_UCI_REPLAY_PLIES) + 4);
	const std::string output = fx.capture([&] { fx.position("position startpos moves " + tooLong); });

	CHECK(output.find("move list too long") != std::string::npos);
	CHECK(fx.board().GetPiece(e2) == WHITE_PAWN);
	CHECK(fx.board().GetPiece(g1) == WHITE_KNIGHT);
	CHECK(fx.board().GetCurrentColor() == WHITE);
}

// An en-passant square on the wrong rank is repaired while the position stays loaded.
TEST_CASE("cmd_position: en-passant square on a non-3/6 rank is repaired, not rejected", "[uci]")
{
	UciHandlerTestFixture fx;
	const std::string output = fx.capture([&] { fx.position("position fen 4k3/8/8/8/8/8/8/4K3 w - d5 0 1"); });

	CHECK(fx.board().GetPiece(e1) == WHITE_KING);
	CHECK(fx.board().GetPiece(e8) == BLACK_KING);
	CHECK(fx.board().ep_square() == NO_SQUARE);
	CHECK(output.find("rejected FEN") == std::string::npos);
	CHECK(output.find("info string position:") != std::string::npos);
}

// UCI reports metadata repairs through info string because spdlog is off.
// a3 has a plausible rank but is wrong for White to move (which needs rank 6).
TEST_CASE("cmd_position: en-passant square inconsistent with side to move is repaired and reported", "[uci]")
{
	UciHandlerTestFixture fx;
	const std::string output = fx.capture([&] { fx.position("position fen 4k3/8/8/8/8/8/8/4K3 w - a3 0 1"); });

	CHECK(fx.board().ep_square() == NO_SQUARE);
	CHECK(output.find("rank inconsistent") != std::string::npos);
}

// Right rank for the side to move, but no pawn on the square the capture would remove.
TEST_CASE("cmd_position: en-passant square with no pawn to capture is repaired and reported", "[uci]")
{
	UciHandlerTestFixture fx;
	const std::string output = fx.capture([&] { fx.position("position fen 4k3/8/8/8/8/8/8/4K3 b - e3 0 1"); });

	CHECK(fx.board().ep_square() == NO_SQUARE);
	CHECK(output.find("no pawn") != std::string::npos);
}

// The control: a fix that cleared en-passant unconditionally would pass every test above for
// the wrong reason. This one must keep it, and the capture must still be playable.
TEST_CASE("cmd_position: a legal en-passant square is preserved, not cleared", "[uci]")
{
	UciHandlerTestFixture fx;
	const std::string output = fx.capture([&] { fx.position("position fen 8/8/8/3Pp3/8/8/8/4K2k w - e6 0 1"); });

	CHECK(fx.board().ep_square() == e6);
	CHECK(output.find("info string") == std::string::npos);

	// fx.board() is const; the capture itself is checked on an independently loaded board.
	Board board("8/8/8/3Pp3/8/8/8/4K2k w - e6 0 1");
	auto ep = MoveFactory::MakeEnPassant(d5, e6);
	CHECK(board.DoMove(ep));
}

// Castling repair (king or rook missing from where the rights claim) already worked; it was
// equally invisible over UCI. Reuses the two-corrections-at-once FEN from
// FENParser::ValidatePositionAgainstFENMetadata's own throwing-sink test.
TEST_CASE("cmd_position: castling repair is reported via UCI (spdlog is off there)", "[uci]")
{
	UciHandlerTestFixture fx;
	const std::string output = fx.capture([&] { fx.position("position fen 4k3/8/8/8/4P3/8/8/3K4 w Q e6 0 1"); });

	CHECK(fx.board().castling_rights() == CastlingRights::NONE);
	CHECK(fx.board().ep_square() == NO_SQUARE);
	CHECK(output.find("king not on") != std::string::npos);
	CHECK(output.find("no pawn") != std::string::npos);
}

TEST_CASE("cmd_position: an illegal position is declined", "[uci]")
{
	UciHandlerTestFixture fx;
	fx.position("position startpos");

	const std::string before = fx.board().ExtractFEN();

	fx.position("position fen 4k3/8/8/8/8/5b2/8/4RK2 w - - 0 1");

	CHECK(fx.board().ExtractFEN() == before);
}

// ---------------------------------------------------------------------------
// A rejected FEN must not leave the previous position on the board.
//
// The load-bearing property is that the answer does not depend on what was
// loaded before: the same rejected FEN from two different prior positions must
// leave the same board. divide_total (UCITestFixture.h) is used here purely as
// a convenient UCI-level oracle for "what position is the board actually in".
// ---------------------------------------------------------------------------

namespace {

	// Nine white pawns — rejected by FENParser's "too many pawns" rule.
	constexpr const char* kRejectedFen = "4k3/8/P7/8/8/8/PPPPPPPP/4K3 w - - 0 1";
	constexpr const char* kKiwipeteFen = "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1";

} // namespace

TEST_CASE("cmd_position: a rejected FEN gives the same board whatever preceded it", "[uci]")
{
	auto perft_after = [](const std::string& prior) {
		UciHandlerTestFixture fix;
		fix.position(prior);
		fix.position(std::string("position fen ") + kRejectedFen);
		return divide_total(fix.capture([&] { fix.perft("perft 1"); }));
	};

	const auto after_startpos = perft_after("position startpos");
	const auto after_kiwipete = perft_after(std::string("position fen ") + kKiwipeteFen);

	// The rejected FEN must reset both prior positions to the same board.
	REQUIRE(after_startpos == after_kiwipete);
	REQUIRE(after_startpos == 20);
}

TEST_CASE("cmd_position: an unparseable move rejects the entire replay and reports it", "[uci]")
{
	UciHandlerTestFixture fix;

	const std::string output = fix.capture([&] { fix.position("position startpos moves e2e4 zzzz e7e5"); });

	REQUIRE(output.find("info string") != std::string::npos);
	REQUIRE(output.find("zzzz") != std::string::npos);

	// The valid prefix is not committed when a later token invalidates the replay.
	REQUIRE(divide_total(fix.capture([&] { fix.perft("perft 1"); })) == 20);
	REQUIRE(fix.board().GetCurrentColor() == WHITE);
	REQUIRE(fix.board().GetPiece(e2) == WHITE_PAWN);
	REQUIRE(fix.board().GetPiece(e4) == NO_PIECE);
}

// ---------------------------------------------------------------------------
// After a rejected position, go and eval refuse until the next accepted one, so a client that
// misses the info string never gets a bestmove for a position it never sent.
// ---------------------------------------------------------------------------

namespace {

	// Runs 'go depth 1' and returns what it printed. A refused go answers synchronously; an accepted
	// one is joined so its bestmove is in the capture.
	std::string go_output(UciHandlerTestFixture& fx)
	{
		return fx.capture([&] {
			fx.dispatch("go depth 1");
			fx.join_search();
		});
	}

	bool refused_go(const std::string& output)
	{
		return output.find("info string go: no valid position") != std::string::npos &&
		       output.find("bestmove 0000") != std::string::npos && output.find("info depth") == std::string::npos;
	}

} // namespace

TEST_CASE("go: refused after a rejected position", "[uci]")
{
	const std::string rejected =
	    GENERATE(std::string("position fen 4k3/8/P7/8/8/8/PPPPPPPP/4K3 w - - 0 1"),
	             std::string("position fen this-is-not-a-fen"), std::string("position startpos moves e2e5"),
	             std::string("position startpos moves e2e4 zzzz"),
	             std::string("position fen 4k3/8/8/8/8/8/8/4K3 w - - 0 1 moves e1e3"), std::string("position nonsense"),
	             // Repairs are reported, but a failed replay still rejects the whole command.
	             std::string("position fen 4k3/8/8/8/4P3/8/8/3K4 w Q - 0 1 moves e1e3"));
	INFO(rejected);

	UciHandlerTestFixture fx;
	fx.position(rejected);

	const std::string output = go_output(fx);
	CHECK(refused_go(output));
	// Exactly one bestmove: a second would answer a go the client never sent.
	CHECK(output.find("bestmove") == output.rfind("bestmove"));
}

TEST_CASE("go: refused after a move list longer than MAX_UCI_REPLAY_PLIES", "[uci]")
{
	UciHandlerTestFixture fx;
	fx.position("position startpos moves " + long_game_moves(static_cast<int>(MAX_UCI_REPLAY_PLIES) + 4));

	CHECK(refused_go(go_output(fx)));
}

TEST_CASE("go: refusal persists until an accepted position, then searches it", "[uci]")
{
	const std::string recovery = GENERATE(std::string("position startpos moves e2e4"),
	                                      std::string("position fen 4k3/8/8/8/8/8/4P3/4K3 b - - 0 1"));
	INFO(recovery);

	UciHandlerTestFixture fx;
	fx.position("position startpos moves e2e5");

	CHECK(refused_go(go_output(fx)));
	// Repeated refusal, and isready / ucinewgame do not make the rejected position searchable.
	fx.dispatch("isready");
	fx.ucinewgame();
	CHECK(refused_go(go_output(fx)));

	fx.position(recovery);
	const std::string output = go_output(fx);
	CHECK(output.find("no valid position") == std::string::npos);
	const std::string best = extract_bestmove(output);
	CHECK_FALSE(best.empty());
	CHECK(best != "0000");
}

TEST_CASE("go: a fresh handler and a repaired FEN are searchable", "[uci]")
{
	UciHandlerTestFixture fx;
	CHECK_FALSE(refused_go(go_output(fx)));

	// Castling right with no rook behind it: repaired, not rejected.
	fx.position("position fen 4k3/8/8/8/4P3/8/8/3K4 w Q - 0 1");
	CHECK_FALSE(refused_go(go_output(fx)));
}

TEST_CASE("eval: refused after a rejected position, restored by an accepted one", "[uci]")
{
	UciHandlerTestFixture fx;
	fx.position("position fen this-is-not-a-fen");

	const std::string refused = fx.capture([&] { fx.eval(); });
	CHECK(refused.find("info string eval: no valid position") != std::string::npos);
	CHECK(refused.find("static eval") == std::string::npos);

	fx.position("position startpos");
	CHECK(fx.capture([&] { fx.eval(); }).find("static eval") != std::string::npos);
}

// Perft is exempt: it is a developer command, and Run-PerftCheck.ps1 classifies a rejected FEN by the
// start-position counts it still answers with.
TEST_CASE("perft: still answers for the reset board after a rejected FEN", "[uci]")
{
	UciHandlerTestFixture fx;
	fx.position("position fen this-is-not-a-fen");

	CHECK(divide_total(fx.capture([&] { fx.perft("go perft 1"); })) == 20);
}

// ---------------------------------------------------------------------------
// Commands that mutate state a running search reads are refused
// ---------------------------------------------------------------------------

TEST_CASE("cmd_position: refused while a search is running, board untouched", "[uci]")
{
	UciHandlerTestFixture fix;
	fix.position("position startpos");

	fix.start_silent_search();
	const std::string output = fix.capture([&] { fix.position("position fen 4k3/8/8/8/8/8/8/4K2R w K - 0 1"); });
	fix.stop();

	REQUIRE(output.find("info string") != std::string::npos);
	REQUIRE(output.find("position") != std::string::npos);

	// The refusal must be a refusal: a partially applied position would be
	// worse than either honouring or rejecting the command outright.
	REQUIRE(divide_total(fix.capture([&] { fix.perft("perft 1"); })) == 20);
	REQUIRE(fix.board().GetCurrentColor() == WHITE);
}

// The client now believes its refused position is loaded, so the next go must not answer for the
// board it replaced.
TEST_CASE("cmd_position: refused mid-search, go and eval refuse until an accepted position", "[uci]")
{
	UciHandlerTestFixture fx;
	fx.position("position startpos");

	fx.start_silent_search();
	fx.position("position startpos moves e2e4");
	fx.stop();

	CHECK(refused_go(go_output(fx)));
	CHECK(fx.capture([&] { fx.eval(); }).find("info string eval: no valid position") != std::string::npos);

	fx.position("position startpos moves e2e4");
	const std::string output = go_output(fx);
	CHECK(output.find("no valid position") == std::string::npos);
	CHECK(extract_bestmove(output) != "0000");
	CHECK_FALSE(extract_bestmove(output).empty());
}

// A go sent while the first search still runs stops it, so its bestmove comes before the refusal's.
TEST_CASE("cmd_position: refused mid-search, a second go answers after the running search", "[uci]")
{
	UciHandlerTestFixture fx;
	fx.position("position startpos");
	fx.dispatch("go infinite");
	fx.position("position startpos moves e2e4");

	fx.dispatch("go depth 1");
	fx.stop(); // ends the infinite search if the go left it running
	const std::string output = fx.output();
	const auto first = output.find("bestmove");
	REQUIRE(first != std::string::npos);
	CHECK(output.compare(first, 13, "bestmove 0000") != 0);
	CHECK(output.rfind("bestmove 0000") > first);
	CHECK(output.find("info string go: no valid position") > first);
}

TEST_CASE("cmd_setoption: refused while a search is running", "[uci][smp]")
{
	UciHandlerTestFixture fix;
	fix.ucinewgame();
	fix.setoption("setoption name Threads value 2");
	REQUIRE(fix.ai_threads() == 2);

	fix.start_silent_search();
	const std::string output = fix.capture([&] { fix.setoption("setoption name Threads value 8"); });
	fix.stop();

	REQUIRE(output.find("info string") != std::string::npos);

	// SetThreads on a live AI is the dangerous half of the pair, so the guard
	// must run before any state changes.
	REQUIRE(fix.ai_threads() == 2);
}

TEST_CASE("Both commands work normally once the search is over", "[uci]")
{
	// Neither stopped nor joined: a client sends 'position' the instant it reads bestmove, while
	// the launch thread is still joinable, and the guard must already accept it.
	UciHandlerTestFixture fix;
	fix.ucinewgame();

	fix.dispatch("go depth 1");
	REQUIRE(fix.wait_for_output("bestmove", std::chrono::seconds(10)));

	fix.position("position startpos moves e2e4");
	REQUIRE(fix.board().GetCurrentColor() == BLACK);
	REQUIRE(fix.output().find("ignored") == std::string::npos);
	fix.join_search();
	REQUIRE(divide_total(fix.capture([&] { fix.perft("perft 1"); })) == 20);

	fix.setoption("setoption name Threads value 3");
	REQUIRE(fix.ai_threads() == 3);
}

// ---------------------------------------------------------------------------
// dispatch() and the received-command log
// ---------------------------------------------------------------------------

// A path in the system temp directory, unique per test, so two tests never
// share a log file -- which is the property CreateUciCommandLogger's
// unregistered, handler-owned logger exists to provide.
static std::filesystem::path temp_log_path(const std::string& stem)
{
	return std::filesystem::temp_directory_path() /
	       ("strat_uci_log_" + stem + "_" + std::to_string(std::random_device{}()) + ".log");
}

static std::string read_file(const std::filesystem::path& path)
{
	std::ifstream in(path);
	return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

TEST_CASE("dispatch: returns false for quit and true for everything else", "[uci]")
{
	UciHandlerTestFixture fix;

	REQUIRE(fix.capture([&] { REQUIRE(fix.dispatch("isready")); }) == "readyok\n");
	REQUIRE(fix.dispatch("not a uci command"));
	REQUIRE(fix.dispatch("position startpos"));
	REQUIRE_FALSE(fix.dispatch("quit"));
}

TEST_CASE("command log: nothing is written unless it is enabled", "[uci]")
{
	// The default a match run gets. There is no path to check for absence here
	// by design -- with no logger there is no filename either, so the assertion
	// is that dispatching is inert.
	UciHandlerTestFixture fix;
	const auto before = std::filesystem::current_path() / "logs";
	const bool logs_existed = std::filesystem::exists(before);

	fix.dispatch("isready");

	if (!logs_existed) {
		REQUIRE_FALSE(std::filesystem::exists(before));
	}
}

TEST_CASE("command log: records every received command, including ignored ones", "[uci]")
{
	const auto path = temp_log_path("received");

	{
		UciHandlerTestFixture fix;
		REQUIRE(fix.handler.EnableCommandLog(path.string()));

		fix.dispatch("isready");
		// Silently ignored by the command loop, and still logged: "the GUI
		// sent something the engine did not act on" is exactly the question
		// this answers.
		fix.dispatch("ponderhit");
		fix.dispatch("position startpos moves e2e4");
	} // handler destroyed -> sink released

	const std::string contents = read_file(path);
	REQUIRE(contents.find(">> isready") != std::string::npos);
	REQUIRE(contents.find(">> ponderhit") != std::string::npos);
	REQUIRE(contents.find(">> position startpos moves e2e4") != std::string::npos);

	// Released with the handler, so the file can be removed while the process
	// lives on. A registered logger under a fixed name would still hold it.
	REQUIRE(std::filesystem::remove(path));
}

TEST_CASE("command log: two handlers log to their own files", "[uci]")
{
	// The regression that a spdlog-registry logger would cause: the second
	// handler would silently inherit the first one's file, and this test would
	// find the second command in the first file.
	const auto first_path = temp_log_path("first");
	const auto second_path = temp_log_path("second");

	{
		UciHandlerTestFixture first;
		REQUIRE(first.handler.EnableCommandLog(first_path.string()));
		first.dispatch("isready");

		UciHandlerTestFixture second;
		REQUIRE(second.handler.EnableCommandLog(second_path.string()));
		second.dispatch("ucinewgame");
	}

	const std::string first_contents = read_file(first_path);
	const std::string second_contents = read_file(second_path);

	REQUIRE(first_contents.find(">> isready") != std::string::npos);
	REQUIRE(first_contents.find(">> ucinewgame") == std::string::npos);
	REQUIRE(second_contents.find(">> ucinewgame") != std::string::npos);
	REQUIRE(second_contents.find(">> isready") == std::string::npos);

	REQUIRE(std::filesystem::remove(first_path));
	REQUIRE(std::filesystem::remove(second_path));
}

TEST_CASE("command log: an unopenable path is reported, not silently ignored", "[uci]")
{
	// The parent has to be impossible to create on EVERY platform, which "a path that does not
	// exist" is not: spdlog's file_helper::open creates missing directories, so an absent path is
	// opened rather than refused. A drive letter is no help either — 'Z:/...' is an absent drive
	// on Windows but an ordinary relative directory name on Linux, which is how the first version
	// of this test passed locally and failed all three Linux jobs.
	//
	// A regular FILE used as a directory component cannot be created through anywhere.
	const auto blocker = temp_log_path("blocker");
	{
		std::ofstream create(blocker);
		create << "not a directory\n";
	}
	REQUIRE(std::filesystem::is_regular_file(blocker));

	UciHandlerTestFixture fix;
	REQUIRE_FALSE(fix.handler.EnableCommandLog((blocker / "uci.log").string()));

	REQUIRE(std::filesystem::remove(blocker));
}

TEST_CASE("DefaultCommandLogPath: carries the process id", "[uci]")
{
	// Six engines share one working directory at -Concurrency 6, and the file
	// sink is not process-safe.
	const std::string path = UciHandler::DefaultCommandLogPath();
	REQUIRE(path.starts_with("logs/uci_commands_"));
	REQUIRE(path.ends_with(".log"));

	const auto digits_begin = path.find_last_of('_') + 1;
	const std::string pid = path.substr(digits_begin, path.size() - digits_begin - 4);
	REQUIRE_FALSE(pid.empty());
	REQUIRE(std::all_of(pid.begin(), pid.end(), [](char c) { return c >= '0' && c <= '9'; }));
}

// ---------------------------------------------------------------------------
// cmd_setoption — SearchTuning options
// ---------------------------------------------------------------------------

TEST_CASE("cmd_uci: advertises the tuning options after Hash", "[uci][tuning]")
{
	UciHandlerTestFixture fix;
	const std::string output = fix.capture([&] { fix.uci(); });

	const auto hash = output.find("option name Hash ");
	const auto rfp = output.find("option name ReverseFutility type check default true\n");
	const auto uciok = output.find("uciok\n");
	REQUIRE(hash != std::string::npos);
	REQUIRE(rfp != std::string::npos);
	REQUIRE(hash < rfp);
	REQUIRE(rfp < uciok);
	REQUIRE(output.find("option name LateMovePruning type check default true\n") != std::string::npos);
	REQUIRE(output.find("option name LateMovePruningDepth2StoreUpper type check default true\n") != std::string::npos);
	REQUIRE(output.find("option name Contempt type spin default 0 min 0 max 100\n") != std::string::npos);
}

TEST_CASE("cmd_setoption: Contempt applies a positive value and refuses a signed one", "[uci][tuning][contempt]")
{
	UciHandlerTestFixture fix;

	const std::string applied = fix.capture([&] { fix.setoption("setoption name Contempt value 20"); });
	REQUIRE(applied == "info string Contempt 20\n");
	REQUIRE(fix.ai_tuning().contempt == 20);

	// The engine's UCI parser takes unsigned decimal digits only, so a negative contempt cannot be
	// set this way at all. Pinned here rather than left to be discovered by a strength-lab run that
	// would silently measure the default: the domain is [0, 100] for exactly this reason.
	const std::string refused = fix.capture([&] { fix.setoption("setoption name Contempt value -20"); });
	REQUIRE(refused.find("not applied") != std::string::npos);
	REQUIRE(fix.ai_tuning().contempt == 20);
}

TEST_CASE("cmd_setoption: FrontierFutilityMaxDepth applies 1 and refuses 3", "[uci][tuning]")
{
	UciHandlerTestFixture fix;

	// A lab run measuring depth 1 against the default does so through this option alone, so a value
	// that failed to apply would silently measure the default.
	const std::string applied = fix.capture([&] { fix.setoption("setoption name FrontierFutilityMaxDepth value 1"); });
	REQUIRE(applied == "info string FrontierFutilityMaxDepth 1\n");
	REQUIRE(fix.ai_tuning().frontier_futility_max_depth == 1);

	const std::string refused = fix.capture([&] { fix.setoption("setoption name FrontierFutilityMaxDepth value 3"); });
	REQUIRE(refused.find("not applied") != std::string::npos);
	REQUIRE(fix.ai_tuning().frontier_futility_max_depth == 1);
}

TEST_CASE("cmd_setoption: ReverseFutilityTtRefine applies both check values", "[uci][tuning]")
{
	UciHandlerTestFixture fix;

	// The lab measures the refinement through this option alone, so a value that failed to apply
	// would silently measure the default. Off first, so each step moves the value.
	for (const bool enabled : {false, true}) {
		const std::string value = enabled ? "true" : "false";
		const std::string output =
		    fix.capture([&] { fix.setoption("setoption name ReverseFutilityTtRefine value " + value); });
		CHECK(output == "info string ReverseFutilityTtRefine " + value + "\n");
		CHECK(fix.ai_tuning().reverse_futility_tt_refine_enabled == enabled);
	}
}

TEST_CASE("cmd_setoption: a changed tuning value is applied, reported and clears the TT", "[uci][tuning][tt]")
{
	UciHandlerTestFixture fix;
	fix.ucinewgame();
	fix.store_tt_marker();

	const std::string same = fix.capture([&] { fix.setoption("setoption name ReverseFutilityMargin value 100"); });
	REQUIRE(same == "info string ReverseFutilityMargin 100\n");
	REQUIRE(fix.has_tt_marker());

	const std::string changed = fix.capture([&] { fix.setoption("setoption name ReverseFutilityMargin value 150"); });
	REQUIRE(changed == "info string ReverseFutilityMargin 150\n");
	REQUIRE(fix.ai_tuning().reverse_futility_margin == 150);
	REQUIRE_FALSE(fix.has_tt_marker());
}

TEST_CASE("cmd_setoption: depth-2 LMP store policy applies both check values and clears old bounds",
          "[uci][tuning][tt]")
{
	UciHandlerTestFixture fix;
	for (const bool enabled : {false, true}) {
		fix.store_tt_marker();
		const std::string value = enabled ? "true" : "false";
		const std::string output =
		    fix.capture([&] { fix.setoption("setoption name LateMovePruningDepth2StoreUpper value " + value); });
		CHECK(output == "info string LateMovePruningDepth2StoreUpper " + value + "\n");
		CHECK(fix.ai_tuning().late_move_pruning_depth2_store_upper == enabled);
		CHECK_FALSE(fix.has_tt_marker());
	}
}

TEST_CASE("cmd_setoption: an invalid tuning value is reported and changes nothing", "[uci][tuning][tt]")
{
	UciHandlerTestFixture fix;
	fix.ucinewgame();
	fix.store_tt_marker();

	for (const char* line : {"setoption name ReverseFutilityMargin value 1001",
	                         "setoption name ReverseFutilityMargin value 12x", "setoption name LateMovePruning value 1",
	                         "setoption name LateMovePruning", "setoption name LateMovePruningDepth2StoreUpper value 1",
	                         "setoption name LateMovePruningDepth2StoreUpper value 0"}) {
		const std::string output = fix.capture([&] { fix.setoption(line); });
		CAPTURE(line);
		REQUIRE(output.starts_with("info string "));
		REQUIRE(output.find(" not applied: ") != std::string::npos);
	}
	REQUIRE(fix.ai_tuning() == SearchTuning{});
	REQUIRE(fix.has_tt_marker());
}

TEST_CASE("cmd_setoption: an unknown option stays silent", "[uci][tuning]")
{
	UciHandlerTestFixture fix;
	fix.ucinewgame();
	const std::string output = fix.capture([&] { fix.setoption("setoption name reversefutility value false"); });
	REQUIRE(output.empty());
	REQUIRE(fix.ai_tuning() == SearchTuning{});
}

TEST_CASE("cmd_setoption: the echo shows the value as applied, tabs trimmed", "[uci][tuning]")
{
	UciHandlerTestFixture fix;
	fix.ucinewgame();
	const std::string output = fix.capture([&] { fix.setoption("setoption name LateMovePruning value \tfalse\t"); });
	REQUIRE(output == "info string LateMovePruning false\n");
	REQUIRE_FALSE(fix.ai_tuning().late_move_pruning_enabled);
}

TEST_CASE("cmd_setoption: tuning is refused while a search is running", "[uci][tuning]")
{
	UciHandlerTestFixture fix;
	fix.ucinewgame();

	fix.start_silent_search();
	const std::string output = fix.capture([&] { fix.setoption("setoption name LateMovePruning value false"); });
	fix.stop();

	REQUIRE(output == "info string setoption: ignored, a search is in progress -- send 'stop' first\n");
	REQUIRE(fix.ai_tuning().late_move_pruning_enabled);
}

TEST_CASE("cmd_setoption: tuning survives cmd_ucinewgame()", "[uci][tuning]")
{
	UciHandlerTestFixture fix;
	fix.setoption("setoption name FrontierFutilityMargin value 250");

	fix.ucinewgame();

	REQUIRE(fix.ai_tuning().frontier_futility_margin == 250);
}

TEST_CASE("cmd_setoption: SingularExtensions toggles both ways", "[uci][tuning]")
{
	UciHandlerTestFixture fix;
	fix.ucinewgame();
	REQUIRE(fix.ai_tuning().singular_extensions_enabled);

	fix.setoption("setoption name SingularExtensions value false");
	REQUIRE_FALSE(fix.ai_tuning().singular_extensions_enabled);
	fix.setoption("setoption name SingularExtensions value true");
	REQUIRE(fix.ai_tuning().singular_extensions_enabled);
}

TEST_CASE("cmd_setoption: singular knobs reach the search", "[uci][tuning]")
{
	UciHandlerTestFixture fix;
	fix.ucinewgame();

	fix.setoption("setoption name SingularMinDepth value 10");
	fix.setoption("setoption name SingularTtDepthMargin value 1");
	fix.setoption("setoption name SingularMarginFactor value 5");

	REQUIRE(fix.ai_tuning().singular_min_depth == 10);
	REQUIRE(fix.ai_tuning().singular_tt_depth_margin == 1);
	REQUIRE(fix.ai_tuning().singular_margin_factor == 5);
}

TEST_CASE("AIPerplex::SetTuning rejects an invalid tuning without touching the TT", "[uci][tuning][service_api]")
{
	UciHandlerTestFixture fix;
	fix.ucinewgame();
	fix.store_tt_marker();

	SearchTuning tuning;
	tuning.min_completion_ratio = std::numeric_limits<double>::quiet_NaN();
	const auto error = fix.set_tuning(tuning);

	REQUIRE(error.has_value());
	REQUIRE(error->field == "min_completion_ratio");
	REQUIRE(fix.ai_tuning() == SearchTuning{});
	REQUIRE(fix.has_tt_marker());
}

TEST_CASE("cmd_setoption: the next search reads the tuning on every thread", "[uci][tuning][smp]")
{
	const unsigned threads = GENERATE(1u, 2u);
	CAPTURE(threads);
	UciHandlerTestFixture fix;
	fix.setoption("setoption name Threads value " + std::to_string(threads));
	// Razoring returns before the move loop at frames frontier futility would prune, and can take them all.
	fix.setoption("setoption name Razoring value false");
	fix.ucinewgame();

	// Deep enough that both prunings fire whatever the helper's timing: at depth 6 two threads can finish
	// without one frontier skip.
	const SearchResult pruned = fix.run_search_directly(8);
	REQUIRE(pruned.telemetry.lmp.skips > 0);
	REQUIRE(pruned.telemetry.frontier.skips > 0);

	fix.setoption("setoption name LateMovePruning value false");
	fix.setoption("setoption name FrontierFutility value false");
	const SearchResult unpruned = fix.run_search_directly(6);
	REQUIRE(unpruned.telemetry.lmp.skips == 0);
	REQUIRE(unpruned.telemetry.frontier.skips == 0);
}
