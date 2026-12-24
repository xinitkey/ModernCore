// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "script_sound_bank.h"

#include "../core/log.h"
#include "../core/patch.h"

namespace mc::sim {

bool InstallExactScriptSoundBank()
{
	const bool done = IsGta10US() && PatchBytes(kScriptBankMath, kScriptBankMathGame, kScriptBankMathExact, sizeof(kScriptBankMathExact));
	LogInfo("SCRIPT_SOUND: the bank of a script sound is %s", done ? "calculated exactly" : "left to the game, its code is different here");
	return done;
}

} // namespace mc::sim
