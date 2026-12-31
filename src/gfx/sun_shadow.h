// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <cstdint>

namespace mc::gfx {

// Where the light finds the shadows of the sun, see SunShadow in light_shader.h.
inline constexpr uint32_t kSunCbSlot      = 1u; // b1
inline constexpr uint32_t kSunMapSlot     = 4u; // t4 near, t5 far, t6 what moves, t7 lamps, t8 what moves under them, t9 the asphalt in the picture
inline constexpr uint32_t kSunSamplerSlot = 1u; // s1 comparison, s2 point

struct SunShadowCb {
	struct Map {
		float right[4];  // xyz: metres to a part of the picture, w = 0.5 / half its width
		float up[4];     // w = metres covered along the light
		float away[4];   // xyz: metres to depth, w = 1 / size of the picture
		float centre[4]; // w = width of a texel in metres
	} map[3];
	float sun[4];  // xyz = the way the light travels, w = how strong the shadows are
	float misc[4]; // x = distance where they end, y = something moves, z = lamps have shadows, w = the light is the moon
	// Street lamps with a map of their own, see lamps.h.
	float    lampAt[4][4];  // w = how much of the shadow is shown
	uint32_t lampIndex[4];  // in the list of the world's lights
	float    lampMoves[4];
	float    lampMap[4];    // kLampWide, kLampDepthA, kLampDepthB, kLampNear
	float    rain[4];       // x = how wet the asphalt is, its depth = y + z / metres
};
static_assert(sizeof(SunShadowCb) == 352, "SunShadowCb must match the shader");

} // namespace mc::gfx
