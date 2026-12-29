// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// The figures of the graphics memory line: every level counts, and every kind lands where it belongs.
#include "gfx/gfx_memory.h"
#include <cstdint>
#include <cstdio>
using namespace mc::gfx;

static int g_failures = 0;
static void Check(bool ok, const char *what)
{
	if (ok) return;
	++g_failures;
	std::printf("FAIL %s\n", what);
}

int main()
{
	const auto plain = [](uint32_t w, uint32_t h) { return w * h * 4u; };
	Check(TextureBytes(4u, 4u, 1u, plain) == 64u, "one level");
	Check(TextureBytes(4u, 1u, 3u, plain) == 16u + 8u + 4u, "a side never gets smaller than one pixel");
	Check(TextureBytes(8u, 8u, 0u, plain) == 0u, "no levels, no bytes");

	GfxMemory m;
	m.AddTexture(4u << 20u, false, false);
	m.AddTexture(100u, false, true);
	m.AddTexture(6u << 20u, true, false);
	m.AddBuffer(false, 1000u, true);
	m.AddBuffer(true, 500u, false);
	Check(m.textures.count == 2u && m.textures.Mb() == 4u, "textures without the targets");
	Check(m.plain.count == 1u && m.large.count == 1u, "plain and large ones");
	Check(m.targets.count == 1u && m.targets.Mb() == 6u, "targets on their own");
	Check(m.vertexBuffers.bytes == 1000u && m.indexBuffers.bytes == 500u && m.copies.bytes == 1000u, "buffers and their copies");

	for (uint32_t i = 0u; i < 3u; ++i) m.AddPlainShape(512u, 512u, 1u, 21u, false, 1u << 20u);
	m.AddPlainShape(1024u, 1024u, 1u, 21u, false, 4u << 20u);
	m.AddPlainShape(512u, 512u, 1u, 21u, true, 1u << 20u);
	for (uint32_t i = 0u; i < 100u; ++i) m.AddPlainShape(i + 1u, 1u, 1u, 21u, false, 4u);
	GfxMemory::Shape shape;
	Check(m.TakeLargestShape(shape) && shape.width == 1024u && shape.kind.Mb() == 4u, "the largest group first");
	Check(m.TakeLargestShape(shape) && shape.kind.count == 3u && shape.kind.Mb() == 3u && !shape.dynamic, "the same size is one group");
	Check(m.TakeLargestShape(shape) && shape.kind.count == 1u && shape.dynamic, "what is written all the time is another");
	uint32_t left = 0u;
	while (m.TakeLargestShape(shape)) ++left;
	Check(left == GfxMemory::kShapes - 3u, "and the list has an end");
	std::printf("gfx_memory failures=%d\n", g_failures);
	return g_failures ? 1 : 0;
}
