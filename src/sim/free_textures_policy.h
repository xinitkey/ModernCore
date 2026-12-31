// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
// The game keeps textures it no longer needs and looks through them before it makes a new one. The small ones that are
// not square wait in one list, and every texture that is made asks each of them for its size, two calls and a cold
// cache line apiece. What was once asked is remembered here next to each other.
#include <cstdint>

namespace mc::sim {

// Nothing larger is ever put into the list.
inline constexpr uint32_t kLargestFreeTexture = 256u;

inline uint64_t FreeTextureKey(uint32_t format, uint32_t width, uint32_t height, bool oneLevel) noexcept
{
	return format | static_cast<uint64_t>(width & 0xFFFFu) << 32u | static_cast<uint64_t>(height & 0x7FFFu) << 48u |
	       static_cast<uint64_t>(oneLevel) << 63u;
}

// What was in each place of the list when it was last asked.
struct KnownTextures {
	const void **items    = nullptr;
	uint64_t    *keys     = nullptr;
	int32_t      capacity = 0;
};

// Takes the last texture with this key out of the list as the game does: the last one of all moves into its place.
// `describe` asks a texture for its key. Another texture can have got the address of a remembered one, so the one that
// is taken is always asked again.
template <class Describe>
void *TakeFreeTexture(void **items, int32_t &count, uint64_t want, const KnownTextures &known, Describe describe)
{
	if (count > known.capacity) return nullptr;
	for (int32_t i = count; i-- > 0;) {
		const bool seen = known.items[i] == items[i];
		if (seen && known.keys[i] != want) continue;
		const uint64_t key = describe(items[i]);
		known.items[i]     = items[i];
		known.keys[i]      = key;
		if (key != want) continue;
		void *found = items[i];
		--count;
		if (i != count) {
			items[i]       = items[count];
			known.items[i] = known.items[count];
			known.keys[i]  = known.keys[count];
		}
		return found;
	}
	return nullptr;
}

} // namespace mc::sim
