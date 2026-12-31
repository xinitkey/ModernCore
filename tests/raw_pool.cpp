// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "../src/gfx/raw_pool.h"
#include <cstdio>
#include <memory>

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
	return failures != 0;
}
