// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::gfx {

// How much the game's own graphics objects take, for the log: on a Mac they share the memory with everything else, and
// what does not fit is compressed, which costs the game thread a wait at the next use.
struct GfxMemory {
	struct Kind {
		uint32_t count = 0u;
		uint64_t bytes = 0u;
		void     Add(uint64_t n) { ++count; bytes += n; }
		uint32_t Mb() const { return static_cast<uint32_t>(bytes >> 20u); }
	};
	Kind textures, targets, plain, large, vertexBuffers, indexBuffers, copies;

	// `packed`: a format of blocks, a quarter or an eighth of plain pixels.
	void AddTexture(uint64_t bytes, bool target, bool packed)
	{
		if (target) { targets.Add(bytes); return; }
		textures.Add(bytes);
		if (!packed) plain.Add(bytes);
		if (bytes >= 1024u * 1024u) large.Add(bytes);
	}
	void AddBuffer(bool index, uint64_t bytes, bool hasCopy)
	{
		(index ? indexBuffers : vertexBuffers).Add(bytes);
		if (hasCopy) copies.Add(bytes);
	}
};

// Every level of a texture. levelBytes(w, h) is the size of one.
template <class LevelBytes>
inline uint64_t TextureBytes(uint32_t w, uint32_t h, uint32_t levels, const LevelBytes &levelBytes)
{
	uint64_t sum = 0u;
	for (uint32_t i = 0u; i < levels && i < 16u; ++i) {
		const uint32_t lw = w >> i, lh = h >> i;
		sum += levelBytes(lw ? lw : 1u, lh ? lh : 1u);
	}
	return sum;
}

} // namespace mc::gfx
