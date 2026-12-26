// EvasionTests.cpp — Catch2 tests for MoveGenerator::ComputeEvasions(), the generation order it
// shares with ComputeLegalMoves() and ComputeCaptures(), ComputeQuietChecks() and LegalEnPassantPawns().
//
// Search is node-identical only while every generator emits its moves in the same order: the
// sorter breaks score ties by generation index. The evasion tests compare against the pseudo-legal
// generator, which shares its helpers, so the pinned sequences below guard that order on their own.

#include <catch2/catch_test_macros.hpp>
#include "Board.h"
#include "MoveFormatter.h"
#include "MoveGenerator.h"
#include "MoveHelper.h"
#include "Tools/Perft.h"
#include <algorithm>
#include <string>
#include <vector>

namespace {
	// "uci:flags" per move, in list order.
	std::vector<std::string> Tagged(const MoveList& moves)
	{
		std::vector<std::string> out;
		for (const auto& move : moves)
			out.push_back(MoveFormatter::ToUCI(move) + ":" + std::to_string(move.flags()));
		return out;
	}

	// A generator's moves for a position, in emission order.
	template <typename Generate> std::vector<std::string> Sequence(const char* fen, Generate generate)
	{
		Board board(fen);
		MoveList moves;
		generate(board, moves);
		return Tagged(moves);
	}

	// The oracle: ComputeLegalMoves() filtered by DoMove(), in emission order.
	void LegalByOracle(Board& board, MoveList& out)
	{
		MoveList all;
		MoveGenerator::ComputeLegalMoves(board, all);
		for (const auto& move : all)
			if (board.IsLegalMove(move))
				out.push(move);
	}

	bool SameSequence(const MoveList& a, const MoveList& b)
	{
		return std::equal(a.begin(), a.end(), b.begin(), b.end());
	}

	// Visits the board and every position within `depth` plies of it, parents first.
	template <typename Visit> void ForEachPosition(Board& board, int depth, const Visit& visit)
	{
		visit(board);
		if (depth == 0)
			return;
		MoveList moves;
		MoveGenerator::ComputeLegalMoves(board, moves);
		for (const auto& move : moves) {
			if (!board.DoMove(move))
				continue;
			ForEachPosition(board, depth - 1, visit);
			board.UndoMove(move);
		}
	}

	struct Tally {
		int compared{0};
		int mismatches{0};

		void Record(const Board& board, bool matches)
		{
			++compared;
			if (!matches && ++mismatches <= 5)
				UNSCOPED_INFO("mismatch at " << board.ExtractFEN());
		}
	};

	// In check, ComputeEvasions() must be the oracle's list.
	void CompareEvasions(Board& board, Tally& tally)
	{
		if (!board.InCheck())
			return;
		MoveList evasions;
		MoveGenerator::ComputeEvasions(board, evasions);
		MoveList expected;
		LegalByOracle(board, expected);
		tally.Record(board, SameSequence(evasions, expected));
	}

	// In check or not, ComputeCaptures() then ComputeQuiets() must be ComputeLegalMoves() stably
	// partitioned by capture-or-promotion.
	void ComparePartitions(Board& board, Tally& tally)
	{
		MoveList moves;
		MoveGenerator::ComputeLegalMoves(board, moves);
		MoveList expected;
		for (const auto& move : moves)
			if (MoveHelper::IsCapture(move) || MoveHelper::IsPromote(move))
				expected.push(move);
		for (const auto& move : moves)
			if (!MoveHelper::IsCapture(move) && !MoveHelper::IsPromote(move))
				expected.push(move);
		MoveList staged;
		MoveGenerator::ComputeCaptures(board, staged);
		MoveGenerator::ComputeQuiets(board, staged);
		tally.Record(board, SameSequence(staged, expected));
	}

	// The evasions of a hand-built position, checked against the oracle, as UCI strings.
	std::vector<std::string> Evasions(const char* fen)
	{
		INFO("fen = " << fen);
		Board board(fen);
		REQUIRE(board.InCheck());
		MoveList evasions;
		MoveGenerator::ComputeEvasions(board, evasions);
		MoveList expected;
		LegalByOracle(board, expected);
		CHECK(SameSequence(evasions, expected));
		std::vector<std::string> out;
		for (const auto& move : evasions)
			out.push_back(MoveFormatter::ToUCI(move));
		return out;
	}

	std::vector<std::string> SortedTagged(const MoveList& moves)
	{
		auto out = Tagged(moves);
		std::ranges::sort(out);
		return out;
	}

	// The oracle for ComputeQuietChecks(): the legal quiet moves, castling aside, that leave the enemy in check.
	void QuietChecksByOracle(Board& board, MoveList& out)
	{
		MoveList quiets;
		MoveGenerator::ComputeQuiets(board, quiets);
		for (const auto& move : quiets) {
			if (MoveHelper::IsCastle(move) || !board.DoMove(move))
				continue;
			const bool gives_check = board.InCheck();
			board.UndoMove(move);
			if (gives_check)
				out.push(move);
		}
	}

	void LegalQuietChecks(Board& board, MoveList& out)
	{
		MoveList checks;
		MoveGenerator::ComputeQuietChecks(board, checks);
		for (const auto& move : checks)
			if (board.IsLegalMove(move))
				out.push(move);
	}

	struct QuietCheckTally : Tally {
		int checks{0};
		int duplicates{0};
	};

	// The legal moves of ComputeQuietChecks() must be the oracle's set, and none listed twice.
	void CompareQuietChecks(Board& board, QuietCheckTally& tally)
	{
		MoveList generated;
		MoveGenerator::ComputeQuietChecks(board, generated);
		const auto all = SortedTagged(generated);
		if (std::ranges::adjacent_find(all) != all.end())
			++tally.duplicates;
		MoveList legal;
		LegalQuietChecks(board, legal);
		MoveList expected;
		QuietChecksByOracle(board, expected);
		tally.checks += static_cast<int>(expected.size());
		tally.Record(board, SortedTagged(legal) == SortedTagged(expected));
	}

	// The legal quiet checks of a hand-built position, checked against the oracle, as sorted UCI strings.
	std::vector<std::string> QuietChecks(const char* fen)
	{
		INFO("fen = " << fen);
		Board board(fen);
		QuietCheckTally tally;
		CompareQuietChecks(board, tally);
		CHECK(tally.mismatches == 0);
		CHECK(tally.duplicates == 0);
		MoveList legal;
		LegalQuietChecks(board, legal);
		std::vector<std::string> out;
		for (const auto& move : legal)
			out.push_back(MoveFormatter::ToUCI(move));
		std::ranges::sort(out);
		return out;
	}

	// The oracle for LegalEnPassantPawns(): the en-passant captures DoMove() accepts.
	BITBOARD LegalEnPassantByOracle(Board& board)
	{
		MoveList legal;
		LegalByOracle(board, legal);
		BITBOARD from = 0;
		for (const auto& move : legal)
			if (MoveHelper::IsEnPassant(move))
				from |= g_bbMask[move.from()];
		return from;
	}

	struct EnPassantTally : Tally {
		int legal{0};
		int illegal{0}; // positions with a pseudo-legal capture DoMove() rejects
	};

	// With an en-passant square, LegalEnPassantPawns() must be the oracle's pawns.
	void CompareEnPassant(Board& board, EnPassantTally& tally)
	{
		if (board.ep_square() == NO_SQUARE)
			return;
		const BITBOARD expected = LegalEnPassantByOracle(board);
		MoveList moves;
		MoveGenerator::ComputeLegalMoves(board, moves);
		if (expected)
			++tally.legal;
		if (std::any_of(moves.begin(), moves.end(), [expected](const Move& move) {
			    return MoveHelper::IsEnPassant(move) && !(expected & g_bbMask[move.from()]);
		    }))
			++tally.illegal;
		tally.Record(board, MoveGenerator::LegalEnPassantPawns(board) == expected);
	}

	bool Contains(const std::vector<std::string>& moves, const char* uci)
	{
		return std::ranges::find(moves, uci) != moves.end();
	}

	// Both colours, pawn captures in both directions, quiet and capture promotions, single and double
	// pushes, every officer type, en passant and castling.
	constexpr const char* kWhiteFen = "r3k2r/1P4P1/8/3pP3/2N5/5B2/P2Q3P/R3K2R w KQkq d6 0 1";
	constexpr const char* kBlackFen = "r3k2r/p2q3p/2n5/8/3Pp3/5b2/1p4p1/R3K2R b KQkq d3 0 1";
} // namespace

// clang-format off
// The pinned emission order: a change here changes search node counts.
TEST_CASE("Generators keep their emission order", "[movegen]")
{
	CHECK(Sequence(kWhiteFen, MoveGenerator::ComputeLegalMoves) == std::vector<std::string>{
		"b7a8q:15", "b7a8r:14", "b7a8b:13", "b7a8n:12", "e5d6:5", "g7h8q:15", "g7h8r:14", "g7h8b:13", "g7h8n:12",
		"b7b8q:11", "b7b8r:10", "b7b8b:9", "b7b8n:8", "g7g8q:11", "g7g8r:10", "g7g8b:9", "g7g8n:8", "e5e6:0", "a2a4:1",
		"h2h4:1", "a2a3:0", "h2h3:0", "c4b6:0", "c4d6:0", "c4a5:0", "c4a3:0", "c4e3:0", "c4b2:0", "f3d5:4", "f3h5:0",
		"f3e4:0", "f3g4:0", "f3e2:0", "f3g2:0", "f3d1:0", "a1b1:0", "a1c1:0", "a1d1:0", "h1f1:0", "h1g1:0", "d2h6:0",
		"d2a5:0", "d2d5:4", "d2g5:0", "d2b4:0", "d2d4:0", "d2f4:0", "d2c3:0", "d2d3:0", "d2e3:0", "d2b2:0", "d2c2:0",
		"d2e2:0", "d2f2:0", "d2g2:0", "d2c1:0", "d2d1:0", "e1e2:0", "e1f2:0", "e1d1:0", "e1f1:0", "e1g1:2", "e1c1:3"});
	CHECK(Sequence(kWhiteFen, MoveGenerator::ComputeCaptures) == std::vector<std::string>{
		"b7a8q:15", "b7a8r:14", "b7a8b:13", "b7a8n:12", "e5d6:5", "g7h8q:15", "g7h8r:14", "g7h8b:13", "g7h8n:12",
		"b7b8q:11", "b7b8r:10", "b7b8b:9", "b7b8n:8", "g7g8q:11", "g7g8r:10", "g7g8b:9", "g7g8n:8", "f3d5:4", "d2d5:4"});
	CHECK(Sequence(kBlackFen, MoveGenerator::ComputeLegalMoves) == std::vector<std::string>{
		"e4d3:5", "b2a1q:15", "b2a1r:14", "b2a1b:13", "b2a1n:12", "g2h1q:15", "g2h1r:14", "g2h1b:13", "g2h1n:12",
		"b2b1q:11", "b2b1r:10", "b2b1b:9", "b2b1n:8", "g2g1q:11", "g2g1r:10", "g2g1b:9", "g2g1n:8", "a7a6:0", "h7h6:0",
		"a7a5:1", "h7h5:1", "e4e3:0", "c6b8:0", "c6d8:0", "c6e7:0", "c6a5:0", "c6e5:0", "c6b4:0", "c6d4:4", "f3h5:0",
		"f3g4:0", "f3e2:0", "f3d1:0", "a8b8:0", "a8c8:0", "a8d8:0", "h8f8:0", "h8g8:0", "d7c8:0", "d7d8:0", "d7b7:0",
		"d7c7:0", "d7e7:0", "d7f7:0", "d7g7:0", "d7d6:0", "d7e6:0", "d7d5:0", "d7f5:0", "d7d4:4", "d7g4:0", "d7h3:0",
		"e8d8:0", "e8f8:0", "e8e7:0", "e8f7:0", "e8g8:2", "e8c8:3"});
	CHECK(Sequence(kBlackFen, MoveGenerator::ComputeCaptures) == std::vector<std::string>{
		"e4d3:5", "b2a1q:15", "b2a1r:14", "b2a1b:13", "b2a1n:12", "g2h1q:15", "g2h1r:14", "g2h1b:13", "g2h1n:12",
		"b2b1q:11", "b2b1r:10", "b2b1b:9", "b2b1n:8", "g2g1q:11", "g2g1r:10", "g2g1b:9", "g2g1n:8", "c6d4:4", "d7d4:4"});
}
// clang-format on

TEST_CASE("Evasions equal the legal subsequence of the pseudo-legal list", "[movegen][evasion]")
{
	Tally tally;
	for (const auto& position : Testing::Perft::get_test_positions(false)) {
		Board board(position.fen);
		ForEachPosition(board, 3, [&tally](Board& b) { CompareEvasions(b, tally); });
	}
	INFO("in-check positions compared: " << tally.compared);
	CHECK(tally.mismatches == 0);
	// A walk that reaches few checks proves little.
	CHECK(tally.compared > 1000);
}

TEST_CASE("Captures then quiets partition the pseudo-legal list", "[movegen]")
{
	Tally tally;
	for (const auto& position : Testing::Perft::get_test_positions(false)) {
		Board board(position.fen);
		ForEachPosition(board, 2, [&tally](Board& b) { ComparePartitions(b, tally); });
	}
	INFO("positions compared: " << tally.compared);
	CHECK(tally.mismatches == 0);
	CHECK(tally.compared > 5'000);
}

TEST_CASE("Quiet checks equal the legal quiet moves that give check", "[movegen][quietcheck]")
{
	QuietCheckTally tally;
	for (const auto& position : Testing::Perft::get_test_positions(false)) {
		Board board(position.fen);
		ForEachPosition(board, 2, [&tally](Board& b) { CompareQuietChecks(b, tally); });
	}
	INFO("positions compared: " << tally.compared << ", quiet checks: " << tally.checks);
	CHECK(tally.mismatches == 0);
	CHECK(tally.duplicates == 0);
	CHECK(tally.checks > 500);
}

TEST_CASE("Quiet checks: discovered by each kind of front piece", "[movegen][quietcheck]")
{
	using Moves = std::vector<std::string>;
	// A pawn off a rank, and off a diagonal with a queen behind it. The queen's own checks are direct.
	CHECK(QuietChecks("8/8/8/R2P3k/8/8/8/K7 w - - 0 1") == Moves{"d5d6"});
	CHECK(QuietChecks("4k3/8/2P5/8/Q7/8/8/K7 w - - 0 1") == Moves{"a4a8", "a4e4", "c6c7"});
	// A knight; d6 and f6 check both ways and are listed once.
	CHECK(QuietChecks("4k3/8/8/8/4N3/8/8/K3R3 w - - 0 1") ==
	      Moves{"e4c3", "e4c5", "e4d2", "e4d6", "e4f2", "e4f6", "e4g3", "e4g5"});
	CHECK(QuietChecks("4k3/8/8/8/4B3/8/8/K3R3 w - - 0 1").size() == 13);
	CHECK(QuietChecks("7k/8/8/8/3R4/8/1B6/K7 w - - 0 1").size() == 14);
	// The king off the line only: e3 and e5 stay on it.
	CHECK(QuietChecks("4k3/8/8/8/4K3/8/8/4R3 w - - 0 1") == Moves{"e4d3", "e4d4", "e4d5", "e4f3", "e4f4", "e4f5"});
	// Black, a pawn off a rank.
	CHECK(QuietChecks("k7/8/8/8/K3p2r/8/8/8 b - - 0 1") == Moves{"e4e3"});
}

TEST_CASE("Quiet checks: a front piece that stays on the line does not check", "[movegen][quietcheck]")
{
	CHECK(QuietChecks("4k3/8/8/8/4P3/8/8/K3R3 w - - 0 1").empty());
}

TEST_CASE("Quiet checks: a double push keeps its move type", "[movegen][quietcheck]")
{
	CHECK(QuietChecks("8/8/8/3k4/8/8/4P3/K7 w - - 0 1") == std::vector<std::string>{"e2e4"});
	CHECK(QuietChecks("k7/4p3/8/8/3K4/8/8/8 b - - 0 1") == std::vector<std::string>{"e7e5"});
}

TEST_CASE("Quiet checks: a pinned checker is left to DoMove()", "[movegen][quietcheck]")
{
	constexpr const char* kPinnedFen = "4r1k1/8/8/8/4N3/8/8/4K3 w - - 0 1";
	const Board board(kPinnedFen);
	MoveList generated;
	MoveGenerator::ComputeQuietChecks(board, generated);
	REQUIRE(generated.size() == 1);
	CHECK(MoveFormatter::ToUCI(generated[0]) == "e4f6");
	CHECK(QuietChecks(kPinnedFen).empty());
}

TEST_CASE("Quiet checks: castling is left out even when it checks", "[movegen][quietcheck]")
{
	constexpr const char* kCastleFen = "5k2/8/8/8/8/8/8/4K2R w K - 0 1";
	Board board(kCastleFen);
	const Move castle = MoveFormatter::FromUCI("e1g1", board);
	REQUIRE(MoveHelper::IsCastle(castle));
	REQUIRE(board.DoMove(castle));
	REQUIRE(board.InCheck());
	CHECK(QuietChecks(kCastleFen) == std::vector<std::string>{"h1f1", "h1h8"});
}

TEST_CASE("Evasions: double check leaves king moves only", "[movegen][evasion]")
{
	const auto moves = Evasions("4r1k1/8/8/8/8/3n4/8/4K3 w - - 0 1");
	REQUIRE_FALSE(moves.empty());
	for (const auto& move : moves)
		CHECK(move.starts_with("e1"));
}

TEST_CASE("Evasions: the king may not retreat along the checking line", "[movegen][evasion]")
{
	const auto moves = Evasions("4r1k1/8/8/8/4K3/8/8/8 w - - 0 1");
	REQUIRE_FALSE(moves.empty());
	CHECK_FALSE(Contains(moves, "e4e3"));
}

TEST_CASE("Evasions: the king takes an undefended checker, not a defended one", "[movegen][evasion]")
{
	CHECK(Contains(Evasions("7k/8/8/8/8/8/4q3/4K3 w - - 0 1"), "e1e2"));
	CHECK_FALSE(Contains(Evasions("4r2k/8/8/8/8/8/4q3/4K3 w - - 0 1"), "e1e2"));
}

TEST_CASE("Evasions: a pinned piece does not block", "[movegen][evasion]")
{
	const auto moves = Evasions("4r1k1/8/8/8/1b6/8/4N3/4K3 w - - 0 1");
	REQUIRE_FALSE(moves.empty());
	CHECK_FALSE(Contains(moves, "e2c3"));
}

TEST_CASE("Evasions: a promotion blocks", "[movegen][evasion]")
{
	const auto moves = Evasions("K6r/2P5/8/8/8/8/8/k7 w - - 0 1");
	CHECK(Contains(moves, "c7c8q"));
	CHECK(Contains(moves, "c7c8n"));
}

TEST_CASE("Evasions: en passant takes the checking pawn unless it uncovers the king", "[movegen][evasion]")
{
	CHECK(Contains(Evasions("7k/8/8/3pP3/4K3/8/8/8 w - d6 0 1"), "e5d6"));

	const auto pinned = Evasions("7k/8/2b5/3pP3/4K3/8/8/8 w - d6 0 1");
	REQUIRE_FALSE(pinned.empty());
	CHECK_FALSE(Contains(pinned, "e5d6"));
}

TEST_CASE("LegalEnPassantPawns: hand cases, both colours", "[movegen][en_passant]")
{
	struct Case {
		const char* name;
		const char* fen;
		BITBOARD expected;
	};
	const Case cases[] = {
	    {"no en-passant square, white", "4k3/8/8/3pP3/8/8/8/4K3 w - - 0 1", 0},
	    {"free capture, white", "4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1", g_bbMask[e5]},
	    {"free capture, black", "4k3/8/8/8/3Pp3/8/8/4K3 b - d3 0 1", g_bbMask[e4]},
	    {"pinned on the file, white", "4r1k1/8/8/3pP3/8/8/8/4K3 w - d6 0 1", 0},
	    {"pinned on the file, black", "4k3/8/8/8/3Pp3/8/8/4R1K1 b - d3 0 1", 0},
	    {"pinned across the capture diagonal, white", "6k1/8/5b2/3pP3/3K4/8/8/8 w - d6 0 1", 0},
	    {"pinned across the capture diagonal, black", "8/8/8/3k4/3Pp3/5B2/8/6K1 b - d3 0 1", 0},
	    {"pinned along the capture diagonal, white", "6k1/2b5/8/3pP3/5K2/8/8/8 w - d6 0 1", g_bbMask[e5]},
	    {"pinned along the capture diagonal, black", "8/8/8/5k2/3Pp3/8/2B5/6K1 b - d3 0 1", g_bbMask[e4]},
	    {"both pawns leave the king's rank, white", "6k1/8/8/K2pP2r/8/8/8/8 w - d6 0 1", 0},
	    {"both pawns leave the king's rank, black", "8/8/8/8/k2Pp2R/8/8/6K1 b - d3 0 1", 0},
	    {"the captured pawn shields the king, white", "b5k1/8/8/3pP3/8/8/6K1/8 w - d6 0 1", 0},
	    {"the captured pawn shields the king, black", "8/6k1/8/8/3Pp3/8/8/B5K1 b - d3 0 1", 0},
	    {"two candidates, both legal, white", "4k3/8/8/2PpP3/8/8/8/K7 w - d6 0 1", g_bbMask[c5] | g_bbMask[e5]},
	    {"two candidates, one pinned, white", "4r1k1/8/8/2PpP3/8/8/8/4K3 w - d6 0 1", g_bbMask[c5]},
	    {"two candidates, one pinned, black", "4k3/8/8/8/2pPp3/8/8/4R1K1 b - d3 0 1", g_bbMask[c4]},
	    {"the captured pawn gives check, white", "7k/8/8/3pP3/4K3/8/8/8 w - d6 0 1", g_bbMask[e5]},
	    {"the captured pawn gives check, black", "8/8/8/4k3/3Pp3/8/8/7K b - d3 0 1", g_bbMask[e4]},
	};
	for (const auto& c : cases) {
		INFO(c.name << ": " << c.fen);
		Board board(c.fen);
		// FEN repair can drop the square, which would make a zero pass for the wrong reason.
		CHECK(board.ExtractFEN() == c.fen);
		CHECK(MoveGenerator::LegalEnPassantPawns(board) == c.expected);
		CHECK(LegalEnPassantByOracle(board) == c.expected);
	}
}

TEST_CASE("LegalEnPassantPawns equals the en-passant captures DoMove accepts", "[movegen][en_passant]")
{
	EnPassantTally tally;
	for (const auto& position : Testing::Perft::get_test_positions(false)) {
		Board board(position.fen);
		ForEachPosition(board, 3, [&tally](Board& b) { CompareEnPassant(b, tally); });
	}
	INFO("legal: " << tally.legal << ", illegal: " << tally.illegal);
	CHECK(tally.mismatches == 0);
	// Both verdicts must occur, or the comparison proves little.
	CHECK(tally.legal > 0);
	CHECK(tally.illegal > 0);
}
