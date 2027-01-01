// Part of the xinitkey/ModernCore fork of ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore).
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "../src/gfx/texture_pool_index.h"
#include <cstdio>
#include <memory>

namespace {

struct Key {
	uint32_t w, h, mips, texFmt, srvFmt, bindFlags, miscFlags;
	bool hasMip0;
	bool operator==(const Key &) const = default;
};
struct Entry {
	Key key;
	unsigned id;
	uint64_t retireFrame;
};
constexpr size_t kLimit = 1536u;
using Pool = mc::gfx::TexturePoolIndex<Entry, kLimit>;

#define CHECK(expr) do { if (!(expr)) { std::printf("FAIL %d: %s\n", __LINE__, #expr); return 1; } } while (0)

} // namespace

int main()
{
	const auto pool = std::make_unique<Pool>();
	std::vector<Entry> ref;
	const Key base{512, 256, 3, 11, 12, 8, 0, false};
	CHECK(pool->empty() && pool->Find(base, 0) == 0);
	pool->Add({base, 42, 11});
	pool->Add({base, 43, 4});
	CHECK(pool->Find(base, 3) == pool->size());
	CHECK(pool->Find(base, 4) == 1 && pool->Find(base, 11) == 0);
	CHECK(pool->Oldest() == 1);
	CHECK(pool->Take(0).id == 42 && pool->Find(base, 4) == 0);
	pool->Drain(ref);
	CHECK(ref.size() == 1 && ref[0].id == 43 && pool->empty());
	ref.clear();

	uint32_t rng = 93;
	const auto draw = [&] {
		rng = rng * 1664525u + 1013904223u;
		return rng >> 8;
	};
	const auto key = [&] {
		Key k = base;
		k.w <<= draw() % 3;
		k.h <<= draw() % 3;
		k.mips += draw() % 2;
		k.texFmt += draw() % 2;
		k.srvFmt += draw() % 2;
		k.bindFlags += draw() % 2;
		k.miscFlags += draw() % 2;
		k.hasMip0 = draw() % 2 != 0;
		return k;
	};
	for (unsigned cycle = 0; cycle < 4; ++cycle) {
		// Saturate, exercise collisions, swap the last entry across blocks,
		// then shrink to zero. Equal retirement frames must retain the first index.
		for (unsigned n = 0; n < 15000; ++n) {
			const unsigned op = draw() % 10u;
			if (ref.size() < kLimit && (n < kLimit || op < 5u)) {
				const Entry row{key(), n, (1ull << 32) + draw() % 27u};
				ref.push_back(row);
				pool->Add(row);
			} else if (op < 8u) {
				const Key wanted = key();
				const uint64_t frame = (1ull << 32) + draw() % 32u;
				size_t i = 0;
				while (i < ref.size() && (ref[i].retireFrame > frame || ref[i].key != wanted)) ++i;
				CHECK(pool->Find(wanted, frame) == i);
				if (i != ref.size()) {
					CHECK(pool->Take(i).id == ref[i].id);
					ref[i] = ref.back();
					ref.pop_back();
				}
			} else if (!ref.empty()) {
				const size_t i = draw() % ref.size();
				CHECK(pool->Take(i).id == ref[i].id);
				ref[i] = ref.back();
				ref.pop_back();
			}
			CHECK(pool->size() == ref.size());
		}
		while (!ref.empty()) {
			size_t oldest = 0;
			for (size_t i = 1; i < ref.size(); ++i)
				if (ref[i].retireFrame < ref[oldest].retireFrame) oldest = i;
			CHECK(pool->Oldest() == oldest && pool->Take(oldest).id == ref[oldest].id);
			ref[oldest] = ref.back();
			ref.pop_back();
		}
		CHECK(pool->empty());
	}
	std::puts("PASS: texture reuse, retirement and eviction match the linear pool");
}
