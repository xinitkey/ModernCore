// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "../src/gfx/raw_pool.h"
#include <cstdio>
#include <memory>
#include <vector>

using mc::gfx::RawPool;

int main()
{
	unsigned failures = 0;
	const auto check = [&](bool ok, const char *label) {
		if (!ok) { ++failures; std::printf("FAIL %s\n", label); }
	};
	const auto at = [](size_t i) { return reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(0x10000u + i * 16u)); };
	constexpr size_t kLimit = mc::gfx::kRawPoolMaxBytes, kStreet = 128u * 1024u;
	const auto pool = std::make_unique<RawPool>();
	check(pool->TakeExact(kStreet) == nullptr && pool->TakeOldest() == nullptr && !pool->TakeSmallestFitting(1u).ptr, "an empty pool has nothing");

	size_t kept = 0u;
	for (size_t i = 0u; i < 500u; ++i)
		if (pool->HasRoom(kStreet, kLimit)) { pool->Add(at(i), kStreet); ++kept; }
	check(kept == 500u && pool->Bytes() == 500u * kStreet, "a street of 500 textures fits");
	check(pool->TakeExact(kStreet + 1u) == nullptr, "only the exact size is handed out");
	check(pool->TakeExact(kStreet) == at(499u) && pool->TakeExact(kStreet) == at(498u), "the last one back is the first one out");
	check(pool->TakeOldest() == at(0u) && pool->TakeOldest() == at(1u), "the oldest is dropped first");
	check(pool->Count() == 496u && pool->Bytes() == 496u * kStreet, "count and size follow");
	while (pool->TakeOldest()) {}
	check(pool->Count() == 0u && pool->Bytes() == 0u, "all of them can be taken");

	for (size_t i = 0u; pool->HasRoom(mc::gfx::kRawPoolMinBytes, kLimit); ++i) pool->Add(at(i), mc::gfx::kRawPoolMinBytes);
	check(pool->Count() == RawPool::kSlots && pool->Bytes() == kLimit, "the smallest buffers fill it to the limit and no more");
	while (pool->TakeOldest()) {}
	check(!pool->HasRoom(kLimit + 1u, kLimit) && pool->HasRoom(kLimit, kLimit) && !pool->HasRoom(1u, 0u), "a buffer over the limit has no room");

	pool->Add(at(1u), 300u);
	pool->Add(at(2u), 200u);
	pool->Add(at(3u), 400u);
	const RawPool::Slot best = pool->TakeSmallestFitting(150u);
	check(best.ptr == at(2u) && best.size == 200u && pool->Bytes() == 700u, "the smallest one that is large enough");
	check(!pool->TakeSmallestFitting(401u).ptr && pool->Count() == 2u, "nothing is large enough");
	check(pool->TakeOldest() == at(1u) && pool->TakeOldest() == at(3u), "the order stays when one is taken out of the middle");
	// Different sizes can share a bucket. Unlink the middle, the oldest, then the newest.
	pool->Add(at(0u), 65536u);
	pool->Add(at(1u), 66523u);
	pool->Add(at(2u), 68120u);
	check(pool->TakeExact(66523u) == at(1u) && !pool->TakeExact(66523u), "collision in the middle");
	check(pool->TakeOldest() == at(0u) && pool->TakeExact(68120u) == at(2u), "collision at either end");

	// Compare arbitrary removals and recycled slots to a plain oldest-first list.
	// Nearby sizes and non-power-of-two lengths must remain distinct.
	std::vector<RawPool::Slot> order;
	size_t bytes = 0u;
	uint32_t rng = 13u;
	const auto draw = [&]() {
		rng = rng * 1664525u + 1013904223u;
		return rng >> 8;
	};
	const auto take = [&](size_t pos) -> uint8_t * {
		if (pos == order.size()) return nullptr;
		const auto slot = order[pos];
		bytes -= slot.size;
		order.erase(order.begin() + static_cast<ptrdiff_t>(pos));
		return slot.ptr;
	};
	size_t serial = 0;
	for (size_t step = 0; step < 30000u && !failures; ++step) {
		const size_t size = mc::gfx::kRawPoolMinBytes + draw() % 1700u;
		const bool fits = bytes + size <= kLimit && order.size() < RawPool::kSlots;
		check(pool->HasRoom(size, kLimit) == fits, "the byte limit survives slot reuse");
		const unsigned op = draw() % 10u;
		if (fits && (order.size() < 1500u || op < 5u)) {
			uint8_t *const ptr = at(++serial);
			pool->Add(ptr, size);
			order.push_back({ptr, size});
			bytes += size;
		} else if (op < 6u) {
			check(pool->TakeOldest() == take(0u), "FIFO after mixed returns");
		} else if (op < 9u) {
			size_t pos = order.size();
			for (size_t i = order.size(); i-- > 0u;)
				if (order[i].size == size) { pos = i; break; }
			check(pool->TakeExact(size) == take(pos), "latest matching size after mixed returns");
		} else {
			size_t pos = order.size();
			for (size_t i = 0; i < order.size(); ++i)
				if (order[i].size >= size && (pos == order.size() || order[i].size < order[pos].size)) pos = i;
			const auto slot = pool->TakeSmallestFitting(size);
			check(slot.size == (pos == order.size() ? 0u : order[pos].size), "best fit capacity");
			check(slot.ptr == take(pos), "oldest among equal best fits");
		}
		check(pool->Count() == order.size() && pool->Bytes() == bytes, "accounting after mixed returns");
	}
	for (const auto &slot : order) check(pool->TakeOldest() == slot.ptr, "drain after slot reuse");
	check(!pool->Count() && !pool->Bytes(), "empty after mixed returns");
	return failures != 0;
}
