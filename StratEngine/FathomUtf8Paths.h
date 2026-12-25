// Force-included into third_party/fathom/tbprobe.c alone, on Windows (CMakeLists.txt).
//
// Fathom opens its files with CreateFile, which without _UNICODE is CreateFileA and knows only the system
// code page, so a path outside it cannot be opened. Replacing the macro here makes Fathom read its path
// as UTF-8 and leaves the vendored files unmodified. A UTF-8 code page manifest would be shorter, but it
// changes every narrow call in the process. Re-check on a Fathom bump: Docs/Dependencies.md.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#	define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#	define NOMINMAX
#endif
#include <windows.h>
#include <string>

inline HANDLE strat_create_file_utf8(const char* name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security,
                                     DWORD disposition, DWORD flags, HANDLE template_file)
{
	// The length counts the terminator, which is converted with the rest.
	const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name, -1, nullptr, 0);
	if (length <= 0)
		return INVALID_HANDLE_VALUE;
	std::wstring wide(static_cast<size_t>(length), L'\0');
	if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name, -1, wide.data(), length) != length)
		return INVALID_HANDLE_VALUE;
	return CreateFileW(wide.c_str(), access, share, security, disposition, flags, template_file);
}

#undef CreateFile
#define CreateFile strat_create_file_utf8
