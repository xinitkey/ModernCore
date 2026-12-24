// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <windows.h>

namespace mc {

// Wine and its wrappers (Sikarugir, CrossOver, Proton) export this from ntdll.
inline bool IsRunningUnderWine()
{
	static const bool s_wine = [] {
		const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
		return ntdll && GetProcAddress(ntdll, "wine_get_version") != nullptr;
	}();
	return s_wine;
}

} // namespace mc
