// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include "../core/patch.h"

#include <stddef.h>
#include <stdint.h>
#include <windows.h>

namespace mc::sim {

// First executable section of a loaded module. `end` is the end of its whole image.
inline bool FindModuleCode(HMODULE mod, const uint8_t *&code, size_t &codeSize, uintptr_t &end)
{
	const auto *base = reinterpret_cast<const uint8_t *>(mod);
	const auto *dos  = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
	if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
	const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS32 *>(base + dos->e_lfanew);
	if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
	end = reinterpret_cast<uintptr_t>(base) + nt->OptionalHeader.SizeOfImage;
	const IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
	for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
		if ((sec->Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0u) continue;
		code     = base + sec->VirtualAddress;
		codeSize = sec->Misc.VirtualSize;
		return IsReadableRange(code, codeSize);
	}
	return false;
}

} // namespace mc::sim
