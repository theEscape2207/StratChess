#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include "AIPerplex.h"
#include "SearchTuningSchema.h"
#include "UCITestFixture.h"
#include "defines.h"

#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

using SearchTuningSchema::TuningError;
using Code = TuningError::Code;
using json = nlohmann::json;

namespace {

	// Independent layout oracle: wide fields first, then integers, then Boolean flags so only
	// tail padding remains. Keep the generated members' types and offsets pinned to this layout.
	struct BaselineTuning {
		int64_t min_nodes_threshold;
		double min_completion_ratio;
		double min_pv_ratio;
		int delta_pruning_margin;
		int aspiration_initial_delta;
		int aspiration_max_retries;
		int lmr_min_depth;
		int lmr_min_move_index;
		int lmr_history_divisor;
		int lmr_log_base;
		int lmr_log_divisor;
		int lmr_cap_slack;
		int lmr_cut_node_extra;
		int null_move_reduction;
		int null_move_min_depth;
		int null_move_depth_divisor;
		int probcut_margin;
		int probcut_min_depth;
		int see_pruning_margin;
		int singular_min_depth;
		int singular_tt_depth_margin;
		int singular_margin_factor;
		int reverse_futility_max_depth;
		int reverse_futility_margin;
		int razoring_margin;
		int frontier_futility_margin;
		int frontier_futility_max_depth;
		int correction_history_grain;
		int correction_history_non_pawn_weight;
		int correction_history_continuation_weight;
		int correction_history_minor_weight;
		int late_move_pruning_min_index;
		int late_move_pruning_depth3_min_index;
		int quiet_see_pruning_min_depth;
		int quiet_see_pruning_max_depth;
		int quiet_see_pruning_margin;
		int capture_see_pruning_max_depth;
		int capture_see_pruning_margin;
		int history_pruning_max_depth;
		int history_pruning_threshold;
		int iir_min_depth;
		int continuation_history_plies;
		int contempt;
		int stability_time_floor;
		int nnue_scale;
		bool aspiration_enabled;
		bool lmr_enabled;
		bool lmr_pv_nodes_enabled;
		bool mate_distance_pruning_enabled;
		bool null_move_enabled;
		bool probcut_enabled;
		bool probcut_tt_skip_proven_only;
		bool see_pruning_enabled;
		bool singular_extensions_enabled;
		bool singular_multicut_enabled;
		bool reverse_futility_enabled;
		bool reverse_futility_tt_refine_enabled;
		bool razoring_enabled;
		bool razoring_checks_enabled;
		bool frontier_futility_enabled;
		bool correction_history_enabled;
		bool correction_history_qsearch;
		bool late_move_pruning_enabled;
		bool late_move_pruning_depth2_store_upper;
		bool late_move_pruning_depth3_enabled;
		bool quiet_see_pruning_enabled;
		bool capture_see_pruning_enabled;
		bool iir_enabled;
		bool staged_generation_enabled;
		bool nnue_enabled;
	};

#define SAME_MEMBER(member)                                                                                            \
	static_assert(std::is_same_v<decltype(SearchTuning::member), decltype(BaselineTuning::member)>);                   \
	static_assert(offsetof(SearchTuning, member) == offsetof(BaselineTuning, member));
	SAME_MEMBER(min_nodes_threshold)
	SAME_MEMBER(min_completion_ratio)
	SAME_MEMBER(min_pv_ratio)
	SAME_MEMBER(delta_pruning_margin)
	SAME_MEMBER(aspiration_initial_delta)
	SAME_MEMBER(aspiration_max_retries)
	SAME_MEMBER(aspiration_enabled)
	SAME_MEMBER(lmr_min_depth)
	SAME_MEMBER(lmr_min_move_index)
	SAME_MEMBER(lmr_enabled)
	SAME_MEMBER(lmr_history_divisor)
	SAME_MEMBER(lmr_log_base)
	SAME_MEMBER(lmr_log_divisor)
	SAME_MEMBER(lmr_cap_slack)
	SAME_MEMBER(lmr_cut_node_extra)
	SAME_MEMBER(lmr_pv_nodes_enabled)
	SAME_MEMBER(mate_distance_pruning_enabled)
	SAME_MEMBER(null_move_enabled)
	SAME_MEMBER(null_move_reduction)
	SAME_MEMBER(null_move_min_depth)
	SAME_MEMBER(null_move_depth_divisor)
	SAME_MEMBER(probcut_enabled)
	SAME_MEMBER(probcut_margin)
	SAME_MEMBER(probcut_min_depth)
	SAME_MEMBER(probcut_tt_skip_proven_only)
	SAME_MEMBER(see_pruning_enabled)
	SAME_MEMBER(see_pruning_margin)
	SAME_MEMBER(singular_extensions_enabled)
	SAME_MEMBER(singular_min_depth)
	SAME_MEMBER(singular_tt_depth_margin)
	SAME_MEMBER(singular_margin_factor)
	SAME_MEMBER(singular_multicut_enabled)
	SAME_MEMBER(reverse_futility_enabled)
	SAME_MEMBER(reverse_futility_max_depth)
	SAME_MEMBER(reverse_futility_margin)
	SAME_MEMBER(reverse_futility_tt_refine_enabled)
	SAME_MEMBER(razoring_enabled)
	SAME_MEMBER(razoring_margin)
	SAME_MEMBER(razoring_checks_enabled)
	SAME_MEMBER(frontier_futility_enabled)
	SAME_MEMBER(frontier_futility_margin)
	SAME_MEMBER(frontier_futility_max_depth)
	SAME_MEMBER(correction_history_enabled)
	SAME_MEMBER(correction_history_grain)
	SAME_MEMBER(correction_history_qsearch)
	SAME_MEMBER(correction_history_non_pawn_weight)
	SAME_MEMBER(correction_history_continuation_weight)
	SAME_MEMBER(correction_history_minor_weight)
	SAME_MEMBER(late_move_pruning_enabled)
	SAME_MEMBER(late_move_pruning_depth2_store_upper)
	SAME_MEMBER(late_move_pruning_min_index)
	SAME_MEMBER(late_move_pruning_depth3_enabled)
	SAME_MEMBER(late_move_pruning_depth3_min_index)
	SAME_MEMBER(quiet_see_pruning_enabled)
	SAME_MEMBER(quiet_see_pruning_min_depth)
	SAME_MEMBER(quiet_see_pruning_max_depth)
	SAME_MEMBER(quiet_see_pruning_margin)
	SAME_MEMBER(capture_see_pruning_enabled)
	SAME_MEMBER(capture_see_pruning_max_depth)
	SAME_MEMBER(capture_see_pruning_margin)
	SAME_MEMBER(history_pruning_max_depth)
	SAME_MEMBER(history_pruning_threshold)
	SAME_MEMBER(iir_enabled)
	SAME_MEMBER(iir_min_depth)
	SAME_MEMBER(staged_generation_enabled)
	SAME_MEMBER(continuation_history_plies)
	SAME_MEMBER(contempt)
	SAME_MEMBER(stability_time_floor)
	SAME_MEMBER(nnue_enabled)
	SAME_MEMBER(nnue_scale)
#undef SAME_MEMBER
	static_assert(sizeof(SearchTuning) == sizeof(BaselineTuning));
	static_assert(alignof(SearchTuning) == alignof(BaselineTuning));

	// Parses one key over the defaults and returns the error, if any.
	std::optional<TuningError> parse_one(const char* key, const json& value)
	{
		SearchTuning tuning;
		return SearchTuningSchema::ParseJson(json{{key, value}}, tuning);
	}

	bool accepts(const char* key, const json& value) { return !parse_one(key, value).has_value(); }

	Code rejection(const char* key, const json& value)
	{
		const auto error = parse_one(key, value);
		REQUIRE(error.has_value());
		CHECK(error->field == key);
		return error->code;
	}

} // namespace

TEST_CASE("SearchTuning defaults are the shipped values", "[tuning]")
{
	const SearchTuning tuning;
	CHECK(tuning.min_nodes_threshold == 1000);
	CHECK(tuning.min_completion_ratio == 0.10);
	CHECK(tuning.min_pv_ratio == 0.33);
	CHECK(tuning.delta_pruning_margin == 200);
	CHECK(tuning.aspiration_initial_delta == 25);
	CHECK(tuning.aspiration_max_retries == 4);
	CHECK(tuning.aspiration_enabled);
	CHECK(tuning.lmr_min_depth == 3);
	CHECK(tuning.lmr_min_move_index == 3);
	CHECK(tuning.lmr_enabled);
	CHECK(tuning.lmr_history_divisor == 64);
	CHECK(tuning.lmr_log_base == 100);
	CHECK(tuning.lmr_log_divisor == 150);
	CHECK(tuning.lmr_cap_slack == 1);
	CHECK(tuning.lmr_cut_node_extra == 1);
	CHECK(tuning.lmr_pv_nodes_enabled);
	CHECK(tuning.mate_distance_pruning_enabled);
	CHECK(tuning.null_move_enabled);
	CHECK(tuning.null_move_reduction == 3);
	CHECK(tuning.null_move_min_depth == 3);
	CHECK(tuning.null_move_depth_divisor == 4);
	CHECK(tuning.see_pruning_enabled);
	CHECK(tuning.see_pruning_margin == 0);
	CHECK(tuning.singular_extensions_enabled);
	CHECK(tuning.singular_min_depth == 6);
	CHECK(tuning.singular_tt_depth_margin == 3);
	CHECK(tuning.singular_margin_factor == 1);
	CHECK(tuning.singular_multicut_enabled);
	CHECK(tuning.reverse_futility_enabled);
	CHECK(tuning.reverse_futility_max_depth == 3);
	CHECK(tuning.reverse_futility_margin == 75);
	CHECK(tuning.reverse_futility_tt_refine_enabled);
	CHECK(tuning.razoring_checks_enabled);
	CHECK(tuning.frontier_futility_enabled);
	CHECK(tuning.frontier_futility_margin == 200);
	CHECK(tuning.late_move_pruning_enabled);
	CHECK(tuning.late_move_pruning_min_index == 8);
	CHECK(tuning.late_move_pruning_depth2_store_upper);
	CHECK(tuning.late_move_pruning_depth3_enabled);
	CHECK(tuning.late_move_pruning_depth3_min_index == 8);
	CHECK(tuning.quiet_see_pruning_enabled);
	CHECK(tuning.quiet_see_pruning_min_depth == 1);
	CHECK(tuning.quiet_see_pruning_max_depth == 3);
	CHECK(tuning.quiet_see_pruning_margin == 20);
	CHECK(tuning.capture_see_pruning_enabled);
	CHECK(tuning.capture_see_pruning_max_depth == 4);
	CHECK(tuning.capture_see_pruning_margin == 100);
	CHECK(tuning.iir_enabled);
	CHECK(tuning.iir_min_depth == 4);
	CHECK(tuning.staged_generation_enabled);
	CHECK(tuning.continuation_history_plies == 2);
	CHECK(tuning.contempt == 0);

	CHECK_FALSE(SearchTuningSchema::Validate(tuning).has_value());
}

TEST_CASE("SearchTuning JSON requires each field's own type", "[tuning]")
{
	CHECK(rejection("lmr_enabled", 1) == Code::InvalidType);
	CHECK(rejection("lmr_enabled", "true") == Code::InvalidType);
	CHECK(rejection("lmr_min_depth", 3.5) == Code::InvalidType);
	CHECK(rejection("lmr_min_depth", "3") == Code::InvalidType);
	CHECK(rejection("lmr_min_depth", true) == Code::InvalidType);
	CHECK(rejection("min_pv_ratio", "0.5") == Code::InvalidType);
	CHECK(accepts("min_pv_ratio", 1)); // an integer is a valid number for a ratio

	CHECK(rejection("lmr_min_move_index", int64_t{INT_MAX} + 1) == Code::OutOfRange);
	CHECK(rejection("lmr_min_move_index", int64_t{INT_MIN} - 1) == Code::OutOfRange);
	CHECK(rejection("min_nodes_threshold", std::numeric_limits<uint64_t>::max()) == Code::OutOfRange);
	CHECK(accepts("min_nodes_threshold", std::numeric_limits<int64_t>::max()));

	SearchTuning tuning;
	const auto error = SearchTuningSchema::ParseJson(json::array(), tuning);
	REQUIRE(error.has_value());
	CHECK(error->code == Code::InvalidType);
}

TEST_CASE("SearchTuning JSON binds the depth-2 LMP store policy", "[tuning]")
{
	SearchTuning tuning;
	SearchTuning expected;
	expected.late_move_pruning_depth2_store_upper = false;
	REQUIRE_FALSE(SearchTuningSchema::ParseJson(json{{"late_move_pruning_depth2_store_upper", false}}, tuning));
	CHECK(tuning == expected);
	REQUIRE_FALSE(SearchTuningSchema::ParseJson(json{{"late_move_pruning_depth2_store_upper", true}}, tuning));
	CHECK(tuning == SearchTuning{});
	CHECK(rejection("late_move_pruning_depth2_store_upper", 1) == Code::InvalidType);
	CHECK(rejection("late_move_pruning_depth2_store_upper", "true") == Code::InvalidType);
}

TEST_CASE("SearchTuning JSON binds LMR at PV nodes", "[tuning]")
{
	// Each value parses over its opposite, so the test holds whichever is the default.
	for (const bool enabled : {true, false}) {
		SearchTuning tuning;
		tuning.lmr_pv_nodes_enabled = !enabled;
		SearchTuning expected = tuning;
		expected.lmr_pv_nodes_enabled = enabled;
		REQUIRE_FALSE(SearchTuningSchema::ParseJson(json{{"lmr_pv_nodes_enabled", enabled}}, tuning));
		CHECK(tuning == expected);
	}
	CHECK(rejection("lmr_pv_nodes_enabled", 1) == Code::InvalidType);
}

TEST_CASE("SearchTuning JSON ignores keys the catalogue does not bind", "[tuning]")
{
	SearchTuning tuning;
	REQUIRE_FALSE(SearchTuningSchema::ParseJson(json{{"no_such_key", 5}, {"singular_min_depth", 0}}, tuning));
	CHECK(tuning == SearchTuning{});
}

TEST_CASE("SearchTuning JSON rejection is atomic", "[tuning]")
{
	SearchTuning tuning;
	tuning.lmr_min_depth = 6;
	const SearchTuning before = tuning;

	const auto error = SearchTuningSchema::ParseJson(
	    json{{"lmr_enabled", false}, {"null_move_reduction", 4}, {"frontier_futility_margin", -1}}, tuning);

	REQUIRE(error.has_value());
	CHECK(error->field == "frontier_futility_margin");
	CHECK(tuning == before);
}

TEST_CASE("SearchTuning bounded fields accept their domain edges and reject beyond", "[tuning]")
{
	CHECK(accepts("delta_pruning_margin", 0));
	CHECK(accepts("delta_pruning_margin", 10000));
	CHECK(rejection("delta_pruning_margin", -1) == Code::OutOfRange);
	CHECK(rejection("delta_pruning_margin", 10001) == Code::OutOfRange);

	CHECK(accepts("min_pv_ratio", 0.0));
	CHECK(accepts("min_pv_ratio", 1.0));
	CHECK(rejection("min_pv_ratio", -0.01) == Code::OutOfRange);
	CHECK(rejection("min_pv_ratio", 1.01) == Code::OutOfRange);

	for (const char* depth_key : {"lmr_min_depth", "null_move_min_depth"}) {
		INFO(depth_key);
		CHECK(accepts(depth_key, 1));
		CHECK(accepts(depth_key, INT_MAX));
		CHECK(rejection(depth_key, 0) == Code::OutOfRange);
	}

	// Capped so null_move_reduction() can add its depth term without overflow.
	CHECK(accepts("null_move_reduction", 1));
	CHECK(accepts("null_move_reduction", MAX_PLY));
	CHECK(rejection("null_move_reduction", 0) == Code::OutOfRange);
	CHECK(rejection("null_move_reduction", MAX_PLY + 1) == Code::OutOfRange);

	CHECK(accepts("null_move_depth_divisor", 0));
	CHECK(accepts("null_move_depth_divisor", MAX_PLY));
	CHECK(rejection("null_move_depth_divisor", -1) == Code::OutOfRange);
	CHECK(rejection("null_move_depth_divisor", MAX_PLY + 1) == Code::OutOfRange);

	CHECK(accepts("reverse_futility_max_depth", 1));
	CHECK(accepts("reverse_futility_max_depth", 4));
	CHECK(accepts("reverse_futility_max_depth", 8));
	CHECK(accepts("reverse_futility_max_depth", MAX_PLY));
	CHECK(rejection("reverse_futility_max_depth", 0) == Code::OutOfRange);
	CHECK(rejection("reverse_futility_max_depth", MAX_PLY + 1) == Code::OutOfRange);

	// Depth 1 would reduce to 0, below the quiescence hand-off pvs() has already passed.
	CHECK(accepts("iir_min_depth", 2));
	CHECK(accepts("iir_min_depth", MAX_PLY));
	CHECK(rejection("iir_min_depth", 1) == Code::OutOfRange);
	CHECK(rejection("iir_min_depth", MAX_PLY + 1) == Code::OutOfRange);

	for (const char* margin_key : {"reverse_futility_margin", "frontier_futility_margin"}) {
		INFO(margin_key);
		CHECK(accepts(margin_key, 0));
		CHECK(accepts(margin_key, 1000));
		CHECK(rejection(margin_key, -1) == Code::OutOfRange);
		CHECK(rejection(margin_key, 1001) == Code::OutOfRange);
	}
}

TEST_CASE("SearchTuning comparison-only thresholds take any representable value", "[tuning]")
{
	CHECK(accepts("min_nodes_threshold", -1));
	CHECK(accepts("min_completion_ratio", -1.0));
	CHECK(accepts("min_completion_ratio", 2.5));
	CHECK(accepts("lmr_min_move_index", -1));
	CHECK(accepts("lmr_min_move_index", INT_MAX));
}

TEST_CASE("SearchTuning validates unbound fields and non-finite ratios directly", "[tuning]")
{
	const auto code_of = [](SearchTuning tuning) {
		const auto error = SearchTuningSchema::Validate(tuning);
		REQUIRE(error.has_value());
		return error->code;
	};

	SearchTuning tuning;
	tuning.singular_min_depth = 0;
	CHECK(code_of(tuning) == Code::OutOfRange);

	tuning = {};
	tuning.singular_tt_depth_margin = -1;
	CHECK(code_of(tuning) == Code::OutOfRange);

	tuning = {};
	tuning.singular_margin_factor = 1001;
	CHECK(code_of(tuning) == Code::OutOfRange);

	tuning = {};
	tuning.singular_margin_factor = 1000;
	CHECK_FALSE(SearchTuningSchema::Validate(tuning).has_value());

	for (const double bad : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
		tuning = {};
		tuning.min_pv_ratio = bad;
		CHECK(code_of(tuning) == Code::OutOfRange);
		tuning = {};
		tuning.min_completion_ratio = bad;
		CHECK(code_of(tuning) == Code::OutOfRange);
	}
}

TEST_CASE("SearchTuning bounds the aspiration window jointly", "[tuning]")
{
	const auto aspiration = [](int64_t delta, int64_t retries) {
		SearchTuning tuning;
		return SearchTuningSchema::ParseJson(
		    json{{"aspiration_initial_delta", delta}, {"aspiration_max_retries", retries}}, tuning);
	};
	// The widest window may be at most INT_MAX - Search_Init.
	CHECK_FALSE(aspiration(1, 30).has_value());
	CHECK_FALSE(aspiration(1000, 21).has_value());

	for (const auto& [delta, retries] : {std::pair<int64_t, int64_t>{1, 31}, {1000, 22}, {1, INT_MAX}}) {
		INFO(delta << " doubled " << retries << " times");
		const auto error = aspiration(delta, retries);
		REQUIRE(error.has_value());
		CHECK(error->code == Code::InvalidCombination);
	}

	CHECK(rejection("aspiration_initial_delta", 0) == Code::OutOfRange);
	CHECK(rejection("aspiration_initial_delta", 1001) == Code::OutOfRange);
	CHECK(rejection("aspiration_max_retries", -1) == Code::OutOfRange);
}

TEST_CASE("SearchTuning keeps a compiled-out feature at its defaults", "[tuning]")
{
	using SearchTuningSchema::CheckAvailable;
	CHECK_FALSE(CheckAvailable("feature", false, false).has_value());
	CHECK_FALSE(CheckAvailable("feature", true, true).has_value());
	const auto error = CheckAvailable("feature", false, true);
	REQUIRE(error.has_value());
	CHECK(error->code == Code::Unavailable);
	CHECK(error->field == "feature");
}

TEST_CASE("SearchTuning accepts disabling and tuning singular extensions", "[tuning]")
{
	CHECK(accepts("singular_extensions_enabled", false));
	CHECK(accepts("singular_min_depth", 10));
	CHECK(accepts("singular_tt_depth_margin", 0));
	CHECK(accepts("singular_margin_factor", 4));
}

TEST_CASE("AIPerplex rejects invalid tuning at construction", "[tuning][service_api]")
{
	SearchTuning tuning;
	tuning.min_pv_ratio = 2.0;
	REQUIRE_THROWS_AS(AIPerplex(AIPerplexConfig{.hash_mb = 1, .tuning = tuning}), std::invalid_argument);
	REQUIRE_THROWS_WITH(AIPerplex(AIPerplexConfig{.hash_mb = 1, .tuning = tuning}),
	                    Catch::Matchers::ContainsSubstring("min_pv_ratio"));
}

namespace {

	// Applies one UCI option over the defaults and returns the error, if any.
	std::optional<TuningError> parse_uci(std::string_view name, std::string_view value, SearchTuning& tuning)
	{
		tuning = SearchTuning{};
		return SearchTuningSchema::ParseUci(name, value, tuning);
	}

	Code uci_rejection(std::string_view name, std::string_view value)
	{
		SearchTuning tuning;
		const auto error = parse_uci(name, value, tuning);
		REQUIRE(error.has_value());
		CHECK(tuning == SearchTuning{});
		return error->code;
	}

} // namespace

TEST_CASE("SearchTuning UCI options set their own member", "[tuning][uci]")
{
	SearchTuning tuning;
	SearchTuning expected;

	REQUIRE_FALSE(parse_uci("ReverseFutility", "false", tuning));
	expected.reverse_futility_enabled = false;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("ReverseFutilityMaxDepth", "8", tuning));
	expected.reverse_futility_max_depth = 8;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("ReverseFutilityMargin", "150", tuning));
	expected.reverse_futility_margin = 150;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("ReverseFutilityTtRefine", "false", tuning));
	expected.reverse_futility_tt_refine_enabled = false;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("FrontierFutility", "false", tuning));
	expected.frontier_futility_enabled = false;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("FrontierFutilityMargin", "250", tuning));
	expected.frontier_futility_margin = 250;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("FrontierFutilityMaxDepth", "1", tuning));
	expected.frontier_futility_max_depth = 1;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("CorrectionHistoryContinuationWeight", "256", tuning));
	expected.correction_history_continuation_weight = 256;
	CHECK(tuning == expected);
	CHECK(uci_rejection("CorrectionHistoryContinuationWeight", "257") == Code::OutOfRange);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("CorrectionHistoryMinorWeight", "256", tuning));
	expected.correction_history_minor_weight = 256;
	CHECK(tuning == expected);
	CHECK(uci_rejection("CorrectionHistoryMinorWeight", "257") == Code::OutOfRange);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("LateMovePruning", "false", tuning));
	expected.late_move_pruning_enabled = false;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("LateMovePruningMinIndex", "8", tuning));
	expected.late_move_pruning_min_index = 8;
	CHECK(tuning == expected);

	// 0 would let a skip leave the node without a searched move.
	CHECK(uci_rejection("LateMovePruningMinIndex", "0") == Code::OutOfRange);
	CHECK(uci_rejection("LateMovePruningMinIndex", "65") == Code::OutOfRange);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("LateMovePruningDepth2StoreUpper", "false", tuning));
	expected.late_move_pruning_depth2_store_upper = false;
	CHECK(tuning == expected);
	REQUIRE_FALSE(SearchTuningSchema::ParseUci("LateMovePruningDepth2StoreUpper", "true", tuning));
	CHECK(tuning == SearchTuning{});
	CHECK(uci_rejection("LateMovePruningDepth2StoreUpper", "1") == Code::InvalidType);
	CHECK(uci_rejection("LateMovePruningDepth2StoreUpper", "0") == Code::InvalidType);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("LateMovePruningDepth3", "false", tuning));
	expected.late_move_pruning_depth3_enabled = false;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("LateMovePruningDepth3MinIndex", "12", tuning));
	expected.late_move_pruning_depth3_min_index = 12;
	CHECK(tuning == expected);

	CHECK(uci_rejection("LateMovePruningDepth3MinIndex", "0") == Code::OutOfRange);
	CHECK(uci_rejection("LateMovePruningDepth3MinIndex", "65") == Code::OutOfRange);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("QuietSeePruning", "false", tuning));
	expected.quiet_see_pruning_enabled = false;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("QuietSeePruningMinDepth", "2", tuning));
	expected.quiet_see_pruning_min_depth = 2;
	CHECK(tuning == expected);
	CHECK(uci_rejection("QuietSeePruningMinDepth", "0") == Code::OutOfRange);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("QuietSeePruningMaxDepth", "4", tuning));
	expected.quiet_see_pruning_max_depth = 4;
	CHECK(tuning == expected);
	CHECK(uci_rejection("QuietSeePruningMaxDepth", "0") == Code::OutOfRange);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("QuietSeePruningMargin", "50", tuning));
	expected.quiet_see_pruning_margin = 50;
	CHECK(tuning == expected);
	CHECK(uci_rejection("QuietSeePruningMargin", "1001") == Code::OutOfRange);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("HistoryPruningMaxDepth", "2", tuning));
	expected.history_pruning_max_depth = 2;
	CHECK(tuning == expected);
	// The band stops at 3: a deeper arm needs its own design, not a wider domain.
	CHECK(uci_rejection("HistoryPruningMaxDepth", "4") == Code::OutOfRange);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("HistoryPruningThreshold", "49152", tuning));
	expected.history_pruning_threshold = 49152;
	CHECK(tuning == expected);
	// 3 * HISTORY_MAX is the lowest quiet score, so the threshold is inert there.
	CHECK(uci_rejection("HistoryPruningThreshold", "49153") == Code::OutOfRange);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("CaptureSeePruning", "false", tuning));
	expected.capture_see_pruning_enabled = false;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("CaptureSeePruningMaxDepth", "3", tuning));
	expected.capture_see_pruning_max_depth = 3;
	CHECK(tuning == expected);
	CHECK(uci_rejection("CaptureSeePruningMaxDepth", "0") == Code::OutOfRange);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("CaptureSeePruningMargin", "200", tuning));
	expected.capture_see_pruning_margin = 200;
	CHECK(tuning == expected);
	CHECK(uci_rejection("CaptureSeePruningMargin", "1001") == Code::OutOfRange);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("InternalIterativeReduction", "false", tuning));
	expected.iir_enabled = false;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("IirMinDepth", "6", tuning));
	expected.iir_min_depth = 6;
	CHECK(tuning == expected);
	CHECK(uci_rejection("IirMinDepth", "1") == Code::OutOfRange);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("Contempt", "20", tuning));
	expected.contempt = 20;
	CHECK(tuning == expected);

	// The domain stops at 0 on purpose, and read_uci() would refuse a sign anyway. Both ends of
	// that are pinned here: the rejection is a type error, not a range error, because the value
	// never reaches the range check.
	CHECK(uci_rejection("Contempt", "-20") == Code::InvalidType);
	CHECK(uci_rejection("Contempt", "101") == Code::OutOfRange);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("StabilityTimeFloor", "70", tuning));
	expected.stability_time_floor = 70;
	CHECK(tuning == expected);
	CHECK(uci_rejection("StabilityTimeFloor", "9") == Code::OutOfRange);
	CHECK(uci_rejection("StabilityTimeFloor", "101") == Code::OutOfRange);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("AspirationInitialDelta", "50", tuning));
	expected.aspiration_initial_delta = 50;
	CHECK(tuning == expected);
	// An advertised maximum must be applicable: the joint retry bound admits it at default retries.
	REQUIRE_FALSE(parse_uci("AspirationInitialDelta", "1000", tuning));
	CHECK(tuning.aspiration_initial_delta == 1000);
	CHECK(uci_rejection("AspirationInitialDelta", "0") == Code::OutOfRange);
	CHECK(uci_rejection("AspirationInitialDelta", "1001") == Code::OutOfRange);
	// The joint bound is out of UCI's reach unless the configuration raised the retries.
	SearchTuning many_retries;
	many_retries.aspiration_max_retries = 22;
	tuning = many_retries;
	const auto joint_error = SearchTuningSchema::ParseUci("AspirationInitialDelta", "1000", tuning);
	REQUIRE(joint_error.has_value());
	CHECK(joint_error->code == Code::InvalidCombination);
	CHECK(tuning == many_retries);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("LmrHistoryDivisor", "8192", tuning));
	expected.lmr_history_divisor = 8192;
	CHECK(tuning == expected);
	CHECK(uci_rejection("LmrHistoryDivisor", "1000001") == Code::OutOfRange);
	CHECK(uci_rejection("LmrHistoryDivisor", "-1") == Code::InvalidType);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("LmrLogBase", "75", tuning));
	expected.lmr_log_base = 75;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("LmrLogDivisor", "225", tuning));
	expected.lmr_log_divisor = 225;
	CHECK(tuning == expected);
	CHECK(uci_rejection("LmrLogBase", "1001") == Code::OutOfRange);
	CHECK(uci_rejection("LmrLogBase", "-1") == Code::InvalidType);
	CHECK(uci_rejection("LmrLogDivisor", "10001") == Code::OutOfRange);
	CHECK(uci_rejection("LmrLogDivisor", "-1") == Code::InvalidType);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("LmrCapSlack", "0", tuning));
	expected.lmr_cap_slack = 0;
	CHECK(tuning == expected);
	CHECK(uci_rejection("LmrCapSlack", "2") == Code::OutOfRange);
	CHECK(uci_rejection("LmrCapSlack", "-1") == Code::InvalidType);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("LmrCutNodeExtra", "0", tuning));
	expected.lmr_cut_node_extra = 0;
	CHECK(tuning == expected);
	CHECK(uci_rejection("LmrCutNodeExtra", "2") == Code::OutOfRange);
	CHECK(uci_rejection("LmrCutNodeExtra", "-1") == Code::InvalidType);

	// Each value parses over its opposite, so the check holds whichever is the default.
	for (const bool enabled : {true, false}) {
		tuning = SearchTuning{};
		tuning.lmr_pv_nodes_enabled = !enabled;
		expected = SearchTuning{};
		expected.lmr_pv_nodes_enabled = enabled;
		REQUIRE_FALSE(SearchTuningSchema::ParseUci("LmrPvNodes", enabled ? "true" : "false", tuning));
		CHECK(tuning == expected);
	}

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("NullMoveDepthDivisor", "6", tuning));
	expected.null_move_depth_divisor = 6;
	CHECK(tuning == expected);
	for (const int divisor : {0, MAX_PLY}) {
		REQUIRE_FALSE(parse_uci("NullMoveDepthDivisor", std::to_string(divisor), tuning));
		CHECK(tuning.null_move_depth_divisor == divisor);
	}
	CHECK(uci_rejection("NullMoveDepthDivisor", std::to_string(MAX_PLY + 1)) == Code::OutOfRange);
	CHECK(uci_rejection("NullMoveDepthDivisor", "-1") == Code::InvalidType);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("ProbCut", "false", tuning));
	expected.probcut_enabled = false;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("ProbCutMargin", "250", tuning));
	expected.probcut_margin = 250;
	CHECK(tuning == expected);
	CHECK(uci_rejection("ProbCutMargin", "1001") == Code::OutOfRange);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("ProbCutMinDepth", "6", tuning));
	expected.probcut_min_depth = 6;
	CHECK(tuning == expected);
	// At depth 4 the probe would be a quiescence, a different heuristic: the floor is policy.
	CHECK(uci_rejection("ProbCutMinDepth", "4") == Code::OutOfRange);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("ProbCutTtSkipProvenOnly", "false", tuning));
	expected.probcut_tt_skip_proven_only = false;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("SeePruningMargin", "200", tuning));
	expected.see_pruning_margin = 200;
	CHECK(tuning == expected);
	CHECK(uci_rejection("SeePruningMargin", "901") == Code::OutOfRange);
	CHECK(uci_rejection("SeePruningMargin", "-100") == Code::InvalidType);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("SingularExtensions", "false", tuning));
	expected.singular_extensions_enabled = false;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("SingularMinDepth", "10", tuning));
	expected.singular_min_depth = 10;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("SingularTtDepthMargin", "1", tuning));
	expected.singular_tt_depth_margin = 1;
	CHECK(tuning == expected);

	expected = SearchTuning{};
	REQUIRE_FALSE(parse_uci("SingularMarginFactor", "5", tuning));
	expected.singular_margin_factor = 5;
	CHECK(tuning == expected);
}

TEST_CASE("SearchTuning UCI singular knobs reject values outside their domain", "[tuning][uci]")
{
	CHECK(uci_rejection("SingularMinDepth", "0") == Code::OutOfRange);
	CHECK(uci_rejection("SingularMinDepth", std::to_string(MAX_PLY + 1)) == Code::OutOfRange);
	CHECK(uci_rejection("SingularTtDepthMargin", std::to_string(MAX_PLY + 1)) == Code::OutOfRange);
	CHECK(uci_rejection("SingularMarginFactor", "1001") == Code::OutOfRange);
}

TEST_CASE("SearchTuning continuation history plies range from 0 to 2", "[tuning]")
{
	for (const int plies : {0, 1, 2})
		CHECK(accepts("continuation_history_plies", plies));
	CHECK(rejection("continuation_history_plies", -1) == Code::OutOfRange);
	CHECK(rejection("continuation_history_plies", 3) == Code::OutOfRange);
}

TEST_CASE("SearchTuning UCI values are lowercase Booleans and unsigned decimals", "[tuning][uci]")
{
	SearchTuning tuning;
	REQUIRE_FALSE(parse_uci("ReverseFutility", " \tfalse ", tuning));
	CHECK_FALSE(tuning.reverse_futility_enabled);

	CHECK(uci_rejection("ReverseFutility", "False") == Code::InvalidType);
	CHECK(uci_rejection("ReverseFutility", "0") == Code::InvalidType);
	CHECK(uci_rejection("ReverseFutility", "") == Code::InvalidType);
	CHECK(uci_rejection("ReverseFutility", "false x") == Code::InvalidType);

	CHECK(uci_rejection("ReverseFutilityMargin", "") == Code::InvalidType);
	CHECK(uci_rejection("ReverseFutilityMargin", "-1") == Code::InvalidType);
	CHECK(uci_rejection("ReverseFutilityMargin", "+5") == Code::InvalidType);
	CHECK(uci_rejection("ReverseFutilityMargin", "12x") == Code::InvalidType);
	CHECK(uci_rejection("ReverseFutilityMargin", "1.5") == Code::InvalidType);
	CHECK(uci_rejection("ReverseFutilityMargin", "1 2") == Code::InvalidType);
	CHECK(uci_rejection("ReverseFutilityMargin", "99999999999999999999") == Code::OutOfRange);
	CHECK(uci_rejection("ReverseFutilityMargin", "1001") == Code::OutOfRange);
}

TEST_CASE("SearchTuning UCI depth band spans the engine's ply capacity", "[tuning][uci]")
{
	SearchTuning tuning;
	for (const int depth : {4, 8, MAX_PLY}) {
		REQUIRE_FALSE(parse_uci("ReverseFutilityMaxDepth", std::to_string(depth), tuning));
		CHECK(tuning.reverse_futility_max_depth == depth);
	}
	CHECK(uci_rejection("ReverseFutilityMaxDepth", "0") == Code::OutOfRange);
	CHECK(uci_rejection("ReverseFutilityMaxDepth", std::to_string(MAX_PLY + 1)) == Code::OutOfRange);
}

TEST_CASE("SearchTuning frontier futility reaches depth 2 at most", "[tuning][uci]")
{
	CHECK(uci_rejection("FrontierFutilityMaxDepth", "0") == Code::OutOfRange);
	CHECK(uci_rejection("FrontierFutilityMaxDepth", "3") == Code::OutOfRange);
	SearchTuning tuning;
	tuning.frontier_futility_max_depth = 3;
	CHECK(SearchTuningSchema::Validate(tuning).has_value());
}

TEST_CASE("SearchTuning UCI ignores names it does not expose", "[tuning][uci]")
{
	CHECK(uci_rejection("reversefutility", "false") == Code::UnknownSetting);
	CHECK(uci_rejection("reverse_futility_enabled", "false") == Code::UnknownSetting);
	CHECK(uci_rejection("MinNodesThreshold", "100") == Code::UnknownSetting);
	CHECK(uci_rejection("Hash", "16") == Code::UnknownSetting);
	CHECK(uci_rejection("", "") == Code::UnknownSetting);
}

TEST_CASE("SearchTuning UCI option lines", "[tuning][uci]")
{
	const std::vector<std::string> expected{
	    "option name DeltaPruningMargin type spin default 200 min 0 max 10000",
	    "option name AspirationInitialDelta type spin default 25 min 1 max 1000",
	    "option name LmrHistoryDivisor type spin default 64 min 0 max 1000000",
	    "option name LmrLogBase type spin default 100 min 0 max 1000",
	    "option name LmrLogDivisor type spin default 150 min 0 max 10000",
	    "option name LmrCapSlack type spin default 1 min 0 max 1",
	    "option name LmrCutNodeExtra type spin default 1 min 0 max 1",
	    "option name LmrPvNodes type check default true",
	    "option name MateDistancePruning type check default true",
	    "option name NullMoveDepthDivisor type spin default 4 min 0 max 256",
	    "option name ProbCut type check default true",
	    "option name ProbCutMargin type spin default 75 min 0 max 1000",
	    "option name ProbCutMinDepth type spin default 5 min 5 max 256",
	    "option name ProbCutTtSkipProvenOnly type check default true",
	    "option name SeePruningMargin type spin default 0 min 0 max 900",
	    "option name SingularExtensions type check default true",
	    "option name SingularMinDepth type spin default 6 min 1 max 256",
	    "option name SingularTtDepthMargin type spin default 3 min 0 max 256",
	    "option name SingularMarginFactor type spin default 1 min 0 max 1000",
	    "option name SingularMultiCut type check default true",
	    "option name ReverseFutility type check default true",
	    "option name ReverseFutilityMaxDepth type spin default 3 min 1 max 256",
	    "option name ReverseFutilityMargin type spin default 75 min 0 max 1000",
	    "option name ReverseFutilityTtRefine type check default true",
	    "option name Razoring type check default true",
	    "option name RazoringMargin type spin default 200 min 0 max 1000",
	    "option name RazoringChecks type check default true",
	    "option name FrontierFutility type check default true",
	    "option name FrontierFutilityMargin type spin default 200 min 0 max 1000",
	    "option name FrontierFutilityMaxDepth type spin default 2 min 1 max 2",
	    "option name CorrectionHistory type check default true",
	    "option name CorrectionHistoryGrain type spin default 4 min 2 max 64",
	    "option name CorrectionHistoryQsearch type check default true",
	    "option name CorrectionHistoryNonPawnWeight type spin default 128 min 0 max 256",
	    "option name CorrectionHistoryContinuationWeight type spin default 128 min 0 max 256",
	    "option name CorrectionHistoryMinorWeight type spin default 128 min 0 max 256",
	    "option name LateMovePruning type check default true",
	    "option name LateMovePruningMinIndex type spin default 8 min 1 max 64",
	    "option name LateMovePruningDepth2StoreUpper type check default true",
	    "option name LateMovePruningDepth3 type check default true",
	    "option name LateMovePruningDepth3MinIndex type spin default 8 min 1 max 64",
	    "option name QuietSeePruning type check default true",
	    "option name QuietSeePruningMinDepth type spin default 1 min 1 max 256",
	    "option name QuietSeePruningMaxDepth type spin default 3 min 1 max 256",
	    "option name QuietSeePruningMargin type spin default 20 min 0 max 1000",
	    "option name CaptureSeePruning type check default true",
	    "option name CaptureSeePruningMaxDepth type spin default 4 min 1 max 256",
	    "option name CaptureSeePruningMargin type spin default 100 min 0 max 1000",
	    "option name HistoryPruningMaxDepth type spin default 2 min 0 max 3",
	    "option name HistoryPruningThreshold type spin default 0 min 0 max 49152",
	    "option name InternalIterativeReduction type check default true",
	    "option name IirMinDepth type spin default 4 min 2 max 256",
	    // No negative half: SearchTuningSchema's read_uci() accepts unsigned decimal digits only,
	    // so an advertised negative minimum would be a value the engine then refuses to apply.
	    "option name Contempt type spin default 0 min 0 max 100",
	    "option name StabilityTimeFloor type spin default 50 min 10 max 100",
	    "option name NnueEval type check default true",
	    "option name NnueScale type spin default 450 min 1 max 4000",
	};
	CHECK(SearchTuningSchema::UciOptionLines() == expected);
}

TEST_CASE("Changing the evaluation or its scale leaves no transposition entry behind", "[tuning][uci][nnue]")
{
	UciHandlerTestFixture fix;
	fix.setoption("setoption name NnueEval value false");
	for (const char* option : {"NnueEval value true", "NnueScale value 500", "NnueEval value false"}) {
		CAPTURE(option);
		fix.store_tt_marker();
		REQUIRE(fix.has_tt_marker());
		fix.setoption(std::string("setoption name ") + option);
		CHECK_FALSE(fix.has_tt_marker());
	}
}
