// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>
#include <string.h>

namespace mc::sim {

constexpr uint32_t kStreamEntrySize      = 20u;   // one element of the game's model table
constexpr uint32_t kRemoveModelStateRead = 0x0Cu; // mov al, [edi + state table] in CStreaming::RemoveModel

// What the running copy of CStreaming::RemoveModel says. Limit adjusters move the table and the id ranges.
struct RemoveModelSite {
	uint32_t stateTable = 0u; // load state of model 0; 0 = the code is not the known one
	uint32_t firstTxd   = 0u;
};

// `code` is the function from its first byte, at least 0x190 bytes. The first five may be another module's jump.
inline RemoveModelSite ReadRemoveModelSite(const uint8_t *code)
{
	constexpr uint8_t kIndex[] = { 0x57, 0x8D, 0x3C, 0xB6, 0xC1, 0xE7, 0x02, 0x8A, 0x87 }; // edi = id * 20
	RemoveModelSite site;
	if (memcmp(code + 5, kIndex, sizeof(kIndex)) != 0 || code[0x12] != 0x84u || code[0x13] != 0xC0u) return site;
	if (code[0x26] != 0x81u || code[0x27] != 0xFEu) return site; // cmp esi, first texture dictionary
	memcpy(&site.firstTxd, code + 0x28, 4);
	memcpy(&site.stateTable, code + 0x0E, 4);
	return site;
}

} // namespace mc::sim
