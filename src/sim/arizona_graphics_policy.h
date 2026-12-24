// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace mc::sim {

// arizona_settings_get() / arizona_settings_set() of arizona.asi 5.0.
struct ArizonaGfxSettings {
	uint8_t materials, cars, extra, pad;
	int32_t reflections, shadows, water;
};
static_assert(sizeof(ArizonaGfxSettings) == 16, "arizona_settings_set copies 16 bytes");

inline bool LooksLikeArizonaSettings(const ArizonaGfxSettings &s)
{
	const auto level = [](int32_t v) { return v >= 0 && v <= 16; };
	return s.materials <= 1u && s.cars <= 1u && s.extra <= 1u && level(s.reflections) && level(s.shadows) && level(s.water);
}

// An effect held off by the mod. The client's own value comes back when the mod lets go.
struct ForcedOffEffect {
	bool active = false;
	int  saved  = 0;

	// Returns true when `write` has to be stored in the client.
	bool Step(bool wantOff, int current, int &write)
	{
		if (wantOff) {
			if (current == 0) return false;
			active = true;
			saved  = current;
			write  = 0;
			return true;
		}
		if (!active) return false;
		active = false;
		if (current != 0) return false; // the player changed it in the client meanwhile
		write = saved;
		return true;
	}
};

// Address operand of the exposure on/off flag in arizona.asi, or 0 unless the code matches in exactly one place:
//   sub esp, 8; cmp byte [flag], 0; je far; mov eax, [area]; cmp dword [eax], 0; jne far
// While exposure is on, every outdoor building is drawn with Arizona's own shader, one draw at a time.
inline uint32_t FindArizonaExposureFlag(const uint8_t *code, size_t size)
{
	constexpr size_t kLen = 26;
	uint32_t found = 0u;
	if (!code || size < kLen) return 0u;
	for (size_t i = 0; i + kLen <= size; ++i) {
		const uint8_t *p = code + i;
		if (p[0] != 0x83u || p[1] != 0xECu || p[2] != 0x08u || p[3] != 0x80u || p[4] != 0x3Du || p[9] != 0x00u ||
		    p[10] != 0x0Fu || p[11] != 0x84u || p[16] != 0xA1u || p[21] != 0x83u || p[22] != 0x38u || p[23] != 0x00u ||
		    p[24] != 0x0Fu || p[25] != 0x85u) continue;
		uint32_t flag = 0u;
		memcpy(&flag, p + 5, sizeof(flag));
		if (found != 0u) return 0u;
		found = flag;
	}
	return found;
}

} // namespace mc::sim
