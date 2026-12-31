// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include "light_frame.h"
#include <cmath>
#include <cstring>

namespace mc::gfx {

// RenderWare can dim or disable the directional for a single object. Pick
// the strongest usable world sample for this camera, never a previous frame.
class SceneSun {
	float eye[3]{};
	float score = -1.f;
	bool haveWorld = false;

public:
	template<class Batch>
	bool Select(const Batch &env, bool world)
	{
		const float *p = env.camPos;
		if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2])) return false;
		const float dx = p[0]-eye[0], dy = p[1]-eye[1], dz = p[2]-eye[2];
		if (!(dx*dx+dy*dy+dz*dz < .01f)) {
			score = -1.f;
			haveWorld = false;
		}
		if (haveWorld && !world) return false;
		const float *l = env.sunDir;
		const float *c = env.sunColor;
		const float len2 = l[0]*l[0]+l[1]*l[1]+l[2]*l[2];
		const float energy = c[0]+c[1]+c[2];
		const bool valid = len2>1.e-6f && std::isfinite(len2) && energy>0.f && std::isfinite(energy);
		// A weak sun above the horizon still beats an upward-pointing fill light.
		const float candidate = !valid ? 0.f : l[2]<0.f ? 1.f+energy : .5f;
		if (world == haveWorld && candidate <= score) return false;
		score = candidate;
		haveWorld = world;
		std::memcpy(eye, p, sizeof(eye));
		return true;
	}

	// Only the shadow pass uses the shared sun. Keep each object's own
	// lighting and the shadow caster camera, fog and projection untouched.
	template<class Batch>
	static void ForShadows(Batch &shadow, const LightEnvironment &scene)
	{
		std::memcpy(shadow.sunDir, scene.sunDir, sizeof(scene.sunDir));
		std::memcpy(shadow.sunColor, scene.sunColor, sizeof(scene.sunColor));
		shadow.dnBalance = scene.night;
	}
};

} // namespace mc::gfx
