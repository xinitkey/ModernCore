// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "sim/rw_free_list_policy.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace mc::sim;

static int failures;
static void Check(bool value, const char *message)
{
	if (!value) { ++failures; std::printf("FAIL %s\n", message); }
}

static uint32_t seed = 801030u;
static uint32_t Next(uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8u) % n; }

// Blocks are numbered, so two lists that do the same can be compared.
struct Heap {
	struct Given { FreeListBlock *block; int number; uint8_t *memory; };
	std::vector<Given> given;
	int  made = 0, back = 0;
	void *Get(uint32_t bytes)
	{
		// A 32-bit heap gives addresses in steps of 8, the pieces want steps of 16.
		const uint32_t off   = Next(2u) * 8u;
		auto          *from  = static_cast<uint8_t *>(std::malloc(bytes + off));
		auto          *block = reinterpret_cast<FreeListBlock *>(from + off);
		given.push_back({ block, made++, from });
		return block;
	}
	void Release(void *block)
	{
		for (size_t i = 0u; i < given.size(); ++i) {
			if (given[i].block != block) continue;
			std::memset(block, 0xDD, 16u); // whoever still walks over it falls
			std::free(given[i].memory);
			given.erase(given.begin() + static_cast<std::ptrdiff_t>(i));
			++back;
			return;
		}
		Check(false, "a block was given back twice");
	}
	// Number of the block and of the piece in it.
	uint64_t Name(const FreeList &list, const void *item, uint32_t bytes) const
	{
		for (const Given &g : given) {
			const auto at = reinterpret_cast<uintptr_t>(item), from = reinterpret_cast<uintptr_t>(g.block);
			if (at < from || at >= from + bytes) continue;
			const uintptr_t first = reinterpret_cast<uintptr_t>(FreeListPiece(list, g.block, 0u));
			if (first % list.alignment != 0u || (at - first) % list.pieceSize != 0u) return ~1ull;
			return (static_cast<uint64_t>(g.number) << 32u) | ((at - first) / list.pieceSize);
		}
		return ~0ull;
	}
};

static FreeList Make(uint32_t size, uint32_t pieces, uint32_t flags, FreeList &self)
{
	self        = { size, pieces, (pieces + 7u) / 8u, 16u, {}, flags, {} };
	self.blocks = { &self.blocks, &self.blocks };
	return self;
}

// 0x801C30 as it is in the game: bit after bit, always from the first block.
static void *OldTake(FreeList &list, Heap &heap)
{
	for (FreeListBlock *block = list.blocks.next; block != &list.blocks; block = block->next) {
		uint32_t left = list.piecesPerBlock;
		for (uint32_t i = 0u; i < list.bitBytes; ++i) {
			uint8_t &byte = FreeListBits(block)[i];
			if (byte == 0xFFu) { left -= 8u; continue; }
			for (uint32_t bit = 0u; bit < 8u && left > 0u; ++bit, --left) {
				if ((byte & (0x80u >> bit)) != 0u) continue;
				byte |= static_cast<uint8_t>(0x80u >> bit);
				return FreeListPiece(list, block, i * 8u + bit);
			}
		}
	}
	return TakeFromFreeList(list, nullptr, [&](uint32_t bytes) { return heap.Get(bytes); }); // full: only the new block is left to make
}

static void Compare(uint32_t size, uint32_t pieces, uint32_t flags, uint32_t upTo)
{
	FreeList       oldList, newList;
	Heap           oldHeap, newHeap;
	FreeListStarts starts, unused;
	Make(size, pieces, flags, oldList);
	Make(size, pieces, flags, newList);
	const uint32_t bytes = size * pieces + 16u + oldList.bitBytes + static_cast<uint32_t>(sizeof(FreeListBlock)) - 1u;
	std::vector<void *> a, b;
	bool     same = true;
	uint32_t want = upTo;
	for (uint32_t step = 0u; step < 60000u && same; ++step) {
		if (step % 5000u == 0u) want = Next(upTo + 1u); // a place fills up, then empties
		if (a.size() < want ? Next(8u) != 0u : Next(8u) == 0u) {
			a.push_back(OldTake(oldList, oldHeap));
			b.push_back(TakeFromFreeList(newList, &starts, [&](uint32_t n) { return newHeap.Get(n); }));
			const uint64_t name = oldHeap.Name(oldList, a.back(), bytes);
			same &= name == newHeap.Name(newList, b.back(), bytes) && name < ~1ull;
		} else if (!a.empty()) {
			const size_t i = Next(static_cast<uint32_t>(a.size()));
			same &= ReturnToFreeList(oldList, a[i], unused, false, [&](void *p) { oldHeap.Release(p); });
			same &= ReturnToFreeList(newList, b[i], starts, true, [&](void *p) { newHeap.Release(p); });
			a[i] = a.back(); a.pop_back();
			b[i] = b.back(); b.pop_back();
		}
	}
	Check(same, "the same piece as the game takes, every time");
	Check(oldHeap.made == newHeap.made && oldHeap.back == newHeap.back, "as many blocks made and given back");
	int inside = 0;
	Check(!ReturnToFreeList(newList, &inside, starts, true, [&](void *p) { newHeap.Release(p); }), "a piece from elsewhere");
	for (const Heap *heap : { &oldHeap, &newHeap })
		for (const Heap::Given &g : heap->given) std::free(g.memory);
}

// Another thread of the game uses no starts. Order and number of blocks may differ then, but no piece is given twice.
static void Mixed()
{
	FreeList       list;
	Heap           heap;
	FreeListStarts starts;
	Make(64u, 20u, kFreeListReturnsBlocks, list);
	std::vector<void *> taken;
	bool good = true;
	for (uint32_t step = 0u; step < 40000u && good; ++step) {
		const bool other = Next(3u) == 0u;
		if (taken.size() < 400u && Next(20000u) > step / 2u) {
			void *item = TakeFromFreeList(list, other ? nullptr : &starts, [&](uint32_t n) { return heap.Get(n); });
			for (void *t : taken) good &= t != item;
			std::memset(item, 0xEE, 64u);
			taken.push_back(item);
		} else if (!taken.empty()) {
			const size_t i = Next(static_cast<uint32_t>(taken.size()));
			good &= ReturnToFreeList(list, taken[i], starts, !other, [&](void *p) { heap.Release(p); });
			taken[i] = taken.back();
			taken.pop_back();
		}
	}
	while (!taken.empty()) {
		good &= ReturnToFreeList(list, taken.back(), starts, true, [&](void *p) { heap.Release(p); });
		taken.pop_back();
	}
	Check(good && heap.given.empty() && list.blocks.next == &list.blocks, "no piece twice, everything given back");
}

static void Speed()
{
	FreeList       list;
	Heap           heap;
	FreeListStarts starts;
	Make(164u, 50u, 0u, list);
	const auto get = [&](uint32_t n) { return heap.Get(n); };
	std::vector<void *> taken;
	for (int i = 0; i < 40000; ++i) taken.push_back(TakeFromFreeList(list, &starts, get));
	// The room is in the oldest block, the last one of the chain.
	const auto time = [&](auto take) {
		for (size_t i = 0u; i < 50u; ++i) ReturnToFreeList(list, taken[i], starts, true, [](void *) {});
		const auto from = std::chrono::steady_clock::now();
		for (int i = 0; i < 50; ++i) take();
		return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - from).count() / 50.0;
	};
	const double before = time([&] { OldTake(list, heap); }), now = time([&] { TakeFromFreeList(list, &starts, get); });
	std::printf("free list: one of 40000 pieces, %.2f us before, %.2f us now\n", before, now);
	for (const Heap::Given &g : heap.given) std::free(g.memory);
}

int main()
{
	Compare(164u, 50u, 0u, 3000u);                      // frames
	Compare(52u, 128u, 0u, 2000u);
	Compare(88u, 17u, kFreeListReturnsBlocks, 600u);    // gives empty blocks back
	Compare(16u, 1u, kFreeListReturnsBlocks, 90u);
	Compare(32u, 64u, kFreeListReturnsBlocks, 200u);

	FreeListStarts starts;
	FreeList       many[300];
	FreeListBlock  block{};
	for (FreeList &list : many) starts.Set(&list, &block);
	int wrong = 0;
	for (FreeList &list : many) {
		starts.Set(&list, &block);
		if (starts.Get(&list) != &block) ++wrong;
		starts.Forget(&list);
		if (starts.Get(&list)) ++wrong;
	}
	Check(wrong == 0, "a list finds only its own start");
	Mixed();
	Speed();
	std::printf("rw free list: %s\n", failures ? "FAIL" : "PASS");
	return failures ? 1 : 0;
}
