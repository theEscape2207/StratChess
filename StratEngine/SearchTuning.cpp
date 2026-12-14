#include "Common.h"
#include "SearchTuning.h"

SearchTuning::SearchTuning()
{
#define TUNING_FIELD(type, member, default_value, ...) member = default_value;
#include "SearchTuning.def"
#undef TUNING_FIELD
}
