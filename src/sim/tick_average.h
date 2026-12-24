// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::sim {

// Average and worst time of the game logic and of the draw preparation between two log lines. A session that slows
// down shows up here as a growing number, without a recording.
struct TickAverage {
	double   gameSum = 0.0, sceneSum = 0.0;
	float    gameMax = 0.0f, sceneMax = 0.0f;
	uint32_t ticks = 0u;

	// Times are performance counter values in the order of the tick; a tick with another order is skipped.
	void Add(int64_t prevStart, int64_t prevEnd, int64_t sceneBegin, int64_t sceneEnd, int64_t present, double msPerTick, float paceMs)
	{
		if (prevEnd < prevStart || sceneBegin < prevEnd || sceneEnd < sceneBegin || present < sceneEnd) return;
		const float before = static_cast<float>(static_cast<double>(sceneBegin - prevEnd) * msPerTick);
		const float game   = before > paceMs ? before - paceMs : 0.0f;
		const float scene  = static_cast<float>(static_cast<double>(sceneEnd - sceneBegin) * msPerTick);
		gameSum += game;
		sceneSum += scene;
		if (game > gameMax) gameMax = game;
		if (scene > sceneMax) sceneMax = scene;
		++ticks;
	}

	double GameMs() const { return ticks ? gameSum / ticks : 0.0; }
	double SceneMs() const { return ticks ? sceneSum / ticks : 0.0; }
};

// Entries in use of a GTA pool: the top bit of a slot's flag byte marks it as free.
inline int CountPoolUsed(const signed char *flags, int size)
{
	int used = 0;
	for (int i = 0; flags && i < size; ++i)
		if (flags[i] >= 0) ++used;
	return used;
}

struct PoolUsage { int peds = -1, vehicles = -1, buildings = -1, objects = -1; };

// [SimThread] -1 = the pool does not exist yet.
PoolUsage ReadPoolUsage();

} // namespace mc::sim
