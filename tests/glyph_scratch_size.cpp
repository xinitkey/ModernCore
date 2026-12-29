// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "gfx/glyph_scratch_size.h"
#include <cstdio>

int main()
{
	bool ok = true;
	// Small requests are padded up to the reusable minimum, never below what was asked for.
	for (int need : { 1, 64, 128, 200 }) {
		const auto s = mc::gfx::GlyphScratchFor(need, need);
		if (!s.fits || s.w < need || s.h < need || s.w < mc::gfx::kGlyphScratchMinW || s.h < mc::gfx::kGlyphScratchMinH) ok = false;
	}
	// Large 3D-label fonts (ID3DXFont heights in the hundreds of pixels) must still get a raster.
	for (int need : { 385, 512, 700, mc::gfx::kGlyphScratchMaxW }) {
		const auto s = mc::gfx::GlyphScratchFor(need, need);
		if (!s.fits || s.w < need || s.h < need) ok = false;
	}
	// Past the hard cap the caller has to reject instead of silently clipping the glyph.
	for (int need : { mc::gfx::kGlyphScratchMaxW + 1, 4096 }) {
		const auto s = mc::gfx::GlyphScratchFor(need, 64);
		if (s.fits || s.w > mc::gfx::kGlyphScratchMaxW) ok = false;
	}
	// Independent axes: a wide-but-short request keeps its own limit per axis.
	const auto wide = mc::gfx::GlyphScratchFor(900, 40);
	if (!wide.fits || wide.w != 900 || wide.h < 40 || wide.h > mc::gfx::kGlyphScratchMaxH) ok = false;
	// Monotonic growth: alternating wide-short and narrow-tall preserves the larger extent on both axes.
	const auto grown = mc::gfx::GlyphScratchGrow(wide.w, wide.h, 40, 700);
	if (!grown.fits || grown.w != 900 || grown.h != 700) ok = false;
	// Invalid/oversized requests are rejected cleanly without modifying growth policy.
	if (mc::gfx::GlyphScratchGrow(900, 700, 0, 64).fits) ok = false;
	if (mc::gfx::GlyphScratchGrow(900, 700, 64, mc::gfx::kGlyphScratchMaxH + 1).fits) ok = false;
	// A sign has a dozen different letters, about 0.6 by 0.75 of the line each. They fit without growing.
	if (mc::gfx::FirstAtlasDim(16) != 256u || mc::gfx::FirstAtlasDim(36) != 256u || mc::gfx::FirstAtlasDim(400) != 1024u) ok = false;
	for (int line = 37; line <= 160; ++line) {
		const int dim = static_cast<int>(mc::gfx::FirstAtlasDim(line)), w = line * 6 / 10 + 2, h = line * 3 / 4 + 2;
		if (dim != 512 || (dim / w) * (dim / h) < 12) ok = false;
	}
	if (!ok) {
		std::fprintf(stderr, "glyph_scratch_size: FAIL\n");
		return 1;
	}
	std::printf("glyph_scratch_size: PASS\n");
	return 0;
}
