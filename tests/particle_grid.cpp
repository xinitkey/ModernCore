// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma comment(lib, "build/obj/moderncore_test.lib")
#pragma comment(lib, "delayimp.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "kernel32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "d3dcompiler.lib")
#include "retained/particle_motion.cpp"
#include <cstdio>
using namespace mc::retained;

struct Heads {
	inline static ParticleGrid ParticleMotionTracker::*value{};
};
template<auto member> struct GridAccess {
	GridAccess() { Heads::value = member; }
	static GridAccess inst;
};
template<auto member> GridAccess<member> GridAccess<member>::inst;
template struct GridAccess<&ParticleMotionTracker::m_grid>;

int main()
{
	auto &tracker = ParticleMotionTracker::Instance();
	int failures = 0;
	auto check = [&](bool ok, const char *name) {
		if (!ok) { ++failures; printf("FAIL %s\n", name); }
	};
	auto empty = [&] { return (tracker.*Heads::value).Empty(); };
	for (int i = 0; i < 512; ++i)
		tracker.TrackQuad(1, 0.1f, 0, 0, 1);
	for (int i = 0; i < 512; ++i) {
		const auto mid = tracker.TrackQuad(2, 0.2f, 0, 0, 1);
		check(mid != 0, "dense particle missing");
	}
	check(empty(), "matched particles remain in the search chain");
	check(!tracker.TrackQuad(2, 0.25f, 0, 0, 1), "matched twice");
	// Two equidistant particles across the zero boundary. Scan order breaks ties.
	tracker.TrackQuad(4, -0.25f, 0, 0, 1);
	tracker.TrackQuad(4, 0.25f, 0, 0, 1);
	float delta[3]{};
	auto hit = [&](uint64_t frame, float x, float size) {
		const uint32_t id = tracker.TrackQuad(frame, x, 0, 0, size);
		return id && MotionTracker::Instance().GetDeltaNegPos(id, delta);
	};
	check(hit(5, 0, 2) && delta[0] == -0.25f, "tie order or size upper bound");
	check(hit(5, 0, 0.5f) && delta[0] == 0.25f, "size lower bound");
	check(empty(), "both sides of origin exhausted");
	tracker.TrackQuad(7, 1.5f, 0, 0, 1);
	check(!hit(8, 1.9f, 3), "incompatible size");
	check(hit(8, 2.09f, 1), "positive cell boundary");
	check(hit(9, 2.09f + 0.59f + 0.59f, 1), "accelerating particle");
	check(hit(10, 4.45f, 1), "fast particle predicted across cell boundary");
	check(!hit(12, 4.46f, 1), "nonconsecutive frame");
	check(!hit(12, 1.0e30f, 1), "invalid cell index");
	tracker.ResetAll();
	check(!hit(13, 4.50f, 1), "stale grid after reset");
	return failures != 0;
}
