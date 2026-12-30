// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include "../core/sky.h"
#include <math.h>

namespace mc::gfx {

struct SkyCamera {
	float right[3], up[3], forward[3];
	float sx, sy, ox, oy, x, y, width, height;
};
struct SkyPose {
	uint32_t request = 0u;
	uint64_t start = 0u;
	float x = 0.0f, y = 1.0f;
};
struct alignas(16) SkyFrame {
	float ray[4], dx[4], dy[4], heading[4];
};
static_assert(sizeof(SkyFrame) == 64u);

inline bool MakeSkyFrame(SkyFrame &out, SkyPose &pose, const SkyCamera &c, uint32_t request, uint64_t now)
{
	const auto id = request & 255u;
	if (!id || id > static_cast<uint32_t>(sky::kCount) || c.width <= 0 || c.height <= 0 ||
	    fabsf(c.sx) < 1e-5f || fabsf(c.sy) < 1e-5f) return false;
	if (pose.request != request) {
		const float x = c.forward[0], y = c.forward[1];
		const float len = sqrtf(x * x + y * y);
		pose.x = len > 1e-4f ? x / len : 0.0f;
		pose.y = len > 1e-4f ? y / len : 1.0f;
		pose.request = request;
		pose.start = now;
	}
	// Invert perspective at unit depth. Translation never contributes to a sky direction.
	for (int i = 0; i < 3; ++i) {
		out.dx[i] = 2.0f * c.right[i] / (c.width * c.sx);
		out.dy[i] = -2.0f * c.up[i] / (c.height * c.sy);
		out.ray[i] = c.forward[i] - (1.0f + c.ox) * c.right[i] / c.sx + (1.0f - c.oy) * c.up[i] / c.sy
			- c.x * out.dx[i] - c.y * out.dy[i];
	}
	out.ray[3] = static_cast<float>(now - pose.start) * 0.001f;
	out.dx[3] = static_cast<float>(id);
	out.dy[3] = 0.0f;
	out.heading[0] = pose.x;
	out.heading[1] = pose.y;
	out.heading[2] = 0.0f;
	out.heading[3] = 0.0f;
	return true;
}

} // namespace mc::gfx
