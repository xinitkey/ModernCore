// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace mc::sim {

// core.asi draws a text (number plates, signs) into its 512x512 target, then moves it to the final texture by hand:
//   if (drawn) { s = RwRasterLock(target, 0, READ); d = RwRasterLock(raster /* edi */, 0, WRITE); copy rows; unlock }
//   return drawn;
// '?' is an address operand. Everything else has to match, so a changed function is left alone.
inline constexpr char kTextCopySignature[] =
	"84 C0 0F 84 B1 00 00 00 6A 02 6A 00 FF 35 ? ? ? ? E8 ? ? ? ? 6A 01 6A 00 57 89 45 C4 E8 ? ? ? ? 8B 4D C4 83 "
	"C4 18 8B D8 85 C9 74 52 85 DB 74 61 8B 15 ? ? ? ? 8B 52 18 3B 57 18 0F 4D 57 18 33 F6 89 55 B8 39 77 10 7E "
	"38 66 0F 1F 44 00 00 A1 ? ? ? ? 52 8B 40 18 0F AF C6 03 C1 50 8B 47 18 0F AF C6 03 C3 50 E8 ? ? ? ? 8B 4D C4 "
	"46 8B 55 B8 83 C4 0C 3B 77 10 7C D4 EB 04 85 DB 74 1D 57 E8 ? ? ? ? 83 C4 04 83 7D C4 00 74 0E FF 35 ? ? ? ? "
	"E8 ? ? ? ? 83 C4 04 8A 45 CB 5F 5E 5B 8B 4D FC 33 CD E8 ? ? ? ? 8B E5 5D C3 32 C0 8B 4D FC 5F 5E 33 CD 5B E8 "
	"? ? ? ? 8B E5 5D C3";

struct TextCopySite {
	size_t readReturn = 0u; // offset just after the call that locks the target for reading
	size_t lockCall   = 0u; // offset of that call
	size_t done       = 0u; // offset of the common exit, reached with the result in al
};

// Offsets of the only match, or readReturn == 0 when there is none or more than one.
inline TextCopySite FindTextCopySite(const uint8_t *code, size_t size)
{
	constexpr size_t kMax = 256u;
	int16_t sig[kMax]{};
	size_t  len = 0u;
	const auto hex = [](char c) { return c <= '9' ? c - '0' : c - 'A' + 10; };
	for (const char *p = kTextCopySignature; *p && len < kMax;) {
		if (*p == ' ') { ++p; continue; }
		if (*p == '?') { sig[len++] = -1; ++p; continue; }
		sig[len++] = static_cast<int16_t>(hex(p[0]) * 16 + hex(p[1]));
		p += 2;
	}
	TextCopySite site;
	if (!code || size < len) return site;
	for (size_t i = 0; i + len <= size; ++i) {
		if (code[i] != 0x84u || code[i + 1] != 0xC0u) continue;
		size_t k = 2u;
		while (k < len && (sig[k] < 0 || code[i + k] == static_cast<uint8_t>(sig[k]))) ++k;
		if (k != len) continue;
		int32_t readRel = 0, writeRel = 0;
		memcpy(&readRel, code + i + 19u, 4);
		memcpy(&writeRel, code + i + 32u, 4);
		if (readRel != writeRel + 13) continue; // both calls have to reach the same function
		if (site.readReturn != 0u) return {};
		site.lockCall   = i + 18u;
		site.readReturn = i + 23u;
		site.done       = i + 8u + 0xB1u;
	}
	return site;
}

} // namespace mc::sim
