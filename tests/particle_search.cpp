// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// The search for the particle of the previous tick has to give what comparing with every one of them gives.
#include "../src/retained/particle_grid.h"

#include <stdio.h>
#include <vector>

using namespace mc::retained;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
	if (ok) return;
	if (++g_failures <= 10) printf("  FAILED: %s\n", what);
}

uint32_t g_random = 12345u;
float Random(float from, float to)
{
	g_random = g_random * 1664525u + 1013904223u;
	return from + (to - from) * (static_cast<float>(g_random >> 8u) / 16777216.0f);
}

ParticleGrid::Match Everyone(std::vector<ParticleRec> &recs, const float c[3], float sizeSq, uint64_t &compared)
{
	ParticleGrid::Match match;
	float best = ParticleGrid::kPredictionRadius * ParticleGrid::kPredictionRadius;
	for (size_t i = 0; i < recs.size(); ++i) {
		const ParticleRec &p = recs[i];
		++compared;
		if (!(sizeSq >= p.sizeSq * 0.5f && sizeSq <= p.sizeSq * 2.0f)) continue;
		const float s[3] = { c[0] - p.pos[0], c[1] - p.pos[1], c[2] - p.pos[2] };
		if (s[0] * s[0] + s[1] * s[1] + s[2] * s[2] <= ParticleGrid::kStaticRadius * ParticleGrid::kStaticRadius) match.wasStatic = true;
		const float d[3] = { c[0] - p.predPos[0], c[1] - p.predPos[1], c[2] - p.predPos[2] };
		const float d2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
		if (d2 < best) { best = d2; match.index = static_cast<int32_t>(i); }
	}
	if (match.index >= 0) recs[static_cast<size_t>(match.index)].sizeSq = -1.0f;
	return match;
}

struct Cloud { const char *name; float middle, spread, speed, jitter; uint32_t count; bool sameOrder; };

void Compare(const Cloud &cloud)
{
	uint64_t all = 0u, looked = 0u;
	for (int round = 0; round < 40; ++round) {
		std::vector<ParticleRec> recs(cloud.count), copy;
		for (ParticleRec &p : recs) {
			for (int k = 0; k < 3; ++k) {
				p.pos[k] = (k < 2 ? cloud.middle : 10.0f) + Random(-cloud.spread, cloud.spread);
				p.vel[k] = Random(0.0f, 1.0f) < 0.2f ? 0.0f : Random(-cloud.speed, cloud.speed);
			}
			p.sizeSq = Random(0.05f, 2.0f);
		}
		ParticleGrid grid;
		copy = recs;
		grid.Build(recs.data(), cloud.count);
		for (ParticleRec &p : copy)
			for (int k = 0; k < 3; ++k) p.predPos[k] = p.pos[k] + p.vel[k];
		const std::vector<ParticleRec> before = copy;
		for (uint32_t i = 0u; i < cloud.count; ++i) {
			const uint32_t from = cloud.sameOrder ? i : static_cast<uint32_t>(Random(0.0f, static_cast<float>(cloud.count) - 1.0f));
			if (Random(0.0f, 1.0f) < 0.05f) continue; // one has died
			float c[3];
			const bool fresh = Random(0.0f, 1.0f) < 0.05f;
			for (int k = 0; k < 3; ++k)
				c[k] = fresh ? (k < 2 ? cloud.middle : 10.0f) + Random(-cloud.spread, cloud.spread) : before[from].predPos[k] + Random(-cloud.jitter, cloud.jitter);
			const float sizeSq = before[from].sizeSq * Random(0.95f, 1.1f);
			const auto want = Everyone(copy, c, sizeSq, all);
			const auto got  = grid.Take(c, sizeSq);
			Check(want.index == got.index, cloud.name);
			Check(want.wasStatic == got.wasStatic, "standing still");
		}
		looked += grid.compared;
	}
	printf("  %-28s compared %llu instead of %llu\n", cloud.name, static_cast<unsigned long long>(looked), static_cast<unsigned long long>(all));
	Check(looked * 4u < all, "it is not faster");
}

} // namespace

int main()
{
	Compare({ "dense smoke", 0.0f, 1.0f, 0.1f, 0.02f, 512u, true });
	Compare({ "smoke behind a car", 1500.0f, 4.0f, 0.4f, 0.05f, 512u, true });
	Compare({ "snow in any order", -2800.0f, 10.0f, 0.2f, 0.3f, 512u, false });
	Compare({ "fast sparks", 2900.0f, 6.0f, 3.0f, 0.1f, 400u, true });
	Compare({ "far outside of the map", 19000.0f, 5.0f, 0.2f, 0.05f, 300u, true });

	// Two at the same distance: the one with the smaller coordinate, as ever.
	ParticleRec two[2];
	two[0].pos[0] = 0.25f;
	two[1].pos[0] = -0.25f;
	two[0].sizeSq = two[1].sizeSq = 1.0f;
	ParticleGrid grid;
	grid.Build(two, 2u);
	const float zero[3] = {};
	Check(grid.Take(zero, 1.0f).index == 1 && grid.Take(zero, 1.0f).index == 0, "equal distances");
	Check(grid.Empty() && grid.Take(zero, 1.0f).index == -1, "all are taken");
	grid.Clear();
	Check(grid.Take(zero, 1.0f).index == -1 && !grid.Take(zero, 1.0f).wasStatic, "nothing there");
	printf("Particle search: %s\n", g_failures == 0 ? "PASS" : "FAIL");
	return g_failures != 0;
}
