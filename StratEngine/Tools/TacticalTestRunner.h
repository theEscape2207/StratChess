#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Testing {

	struct TacticalPosition {
		std::string id;
		std::string description;
		std::string fen;
		std::vector<std::string> best_moves; // accepted first moves in UCI format (e.g. "e2e4")
		int depth = 5;
	};

	struct TacticalResult {
		std::string id;
		std::string engine_move_uci;
		bool passed = false;
		int64_t time_ms = 0;
	};

	class TacticalTestRunner {
	  public:
		struct SuiteVerdict {
			bool ok = false;
			int passed = 0;
			int total = 0;
		};

		// Pure verdict policy (unit-tested in SuitePolicyTests.cpp):
		// ok iff there is at least one position and every position passed.
		[[nodiscard]] static SuiteVerdict evaluate_results(const std::vector<TacticalResult>& results);

		struct StabilityVerdict {
			bool ok = false;
			bool comparable = true; // false if runs differ in size (structural error)
			int runs = 0;
			std::vector<std::string> flipped_ids; // positions whose pass flag differed across runs
			std::vector<int> failed_run_indices;  // 1-based indices of runs failing evaluate_results
		};

		// Pure stability policy (unit-tested in SuitePolicyTests.cpp):
		// ok iff at least one run, all runs the same size, and every run satisfies
		// evaluate_results(). flipped_ids tells a nondeterministic miss (the SMP
		// race-bug signal) from one that every run repeats.
		[[nodiscard]] static StabilityVerdict evaluate_stability(const std::vector<std::vector<TacticalResult>>& runs);

		// Run all positions from the JSON file. Prints per-position results and summary.
		// threads is supplied through AIPerplexConfig before each Search() call;
		// default 1 keeps existing call sites' behavior unchanged.
		// Returns true iff every position passes.
		[[nodiscard]] static bool run_test_suite(bool verbose = true,
		                                         const std::string& json_filename = "tactical_test_cases.json",
		                                         unsigned threads = 1);

		// Run the whole suite n_runs consecutive times. Prints one summary line
		// per run (plus any failing positions) and a final stability verdict.
		// threads is forwarded to run_test_suite/run_position (see above); default 1.
		// Returns true iff every position passes in every run.
		[[nodiscard]] static bool run_stability_suite(int n_runs,
		                                              const std::string& json_filename = "tactical_test_cases.json",
		                                              unsigned threads = 1);

		// Load positions from a JSON file.
		// Must be run from the Tests/ directory — resolves path as:
		//   current_path().parent_path() / "Tests" / json_filename
		// (same convention as Perft::load_perft_tests_modern)
		[[nodiscard]] static std::vector<TacticalPosition> load_test_cases(const std::string& json_filename);

		// Run a single position. Constructs its own local Board from pos.fen internally.
		// threads is supplied through AIPerplexConfig before Search(); default 1
		// (single-threaded, matches pre-Gate-2 behavior) so existing callers are unaffected.
		static TacticalResult run_position(const TacticalPosition& pos, unsigned threads = 1);
	};

} // namespace Testing
