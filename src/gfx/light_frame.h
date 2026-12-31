// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <cmath>
#include <stdint.h>

namespace mc::gfx {

struct LightCamera {
	float right[3], up[3], forward[3], translation[3];
	float p11, p22, p31, p32, p33, p34, p43;
};

struct LightEnvironment {
	float sunDir[3], sunColor[3], ambientColor[3], night;
	float wet; // asphalt in the rain, 0..1
	float gain[3]; // the game multiplies the finished picture by this after the light, 0 = it does not
};

struct alignas(16) LightFrame {
	float right[4], up[4], forward[4], origin[4]; // the fourth of the first three: LightEnvironment::gain
	float proj[4], depth[4], size[4];
	float sun[4], key[4], sky[4], ambient[4];
	float haloAt[8][4], haloRgb[8][4]; // see HaloSet in lamps.h
};
static_assert(sizeof(LightFrame) == 432u);

inline float LightClamp(float x, float limit = 1.0f)
{
	return !(x > 0.0f) || !std::isfinite(x) ? 0.0f : (x > limit ? limit : x);
}

inline bool MakeLightFrame(LightFrame &out, const LightCamera &v, const LightEnvironment &env,
                           uint32_t w, uint32_t h, float scale, uint32_t skyId, float fogEnd)
{
	if (!w || !h || !(scale >= .05f && scale <= 100.f) ||
	    !(std::fabs(v.p34) >= .5f && std::fabs(v.p34) <= 10.f) || !std::isfinite(v.p31) ||
	    !std::isfinite(v.p32) || !std::isfinite(v.p11) || !std::isfinite(v.p22) ||
	    std::fabs(v.p11 * scale) < .1f || std::fabs(v.p22 * scale) < .1f ||
	    std::fabs(v.p11 * scale) >= 1e5f || std::fabs(v.p22 * scale) >= 1e5f ||
	    std::fabs(v.p31 / v.p34) > 10.f || std::fabs(v.p32 / v.p34) > 10.f) return false;
	// Origin reconstruction uses the transposed rotation as its inverse.
	const auto dot3 = [](const float *a, const float *b) {
		return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
	};
	if (!(std::fabs(dot3(v.right, v.right)-1.f) < .03f && std::fabs(dot3(v.up, v.up)-1.f) < .03f &&
	      std::fabs(dot3(v.forward, v.forward)-1.f) < .03f && std::fabs(dot3(v.right, v.up)) < .03f &&
	      std::fabs(dot3(v.up, v.forward)) < .03f && std::fabs(dot3(v.forward, v.right)) < .03f)) return false;
	out = {};
	const float sign = v.p34 > 0.f ? 1.f : -1.f;
	out.depth[0] = -v.p43 / std::fabs(v.p34);
	out.depth[1] = static_cast<float>(static_cast<double>(v.p33) / v.p34 - 1.0);
	if (!(out.depth[0] > 1e-5f && out.depth[0] < 1e7f && out.depth[1] >= -.05f && out.depth[1] < 1e5f)) return false;
	out.depth[2] = std::isfinite(fogEnd) && fogEnd > 5.f ? LightClamp(fogEnd, 280.f) : 180.f;
	out.size[0] = static_cast<float>(w); out.size[1] = static_cast<float>(h);
	out.size[2] = 1.f / out.size[0]; out.size[3] = 1.f / out.size[1];
	out.proj[0] = std::fabs(v.p34) / (scale * v.p11); out.proj[1] = std::fabs(v.p34) / (scale * v.p22);
	out.proj[2] = v.p31 / v.p34; out.proj[3] = v.p32 / v.p34;

	// Match the horizon and sky glow, keeping indirect light low enough to preserve paint and skin tones.
	static constexpr float tints[][3] = {
		{.69f,.81f,1.f}, {.99f,.74f,.53f}, {.69f,.58f,1.f}, {.48f,.64f,.91f}, {1.f,.45f,.23f},
		{1.f,.77f,.49f}, {.38f,.94f,.82f}, {.91f,.49f,.66f}, {1.f,.63f,.79f}, {1.f,.37f,.24f},
		{.32f,.67f,1.f}, {.54f,.73f,.99f}, {1.f,.48f,.21f}, {.98f,.54f,.27f}, {.74f,.86f,1.f},
		{.77f,.55f,.97f}, {.62f,.73f,.72f}, {.39f,.66f,1.f}, {.75f,.88f,1.f}, {.41f,.76f,1.f},
		{.54f,.88f,1.f}, {.89f,.51f,.84f}, {1.f,.72f,.42f}, {1.f,.56f,.39f}, {.63f,.79f,.97f},
		{.58f,.76f,.87f}, {.53f,.87f,.83f}, {1.f,.47f,.32f}, {1.f,.68f,.49f}, {.55f,.63f,1.f},
		{1.f,.58f,.38f}
	};
	if (skyId >= sizeof(tints)/sizeof(tints[0])) skyId = 0;
	float len = 0.f, power = 0.f;
	for (unsigned i=0; i<3; ++i) {
		out.right[i] = v.right[i]; out.up[i] = v.up[i]; out.forward[i] = v.forward[i] * sign;
		out.origin[i] = -(v.right[i]*v.translation[0]+v.up[i]*v.translation[1]+v.forward[i]*v.translation[2]);
		if (!std::isfinite(out.origin[i])) return false;
		out.sun[i] = -env.sunDir[i];
		len += out.sun[i]*out.sun[i];
		out.key[i] = LightClamp(env.sunColor[i], 2.f);
		power += out.key[i];
		out.sky[i] = tints[skyId][i];
		out.ambient[i] = LightClamp(env.ambientColor[i], 1.5f);
	}
	for (unsigned i=0; i<3; ++i) {
		const float gain = env.gain[i] > 1.f ? LightClamp(env.gain[i], 4.f) : 1.f;
		(i == 0 ? out.right : i == 1 ? out.up : out.forward)[3] = gain;
	}
	out.ambient[3] = LightClamp(env.night);
	out.sky[3] = skyId == 0 ? .29f : .69f;
	if (len > 1e-6f && std::isfinite(len) && power > .001f) {
		const float invLen = 1.f / std::sqrt(len);
		for (unsigned i=0; i<3; ++i) out.sun[i] *= invLen;
		out.sun[3] = LightClamp(power * .57f) * (1.f - .94f * out.ambient[3]);
	} else {
		// Indoors or without a valid scene snapshot, never manufacture a directional light.
		out.sun[0] = out.sun[1] = 0.f; out.sun[2] = 1.f;
	}
	return true;
}
} // namespace mc::gfx
