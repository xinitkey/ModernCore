// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include "particle_grid.h"

#include <stdint.h>

namespace mc::retained {

// [SimThread] Tracks world-space Im3D FX particle quads (tire/exhaust smoke, sparks, fire, blood, splash)
// across consecutive Sim ticks via spatial-hashed prev -> curr matching so particles interpolate smoothly
// at 1000+ FPS on GPU even at SimHz=20..60 without detaching from moving vehicles.
class ParticleMotionTracker {
public:
	static ParticleMotionTracker &Instance();

	// Matches a particle quad center (cx, cy, cz) and squared diagonal size against the previous Sim tick
	// and returns a GpuMotionDelta motionId (0 if static/unmatched and not near a moving emitter).
	uint32_t TrackQuad(uint64_t frameId, float cx, float cy, float cz, float sizeSq);

	void ResetAll();

private:
	static constexpr uint32_t kMaxParticles = 512u;

	void BeginFrameIfNeeded(uint64_t frameId);

	ParticleRec m_buf[2][kMaxParticles]{};
	uint32_t    m_cnt[2] = { 0u, 0u };
	uint32_t    m_curIdx = 0u;
	ParticleGrid m_grid; // of the previous tick
	uint64_t    m_curFrameId = UINT64_MAX;
};

} // namespace mc::retained
