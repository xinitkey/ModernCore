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

	// One sun for the whole picture, whatever the objects in it say.
	struct GameBatch : Batch { float frameSun, frameAmbient[3]; };
	const auto game = [&](float object, float frame) {
		GameBatch b{};
		static_cast<Batch &>(b) = lit;
		for (float &c : b.sunColor) c = object;
		b.frameSun = frame;
		b.frameAmbient[0] = b.frameAmbient[1] = b.frameAmbient[2] = .3f;
		return b;
	};
	FrameSun sun;
	const float camera[3] = {20.f, 3.f, 2.f};
	const float seen[] = {1.03f, .45f, .33f, 0.f, 1.03f};
	for (float object : seen) {
		SceneSun pick;
		LightEnvironment now{};
		FrameSunSample sample;
		const GameBatch b = game(object, 1.03f);
		Capture(pick, now, b, true);
		now.night = 0.f;
		sample.See(b);
		sun.Settle(now, sample, camera, true);
		CHECK(now.sunColor[0] == 1.03f && now.sunColor[2] == 1.03f && now.sunDir[2] == -.8f && now.ambientColor[1] == .3f);
	}
	// Nothing in the picture asked the game: the sun of a moment ago, but not for ever and not in another place.
	for (uint32_t i = 0; i < FrameSun::kKeepTicks; ++i) {
		LightEnvironment now{};
		sun.Settle(now, FrameSunSample{}, camera, false); // the same frame drawn again costs nothing
		CHECK(now.sunColor[0] == 1.03f);
		now = {};
		sun.Settle(now, FrameSunSample{}, camera, true);
		CHECK(now.sunColor[0] == 1.03f && now.sunDir[2] == -.8f);
	}
	LightEnvironment late{};
	sun.Settle(late, FrameSunSample{}, camera, true);
	CHECK(late.sunColor[0] == 0.f);
	const auto know = [&](float object, float frame) {
		LightEnvironment now{};
		SceneSun pick;
		FrameSunSample sample;
		const GameBatch b = game(object, frame);
		Capture(pick, now, b, true);
		sample.See(b);
		sun.Settle(now, sample, camera, true);
		return now.sunColor[0];
	};
	CHECK(know(.5f, 1.f) == 1.f);
	const float away[3] = {900.f, 3.f, 2.f};
	late = {};
	sun.Settle(late, FrameSunSample{}, away, true);
	CHECK(late.sunColor[0] == 0.f);
	CHECK(know(.5f, 0.f) == .5f);  // rooms and nights: as before, by the objects
	CHECK(know(.5f, -1.f) == .5f); // a client that hides it: by the objects or what was known
	std::puts("PASS: matching sun and shadows in all six draw orders, camera cuts, night, invalid lights");
}
