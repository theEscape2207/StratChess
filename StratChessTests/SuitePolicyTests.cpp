// SuitePolicyTests.cpp — the tactical suite's verdict policy, in TacticalTestRunner.
//
// Every position must pass, in every run. Which misses may be answered by raising a depth is a
// review question (Docs/TestDesign.md → Full tactical suite in main executable), not a tolerance here.

#include <catch2/catch_test_macros.hpp>
#include "Tools/TacticalTestRunner.h"

using Testing::TacticalResult;
using Testing::TacticalTestRunner;

static std::vector<TacticalResult> make_run(std::initializer_list<std::pair<const char*, bool>> entries)
{
	std::vector<TacticalResult> run;
	for (const auto& [id, passed] : entries) {
		TacticalResult r;
		r.id = id;
		r.passed = passed;
		run.push_back(r);
	}
	return run;
}

TEST_CASE("all positions passing yields ok", "[suite_policy]")
{
	const auto v = TacticalTestRunner::evaluate_results(make_run({{"A", true}, {"B", true}, {"C", true}}));
	CHECK(v.ok);
	CHECK(v.passed == 3);
	CHECK(v.total == 3);
}

TEST_CASE("one miss fails the suite, however many positions pass", "[suite_policy]")
{
	auto run = make_run({{"MISS", false}});
	for (int i = 0; i < 99; ++i)
		run.push_back(make_run({{"T", true}}).front());

	const auto v = TacticalTestRunner::evaluate_results(run);
	CHECK_FALSE(v.ok);
	CHECK(v.passed == 99);
	CHECK(v.total == 100);
}

TEST_CASE("empty result set fails safe", "[suite_policy]")
{
	const auto v = TacticalTestRunner::evaluate_results({});
	CHECK_FALSE(v.ok);
	CHECK(v.total == 0);
}

TEST_CASE("identical passing runs are stable", "[suite_policy]")
{
	const auto run = make_run({{"A", true}, {"B", true}, {"C", true}});
	const auto v = TacticalTestRunner::evaluate_stability({run, run, run});
	CHECK(v.ok);
	CHECK(v.runs == 3);
	CHECK(v.flipped_ids.empty());
	CHECK(v.failed_run_indices.empty());
}

TEST_CASE("a single run degenerates to the per-run gate verdict", "[suite_policy]")
{
	const auto v = TacticalTestRunner::evaluate_stability({make_run({{"A", true}, {"B", true}})});
	CHECK(v.ok);
	CHECK(v.runs == 1);
}

TEST_CASE("a position flipping between runs fails the run it missed in and is named", "[suite_policy]")
{
	const auto pass = make_run({{"A", true}, {"FLIP", true}});
	const auto miss = make_run({{"A", true}, {"FLIP", false}});

	const auto v = TacticalTestRunner::evaluate_stability({pass, miss});
	CHECK_FALSE(v.ok);
	CHECK(v.failed_run_indices == std::vector<int>{2});
	CHECK(v.flipped_ids == std::vector<std::string>{"FLIP"});
}

TEST_CASE("a miss every run repeats fails every run but is not a flip", "[suite_policy]")
{
	const auto run = make_run({{"A", true}, {"MISS", false}});

	const auto v = TacticalTestRunner::evaluate_stability({run, run});
	CHECK_FALSE(v.ok);
	CHECK(v.flipped_ids.empty());
	CHECK(v.failed_run_indices == std::vector<int>{1, 2});
}

TEST_CASE("empty run set fails stability safe", "[suite_policy]")
{
	const auto v = TacticalTestRunner::evaluate_stability({});
	CHECK_FALSE(v.ok);
	CHECK(v.runs == 0);
}

TEST_CASE("mismatched run sizes fail stability safe", "[suite_policy]")
{
	const auto v =
	    TacticalTestRunner::evaluate_stability({make_run({{"A", true}, {"B", true}}), make_run({{"A", true}})});
	CHECK_FALSE(v.ok);
	CHECK_FALSE(v.comparable);
}
