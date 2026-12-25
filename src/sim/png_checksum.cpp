// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "png_checksum.h"

#include "../core/fast_crc32.h"
#include "../core/log.h"
#include "../core/patch.h"
#include "../core/sentinel.h"

#include <stdint.h>
#include <string.h>
#include <windows.h>

namespace mc::sim {
namespace {

constexpr uintptr_t kCrc32Addr = 0x007E10A0u;

uint32_t __cdecl HkCrc32(uint32_t crc, const uint8_t *data, uint32_t size) { return FastCrc32(crc, data, size); }

} // namespace

bool InstallPngChecksum()
{
	// mov ecx, [esp+8]; test ecx, ecx; jne +3; xor eax, eax; ret; mov eax, [esp+4]
	static constexpr uint8_t kExpect[15] = { 0x8B, 0x4C, 0x24, 0x08, 0x85, 0xC9, 0x75, 0x03, 0x33, 0xC0, 0xC3, 0x8B, 0x44, 0x24, 0x04 };
	const auto *at = reinterpret_cast<const uint8_t *>(kCrc32Addr);
	if (!IsReadableRange(at, sizeof(kExpect)) || memcmp(at, kExpect, sizeof(kExpect)) != 0) {
		LogInfo("PngChecksum: other code at 0x7E10A0, left alone");
		return false;
	}
	uint8_t       jump[5] = { 0xE9u, 0, 0, 0, 0 };
	const int32_t rel     = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&HkCrc32) - (kCrc32Addr + 5u));
	memcpy(jump + 1, &rel, 4);
	if (!PatchBytes(kCrc32Addr, nullptr, jump, 5)) return false;
	LogInfo("PngChecksum: active");
	return true;
}

} // namespace mc::sim
