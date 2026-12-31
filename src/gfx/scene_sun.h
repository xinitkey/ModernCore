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

// [RenderThread] One sun for the whole picture. The game dims it for every object on its own (under a bridge, next to a wall), and
// which objects are in the picture changes with each turn of the camera: the light and the shadows jumped with them. So the
// strength is the one the game worked out for the frame, and a frame in which nothing asked the game keeps the last one.
struct FrameSunSample {
	float power = -1.f, dir[3]{}, ambient[3]{};

	template<class Batch>
	void See(const Batch &env)
	{
		if (!(env.frameSun >= 0.f) || !std::isfinite(env.frameSun) || env.frameSun <= power) return;
		power = env.frameSun;
		std::memcpy(dir, env.sunDir, sizeof(dir));
		std::memcpy(ambient, env.frameAmbient, sizeof(ambient));
	}
};

class FrameSun {
	LightEnvironment last{};
	float eye[3]{};
	uint32_t left = 0u;

public:
	static constexpr uint32_t kKeepTicks = 120u;

	// `tick` = a new frame of the game, not the same one drawn again.
	void Settle(LightEnvironment &env, const FrameSunSample &game, const float camera[3], bool tick)
	{
		if (game.power >= 0.f) {
			const float len2 = game.dir[0]*game.dir[0]+game.dir[1]*game.dir[1]+game.dir[2]*game.dir[2];
			if (game.power > 0.f && len2 > 1.e-6f && std::isfinite(len2)) {
				std::memcpy(env.sunDir, game.dir, sizeof(env.sunDir));
				for (float &c : env.sunColor) c = game.power;
				if (game.ambient[0]+game.ambient[1]+game.ambient[2] > 0.f) std::memcpy(env.ambientColor, game.ambient, sizeof(env.ambientColor));
			}
			if (!tick) return;
			last = env;
			std::memcpy(eye, camera, sizeof(eye));
			left = kKeepTicks;
			return;
		}
		const float dx = camera[0]-eye[0], dy = camera[1]-eye[1], dz = camera[2]-eye[2];
		if (!(dx*dx+dy*dy+dz*dz < 50.f*50.f)) left = 0u;
		if (!left) return;
		if (tick) --left;
		env = last;
	}
};

} // namespace mc::gfx
