// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>
#include <string.h>

namespace mc::sim {

// SA-MP creates an object by asking for its model and telling the game to load everything that is waiting. The model it
// needs is one, but the renderer may have a hundred models of the city in the same queue, and the frame waits for them all.
// The game itself can load only what is marked urgent, so the models somebody really asked for are marked and the rest
// stays in the queue for the usual loading in the background.

inline constexpr uint32_t kQueueEntrySize  = 20u;
inline constexpr uint8_t  kAskedFor        = 0x0Eu; // needed by the game, needed by a script, keep in memory; the renderer passes 0
inline constexpr uint8_t  kUrgent          = 0x10u;
inline constexpr uint8_t  kStateLoaded     = 1u;
inline constexpr uint32_t kMaxAskedFor     = 256u;
inline constexpr uint32_t kMaxQueueEntries = 0x8000u;

// Where the running game keeps the queue. Limit adjusters move it, so the addresses are read from the code.
struct QueueLayout {
	uint32_t table      = 0u; // entry of model 0; 0 = the code is not the known one
	uint32_t poolVar    = 0u; // holds the same address
	uint32_t startVar   = 0u; // holds the address of the entry in front of the first one
	uint32_t endVar     = 0u; // and behind the last one
	uint32_t urgentVar  = 0u; // how many are marked urgent
	uint32_t infos      = 0u; // pointers to the descriptions of the models, 0 = not known, the next two as well
	uint32_t firstTxd   = 0u; // number of the first texture dictionary
	uint32_t requestTxd = 0u; // offset in RequestModel its call of RequestTxdModel leads to
};

inline constexpr uint32_t kLoadAllWalk    = 0x31u; // offsets in LoadAllRequestedModels
inline constexpr uint32_t kLoadAllUrgent  = 0xCFu;
inline constexpr uint32_t kLoadAllSize    = 0x152u;
inline constexpr uint32_t kRequestTable   = 0x55u; // offset in RequestModel
inline constexpr uint32_t kRequestDff     = 0x11Bu;
inline constexpr uint32_t kRequestSize    = 0x140u;

inline QueueLayout ReadQueueLayout(const uint8_t *loadAll, const uint8_t *request)
{
	QueueLayout layout;
	const uint8_t *const w = loadAll + kLoadAllWalk, *const u = loadAll + kLoadAllUrgent, *const r = request + kRequestTable, *const d = request + kRequestDff;
	constexpr uint8_t kNext[]  = { 0x66, 0x8B, 0x40, 0x02, 0x66, 0x3D, 0xFF, 0xFF, 0x75, 0x04, 0x33, 0xC0, 0xEB, 0x0F, 0x8B, 0x15 };
	constexpr uint8_t kIndex[] = { 0x0F, 0xBF, 0xC0, 0x8D, 0x0C, 0x80, 0x8D, 0x04, 0x8A, 0x3B, 0x05 }; // table + index * 20
	constexpr uint8_t kArg[]   = { 0x8A, 0x44, 0x24, 0x10, 0x84, 0xC0, 0x74, 0x09, 0xA1 };             // only the urgent ones?
	constexpr uint8_t kMark[]  = { 0x0A, 0xD3, 0x88, 0x56, 0x06 };                                      // flags |= asked flags
	if (w[0] != 0xA1u || memcmp(w + 5, kNext, sizeof(kNext)) != 0 || memcmp(w + 25, kIndex, sizeof(kIndex)) != 0) return layout;
	if (memcmp(u, kArg, sizeof(kArg)) != 0) return layout;
	if (r[0] != 0x8Du || r[1] != 0xB7u || memcmp(r + 6, kMark, sizeof(kMark)) != 0) return layout;
	constexpr uint8_t kTxd[] = { 0x0F, 0xBF, 0x4D, 0x0A, 0x53, 0x51, 0xE8 }; // RequestTxdModel(info->txd, flags)
	if (d[0] == 0x81u && d[1] == 0xFDu && d[8] == 0x8Bu && d[9] == 0x2Cu && d[10] == 0xADu && memcmp(d + 15, kTxd, sizeof(kTxd)) == 0) {
		memcpy(&layout.firstTxd, d + 2, 4);
		memcpy(&layout.infos, d + 11, 4);
		memcpy(&layout.requestTxd, d + 22, 4);
		layout.requestTxd += kRequestDff + 26u;
	}
	memcpy(&layout.startVar, w + 1, 4);
	memcpy(&layout.poolVar, w + 21, 4);
	memcpy(&layout.endVar, w + 36, 4);
	memcpy(&layout.urgentVar, u + 9, 4);
	memcpy(&layout.table, r + 2, 4);
	return layout;
}

struct UrgentPick {
	uint32_t asked  = 0u; // now urgent
	uint32_t others = 0u; // left for the background
	bool     valid  = false;
};

// Marks what somebody asked for. `start` and `end` are the numbers of the entries around the queue. When the queue looks
// wrong or holds more than fits, nothing is changed.
inline UrgentPick MarkAskedFor(uint8_t *table, uint32_t start, uint32_t end, int32_t &urgent, uint16_t (&ids)[kMaxAskedFor])
{
	UrgentPick pick;
	const auto next = [&](uint32_t at) {
		int16_t link = -1;
		memcpy(&link, table + at * kQueueEntrySize + 2u, 2);
		return static_cast<int32_t>(link);
	};
	if (start >= kMaxQueueEntries || end >= kMaxQueueEntries) return pick;
	uint32_t steps = 0u;
	for (int32_t at = next(start); at != static_cast<int32_t>(end); at = next(static_cast<uint32_t>(at))) {
		if (at < 0 || ++steps > kMaxQueueEntries) return pick;
		if (!(table[static_cast<uint32_t>(at) * kQueueEntrySize + 6u] & (kAskedFor | kUrgent))) {
			++pick.others;
		} else {
			if (pick.asked == kMaxAskedFor) return pick;
			ids[pick.asked++] = static_cast<uint16_t>(at);
		}
	}
	pick.valid = true;
	if (pick.others == 0u) return pick;
	for (uint32_t i = 0u; i < pick.asked; ++i) {
		uint8_t &flags = table[ids[i] * kQueueEntrySize + 6u];
		if (flags & kUrgent) continue;
		flags |= kUrgent;
		++urgent;
	}
	return pick;
}

inline uint32_t CountNotLoaded(const uint8_t *table, const uint16_t *ids, uint32_t count)
{
	uint32_t missing = 0u;
	for (uint32_t i = 0u; i < count; ++i) missing += table[ids[i] * kQueueEntrySize + 16u] != kStateLoaded;
	return missing;
}

} // namespace mc::sim
