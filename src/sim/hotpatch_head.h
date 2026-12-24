// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::sim {

// The two filler bytes of a hot-patchable function as a little-endian word, or 0 when it has none.
//   Windows: mov edi, edi (8B FF); push ebp; mov ebp, esp (8B EC)
//   Wine:    xchg ax, ax  (66 90); push ebp; mov ebp, esp (89 E5)
inline uint16_t HotpatchHead(const uint8_t *fn)
{
	if (fn[2] != 0x55u) return 0u;
	if (fn[0] == 0x8Bu && fn[1] == 0xFFu && fn[3] == 0x8Bu && fn[4] == 0xECu) return 0xFF8Bu;
	if (fn[0] == 0x66u && fn[1] == 0x90u && fn[3] == 0x89u && fn[4] == 0xE5u) return 0x9066u;
	return 0u;
}

} // namespace mc::sim
