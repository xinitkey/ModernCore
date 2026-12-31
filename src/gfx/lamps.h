// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include "world_lights.h"
#include <cmath>
#include <cstdint>
#include <cstring>

// Which of the lamps around the camera get a halo in the air and which ones throw shadows. Plain logic without a GPU.
namespace mc::gfx {

inline constexpr uint32_t kHaloLamps   = 8u;
inline constexpr uint32_t kShadowLamps = 4u;
inline constexpr float    kHaloEnd     = 50.0f; // metres from the camera
inline constexpr float    kLampEnd     = 42.0f;

inline float LampFade(float x) { return !(x > 0.0f) ? 0.0f : (x > 1.0f ? 1.0f : x); }

inline float LampDistance(const float a[3], const float b[3])
{
	const float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
	return std::sqrt(x * x + y * y + z * z);
}

// A street lamp or a sign, not a headlight and not a spark.
inline bool IsLamp(const WorldLight &l, float leastReach)
{
	return l.rgbSpot[3] <= 0.0f && l.posInvR2[3] > 0.0f && l.posInvR2[3] * leastReach * leastReach <= 1.0f &&
	       l.rgbSpot[0] + l.rgbSpot[1] + l.rgbSpot[2] > 0.12f;
}

struct HaloSet {
	float at[kHaloLamps][4]{};  // w = 1 / reach^2
	float rgb[kHaloLamps][4]{}; // already faded, w = 1 for a lamp in use
};

// The nearest ones. The last of them fades before it loses its place to another, so nothing pops.
inline void PickHalos(const WorldLightFrame &lights, const float eye[3], HaloSet &out)
{
	out = {};
	struct Near { float d; uint32_t i; } best[kHaloLamps + 1u];
	uint32_t n = 0;
	for (uint32_t i = 0; i < lights.count && i < kWorldLightCount; ++i) {
		const WorldLight &l = lights.grid.lights[i];
		if (!IsLamp(l, 5.0f)) continue;
		const float d = LampDistance(l.posInvR2, eye);
		if (!(d < kHaloEnd)) continue;
		uint32_t at = n < kHaloLamps + 1u ? n : kHaloLamps;
		if (n == kHaloLamps + 1u && d >= best[at].d) continue;
		while (at > 0u && best[at - 1u].d > d) { best[at] = best[at - 1u]; --at; }
		best[at] = { d, i };
		if (n < kHaloLamps + 1u) ++n;
	}
	const float edge = n > kHaloLamps ? best[kHaloLamps].d : kHaloEnd + 100.0f;
	for (uint32_t k = 0; k < n && k < kHaloLamps; ++k) {
		const WorldLight &l = lights.grid.lights[best[k].i];
		const float fade = LampFade((edge - best[k].d) / 6.0f) * LampFade((kHaloEnd - best[k].d) / 16.0f);
		std::memcpy(out.at[k], l.posInvR2, sizeof(out.at[k]));
		for (int c = 0; c < 3; ++c) out.rgb[k][c] = l.rgbSpot[c] * fade;
		out.rgb[k][3] = 1.0f;
	}
}

// [RenderThread] The lamps with a shadow map of their own. A lamp keeps its place while it matters. A new one is drawn
// first and then its shadows come in softly, an old one lets them go the same way before another lamp takes the place.
class LampSlots {
public:
	struct Slot {
		float    at[3]{};
		float    reach  = 0.0f; // 0 = free
		float    level  = 0.0f; // how much of the shadow is shown
		uint32_t index  = 0xFFFFFFFFu; // in the list of this tick
		bool     wanted = false, dirty = false, drawn = false;
		uint32_t waited = 0, retries = 0;
		bool Used() const { return reach > 0.0f; }
		bool Touches(const float sphere[4], float more = 0.0f) const
		{
			return Used() && LampDistance(at, sphere) < reach + sphere[3] + more && sphere[2] - sphere[3] < at[2] + more;
		}
	};
	Slot slot[kShadowLamps];

	void Clear() { for (Slot &s : slot) s = {}; }
	bool Any() const { for (const Slot &s : slot) if (s.Used()) return true; return false; }
	bool Shown() const { for (const Slot &s : slot) if (s.Used() && s.level > 0.0f && s.index != 0xFFFFFFFFu) return true; return false; }

	void Tick(const WorldLightFrame &lights, const float eye[3], const float forward[3])
	{
		constexpr float kStep = 1.0f / 14.0f;
		const float focus[3] = { eye[0] + 7.0f * forward[0], eye[1] + 7.0f * forward[1], eye[2] };
		struct Pick { float score; uint32_t i; int slot; } best[kShadowLamps];
		uint32_t n = 0;
		for (Slot &s : slot) { s.index = 0xFFFFFFFFu; s.wanted = false; ++s.waited; }
		for (uint32_t i = 0; i < lights.count && i < kWorldLightCount; ++i) {
			const WorldLight &l = lights.grid.lights[i];
			if (!IsLamp(l, 9.0f)) continue;
			const float d = LampDistance(l.posInvR2, eye);
			if (!(d < kLampEnd)) continue;
			int mine = -1;
			for (uint32_t k = 0; k < kShadowLamps; ++k)
				if (slot[k].Used() && slot[k].index == 0xFFFFFFFFu && LampDistance(slot[k].at, l.posInvR2) < 0.05f) { mine = static_cast<int>(k); break; }
			if (mine >= 0) slot[mine].index = i;
			else {
				// Several lights in one head are one lamp for the shadows.
				bool twin = false;
				for (uint32_t k = 0; k < n; ++k) twin = twin || LampDistance(lights.grid.lights[best[k].i].posInvR2, l.posInvR2) < 1.2f;
				if (twin) continue;
			}
			const float score = LampDistance(l.posInvR2, focus) - (mine >= 0 ? 5.0f : 0.0f);
			uint32_t at = n < kShadowLamps ? n : kShadowLamps - 1u;
			if (n == kShadowLamps && score >= best[at].score) continue;
			while (at > 0u && best[at - 1u].score > score) { best[at] = best[at - 1u]; --at; }
			best[at] = { score, i, mine };
			if (n < kShadowLamps) ++n;
		}
		for (uint32_t k = 0; k < n; ++k) if (best[k].slot >= 0) slot[best[k].slot].wanted = true;
		for (Slot &s : slot) {
			if (!s.Used()) continue;
			if (s.index == 0xFFFFFFFFu) { s = {}; continue; } // the lamp went out: there is no light to shade either
			const float most = LampFade((kLampEnd - LampDistance(s.at, eye)) / 9.0f);
			if (!s.wanted) s.level -= kStep;
			else if (s.drawn) s.level = s.level + kStep < most ? s.level + kStep : most;
			if (s.level > most) s.level = most;
			if (!s.wanted && !(s.level > 0.0f)) s = {};
		}
		for (uint32_t k = 0; k < n; ++k) {
			if (best[k].slot >= 0) continue;
			for (Slot &s : slot) {
				if (s.Used()) continue;
				const WorldLight &l = lights.grid.lights[best[k].i];
				std::memcpy(s.at, l.posInvR2, sizeof(s.at));
				const float reach = 1.0f / std::sqrt(l.posInvR2[3]);
				s.reach = reach < 22.0f ? reach : 22.0f;
				s.index = best[k].i;
				s.wanted = s.dirty = true;
				s.waited = 1000u;
				break;
			}
		}
	}
};

// A lamp looks straight down on a square of the ground: x and y stay x and y, so a texel is the same size everywhere on a road.
inline constexpr float kLampWide = 0.38f;  // 1 / tan of half the angle, 69 degrees to each side
inline constexpr float kLampNear = 0.55f;  // the head of the lamp itself is left out
inline constexpr float kLampFar  = 26.0f;
inline constexpr float kLampDepthA = kLampFar / (kLampFar - kLampNear);              // depth = A + B / metres below the lamp
inline constexpr float kLampDepthB = -kLampNear * kLampFar / (kLampFar - kLampNear);

// For a place measured from the lamp, as a row vector like everywhere in the mod.
inline void LampMatrix(float m[4][4])
{
	std::memset(m, 0, 16 * sizeof(float));
	m[0][0] = m[1][1] = kLampWide;
	m[2][2] = -kLampDepthA; m[3][2] = kLampDepthB;
	m[2][3] = -1.0f;
}

} // namespace mc::gfx
