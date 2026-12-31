// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace mc::sim {

// bass.dll frees a stream only when no other thread has asked for it lately, as that one may still be inside of its call:
//   wait = min(0, lastUseByAnotherThread - now) + (played on a device ? 28 : 0) + 2;  if (wait > 0) Sleep(wait);
// The client stops a sound, frees it at once and stands still for all of the 30 ms. A call of that library takes
// microseconds, and for sounds that are only decoded it is content with 2 ms itself.
inline constexpr uint32_t kSoundFreeWaitMs  = 30u;
inline constexpr uint32_t kSoundFreeEnoughMs = 4u;

constexpr uint32_t ShortSoundFreeWait(uint32_t ms) noexcept
{
	if (ms <= 2u || ms > kSoundFreeWaitMs) return ms; // the short wait of a decoded sound, or something unknown
	constexpr uint32_t less = kSoundFreeWaitMs - kSoundFreeEnoughMs;
	return ms > less ? ms - less : 0u;
}

inline constexpr size_t kNoSoundFreeSleep = ~size_t{ 0u };

// Offset of the call of Sleep in there (FF 15, then the address of the import), if there is exactly one such place.
inline size_t FindSoundFreeSleep(const uint8_t *code, size_t size) noexcept
{
	// mov eax, [esi+20h]; neg eax; sbb eax, eax; and eax, 1Ch; add eax, 2; add ecx, eax; cmp ecx, ebx; jle +7; push ecx; call [...]
	static constexpr uint8_t kSite[22] = { 0x8B, 0x46, 0x20, 0xF7, 0xD8, 0x1B, 0xC0, 0x83, 0xE0, 0x1C, 0x83,
	                                       0xC0, 0x02, 0x03, 0xC8, 0x3B, 0xCB, 0x7E, 0x07, 0x51, 0xFF, 0x15 };
	size_t found = kNoSoundFreeSleep;
	if (!code || size < sizeof(kSite) + 4u) return found;
	const uint8_t *at = code, *const last = code + size - sizeof(kSite) - 4u;
	while (at <= last && (at = static_cast<const uint8_t *>(memchr(at, kSite[0], static_cast<size_t>(last - at) + 1u))) != nullptr) {
		if (memcmp(at, kSite, sizeof(kSite)) == 0) {
			if (found != kNoSoundFreeSleep) return kNoSoundFreeSleep;
			found = static_cast<size_t>(at - code) + sizeof(kSite) - 2u;
		}
		++at;
	}
	return found;
}

} // namespace mc::sim
