// Part of the xinitkey/ModernCore fork of ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore).
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace mc::gfx {

struct TransparentKey {
	uint64_t key;
	uint32_t idx;
};

// Sort the compact keys instead of chasing two draw records per comparison.
// Replay and static chunks must use the same back-to-front blend order.
template<class Ref>
void SortTransparentKeys(std::vector<TransparentKey> &keys, const std::vector<Ref> &refs, const float *camera)
{
	static_assert(std::numeric_limits<float>::is_iec559);
	constexpr uint32_t infinity = std::bit_cast<uint32_t>(std::numeric_limits<float>::infinity());
	keys.resize(refs.size());
	for (size_t i = 0; i < refs.size(); ++i) {
		const float dx = refs[i].boundSphere[0] - camera[0];
		const float dy = refs[i].boundSphere[1] - camera[1];
		const float dz = refs[i].boundSphere[2] - camera[2];
		const float d = dx * dx + dy * dy + dz * dz;
		// Non-negative IEEE floats sort like their unsigned bits. Reverse
		// depth (including infinity), keep sortOrder ascending and NaNs last.
		const uint32_t bits = std::bit_cast<uint32_t>(d);
		const uint32_t depth = bits <= infinity ? infinity - bits : UINT32_MAX;
		keys[i] = { (uint64_t(depth) << 32) | refs[i].sortOrder, static_cast<uint32_t>(i) };
	}
	std::sort(keys.begin(), keys.end(), [](const TransparentKey &a, const TransparentKey &b) {
		return a.key < b.key;
	});
}

} // namespace mc::gfx
