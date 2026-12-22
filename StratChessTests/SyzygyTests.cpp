// SyzygyTests.cpp — the tablebase root probe: which root moves survive, what the search does with
// them, and what UCI reports. Runs on the 3-man and KBN v K tables in Tests/syzygy; the full 5-man
// set is covered by Scripts/check_syzygy_root.py. Expected survivors come from python-chess.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include "Syzygy.h"
#include "TestsDataFile.h"
#include "UCITestFixture.h"
#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <set>

namespace {
	using Syzygy::Result;
	namespace fs = std::filesystem;

#ifdef _WIN32
	const std::string kSeparator = ";";
#else
	const std::string kSeparator = ":";
#endif

	std::string fixture_path() { return TestsDataFile("syzygy").string(); }

	// Tables on for one scope. They are process-wide, so every test must leave them off.
	class TableScope {
	  public:
		explicit TableScope(const std::string& path = fixture_path()) : report(Syzygy::SetPath(path)) {}
		~TableScope() { (void)Syzygy::SetPath(""); }
		TableScope(const TableScope&) = delete;
		TableScope& operator=(const TableScope&) = delete;

		const Syzygy::LoadReport report;
	};

	// An empty directory for one test, removed again. The tables in it must be off by then.
	class TempDirectory {
	  public:
		TempDirectory()
		{
			static std::atomic<int> counter{0};
			const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
			path_ =
			    fs::temp_directory_path() / ("strat_syzygy_" + std::to_string(stamp) + "_" + std::to_string(counter++));
			fs::create_directories(path_);
		}
		~TempDirectory()
		{
			std::error_code ignored;
			fs::remove_all(path_, ignored);
		}
		TempDirectory(const TempDirectory&) = delete;
		TempDirectory& operator=(const TempDirectory&) = delete;

		void copy(const std::string& name) const { fs::copy_file(TestsDataFile("syzygy") / name, path_ / name); }
		void create(const std::string& name, size_t size) const
		{
			std::ofstream(path_ / name, std::ios::binary) << std::string(size, '\0');
		}
		std::string str() const { return path_.string(); }

	  private:
		fs::path path_;
	};

	using Names = std::set<std::string>;

	Names legal_names(Board board)
	{
		Names names;
		MoveList moves;
		MoveGenerator::ComputeLegalMoves(board, moves);
		for (const Move& move : moves)
			if (board.IsLegalMove(move))
				names.insert(MoveFormatter::ToUCI(move));
		return names;
	}

	Names survivors(const Board& board, const Syzygy::RootVerdict& verdict)
	{
		Names names = legal_names(board);
		for (const Move& move : verdict.dropped)
			CHECK(names.erase(MoveFormatter::ToUCI(move)) == 1);
		return names;
	}

	void play(Board& board, const std::string& moves)
	{
		std::istringstream stream(moves);
		for (std::string token; stream >> token;) {
			const Move move = MoveFormatter::FromUCI(token, board);
			REQUIRE_FALSE(move.is_null());
			REQUIRE(board.DoMove(move));
			board.CommitPosition();
		}
	}

	struct RankCase {
		const char* name;
		const char* fen;
		Result result;
		Names survivors;
	};

	// Won, king to move; only Kf6 wins. The generator emits a dropped move first.
	constexpr const char* kOneWinner = "8/4K3/7k/8/8/8/6P1/8 w - - 0 1";
	constexpr const char* kKbnk = "8/8/8/8/8/2k5/8/KBN5 w - - 0 1";
	// Won with DTZ 48; six of 21 moves keep the win.
	constexpr const char* kSixWinners = "8/4kN2/8/8/3K4/8/8/3B4 w - - 0 1";
} // namespace

TEST_CASE("Syzygy: the moves sharing the best rank survive", "[syzygy]")
{
	const RankCase test = GENERATE(
	    RankCase{"won, slack", kSixWinners, Result::Win, {"d1b3", "d1h5", "f7e5", "f7g5", "f7h6", "f7h8"}},
	    RankCase{"won, one move", kOneWinner, Result::Win, {"e7f6"}},
	    RankCase{"won, promotions",
	             "4k3/1P6/8/7K/8/8/8/8 w - - 0 1",
	             Result::Win,
	             {"b7b8q", "b7b8r", "h5g4", "h5g5", "h5g6", "h5h4", "h5h6"}},
	    RankCase{"won, tight clock", "8/8/K7/8/8/k7/8/3R4 w - - 85 1", Result::Win, {"d1b1"}},
	    RankCase{"DTZ + clock is 100",
	             "6k1/8/8/8/2K5/5B2/7N/8 w - - 48 1",
	             Result::Unproven,
	             {"c4c5", "c4d4", "c4d5", "f3e4", "f3h5", "h2g4"}},
	    RankCase{"cursed win", "8/6N1/8/6K1/B7/8/1k6/8 w - - 50 1", Result::Draw, {"g5f4", "g5f5"}},
	    RankCase{"draw, king and pawn", "8/8/8/7k/8/1P6/6K1/8 b - - 0 1", Result::Draw, {"h5g4", "h5g5", "h5g6"}},
	    RankCase{"blessed loss", "K7/8/8/N6B/8/8/2k5/8 b - - 50 1", Result::Draw, {"c2b2", "c2c3", "c2d2", "c2d3"}},
	    RankCase{"lost by exactly 100", "8/8/8/4k3/N7/B7/2K5/8 b - - 43 1", Result::Unproven, {"e5d4"}},
	    RankCase{"long loss", "8/8/3B2N1/8/8/8/K7/4k3 b - - 10 1", Result::Loss, {"e1d2", "e1e2"}},
	    RankCase{"other loss",
	             "8/8/8/8/8/2k2Q2/8/5K2 b - - 0 1",
	             Result::Loss,
	             {"c3b2", "c3b4", "c3c2", "c3c4", "c3d2", "c3d4"}});
	INFO(test.name);
	const TableScope tables;
	const Board board(test.fen);
	const auto verdict = Syzygy::ProbeRoot(board);
	REQUIRE(verdict);
	CHECK(verdict->result == test.result);
	CHECK(survivors(board, *verdict) == test.survivors);
	CHECK(verdict->probed == static_cast<int>(legal_names(board).size()));
}

TEST_CASE("Syzygy: a clock past Fathom's eight bits is still a draw", "[syzygy]")
{
	const TableScope tables;
	const int clock = GENERATE(100, 255, 256, 300);
	INFO(clock);
	const auto verdict = Syzygy::ProbeRoot(Board("8/8/8/8/8/2k5/8/KBN5 w - - " + std::to_string(clock) + " 200"));
	REQUIRE(verdict);
	CHECK(verdict->result == Result::Draw);
}

TEST_CASE("Syzygy: history changes the ranking", "[syzygy]")
{
	const TableScope tables;
	Board board(kKbnk);
	const auto fresh = Syzygy::ProbeRoot(board);
	REQUIRE(fresh);
	CHECK(survivors(board, *fresh).size() == 10);

	// Back to the start: a win still, but only the lowest DTZ counts now.
	play(board, "a1a2 c3c4 a2a1 c4c3");
	CHECK(board.has_repeated_since_irreversible());
	const auto repeated = Syzygy::ProbeRoot(board);
	REQUIRE(repeated);
	CHECK(repeated->result == Result::Win);
	CHECK(survivors(board, *repeated) == Names{"b1f5", "c1d3", "c1e2"});

	// Black, otherwise lost, can bring the position about a third time.
	play(board, "a1a2 c3c4 a2a1");
	const auto drawn = Syzygy::ProbeRoot(board);
	REQUIRE(drawn);
	CHECK(drawn->result == Result::Draw);
	CHECK(survivors(board, *drawn) == Names{"c4c3"});
}

TEST_CASE("Syzygy: repetition history starts at the last irreversible move", "[syzygy][board]")
{
	Board board("8/8/8/8/8/2k5/7P/KBN5 w - - 0 1");
	CHECK_FALSE(board.has_repeated_since_irreversible());
	play(board, "a1a2 c3c4 a2a1 c4c3");
	CHECK(board.has_repeated_since_irreversible());
	play(board, "a1a2"); // the current position is new, an earlier one still repeated
	CHECK(board.has_repeated_since_irreversible());
	play(board, "c3c4 h2h3");
	CHECK_FALSE(board.has_repeated_since_irreversible());
}

TEST_CASE("Syzygy: roots that are not probed", "[syzygy]")
{
	const TableScope tables;
	CHECK(Syzygy::ProbeRoot(Board("4k3/8/8/8/8/8/8/4K2R b - - 0 1")));
	CHECK_FALSE(Syzygy::ProbeRoot(Board("4k3/8/8/8/8/8/8/4K2R b K - 0 1")));    // castling rights
	CHECK_FALSE(Syzygy::ProbeRoot(Board("4k3/pp6/8/8/8/8/PP6/4K3 w - - 0 1"))); // six men
	CHECK_FALSE(Syzygy::ProbeRoot(Board("4k3/p7/8/8/8/8/P7/4K3 w - - 0 1")));   // no such table
	CHECK_FALSE(Syzygy::ProbeRoot(Board("k7/2Q5/1K6/8/8/8/8/8 b - - 0 1")));    // stalemate
	CHECK(Syzygy::ProbeRoot(Board("4k3/8/8/8/8/8/8/4K3 w - - 0 1")));           // bare kings
}

TEST_CASE("Syzygy: SetPath counts and normalises", "[syzygy]")
{
	const std::string fixture = fixture_path();
	const Board won(kOneWinner);

	SECTION("a directory twice, and stray separators")
	{
		for (const std::string& path :
		     {fixture, fixture + kSeparator, kSeparator + fixture, fixture + kSeparator + kSeparator + fixture,
		      kSeparator + kSeparator + fixture + kSeparator + kSeparator}) {
			INFO(path);
			const TableScope tables(path);
			CHECK(tables.report.enabled);
			CHECK(tables.report.wdl_tables == 6);
			CHECK(tables.report.dtz_tables == 6);
			CHECK(tables.report.messages.size() == 1);
			CHECK(Syzygy::ProbeRoot(won));
		}
	}
	SECTION("values that turn tables off")
	{
		for (const std::string& path : {std::string{}, std::string{"<empty>"}, kSeparator, kSeparator + kSeparator}) {
			INFO(path);
			const TableScope tables(path);
			CHECK_FALSE(tables.report.enabled);
			REQUIRE(tables.report.messages.size() == 1);
			CHECK(tables.report.messages[0].find("tablebases are off") != std::string::npos);
			CHECK_FALSE(Syzygy::ProbeRoot(won));
		}
	}
	SECTION("a missing directory is named and the others still count")
	{
		const TempDirectory empty;
		const std::string missing = empty.str() + "_missing";
		{
			const TableScope tables(missing + kSeparator + fixture);
			CHECK(tables.report.enabled);
			REQUIRE(tables.report.messages.size() == 2);
			CHECK(tables.report.messages[0].find(missing) != std::string::npos);
			CHECK(Syzygy::ProbeRoot(won));
		}
		const TableScope tables(missing);
		CHECK_FALSE(tables.report.enabled);
		CHECK(tables.report.messages.size() == 2);
	}
	SECTION("bytes no code page has")
	{
		const TableScope tables("\xff\xfe\x81" + kSeparator + fixture);
		CHECK(tables.report.enabled);
	}
	SECTION("only usable names count")
	{
		const TempDirectory directory;
		directory.copy("KRvK.rtbz"); // no WDL file beside it
		for (const char* name : {"KRBNvKQ.rtbw", "KvKQ.rtbw", "KBQvK.rtbw", "KvK.rtbw", "KQvKvK.rtbw", "QvK.rtbw",
		                         "KXvK.rtbw", "K.rtbw", ".rtbw", "KQvK.txt"})
			directory.create(name, 80);
		const TableScope tables(directory.str());
		CHECK_FALSE(tables.report.enabled);
		CHECK(tables.report.wdl_tables == 0);
		CHECK(tables.report.dtz_tables == 0);
	}
	SECTION("directories named like tables")
	{
		const TempDirectory directory;
		directory.copy("KQvK.rtbw");
		fs::create_directory(fs::path(directory.str()) / "KQvK.rtbz");
		fs::create_directory(fs::path(directory.str()) / "KRvK.rtbw");
		const TableScope tables(directory.str());
		CHECK(tables.report.wdl_tables == 1);
		CHECK(tables.report.dtz_tables == 0);
		CHECK(tables.report.messages.size() == 2); // the missing DTZ file is reported
	}
	SECTION("DTZ in another directory")
	{
		const TempDirectory wdl;
		const TempDirectory dtz;
		wdl.copy("KPvK.rtbw");
		wdl.copy("KQvK.rtbw");
		dtz.copy("KPvK.rtbz");
		const TableScope tables(wdl.str() + kSeparator + dtz.str());
		CHECK(tables.report.wdl_tables == 2);
		CHECK(tables.report.dtz_tables == 1);
		CHECK(tables.report.messages.size() == 2);
	}
	SECTION("a file of a rejected size")
	{
		const TempDirectory directory;
		directory.create("KQvK.rtbw", 100);
		const TableScope tables(directory.str());
		CHECK_FALSE(Syzygy::ProbeRoot(Board("8/8/8/8/2k5/8/8/Q4K2 w - - 0 1")));
	}
}

TEST_CASE("Syzygy: WDL alone keeps the result class but proves no win", "[syzygy]")
{
	const TempDirectory directory;
	for (const char* name : {"KQvK.rtbw", "KRvK.rtbw", "KBvK.rtbw", "KNvK.rtbw", "KPvK.rtbw"})
		directory.copy(name);
	const TableScope tables(directory.str());
	const Board won(kOneWinner);
	const auto win = Syzygy::ProbeRoot(won);
	REQUIRE(win);
	CHECK(win->result == Result::Unproven);
	CHECK(survivors(won, *win) == Names{"e7f6"});
	const Board drawn("8/8/8/7k/8/1P6/6K1/8 b - - 0 1");
	const auto draw = Syzygy::ProbeRoot(drawn);
	REQUIRE(draw);
	CHECK(draw->result == Result::Draw);
	CHECK(survivors(drawn, *draw) == Names{"h5g4", "h5g5", "h5g6"});
}

TEST_CASE("Syzygy: the reported score", "[syzygy]")
{
	constexpr int kMateIn3 = GameValues::Mate - 5;
	CHECK(Syzygy::ReportedScore(Result::Win, 310) == 20000);
	CHECK(Syzygy::ReportedScore(Result::Win, -310) == 20000);
	CHECK(Syzygy::ReportedScore(Result::Win, kMateIn3) == kMateIn3);
	CHECK(Syzygy::ReportedScore(Result::Win, -kMateIn3) == 20000);
	CHECK(Syzygy::ReportedScore(Result::Loss, 310) == -20000);
	CHECK(Syzygy::ReportedScore(Result::Loss, -kMateIn3) == -kMateIn3);
	CHECK(Syzygy::ReportedScore(Result::Loss, kMateIn3) == -20000);
	CHECK(Syzygy::ReportedScore(Result::Draw, 150) == 0);
	CHECK(Syzygy::ReportedScore(Result::Unproven, 150) == 150);
}

TEST_CASE("Syzygy: the search keeps its own score behind the reported one", "[syzygy][search]")
{
	// A cursed win: reported as 0, searched as a piece up. Seeded with the 0, every window would fail high.
	const TableScope tables;
	const AIPerlexTestFixture fix("8/6N1/8/6K1/B7/8/1k6/8 w - - 50 1");
	const SearchResult result = fix.ai->Search(fix.board_, SearchLimits::fixed_depth(6));
	CHECK(result.best_score == 0);
	const AspirationStats& windows = result.telemetry.aspiration;
	REQUIRE(windows.iterations == 5);
	INFO("fail highs " << windows.fail_highs);
	CHECK(windows.fail_highs < windows.iterations);
}

TEST_CASE("Syzygy: root exclusion guards nest", "[syzygy][search]")
{
	const AIPerlexTestFixture fix(kKbnk);
	ThreadData& td = fix.thread_data();
	const Move a(a1, a2);
	const Move b(b1, c2);
	const Move c(c1, d3);
	{
		RootExclusionGuard outer(td);
		outer.add(a);
		td.root_rank_hint = b;
		{
			RootExclusionGuard inner(td);
			inner.add(b);
			CHECK(inner.first_added() == b);
			td.root_rank_hint = c;
			CHECK(td.root_excluded_count == 2);
		}
		CHECK(td.root_excluded_count == 1);
		CHECK(td.is_root_excluded(a));
		CHECK_FALSE(td.is_root_excluded(b));
		CHECK(td.root_rank_hint == b);
	}
	CHECK(td.root_excluded_count == 0);
	CHECK(td.root_rank_hint.is_null());
}

TEST_CASE("Syzygy: MultiPV ranks the surviving moves only", "[syzygy][search][multipv]")
{
	const TableScope tables;
	const unsigned multipv = GENERATE(1u, 2u, 4u, 218u);
	const char* const fen = GENERATE(kOneWinner, kSixWinners);
	const unsigned threads = GENERATE(1u, 4u);
	INFO(fen << " MultiPV " << multipv << " Threads " << threads);
	const AIPerlexTestFixture fix(fen);
	fix.ai->SetMultiPV(multipv);
	fix.ai->SetThreads(threads);
	const auto verdict = Syzygy::ProbeRoot(fix.board_);
	REQUIRE(verdict);
	Names kept = survivors(fix.board_, *verdict);
	const size_t lines = std::min<size_t>(multipv, kept.size());

	const SearchResult result = fix.ai->Search(fix.board_, SearchLimits::fixed_depth(5));
	CHECK(result.depth_completed > 0);
	CHECK(result.tbhits == verdict->probed);
	CHECK(result.best_score >= Syzygy::kProvenScore);
	CHECK(kept.erase(MoveFormatter::ToUCI(result.best_move)) == 1);
	CHECK(result.alternatives.size() == lines - 1);
	for (const RootLine& line : result.alternatives) {
		CHECK(kept.erase(MoveFormatter::ToUCI(line.move)) == 1);
		CHECK(line.score >= Syzygy::kProvenScore);
	}

	// The next search, without tables, sees every move again.
	CHECK(fix.root_excluded_count() == 0);
	CHECK(fix.root_rank_hint().is_null());
	(void)Syzygy::SetPath("");
	const SearchResult plain = fix.ai->Search(fix.board_, SearchLimits::fixed_depth(2));
	CHECK(plain.tbhits == 0);
	CHECK(plain.alternatives.size() + 1 == std::min<size_t>(multipv, legal_names(fix.board_).size()));
}

TEST_CASE("Syzygy: a search stopped anywhere plays a surviving move", "[syzygy][search]")
{
	const TableScope tables;
	const AIPerlexTestFixture fix(kSixWinners);
	fix.ai->SetMultiPV(4);
	const auto verdict = Syzygy::ProbeRoot(fix.board_);
	REQUIRE(verdict);
	const Names kept = survivors(fix.board_, *verdict);
	int after_a_set = 0;
	for (int64_t nodes = 1; nodes < 60'000; nodes += 3'000) {
		INFO("nodes " << nodes);
		fix.ai->StartNewGame();
		const SearchResult result = fix.ai->Search(fix.board_, SearchLimits::fixed_nodes(nodes));
		CHECK(kept.contains(MoveFormatter::ToUCI(result.best_move)));
		for (const RootLine& line : result.alternatives)
			CHECK(kept.contains(MoveFormatter::ToUCI(line.move)));
		CHECK(fix.root_excluded_count() == 0);
		CHECK(fix.root_rank_hint().is_null());
		after_a_set += fix.search_is_aborted() && result.alternatives.size() == 3 ? 1 : 0;
	}
	CHECK(after_a_set > 5); // the stops did land after a complete set
}

TEST_CASE("Syzygy: a stop before depth 1 still plays a surviving move", "[syzygy][search]")
{
	const TableScope tables;
	const AIPerlexTestFixture fix(kOneWinner);
	REQUIRE(MoveFormatter::ToUCI(fix.first_legal_move()) != "e7f6");
	AIPerlexTestFixture::set_launch_barrier(*fix.ai, [&fix] { fix.ai->Stop(); });
	SearchResult result;
	fix.ai->StartAsync(fix.board_, SearchLimits::fixed_depth(5), {}, [&result](const SearchResult& r) { result = r; });
	fix.ai->Wait();
	CHECK(result.depth_completed == 0);
	CHECK(MoveFormatter::ToUCI(result.best_move) == "e7f6");
	REQUIRE(result.pv.size() == 1);
	CHECK(result.pv[0] == result.best_move);
	CHECK(result.best_score == Syzygy::kProvenScore);
	CHECK(result.tbhits == static_cast<int>(legal_names(fix.board_).size()));
}

TEST_CASE("Syzygy: each depth of a filtered root starts on the previous depth's best", "[syzygy][search]")
{
	const TableScope tables;
	const AIPerlexTestFixture fix(kSixWinners);
	Move previous;
	int depths = 0;
	(void)fix.ai->Search(fix.board_, SearchLimits::fixed_depth(6), [&](const IterationInfo& info) {
		CHECK(fix.root_rank_hint() == previous);
		previous = info.pv.front();
		++depths;
	});
	CHECK(depths > 3);

	// And the hint is what the root searches first: with every move worth the same, the first one stays best.
	const AIPerlexTestFixture level("8/8/8/3k4/8/8/8/KB6 w - - 0 1");
	const Move excluded(a1, a2);
	for (const char* const hint : {"a1b2", "b1h7", "b1c2", "b1d3"}) {
		const Move move = MoveFormatter::FromUCI(hint, level.board_);
		CHECK(level.best_of_excluded_root(excluded, move, 2) == move);
	}
}

TEST_CASE("Syzygy: KBN v K is mated inside the fifty-move rule", "[syzygy][search]")
{
	const TableScope tables;
	const AIPerlexTestFixture fix(kKbnk);
	Board board = fix.board_;
	int plies = 0;
	while (!board.IsCheckmated() && plies < 200) {
		const SearchResult result = fix.ai->Search(board, SearchLimits::fixed_depth(4));
		REQUIRE_FALSE(result.best_move.is_null());
		REQUIRE(board.DoMove(result.best_move));
		board.CommitPosition();
		REQUIRE(board.halfmove_clock() < 100);
		++plies;
	}
	CHECK(board.IsCheckmated());
}

TEST_CASE("Syzygy UCI: the option and its diagnostics", "[syzygy][uci]")
{
	const TableScope off(""); // leaves the process without tables, whatever the handler set
	UciHandlerTestFixture fix;
	const std::string listing = fix.capture([&] { fix.uci(); });
	CHECK(listing.find("option name SyzygyPath type string default <empty>\n") < listing.find("uciok"));

	const std::string on = fix.capture([&] { fix.setoption("setoption name SyzygyPath value " + fixture_path()); });
	CHECK(on == "info string SyzygyPath: found 6 WDL and 6 DTZ files, 5 men or fewer\n");
	CHECK(Syzygy::ProbeRoot(Board(kOneWinner)));
	const std::string cleared = fix.capture([&] { fix.setoption("setoption name SyzygyPath value"); });
	CHECK(cleared == "info string SyzygyPath: empty, tablebases are off\n");

	// Path set, then cleared: a small ending is searched as if it had never been set.
	fix.position(std::string("position fen ") + kOneWinner);
	const std::string search = fix.capture([&] {
		fix.dispatch("go depth 3");
		fix.join_search();
	});
	CHECK(search.find("tbhits") == std::string::npos);
	CHECK(count_bestmoves(search) == 1);
}

TEST_CASE("Syzygy UCI: iteration and final lines agree on score and tbhits", "[syzygy][uci]")
{
	const TableScope tables;
	const int multipv = GENERATE(1, 3);
	struct Case {
		const char* fen;
		const char* score;
	};
	const Case test = GENERATE(Case{"8/4kN2/8/8/3K4/8/8/3B4 w - - 0 1", "cp 20000"},
	                           Case{"8/8/3B2N1/8/8/8/K7/4k3 b - - 10 1", "cp -20000"},
	                           Case{"8/6N1/8/6K1/B7/8/1k6/8 w - - 50 1", "cp 0"});
	INFO(test.fen << " MultiPV " << multipv);
	UciHandlerTestFixture fix;
	fix.setoption("setoption name MultiPV value " + std::to_string(multipv));
	fix.position(std::string("position fen ") + test.fen);
	const std::string output = fix.capture([&] {
		fix.dispatch("go depth 4");
		fix.join_search();
	});
	const auto lines = parse_info_depth_lines(output);
	REQUIRE(lines.size() >= 5);
	const int legal = static_cast<int>(legal_names(fix.board()).size());
	for (const ParsedInfoLine& line : lines) {
		CHECK(line.score == test.score);
		CHECK(line.tbhits == legal);
		CHECK_FALSE(line.pv.empty());
	}
	static const std::regex kOrder{R"( time \d+ tbhits \d+ pv )"};
	CHECK(std::regex_search(output, kOrder));
}

TEST_CASE("Syzygy UCI: a limited search ignores the tables", "[syzygy][uci][strength]")
{
	const auto limited = [](const std::string& path) {
		const TableScope tables(path);
		UciHandlerTestFixture fix;
		fix.setoption("setoption name MultiPV value 4");
		fix.setoption("setoption name UCI_LimitStrength value true");
		fix.setoption("setoption name UCI_Elo value 2000");
		fix.position(std::string("position fen ") + kSixWinners);
		const std::string output = fix.capture([&] {
			fix.dispatch("go depth 5");
			fix.join_search();
		});
		CHECK(output.find("tbhits") == std::string::npos);
		// Depth, rank, score, nodes and line of every iteration; the final block repeats the last one
		// in the order of a random pick.
		std::vector<std::string> ranked;
		for (const ParsedInfoLine& line : parse_info_depth_lines(output)) {
			std::string text = std::to_string(line.depth) + " " + std::to_string(line.nodes);
			for (const std::string& move : line.pv)
				text += " " + move;
			ranked.push_back(line.score + " " + text);
		}
		std::ranges::sort(ranked);
		return ranked;
	};
	const auto without = limited("");
	CHECK(without.size() >= 8);
	CHECK(limited(fixture_path()) == without);
	const TableScope tables;
	UciHandlerTestFixture fix; // the same position is filtered once the limit is off
	fix.setoption("setoption name UCI_LimitStrength value true");
	fix.setoption("setoption name UCI_LimitStrength value false");
	fix.position(std::string("position fen ") + kSixWinners);
	CHECK(fix.capture([&] {
		         fix.dispatch("go depth 2");
		         fix.join_search();
	         })
	          .find("tbhits 21") != std::string::npos);
}
