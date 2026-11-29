// SearchServiceTests.cpp — Catch2 tests for the AIPerplex service surface: what the player
// factory builds and configures, what one Search() call promises about the board and the
// observer it was handed, and what StartNewGame() resets.

#include "SearchTestFixture.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers.hpp> // REQUIRE_THROWS_WITH
#include "AIPerplex.h"
#include "Board.h"
#include "MoveFactory.h"
#include "PlayerFactory.h"
#include "SearchPlayer.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <spdlog/spdlog.h>
#include <spdlog/sinks/ostream_sink.h>

namespace {
	class ScopedFactoryLogCapture {
	  public:
		ScopedFactoryLogCapture() : sink_(std::make_shared<spdlog::sinks::ostream_sink_mt>(output_))
		{
			sink_->set_pattern("%v");
			spdlog::default_logger()->sinks().push_back(sink_);
		}

		~ScopedFactoryLogCapture()
		{
			auto& sinks = spdlog::default_logger()->sinks();
			sinks.erase(std::remove(sinks.begin(), sinks.end(), sink_), sinks.end());
		}

		std::string text() const { return output_.str(); }

	  private:
		std::ostringstream output_;
		std::shared_ptr<spdlog::sinks::ostream_sink_mt> sink_;
	};
} // namespace

TEST_CASE("SearchPlayer searches the Board's current position on every move", "[player][search_player]")
{
	Board board("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
	Config::PlayerConfig config;
	config.type = static_cast<unsigned>(PlayerType::Search);
	config.depth = 1;
	auto player = CreatePlayer(config, board, {.verbose_search_logging = false, .hash_mb = 1});

	const SearchResult first = player->GetMove(SearchLimits::fixed_depth(1));
	const Move e2e4 = MoveFactory::MakeMove(e2, e4, MoveType::DOUBLE_PAWN_PUSH);
	REQUIRE(board.DoMove(e2e4));
	board.ResetSearchDepth();
	const SearchResult second = player->GetMove(SearchLimits::fixed_depth(1));

	CHECK_FALSE(first.best_move.is_null());
	CHECK_FALSE(second.best_move.is_null());
	CHECK(board.IsLegalMove(second.best_move));
}

TEST_CASE("Player factory creates human and search players", "[player][factory]")
{
	Board board("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");

	Config::PlayerConfig human_config;
	human_config.type = static_cast<unsigned>(PlayerType::Human);
	auto human = CreatePlayer(human_config, board);
	CHECK(human->IsHuman());
	CHECK(std::string(human->GetType()) == "Human");

	Config::PlayerConfig search_config;
	search_config.type = static_cast<unsigned>(PlayerType::Search);
	search_config.depth = 1;
	auto search = CreatePlayer(search_config, board, {.hash_mb = 1});
	CHECK_FALSE(search->IsHuman());
	CHECK(dynamic_cast<SearchPlayer*>(search.get()) != nullptr);
}

TEST_CASE("Player factory rejects a type that is not a PlayerType and names the valid ones", "[player][factory]")
{
	// 6 is the former AIPerplex value, so a stale settings file must fail loudly rather than play.
	const unsigned invalid_type = GENERATE(2u, 6u);
	Board board;
	Config::PlayerConfig config;
	config.type = invalid_type;

	REQUIRE_THROWS_WITH(CreatePlayer(config, board),
	                    "unknown player type " + std::to_string(invalid_type) + "; valid: 0 (Human), 1 (Search)");
}

TEST_CASE("Player factory configures the default depth used by empty SearchLimits", "[player][search_player][factory]")
{
	Board board("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
	Config::PlayerConfig config;
	config.type = static_cast<unsigned>(PlayerType::Search);
	config.depth = 2;
	auto player = CreatePlayer(config, board, {.hash_mb = 1});

	const SearchResult result = player->GetMove(SearchLimits{});

	REQUIRE_FALSE(result.best_move.is_null());
	REQUIRE(result.depth_completed == 2);
}

TEST_CASE("Player factory warns when search tuning is supplied to a human player", "[player][factory]")
{
	Board board;
	Config::PlayerConfig config;
	config.type = static_cast<unsigned>(PlayerType::Human);
	config.search_tuning = SearchTuning{};

	const ScopedFactoryLogCapture capture;
	auto player = CreatePlayer(config, board);

	REQUIRE(player != nullptr);
	REQUIRE(capture.text().find("search_tuning in game_settings.json is ignored for a Human player") !=
	        std::string::npos);
}

TEST_CASE("AIPerplex Search uses the board supplied for each call and does not retain observers",
          "[search][service_api]")
{
	Board first_board("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
	Board second_board("6k1/5ppp/8/8/8/4R3/5PPP/6K1 w - - 0 1");
	AIPerplex ai(AIPerplexConfig{.default_depth = 2, .hash_mb = 1, .verbose_logging = false});

	int first_observations = 0;
	const auto first =
	    ai.Search(first_board, SearchLimits::fixed_depth(2), [&](const IterationInfo&) { ++first_observations; });
	const int first_observations_after_first_search = first_observations;
	int second_observations = 0;
	const auto second =
	    ai.Search(second_board, SearchLimits::fixed_depth(2), [&](const IterationInfo&) { ++second_observations; });
	const int second_observations_after_second_search = second_observations;
	CHECK(first_observations == first_observations_after_first_search);
	const auto third = ai.Search(first_board, SearchLimits::fixed_depth(2));

	CHECK_FALSE(first.best_move.is_null());
	CHECK_FALSE(second.best_move.is_null());
	CHECK(first_board.IsLegalMove(first.best_move));
	CHECK(second_board.IsLegalMove(second.best_move));
	CHECK(second.best_move.from() == e3);
	CHECK(second.best_move.to() == e8);
	CHECK(first_observations > 0);
	CHECK(second_observations > 0);
	CHECK(first_observations == first_observations_after_first_search);
	CHECK(second_observations == second_observations_after_second_search);
	CHECK_FALSE(third.best_move.is_null());
}

TEST_CASE("AIPerplex clears launch state when an iteration observer throws", "[search][service_api]")
{
	Board board("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
	AIPerplex ai(AIPerplexConfig{.default_depth = 2, .hash_mb = 1, .threads = 2, .verbose_logging = false});

	const auto failed_search_started = std::chrono::steady_clock::now();
	REQUIRE_THROWS_AS(ai.Search(board, SearchLimits::fixed_depth(50),
	                            [](const IterationInfo&) { throw std::runtime_error("observer failure"); }),
	                  std::runtime_error);
	CHECK(std::chrono::steady_clock::now() - failed_search_started < std::chrono::seconds(2));

	// A stop arriving after the failed call belongs to no search. It must not be
	// remembered by a stale launch handshake and poison the next call.
	ai.Stop();
	const SearchResult recovered = ai.Search(board, SearchLimits::fixed_depth(2));

	CHECK_FALSE(recovered.best_move.is_null());
	CHECK(recovered.depth_completed == 2);
}

TEST_CASE("Player factory maps AIPerplex evaluator tuning threads and logging before erasure",
          "[player][search_player][factory]")
{
	Board board("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
	Config::PlayerConfig config;
	config.type = static_cast<unsigned>(PlayerType::Search);
	config.depth = 2;
	config.threads = 3;
	config.search_tuning = SearchTuning{.min_nodes_threshold = 17,
	                                    .min_completion_ratio = 0.21,
	                                    .min_pv_ratio = 0.45,
	                                    .delta_pruning_margin = 211,
	                                    .aspiration_initial_delta = 61,
	                                    .aspiration_max_retries = 7,
	                                    .lmr_min_depth = 5,
	                                    .lmr_min_move_index = 6,
	                                    .null_move_reduction = 4,
	                                    .null_move_min_depth = 7,
	                                    .aspiration_enabled = false,
	                                    .lmr_enabled = false,
	                                    .null_move_enabled = false,
	                                    .see_pruning_enabled = false};

	auto player = CreatePlayer(config, board, {.verbose_search_logging = true, .hash_mb = 1});
	AIPerplex& search = SearchPlayerTestFixture::search(*player);
	const SearchTuning& tuning = AIPerlexTestFixture::tuning(search);

	CHECK(AIPerlexTestFixture::configured_threads(search) == 3);
	CHECK(AIPerlexTestFixture::verbose_logging(search));
	CHECK(tuning.min_nodes_threshold == 17);
	CHECK(tuning.min_completion_ratio == 0.21);
	CHECK(tuning.min_pv_ratio == 0.45);
	CHECK(tuning.delta_pruning_margin == 211);
	CHECK(tuning.aspiration_initial_delta == 61);
	CHECK(tuning.aspiration_max_retries == 7);
	CHECK_FALSE(tuning.aspiration_enabled);
	CHECK(tuning.lmr_min_depth == 5);
	CHECK(tuning.lmr_min_move_index == 6);
	CHECK_FALSE(tuning.lmr_enabled);
	CHECK_FALSE(tuning.null_move_enabled);
	CHECK(tuning.null_move_reduction == 4);
	CHECK(tuning.null_move_min_depth == 7);
	CHECK_FALSE(tuning.see_pruning_enabled);
	CHECK(player->getDescription() == "\n\tEngine type:\tPerplexity Transpositional AlphaBeta\n\tDepth:\t\t2\n");
}

TEST_CASE("Player factory starts the AIPerplex new-game lifecycle before returning", "[player][search_player][factory]")
{
	Board board;
	Config::PlayerConfig config;
	config.type = static_cast<unsigned>(PlayerType::Search);
	auto player = CreatePlayer(config, board, {.hash_mb = 1});

	CHECK(AIPerlexTestFixture::game_generation(SearchPlayerTestFixture::search(*player)) == 1);
}

TEST_CASE("AIPerplex Stop does not abort the next direct Search", "[search][service_api]")
{
	Board board("rnbqkbnr/pppp1ppp/8/4p3/4P3/5N2/PPPP1PPP/RNBQKB1R b KQkq - 1 2");
	AIPerplex ai(AIPerplexConfig{.default_depth = 50, .hash_mb = 1, .verbose_logging = false});
	std::atomic<bool> accepted_iteration{false};
	SearchResult stopped_result;

	std::jthread search_thread([&] {
		stopped_result = ai.Search(board, SearchLimits::fixed_depth(50), [&](const IterationInfo&) {
			accepted_iteration.store(true, std::memory_order_release);
		});
	});

	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while (!accepted_iteration.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < deadline)
		std::this_thread::yield();

	ai.Stop();
	search_thread.join();
	REQUIRE(accepted_iteration.load(std::memory_order_acquire));
	CHECK_FALSE(stopped_result.best_move.is_null());

	const SearchResult next = ai.Search(board, SearchLimits::fixed_depth(2));
	CHECK_FALSE(next.best_move.is_null());
	CHECK(next.depth_completed == 2);
}

TEST_CASE("AIPerplex StartAsync: IsSearching() is false before the completion handler runs", "[search][service_api]")
{
	// A client sends 'position' the instant it reads bestmove, which the handler sends. IsSearching()
	// is read inside the handler deliberately: it only takes the stop mutex. The promise is declared
	// before the service so a failed REQUIRE never leaves the handler writing a destroyed promise.
	const Board board("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
	std::promise<bool> searching_in_handler;
	std::future<bool> observed = searching_in_handler.get_future();
	AIPerplex ai(AIPerplexConfig{.hash_mb = 1, .verbose_logging = false});

	ai.StartAsync(board, SearchLimits::fixed_depth(1), {},
	              [&](const SearchResult&) { searching_in_handler.set_value(ai.IsSearching()); });

	REQUIRE(observed.wait_for(std::chrono::seconds(10)) == std::future_status::ready);
	CHECK_FALSE(observed.get());
	ai.Wait();
}

TEST_CASE("AIPerplex StartAsync: a Stop() before the search initialises is not lost", "[search][service_api]")
{
	// The barrier holds the launch thread before Search(), forcing the order instead of hoping the
	// scheduler produces it. A lost stop leaves an infinite search running, and every later join
	// would hang, so the deadline exits the process rather than failing an assertion.
	const Board board("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
	AIPerplex ai(AIPerplexConfig{.hash_mb = 1, .verbose_logging = false});
	std::promise<void> release;
	AIPerlexTestFixture::set_launch_barrier(ai, [released = release.get_future().share()] { released.wait(); });
	std::promise<void> done;
	std::future<void> finished = done.get_future();

	SearchLimits limits = SearchLimits::infinite_search();
	limits.depth = 50;
	ai.StartAsync(board, limits, {}, [&](const SearchResult&) { done.set_value(); });
	ai.Stop();
	release.set_value();

	if (finished.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
		std::fputs("FAILED: a Stop() before initialisation was lost; the search is still running\n", stderr);
		std::_Exit(1);
	}
	ai.Wait();
	CHECK_FALSE(ai.IsSearching());
}

TEST_CASE("AIPerplex StartAsync: an infinite launch that ends on its own holds on_done until Stop()",
          "[search][service_api]")
{
	// UCI forbids bestmove after 'go infinite' until 'stop', however the search ended (#991). A hold
	// that is never released hangs every later join, so the deadline exits rather than asserting.
	const Board board("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
	std::promise<void> done;
	std::future<void> finished = done.get_future();
	AIPerplex ai(AIPerplexConfig{.hash_mb = 1, .verbose_logging = false});

	SearchLimits limits = SearchLimits::infinite_search();
	limits.depth = 1;
	ai.StartAsync(board, limits, {}, [&](const SearchResult&) { done.set_value(); });

	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
	while (ai.IsSearching() && std::chrono::steady_clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	REQUIRE_FALSE(ai.IsSearching());
	CHECK(finished.wait_for(std::chrono::milliseconds(200)) == std::future_status::timeout);

	ai.Stop();
	if (finished.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
		std::fputs("FAILED: Stop() did not release a held infinite launch\n", stderr);
		std::_Exit(1);
	}
	ai.Wait();
}

TEST_CASE("AIPerplex StartAsync: the launch searches a copy of the root, not the caller's board",
          "[search][service_api]")
{
	// The caller's board is replaced while the barrier holds the launch thread, so a launch that kept
	// a reference would search bare kings. No start-position move starts on e1; every bare-king
	// move does, so the two move sets are disjoint.
	Board board("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
	const Board original = board;
	std::promise<void> release;
	std::promise<SearchResult> done;
	std::future<SearchResult> finished = done.get_future();
	AIPerplex ai(AIPerplexConfig{.hash_mb = 1, .verbose_logging = false});
	AIPerlexTestFixture::set_launch_barrier(ai, [released = release.get_future().share()] { released.wait(); });

	ai.StartAsync(board, SearchLimits::fixed_depth(2), {}, [&](const SearchResult& result) { done.set_value(result); });
	CHECK(board.SetupFromFEN("4k3/8/8/8/8/8/8/4K3 w - - 0 1")); // CHECK: a throw here would never release
	release.set_value();

	REQUIRE(finished.wait_for(std::chrono::seconds(10)) == std::future_status::ready);
	const Move best = finished.get().best_move;
	ai.Wait();

	MoveList legal;
	MoveGenerator::ComputeLegalMoves(original, legal);
	CHECK(std::find(legal.begin(), legal.end(), best) != legal.end());
}

TEST_CASE("AIPerplex verbosity configuration is isolated per engine", "[search][service_api]")
{
	AIPerplex quiet(AIPerplexConfig{.hash_mb = 1, .verbose_logging = false});
	REQUIRE_FALSE(AIPerlexTestFixture::verbose_logging(quiet));

	AIPerplex verbose(AIPerplexConfig{.hash_mb = 1, .verbose_logging = true});
	CHECK_FALSE(AIPerlexTestFixture::verbose_logging(quiet));
	CHECK(AIPerlexTestFixture::verbose_logging(verbose));
}

// ============================================================================
// New-game lifecycle tests
// ============================================================================

TEST_CASE("Search - StartNewGame clears a populated AIPerplex TT", "[search][tt]")
{
	AIPerlexTestFixture fix;
	fix.store_tt_marker();
	REQUIRE(fix.has_tt_marker());

	fix.start_new_game();

	REQUIRE_FALSE(fix.has_tt_marker());
}

TEST_CASE("Search - fullmove-one position does not define TT lifetime", "[search][tt]")
{
	AIPerlexTestFixture fix;
	fix.store_tt_marker();

	fix.search_depth_one();

	REQUIRE(fix.has_tt_marker());
}

TEST_CASE("Search - StartNewGame resets td_ history and killers", "[search]")
{
	AIPerlexTestFixture fix;
	fix.poke_history();
	fix.poke_killer(0);
	REQUIRE_FALSE(fix.history_is_clear());
	REQUIRE(fix.has_killer(0));

	fix.start_new_game();

	REQUIRE(fix.history_is_clear());
	REQUIRE_FALSE(fix.has_killer(0));
}

TEST_CASE("Search - StartNewGame clears helper_tds_", "[search][smp]")
{
	// Lazy SMP helpers are reused across searches within a game (Search()
	// only grows helper_tds_, never shrinks it) — StartNewGame() must clear
	// the vector so the next search reconstructs them fresh instead of
	// carrying killers/history over from the previous game.
	AIPerlexTestFixture fix;
	fix.add_fake_helper();
	REQUIRE(fix.helper_count() == 1);

	fix.start_new_game();

	REQUIRE(fix.helper_count() == 0);
}

TEST_CASE("Search - StartNewGame does not reset tuning_", "[search]")
{
	// Regression: CreatePlayer() applies game_settings.json's
	// search_tuning overrides and then unconditionally calls StartNewGame()
	// on the same object -- if StartNewGame() reset tuning_, every configured
	// override would be silently discarded before the first move is searched.
	AIPerlexTestFixture fix;
	fix.set_null_move_enabled(false);

	fix.start_new_game();

	REQUIRE_FALSE(fix.null_move_enabled());
}
