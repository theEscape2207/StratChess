#pragma once
#include <cstdint>

// Search tuning shared by the service configuration and the search implementation. Every field,
// its default, domain and bindings are declared in SearchTuning.def; validation and parsing live
// in SearchTuningSchema.h, so this header stays free of JSON.
struct SearchTuning {
	// Defined in SearchTuning.cpp, the only place the defaults are expanded: a changed default then leaves
	// every includer's preprocessed text alone, and ccache serves those objects instead of recompiling.
	SearchTuning();

	// Keep the catalogue grouped by feature; emit numeric members before flags to avoid padding.
#define TUNING_FIELD(type, member, ...) type member;
#define TUNING_FLAG(...)
#include "SearchTuning.def"
#undef TUNING_FIELD
#undef TUNING_FLAG

#define TUNING_FIELD(...)
#define TUNING_FLAG(member, ...) bool member;
#include "SearchTuning.def"
#undef TUNING_FIELD
#undef TUNING_FLAG

	friend bool operator==(const SearchTuning&, const SearchTuning&) = default;
};
