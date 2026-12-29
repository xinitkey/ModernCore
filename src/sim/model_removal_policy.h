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

// The client has the game drop every model that is not in use each time the player has moved 50 metres. In a car that is
// every second or two, and most of it is read from the disk again right away. The game drops the oldest models by itself
// when its memory for models runs out, so the cleaning is only worth it when a good part of that memory is taken.
constexpr bool IsCleaningWorthIt(uint32_t usedBytes, uint32_t limitBytes) { return usedBytes >= limitBytes / 2u; }

// The game's cleaning takes all unused models at once, a few hundred of them, those loaded a moment ago as well. In a city
// that was a tick of 12 to 20 ms every quarter of a minute, and most of it was read again. So the oldest go first, a few per
// tick, until a good part of the memory is free. Close to the limit the game's own cleaning still runs.
enum class Cleaning { skipped, inParts, whole };

constexpr Cleaning ChooseCleaning(uint32_t usedBytes, uint32_t limitBytes, bool partsPossible)
{
	if (!IsCleaningWorthIt(usedBytes, limitBytes)) return Cleaning::skipped;
	return partsPossible && usedBytes < limitBytes / 4u * 3u ? Cleaning::inParts : Cleaning::whole;
}

constexpr bool IsCleaningEnough(uint32_t usedBytes, uint32_t limitBytes) { return usedBytes < limitBytes / 8u * 3u; }

constexpr uint32_t kFirstCleanedModel = 1000u; // where the game's cleaning starts too: no people, cars and weapons
constexpr uint32_t kCleanedPerTick    = 8u;
constexpr uint32_t kScannedPerTick    = 4096u;
constexpr uint32_t kMaxLoadedEntries  = 0x8000u;

// Where the running game keeps the list of loaded models it may drop, newest first. Read from CStreaming::RemoveLeastUsedModel.
struct LoadedLayout {
	uint32_t table    = 0u; // entry of model 0; 0 = the code is not the known one
	uint32_t poolVar  = 0u; // holds the same address
	uint32_t startVar = 0u; // holds the address of the entry in front of the newest
	uint32_t endVar   = 0u; // and behind the oldest
	uint32_t infos    = 0u; // pointers to the descriptions of the models
	uint32_t firstTxd = 0u;
};

constexpr uint32_t kLeastUsedSize = 0x9Cu; // so much of the function is looked at

inline LoadedLayout ReadLoadedLayout(const uint8_t *code)
{
	constexpr uint8_t kPrev[]  = { 0x66, 0x8B, 0x40, 0x02, 0x66, 0x3D, 0xFF, 0xFF, 0x53, 0x56, 0x57, 0x75, 0x04, 0x33, 0xFF, 0xEB, 0x0F, 0x8B, 0x15 };
	constexpr uint8_t kEntry[] = { 0x0F, 0xBF, 0xC0, 0x8D, 0x0C, 0x80, 0x8D, 0x3C, 0x8A, 0x3B, 0x3D }; // table + number * 20
	constexpr uint8_t kBack[]  = { 0x8B, 0xCF, 0x81, 0xE9 };                                             // entry - table
	constexpr uint8_t kInfo[]  = { 0x7D, 0x17, 0x8B, 0x04, 0xB5 };
	constexpr uint8_t kUsers[] = { 0x66, 0x83, 0x78, 0x08, 0x00, 0x0F, 0x84 }; // used by nobody?
	LoadedLayout layout;
	if (code[0] != 0xA1u || memcmp(code + 5, kPrev, sizeof(kPrev)) != 0 || memcmp(code + 28, kEntry, sizeof(kEntry)) != 0) return layout;
	if (memcmp(code + 0x40, kBack, sizeof(kBack)) != 0 || code[0x85] != 0x81u || code[0x86] != 0xFEu) return layout;
	if (memcmp(code + 0x8B, kInfo, sizeof(kInfo)) != 0 || memcmp(code + 0x94, kUsers, sizeof(kUsers)) != 0) return layout;
	memcpy(&layout.endVar, code + 1, 4);
	memcpy(&layout.poolVar, code + 24, 4);
	memcpy(&layout.startVar, code + 39, 4);
	memcpy(&layout.firstTxd, code + 0x87, 4);
	memcpy(&layout.infos, code + 0x90, 4);
	memcpy(&layout.table, code + 0x44, 4);
	return layout;
}

// The test of the game's cleaning: loaded, and nothing in the world uses it.
inline bool IsModelUnused(const uint8_t *table, const uint8_t *const *infos, uint32_t id)
{
	if (table[id * kStreamEntrySize + 0x10u] != 1u || !infos[id]) return false;
	uint16_t users = 1u;
	memcpy(&users, infos[id] + 8, 2);
	return users == 0u;
}

// What was unused when the client asked for the cleaning. The parts take several ticks, and a model that is loaded again in the
// meantime is wanted by somebody, so it is forgotten as soon as it goes and never taken twice.
struct UnusedModels {
	uint32_t now[kMaxLoadedEntries / 32u]{}, before[kMaxLoadedEntries / 32u]{};

	void Take(const uint8_t *table, const uint8_t *const *infos, uint32_t firstTxd)
	{
		memcpy(before, now, sizeof(before));
		memset(now, 0, sizeof(now));
		for (uint32_t id = kFirstCleanedModel; id < firstTxd && id < kMaxLoadedEntries; ++id)
			if (IsModelUnused(table, infos, id)) now[id / 32u] |= 1u << (id % 32u);
	}
	void Forget(uint32_t id)
	{
		if (id >= kMaxLoadedEntries) return;
		now[id / 32u] &= ~(1u << (id % 32u));
		before[id / 32u] &= ~(1u << (id % 32u));
	}
	bool Has(uint32_t id) const { return id < kMaxLoadedEntries && (now[id / 32u] >> (id % 32u) & 1u) != 0u; }
	bool HadBefore(uint32_t id) const { return Has(id) && (before[id / 32u] >> (id % 32u) & 1u) != 0u; }
};

struct UnusedPick {
	uint32_t count = 0u;
	bool     valid = false; // the list was whole as far as it was read
};

// The oldest unused models of the list. `start` and `end` are the numbers of the entries around it.
inline UnusedPick PickOldestUnused(const uint8_t *table, const uint8_t *const *infos, const UnusedModels &unused, uint32_t start,
                                   uint32_t end, uint16_t (&ids)[kCleanedPerTick])
{
	UnusedPick pick;
	const auto previous = [&](uint32_t at) {
		int16_t link = -1;
		memcpy(&link, table + at * kStreamEntrySize + 2u, 2);
		return static_cast<int32_t>(link);
	};
	if (start >= kMaxLoadedEntries || end >= kMaxLoadedEntries) return pick;
	uint32_t steps = 0u;
	for (int32_t at = previous(end); at != static_cast<int32_t>(start) && pick.count < kCleanedPerTick; at = previous(static_cast<uint32_t>(at))) {
		if (at < 0 || ++steps > kMaxLoadedEntries) return UnusedPick{};
		const uint32_t id = static_cast<uint32_t>(at);
		if (unused.Has(id) && IsModelUnused(table, infos, id)) ids[pick.count++] = static_cast<uint16_t>(id);
	}
	pick.valid = true;
	return pick;
}

// What a script asked to keep is not in the list, so it is found by its number. It may have been loaded just now for something
// that is about to be made, so it only goes when it was unused at the last cleaning as well.
inline uint32_t PickKeptUnused(const uint8_t *table, const uint8_t *const *infos, const UnusedModels &unused, uint32_t firstTxd,
                               uint32_t &at, uint16_t (&ids)[kCleanedPerTick])
{
	uint32_t count = 0u;
	for (uint32_t steps = 0u; steps < kScannedPerTick && count < kCleanedPerTick && at < firstTxd; ++steps, ++at)
		if (unused.HadBefore(at) && IsModelUnused(table, infos, at)) ids[count++] = static_cast<uint16_t>(at);
	return count;
}

// Target of a five-byte jump at `va`, 0 when there is none.
inline uint32_t ReadJump(const uint8_t *code, uint32_t va)
{
	if (code[0] != 0xE9u) return 0u;
	uint32_t rel = 0u;
	memcpy(&rel, code + 1, 4);
	return va + 5u + rel;
}

} // namespace mc::sim
