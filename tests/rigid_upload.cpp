// Part of the xinitkey/ModernCore fork of ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore).
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "../src/gfx/rigid_upload.h"

#include <algorithm>
#include <cstdio>
#include <random>

namespace {

struct Ref { uint32_t sortOrder; };
struct Batch {
	uint32_t drawBase[3]{};
	uint32_t drawCount[3]{};
	std::vector<Ref> directRefs[2];
};
struct alignas(16) Item {
	uint32_t word[32];
	bool operator==(const Item &) const = default;
};

bool Check(uint32_t mask, bool combine, bool direct, bool partial, std::vector<Item> &scratch, std::mt19937 &rng)
{
	Batch b;
	std::vector<Item> passes[3];
	std::vector<Item> expected;
	const uint32_t base = rng() % 512u;
	uint32_t sizes[3]{};
	uint32_t offsets[3]{};
	unsigned active = 0;
	for (unsigned p = 0; p < 3; ++p) {
		offsets[p] = base + static_cast<uint32_t>(expected.size());
		if (!(mask & (1u << p))) continue;
		++active;
		sizes[p] = 1u + rng() % 100u;
		for (uint32_t i = 0; i < sizes[p]; ++i) {
			Item item{};
			for (auto &word : item.word) word = static_cast<uint32_t>(rng());
			passes[p].push_back(item);
			if (p == 0) b.directRefs[0].push_back({i});
		}
		if (p == 0) {
			auto &refs = b.directRefs[0];
			std::shuffle(refs.begin(), refs.end(), rng);
			if (partial) refs.pop_back();
			if (direct && !partial) {
				for (auto ref : refs) expected.push_back(passes[p][ref.sortOrder]);
				continue;
			}
		}
		expected.insert(expected.end(), passes[p].begin(), passes[p].end());
	}
	const auto before = b.directRefs[0];
	const auto previousSize = scratch.size();
	std::vector<Item> uploaded;
	unsigned calls = 0;
	bool valid = true;
	mc::gfx::UploadRigidPasses(b, passes, scratch, base, combine, direct,
		[&](uint32_t start, const Item *data, uint32_t count) {
			if (!count || start != base + uploaded.size()) valid = false;
			if (!combine || active == 1) {
				unsigned p = 0;
				while (p < 3 && (!sizes[p] || offsets[p] != start)) ++p;
				if (p >= 3 || count != sizes[p]) valid = false;
				else if ((p != 0 || !direct || partial) && data != passes[p].data()) valid = false;
			}
			uploaded.insert(uploaded.end(), data, data + count);
			++calls;
		});
	if (scratch.size() < previousSize) return false;
	if (!valid || uploaded != expected || calls != (combine && active ? 1u : active)) return false;
	for (unsigned p = 0; p < 3; ++p)
		if (b.drawBase[p] != offsets[p] || b.drawCount[p] != sizes[p]) return false;
	for (size_t i = 0; i < before.size(); ++i)
		if (b.directRefs[0][i].sortOrder != (direct && !partial ? i : before[i].sortOrder)) return false;
	return true;
}

} // namespace

int main()
{
	std::mt19937 rng(731);
	std::vector<Item> scratch;
	for (int round = 0; round < 32; ++round)
		for (uint32_t mask = 0; mask < 8; ++mask)
			for (bool combine : {false, true})
				for (bool direct : {false, true})
					for (bool partial : {false, true})
						if (!Check(mask, combine, direct, partial, scratch, rng)) return 1;
	std::puts("Rigid uploads OK");
	return 0;
}
