// Part of the xinitkey/ModernCore fork of ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore).
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "../src/gfx/transparent_order.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
#include <random>
#include <span>

namespace {

struct Ref {
	float boundSphere[4];
	uint32_t sortOrder;
};

using mc::gfx::TransparentKey;
using mc::gfx::SortTransparentKeys;

bool CheckOrder(const std::vector<Ref> &refs, const float *camera, std::vector<TransparentKey> &order)
{
	// Reference the old comparison directly, including the secondary key.
	auto distance = [&](uint32_t i) {
		const float dx = refs[i].boundSphere[0] - camera[0];
		const float dy = refs[i].boundSphere[1] - camera[1];
		const float dz = refs[i].boundSphere[2] - camera[2];
		return dx * dx + dy * dy + dz * dz;
	};
	std::vector<uint32_t> expected(refs.size());
	std::iota(expected.begin(), expected.end(), 0u);
	std::sort(expected.begin(), expected.end(), [&](uint32_t a, uint32_t b) {
		const float da = distance(a), db = distance(b);
		if (da != db) return da > db;
		return refs[a].sortOrder < refs[b].sortOrder;
	});

	const auto capacity = order.capacity();
	SortTransparentKeys(order, refs, camera);
	if (order.size() != refs.size() || order.capacity() != capacity) return false;
	std::vector<bool> seen(refs.size());
	for (size_t i = 0; i < expected.size(); ++i) {
		const auto idx = order[i].idx;
		if (idx >= refs.size() || seen[idx]) return false;
		seen[idx] = true;
		// Equal keys may be permuted by std::sort.
		if (distance(idx) != distance(expected[i]) || refs[idx].sortOrder != refs[expected[i]].sortOrder)
			return false;
	}
	return true;
}

} // namespace

int main()
{
	std::vector<TransparentKey> order;
	order.reserve(4096);
	std::mt19937 rng(1234);
	std::uniform_int_distribution<int> coord(-256, 256);
	auto position = [&]() { return static_cast<float>(coord(rng)) * 0.125f; };
	for (uint32_t n : {0u, 1u, 2u, 32u, 33u, 4096u, 1024u, 65u, 7u, 0u}) {
		std::vector<Ref> refs(n);
		for (uint32_t i = 0; i < n; ++i)
			refs[i] = {{position(), position(), position(), position()}, i};
		for (int frame = 0; frame < 32; ++frame) {
			const float camera[] = {position(), position(), position()};
			if (!CheckOrder(refs, camera, order)) return 1;
		}
		const float origin[3]{};
		for (uint32_t i = 0; i < n; ++i)
			refs[i] = {{i % 2 ? -3.f : 3.f, 4.f, 0.f, position()}, n - i};
		if (!CheckOrder(refs, origin, order)) return 2;
		for (auto &ref : refs) ref.sortOrder %= 7;
		if (!CheckOrder(refs, origin, order)) return 3;
	}

	const float origin[3]{};
	const float nan = std::numeric_limits<float>::quiet_NaN();
	const std::vector<Ref> invalid{{{nan, 0, 0, 1}, 0}, {{0, 0, 0, 1}, 1}, {{2, 0, 0, 1}, 2}};
	SortTransparentKeys(order, invalid, origin);
	if (order.size() != 3 || order[0].idx != 2 || order[1].idx != 1 || order[2].idx != 0) return 4;
	const float huge = (std::numeric_limits<float>::max)();
	const std::vector<Ref> extreme{
		{{huge, 0, 0, 1}, UINT32_MAX}, {{-huge, 0, 0, 1}, 0},
		{{1, 0, 0, 1}, UINT32_MAX}, {{1, 0, 0, 1}, 0}, {{-0.f, 0, 0, 1}, 0},
		{{std::nextafter(1.f, 2.f), 0, 0, 1}, UINT32_MAX}
	};
	if (!CheckOrder(extreme, origin, order)) return 5;
	// A capped GPU upload only contains the first two refs. The distant
	// third object must neither displace them nor enter the draw list.
	const std::vector<Ref> capped{{{1, 0, 0, 1}, 0}, {{2, 0, 0, 1}, 1}, {{100, 0, 0, 1}, 2}};
	SortTransparentKeys(order, std::span{capped}.first(2), origin);
	if (order.size() != 2 || order[0].idx != 1 || order[1].idx != 0) return 6;
	std::puts("Transparent ordering OK");
	return 0;
}
