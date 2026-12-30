// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <cstdint>

namespace mc::gfx {

// Where the light finds the shadows of the sun, see SunShadow in light_shader.h.
inline constexpr uint32_t kSunCbSlot      = 1u; // b1
inline constexpr uint32_t kSunMapSlot     = 4u; // t4 near, t5 far, t6 what moves
inline constexpr uint32_t kSunSamplerSlot = 1u; // s1 comparison, s2 point

struct SunShadowCb {
	struct Map {
		float right[4];  // xyz: metres to a part of the picture, w = 0.5 / half its width
		float up[4];     // w = metres covered along the light
		float away[4];   // xyz: metres to depth, w = 1 / size of the picture
		float centre[4]; // w = width of a texel in metres
	} map[3];
	float sun[4];  // xyz = the way the light travels, w = how strong the shadows are
	float misc[4]; // x = distance where they end, y = something moves
};
static_assert(sizeof(SunShadowCb) == 224, "SunShadowCb must match the shader");

} // namespace mc::gfx
