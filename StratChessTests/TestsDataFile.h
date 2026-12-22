// TestsDataFile.h — where the test exe finds the files under Tests/.

#pragma once

#include <filesystem>
#include <string>

#ifdef _WIN32
#	ifndef WIN32_LEAN_AND_MEAN
#		define WIN32_LEAN_AND_MEAN
#	endif
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <windows.h>
#endif

// Tests/<name>, found from the running exe rather than the working directory: the exe always
// sits in its own build tree, while a runner can stand anywhere.
inline std::filesystem::path TestsDataFile(const char* name)
{
#ifdef _WIN32
	std::wstring exe(32768, L'\0');
	exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
	const std::filesystem::path exePath(exe);
#else
	const std::filesystem::path exePath = std::filesystem::read_symlink("/proc/self/exe");
#endif
	return exePath.parent_path() / STRAT_TESTS_DATA_DIR / name;
}
