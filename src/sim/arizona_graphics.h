// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

namespace mc::sim {

struct ArizonaGfxState {
	bool present = false; // arizona.asi with its graphics settings was found
	int  shadows = -1;    // 0 = off, -1 = unknown
	int  hdr     = -1;    // 0 = off, -1 = unknown
};

// Arizona RP ONLY. Either effect makes the client draw every outdoor building with its own shader, past the
// retained path. Holds the ones switched off in ModernCore.ini at 0 and gives the client's value back later.
void TickArizonaGraphics();
// Applies a changed setting on the next tick instead of the next poll.
void RequestArizonaGraphicsUpdate();
ArizonaGfxState GetArizonaGraphicsState();

} // namespace mc::sim
