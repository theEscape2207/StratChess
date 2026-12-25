#pragma once

#include <filesystem>

// The directory of the running executable, from the operating system rather than argv[0] or the working
// directory; empty if it cannot be determined.
std::filesystem::path ExecutableDirectory();
