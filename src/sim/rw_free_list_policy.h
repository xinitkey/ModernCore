// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include <stdint.h>
#include <string.h>

namespace mc::sim {

// RwFreeList of RenderWare: blocks of equal pieces, in front of the pieces one bit for each, the first is the highest.
struct FreeListBlock {
	FreeListBlock *next, *prev;
};
struct FreeList {
	uint32_t      pieceSize, piecesPerBlock, bitBytes, alignment;
	FreeListBlock blocks; // the ends of the chain
	uint32_t      flags;
	FreeListBlock lists;
};
constexpr uint32_t kFreeListReturnsBlocks = 2u;

// For each list a block that has only full ones in front of it, so a search does not pass them all again. Losing an entry only
// costs time. A block that is given back or moved has to be forgotten.
class FreeListStarts {
public:
	FreeListBlock *Get(const FreeList *list) const { const Entry &e = m_entries[Place(list)]; return e.list == list ? e.block : nullptr; }
	void           Set(const FreeList *list, FreeListBlock *block) { m_entries[Place(list)] = { list, block }; }
	void           Forget(const FreeList *list) { if (Entry &e = m_entries[Place(list)]; e.list == list) e = {}; }

private:
	static constexpr uint32_t kEntries = 128u;
	struct Entry { const FreeList *list = nullptr; FreeListBlock *block = nullptr; };
	static uint32_t Place(const FreeList *list)
	{
		const auto at = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(list) >> 2u);
		return (at ^ (at >> 7u) ^ (at >> 14u)) % kEntries;
	}
	Entry m_entries[kEntries];
};

inline uint8_t *FreeListBits(FreeListBlock *block) { return reinterpret_cast<uint8_t *>(block + 1); }

inline uint32_t LowestFreePiece(const uint8_t *bits, uint32_t bytes)
{
	uint32_t i = 0u;
	for (uint32_t four; i + 4u <= bytes; i += 4u) {
		memcpy(&four, bits + i, 4u);
		if (four != 0xFFFFFFFFu) break;
	}
	for (; i < bytes; ++i) {
		if (bits[i] == 0xFFu) continue;
		uint32_t piece = i * 8u;
		for (uint32_t bit = 0x80u; (bits[i] & bit) != 0u; bit >>= 1u) ++piece;
		return piece;
	}
	return ~0u;
}

inline void *FreeListPiece(const FreeList &list, FreeListBlock *block, uint32_t piece)
{
	const uintptr_t mask = ~(static_cast<uintptr_t>(list.alignment) - 1u);
	return reinterpret_cast<void *>(((reinterpret_cast<uintptr_t>(FreeListBits(block)) + list.bitBytes + list.alignment - 1u) & mask) + piece * list.pieceSize);
}

// 0x801C30. `starts` may be null, `get(bytes)` is the game's allocator.
template <class Get>
void *TakeFromFreeList(FreeList &list, FreeListStarts *starts, Get get)
{
	FreeListBlock *const end   = &list.blocks;
	FreeListBlock       *block = starts ? starts->Get(&list) : nullptr;
	for (block = block ? block : end->next; block != end; block = block->next) {
		const uint32_t piece = LowestFreePiece(FreeListBits(block), list.bitBytes);
		if (piece >= list.piecesPerBlock) continue;
		FreeListBits(block)[piece / 8u] |= static_cast<uint8_t>(0x80u >> (piece % 8u));
		if (starts) starts->Set(&list, block);
		return FreeListPiece(list, block, piece);
	}
	block = static_cast<FreeListBlock *>(get(list.pieceSize * list.piecesPerBlock + list.alignment + list.bitBytes + static_cast<uint32_t>(sizeof(FreeListBlock)) - 1u));
	if (!block) return nullptr;
	memset(FreeListBits(block), 0, list.bitBytes);
	block->next     = end->next;
	block->prev     = end;
	end->next->prev = block;
	end->next       = block;
	FreeListBits(block)[0] = 0x80u;
	if (starts) starts->Set(&list, block);
	return FreeListPiece(list, block, 0u);
}

// 0x801D50, false when the piece is not from this list. `release(block)` is the game's way to give memory back.
template <class Release>
bool ReturnToFreeList(FreeList &list, const void *item, FreeListStarts &starts, bool keepStarts, Release release)
{
	FreeListBlock *const end = &list.blocks, *const start = starts.Get(&list);
	const auto           at  = reinterpret_cast<uintptr_t>(item);
	bool                 behind = false;
	for (FreeListBlock *block = end->next; block != end; block = block->next) {
		behind |= block == start;
		const uintptr_t first = reinterpret_cast<uintptr_t>(FreeListBits(block)) + list.bitBytes;
		if (at < first || at > first + list.piecesPerBlock * list.pieceSize) continue;
		uint8_t *const bits  = FreeListBits(block);
		const auto     piece = static_cast<uint32_t>((at - first) / list.pieceSize);
		bits[piece / 8u] &= static_cast<uint8_t>(~(0x80u >> (piece % 8u)));
		if (keepStarts && start && !behind) starts.Set(&list, block);
		if ((list.flags & kFreeListReturnsBlocks) == 0u) return true;
		for (uint32_t i = 0u; i < list.bitBytes; ++i)
			if (bits[i] != 0u) return true;
		starts.Forget(&list);
		block->prev->next = block->next;
		block->next->prev = block->prev;
		release(block);
		return true;
	}
	return false;
}

} // namespace mc::sim
