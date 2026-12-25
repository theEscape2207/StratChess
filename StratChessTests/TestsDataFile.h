// TestsDataFile.h — where the test exe finds the files under Tests/.

#pragma once

#include "Utils/ExecutablePath.h"
#include <filesystem>

// Tests/<name>, found from the running exe rather than the working directory: the exe always
// sits in its own build tree, while a runner can stand anywhere.
inline std::filesystem::path TestsDataFile(const char* name)
{
	return ExecutableDirectory() / STRAT_TESTS_DATA_DIR / name;
}
