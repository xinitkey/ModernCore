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
	// Plain textures of the same size and kind. What does not fit into the table is only missing from the list in the log.
	struct Shape {
		uint32_t width = 0u, height = 0u, levels = 0u, format = 0u;
		bool     dynamic = false;
		Kind     kind;
	};
	static constexpr uint32_t kShapes = 64u;

	Kind  textures, targets, plain, large, vertexBuffers, indexBuffers, copies;
	Shape shapes[kShapes];

	void AddPlainShape(uint32_t width, uint32_t height, uint32_t levels, uint32_t format, bool dynamic, uint64_t bytes)
	{
		for (Shape &s : shapes) {
			if (s.kind.count == 0u) s = { width, height, levels, format, dynamic, {} };
			if (s.width != width || s.height != height || s.levels != levels || s.format != format || s.dynamic != dynamic) continue;
			s.kind.Add(bytes);
			return;
		}
	}

	// The one that takes the most memory, taken off the list. False at the end.
	bool TakeLargestShape(Shape &out)
	{
		Shape *largest = nullptr;
		for (Shape &s : shapes)
			if (s.kind.bytes > (largest ? largest->kind.bytes : 0u)) largest = &s;
		if (!largest) return false;
		out                 = *largest;
		largest->kind.bytes = 0u;
		return true;
	}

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
