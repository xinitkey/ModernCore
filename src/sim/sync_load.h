// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::sim {

// When SA-MP or one of the client's own modules has the game load the whole queue, only what they asked for is waited for.
// [SimThread]
void InstallSyncLoad();

struct SyncLoadCounts {
	uint32_t calls    = 0u;
	uint32_t others   = 0u; // calls from elsewhere, untouched
	uint32_t trimmed  = 0u; // calls that left something to the background
	uint32_t asked    = 0u; // models waited for in those
	uint32_t left     = 0u; // models left
	uint32_t again    = 0u; // a model was still missing, everything was loaded as before
	double   ms       = 0.0;
	double   flushMs  = 0.0; // of it: finishing what was already being read
	double   maxMs    = 0.0;
	double   readMs   = 0.0; // of it: waiting for the disk, the rest is making models and textures of what was read
	double   tickMs   = 0.0; // the most in one tick, and how many calls that was
	uint32_t tickCalls = 0u;
};
SyncLoadCounts TakeSyncLoadCounts();

} // namespace mc::sim
