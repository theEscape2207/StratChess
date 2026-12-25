#include "Common.h"
#include "Utils/ExecutablePath.h"
#include <system_error>
#ifdef _WIN32
#	ifndef WIN32_LEAN_AND_MEAN
#		define WIN32_LEAN_AND_MEAN
#	endif
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <windows.h>
#endif

std::filesystem::path ExecutableDirectory()
{
#ifdef _WIN32
	std::wstring name(32768, L'\0'); // the longest path Windows has
	const DWORD length = GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size()));
	if (length == 0 || length == name.size())
		return {};
	name.resize(length);
	return std::filesystem::path(name).parent_path();
#else
	std::error_code error;
	return std::filesystem::read_symlink("/proc/self/exe", error).parent_path();
#endif
}
