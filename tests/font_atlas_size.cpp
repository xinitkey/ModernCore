// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// The picture of a font's letters starts as small as the font allows.
#include "gfx/font_atlas_size.h"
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
	Check(FirstAtlasHeight(6, 14) == 64u, "a chat font takes 256 KB instead of 4 MB");
	Check(FirstAtlasHeight(9, 20) == 128u, "a dialog font");
	Check(FirstAtlasHeight(28, 60) == 1024u, "a large heading");
	Check(FirstAtlasHeight(100, 240) == kAtlasMaxH, "never above the largest");
	Check(FirstAtlasHeight(0, 0) == kAtlasMinH && FirstAtlasHeight(-5, -9) == kAtlasMinH, "a font that tells nothing");
	Check(FirstAtlasHeight(100000, 100000) == kAtlasMaxH, "a font that tells nonsense");
	bool power = true, rising = true;
	uint32_t last = 0u;
	for (int h = 6; h <= 200; ++h) {
		const uint32_t size = FirstAtlasHeight(h / 2, h);
		power  = power && size >= kAtlasMinH && size <= kAtlasMaxH && (size & (size - 1u)) == 0u;
		rising = rising && size >= last;
		last   = size;
	}
	Check(power, "always a power of two within the limits");
	Check(rising, "never smaller for a larger font");
	std::printf("font_atlas_size failures=%d\n", g_failures);
	return g_failures ? 1 : 0;
}
