// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>
#include <string.h>

namespace mc::sim {

// An animation block that is thrown out and asked for again a moment later costs a file read and a parse on the game
// thread every time. A block that came back three times in a row is left loaded while model memory is plentiful.
class AnimKeeper {
public:
	static constexpr uint32_t kMaxBlocks    = 1024u;
	static constexpr uint32_t kReturnMs     = 10000u;
	static constexpr uint32_t kForgetMs     = 120000u;
	static constexpr uint8_t  kReturnsToKeep = 3u;

	void OnLoaded(uint32_t block, uint32_t nowMs)
	{
		if (block >= kMaxBlocks) return;
		Block &b = m_blocks[block];
		if (!b.removed) return;
		b.removed = false;
		if (nowMs - b.removedMs > kReturnMs) b.returns = 0u;
		else if (b.returns < kReturnsToKeep) ++b.returns;
	}

	// The game wants to remove a loaded block. True = leave it loaded.
	bool OnRemove(uint32_t block, uint32_t nowMs, uint32_t usedBytes, uint32_t limitBytes)
	{
		if (block >= kMaxBlocks) return false;
		Block &b = m_blocks[block];
		if (b.returns != 0u && nowMs - b.removedMs > kForgetMs) b.returns = 0u;
		b.removedMs = nowMs;
		if (b.returns >= kReturnsToKeep && usedBytes < limitBytes / 2u) return true;
		b.removed = true;
		return false;
	}

private:
	struct Block {
		uint32_t removedMs = 0u;
		uint8_t  returns   = 0u;
		bool     removed   = false;
	};
	Block m_blocks[kMaxBlocks];
};

// One element of the game's model table: 20 bytes, 16-bit list links at the start.
constexpr uint32_t kStreamEntrySize = 20u;

// Takes a model out of the list of unused models. A caller that evicts until memory is free would otherwise meet the
// same kept block for ever. False = the links do not agree with each other, nothing was changed.
inline bool UnlinkStreamEntry(uint8_t *table, uint32_t id)
{
	int16_t link[2];
	uint8_t *const self = table + id * kStreamEntrySize;
	memcpy(link, self, sizeof(link));
	if (link[0] == -1 && link[1] == -1) return true;
	if (link[0] < 0 || link[1] < 0) return false;
	uint8_t *const next = table + static_cast<uint32_t>(link[0]) * kStreamEntrySize;
	uint8_t *const prev = table + static_cast<uint32_t>(link[1]) * kStreamEntrySize;
	int16_t back = 0, forward = 0;
	memcpy(&back, next + 2, 2);
	memcpy(&forward, prev, 2);
	if (back != static_cast<int16_t>(id) || forward != static_cast<int16_t>(id)) return false;
	memcpy(next + 2, &link[1], 2);
	memcpy(prev, &link[0], 2);
	constexpr int16_t kNone[2] = { -1, -1 };
	memcpy(self, kNone, sizeof(kNone));
	return true;
}

// What the running copy of CStreaming::RemoveModel says about the model table. Limit adjusters move the table and the
// id ranges, so they are read from the code.
struct RemoveModelSite {
	uint32_t stateTable = 0u; // load state of model 0; 0 = the code is not the known one
	uint32_t firstAnim  = 0u;
	uint32_t animCount  = 0u;
};

constexpr uint32_t kRemoveModelStateRead = 0x0Cu; // mov al, [edi + state table]

// `code` is the function from its first byte, at least 0x190 bytes. The first five may be another module's jump.
inline RemoveModelSite ReadRemoveModelSite(const uint8_t *code)
{
	constexpr uint8_t kIndex[]  = { 0x57, 0x8D, 0x3C, 0xB6, 0xC1, 0xE7, 0x02, 0x8A, 0x87 }; // edi = id * 20
	constexpr uint8_t kLinks[]  = { 0x0F, 0xBF, 0x87 };                                     // 16-bit list links
	RemoveModelSite site;
	uint32_t table = 0u, links = 0u, first = 0u, end = 0u;
	memcpy(&table, code + 0x0E, 4);
	memcpy(&links, code + 0x185, 4);
	memcpy(&first, code + 0xD8, 4);
	memcpy(&end,   code + 0xF3, 4);
	if (memcmp(code + 5, kIndex, sizeof(kIndex)) != 0 || code[0x12] != 0x84u || code[0x13] != 0xC0u) return site;
	if (memcmp(code + 0x182, kLinks, sizeof(kLinks)) != 0 || links + 0x10u != table) return site;
	if (code[0xD6] != 0x81u || code[0xD7] != 0xFEu || code[0xF1] != 0x81u || code[0xF2] != 0xFEu) return site;
	if (end <= first || end - first > AnimKeeper::kMaxBlocks || end > 0x7FFFu) return site;
	site.stateTable = table;
	site.firstAnim  = first;
	site.animCount  = end - first;
	return site;
}

} // namespace mc::sim
