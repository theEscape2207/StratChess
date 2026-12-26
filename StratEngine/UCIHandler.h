// UCIHandler.h — UCI protocol command loop for StratChess engine.
#pragma once
#include <filesystem>
#include <memory>
#include <random>
#include <string>
#include <spdlog/fwd.h>
#include "GameState.h"
#include "Board.h"
#include "Eval.h"
#include "SearchLimits.h"
#include "SearchTuning.h"
#include "StrengthLimit.h"
#include "Syzygy.h"
#include "UciWriter.h"

class AIPerplex;
struct AIPerplexConfig;
class UciHandler {
  public:
	// The search service is built here, once, and persists across ucinewgame. A null writer
	// builds a stdout UciWriter; a caller passes one only to inject a different sink (tests).
	// `tables_folder` is where Syzygy tables are looked for when the client names no path; empty, the
	// default, for nowhere, so a test stays without tables whatever lies beside its binary.
	explicit UciHandler(const AIPerplexConfig& config, std::shared_ptr<UciWriter> writer = nullptr,
	                    std::filesystem::path tables_folder = {});
	// The UCI defaults; a caller adjusts a copy rather than restating them.
	static AIPerplexConfig DefaultSearchConfig();
	~UciHandler();
	void run(); // blocking command loop; reads from stdin

	/// Start logging every received command to `filename`, one line each.
	/// Off unless a caller asks for it: 'uci --log-commands[=path]'.
	/// Returns false if the file could not be opened, in which case nothing is logged.
	bool EnableCommandLog(const std::string& filename);

	/// Default log path for EnableCommandLog. The process id is part of the name because a match
	/// at -Concurrency 6 runs six engines from one working directory, and spdlog's file sink is
	/// thread-safe but not process-safe — one shared path yields interleaved or truncated files.
	static std::string DefaultCommandLogPath();

	/// Parameters parsed from a UCI 'go' command line.
	/// Public so unit tests can call parse_go() directly without a running handler.
	struct GoParams {
		int wtime = 0;
		int btime = 0;
		int winc = 0;
		int binc = 0;
		int movestogo = 0;
		int depth = 0;     // 0 = use engine default
		int movetime = 0;  // 0 = use clock / depth
		int64_t nodes = 0; // 0 = unlimited
		bool infinite = false;
	};

	/// Parse a UCI 'go' line into a GoParams struct.
	/// Pure function — no side effects; public for unit testing.
	static GoParams parse_go(std::string_view line);

	/// Translate parsed UCI parameters into the per-call constraints the search consumes.
	/// Pure function — precedence and fallback policy are testable without launching a search.
	static SearchLimits search_limits_for(const GoParams& params, eColor side_to_move) noexcept;

  private:
	void cmd_uci();
	void cmd_isready();
	void cmd_ucinewgame();
	void cmd_eval();
	void cmd_position(std::string_view line);
	void cmd_go(std::string_view line);
	void cmd_perft(std::string_view line);
	void cmd_stop();
	void cmd_setoption(std::string_view line);
	void set_tuning_option(std::string_view name, std::string_view value);
	void set_limit_strength(std::string_view value);
	void set_syzygy_path(std::string_view value);
	void send_tables_report(const Syzygy::LoadReport& report);
	void apply_strength_tuning();
	SearchTuning effective_tuning(SearchTuning tuning) const;
	// The search's MultiPV: the user's, raised to StrengthLimit::kMinMultiPV while limiting.
	void apply_multipv();

	/// Routes one command line. Returns false for 'quit', which ends the loop.
	/// Separate from run() so the routing — and the command log — are unit-testable without
	/// feeding stdin.
	bool dispatch(std::string_view line);

	/// Reports and returns true when a search is in flight, for the commands
	/// that mutate state the search is reading. Named for the decision it
	/// carries: those commands are refused, not queued and not honoured.
	bool refuse_while_searching(std::string_view command);

	/// Reports and returns true after a rejected 'position', for the commands that read board_ as
	/// the client's position (go, eval). Perft is exempt: see cmd_position.
	bool refuse_without_position(std::string_view command);

	void send(std::string_view msg) const; // forwards to writer_

	Board board_;
	// False from a rejected 'position', or one refused mid-search, until the next accepted one; go and eval refuse meanwhile, so
	// no client gets an answer for a position it never sent. A fresh handler is valid: UCI clients may
	// search the start position without sending 'position'. ucinewgame does not reset it.
	bool position_valid_ = true;
	std::unique_ptr<AIPerplex> ai_;     // never null
	Evaluator eval_;                    // never configured, so it reports untinted scores; see Eval.h
	std::shared_ptr<UciWriter> writer_; // never null

	// UCI_LimitStrength / UCI_Elo and the MultiPV the user set; all kept across ucinewgame. While
	// limiting the search runs at a raised MultiPV, so the user's N is kept here to decide what prints.
	bool limit_strength_ = false;
	int uci_elo_ = StrengthLimit::kMinElo;
	unsigned user_multipv_ = 1;
	// The tuning as the user set it. While limiting, razoring, ProbCut and LMR at PV nodes are off whatever
	// this says: the limited search runs at a fixed pick depth, where a prune or reduction saves no plies
	// and only keeps its misses, and the UCI_Elo calibration was measured without them.
	SearchTuning user_tuning_;
	std::filesystem::path tables_folder_;
	// True until the first 'uci' or an accepted SyzygyPath, whichever comes first.
	bool automatic_tables_due_ = true;

	// One seed per limited search is drawn from this, on the controlling thread (StrengthLimit.h).
	std::mt19937_64 strength_rng_{std::random_device{}()};

	// Null unless EnableCommandLog() succeeded. Owned here and nowhere else — it is deliberately
	// not registered with spdlog (see Logger::CreateUciCommandLogger), so the file is closed when
	// this handler is destroyed.
	std::shared_ptr<spdlog::logger> command_log_;

#ifdef STRAT_ENABLE_TEST_ACCESS
	// Enables unit tests for private command handlers (cmd_position replay).
	// Same mechanism as AIPerplex's fixture; defined only in the test project.
	friend class UciHandlerTestFixture;
#endif
};
