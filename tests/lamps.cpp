// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Which lamps get halos and shadows, and that nothing pops when the camera walks down a street.
#include "gfx/lamps.h"
#include <cstdio>
#include <memory>

using namespace mc::gfx;

namespace {
int g_fails = 0;
void Check(bool ok, const char *what) { if (!ok) { ++g_fails; std::printf("[FAIL] %s\n", what); } }

void Put(WorldLightFrame &f, float x, float y, float z, float reach, float spot = 0.0f)
{
	WorldLight &l = f.grid.lights[f.count++];
	l = {};
	l.posInvR2[0] = x; l.posInvR2[1] = y; l.posInvR2[2] = z; l.posInvR2[3] = 1.0f / (reach * reach);
	l.rgbSpot[0] = 1.0f; l.rgbSpot[1] = 0.8f; l.rgbSpot[2] = 0.5f; l.rgbSpot[3] = spot;
}
// Lamps on both sides of a street, in an order that changes with the camera, as in the game.
void Street(WorldLightFrame &f, float y, bool backwards)
{
	f.Reset();
	for (int k = 0; k < 40; ++k) {
		const int i = backwards ? 39 - k : k;
		const float ly = 12.0f * static_cast<float>(i) - 100.0f;
		if (std::fabs(ly - y) < 60.0f) Put(f, (i & 1) ? 6.0f : -6.0f, ly, 7.0f, 18.0f);
	}
}
} // namespace

int main()
{
	const auto lights = std::make_unique<WorldLightFrame>();
	WorldLightFrame &f = *lights;
	const float ahead[3] = { 0.0f, 1.0f, 0.0f };

	HaloSet halos;
	float eye[3] = { 0.0f, 0.0f, 2.2f };
	PickHalos(f, eye, halos);
	Check(halos.rgb[0][3] == 0.0f, "no lamps, no halos");
	Put(f, 1, 1, 1, 3.0f);
	Put(f, 1, 1, 1, 18.0f, 0.5f);
	Put(f, 0, 60, 7, 18.0f);
	PickHalos(f, eye, halos);
	Check(halos.rgb[0][3] == 0.0f, "a spark, a headlight and a far lamp have none");

	// Walk 200 metres: the brightness of a place in the air and the level of a shadow only change little by little.
	LampSlots slots;
	float lastSum = -1.0f, lastLevel[kShadowLamps]{}, lastAt[kShadowLamps][3]{};
	uint32_t most = 0;
	for (int step = 0; step < 4000; ++step) {
		eye[1] = 0.05f * static_cast<float>(step);
		Street(f, eye[1], (step / 7) & 1);
		PickHalos(f, eye, halos);
		float sum = 0.0f;
		for (uint32_t k = 0; k < kHaloLamps; ++k) {
			sum += halos.rgb[k][0];
			for (uint32_t j = 0; j < k; ++j) Check(halos.rgb[k][3] == 0.0f || LampDistance(halos.at[k], halos.at[j]) > 1.0f, "a lamp has one halo");
		}
		Check(lastSum < 0.0f || std::fabs(sum - lastSum) < 0.12f, "halos do not pop");
		lastSum = sum;
		slots.Tick(f, eye, ahead);
		uint32_t used = 0;
		for (uint32_t k = 0; k < kShadowLamps; ++k) {
			LampSlots::Slot &s = slots.slot[k];
			if (s.Used()) {
				++used;
				Check(s.index < f.count && LampDistance(f.grid.lights[s.index].posInvR2, s.at) < 0.05f, "a place points at its own lamp");
			}
			const bool same = LampDistance(s.at, lastAt[k]) < 0.05f;
			Check(same ? std::fabs(s.level - lastLevel[k]) < 0.08f : (lastLevel[k] < 0.08f && s.level == 0.0f), "shadows come and go softly");
			if (s.dirty && s.Used()) { Check(s.level == 0.0f || s.drawn, "an empty map is never shown"); if (step % 3 == 0) { s.dirty = false; s.drawn = true; } }
			lastLevel[k] = s.level;
			std::memcpy(lastAt[k], s.at, sizeof(s.at));
		}
		most = used > most ? used : most;
	}
	Check(most == kShadowLamps, "all places are in use on a street");
	Check(slots.Any() && slots.Shown(), "lamps are shown");
	f.Reset();
	slots.Tick(f, eye, ahead);
	Check(!slots.Any(), "lamps that went out leave at once");

	// The nearest lamp is among them, and one with two bulbs takes one place.
	Put(f, 0, eye[1] + 5, 7, 18.0f); Put(f, 0.5f, eye[1] + 5, 7, 18.0f); Put(f, 0, eye[1] + 30, 7, 18.0f);
	slots.Tick(f, eye, ahead);
	uint32_t used = 0;
	for (const auto &s : slots.slot) used += s.Used() ? 1u : 0u;
	Check(used == 2u, "two bulbs in one head are one lamp");

	// A place on the ground lands where the shader looks for it.
	const float p[4] = { 4.0f, -3.0f, -7.0f, 1.0f };
	float m[4][4], c[4]{};
	LampMatrix(m);
	for (int j = 0; j < 4; ++j) for (int i = 0; i < 4; ++i) c[j] += p[i] * m[i][j];
	Check(std::fabs(c[3] - 7.0f) < 1e-3f, "w is the distance below the lamp");
	Check(std::fabs(c[0] / c[3] - 4.0f * kLampWide / 7.0f) < 1e-4f && std::fabs(c[1] / c[3] + 3.0f * kLampWide / 7.0f) < 1e-4f, "x and y");
	Check(std::fabs(c[2] / c[3] - (kLampDepthA + kLampDepthB / 7.0f)) < 1e-4f, "depth");
	Check(std::fabs(kLampDepthA + kLampDepthB / kLampNear) < 1e-5f && std::fabs(kLampDepthA + kLampDepthB / kLampFar - 1.0f) < 1e-5f, "near and far");
	std::printf("lamps: %d failure(s)\n", g_fails);
	return g_fails ? 1 : 0;
}
