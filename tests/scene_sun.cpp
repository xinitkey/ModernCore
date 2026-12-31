// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "../src/gfx/light_frame.h"
#include "../src/gfx/sun_casters.h"
#include "../src/gfx/scene_sun.h"
#include <cstdio>
#include <limits>

#define CHECK(x) do { if (!(x)) { std::printf("FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

using namespace mc::gfx;

struct Batch {
	float camPos[3], sunDir[3], sunColor[3], ambientColor[3], dnBalance;
};

void Capture(SceneSun &choice, LightEnvironment &out, const Batch &env, bool world)
{
	if (!choice.Select(env, world)) return;
	std::memcpy(out.sunDir, env.sunDir, sizeof(out.sunDir));
	std::memcpy(out.sunColor, env.sunColor, sizeof(out.sunColor));
	std::memcpy(out.ambientColor, env.ambientColor, sizeof(out.ambientColor));
	out.night = env.dnBalance;
}

int main()
{
	const Batch lit{{20.f, 3.f, 2.f}, {.6f, 0.f, -.8f}, {1.f, .88f, .63f}, {.42f, .52f, .63f}, .125f};
	Batch unlit = lit;
	unlit.sunColor[0] = unlit.sunColor[1] = unlit.sunColor[2] = 0.f;
	Batch dim = lit;
	dim.sunColor[0] = dim.sunColor[1] = dim.sunColor[2] = .1f;
	const Batch batches[] = {lit, unlit, dim};
	for (unsigned first=0; first<3; ++first) {
		for (unsigned last=0; last<3; ++last) {
			if (first == last) continue;
			SceneSun choice;
			LightEnvironment env{};
			Capture(choice, env, batches[first], true);
			Capture(choice, env, batches[3u-first-last], true);
			Capture(choice, env, batches[last], true);
			CHECK(env.sunColor[0] == 1.f && env.sunDir[2] == -.8f);
			Batch shadow = batches[first];
			SceneSun::ForShadows(shadow, env);
			CHECK(shadow.sunColor[0] == 1.f && shadow.sunDir[2] == env.sunDir[2]);
			CHECK(SunShadowPower(shadow.sunDir, shadow.sunColor, shadow.dnBalance) == .875f);
		}
	}
	SceneSun choice;
	LightEnvironment env{};
	Capture(choice, env, lit, true);
	Batch bad = lit;
	bad.sunColor[1] = std::numeric_limits<float>::quiet_NaN();
	Capture(choice, env, bad, true);
	CHECK(env.sunColor[1] == lit.sunColor[1]);
	bad = lit;
	bad.sunDir[2] = .8f;
	bad.sunColor[0] = 10.f;
	Capture(choice, env, bad, true);
	CHECK(env.sunDir[2] == -.8f);
	Capture(choice, env, unlit, false);
	CHECK(env.sunColor[0] == 1.f);
	bad.camPos[0] = std::numeric_limits<float>::infinity();
	CHECK(!choice.Select(bad, true));
	Batch interior = unlit;
	interior.camPos[0] += 40.f;
	Capture(choice, env, interior, true);
	CHECK(env.sunColor[0] == 0.f);
	SceneSun night;
	Batch dark = unlit;
	dark.dnBalance = 1.f;
	Capture(night, env, dark, true);
	Capture(night, env, lit, false);
	CHECK(env.night == 1.f && env.sunColor[0] == 0.f);
	Batch shadow = lit;
	SceneSun::ForShadows(shadow, env);
	CHECK(SunShadowPower(shadow.sunDir, shadow.sunColor, shadow.dnBalance) == 0.f);
	std::puts("PASS: matching sun and shadows in all six draw orders, camera cuts, night, invalid lights");
}
