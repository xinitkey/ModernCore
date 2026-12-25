// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "stream_copy.h"

#include "../core/log.h"
#include "../core/patch.h"
#include "../core/wide_copy.h"

#include <intrin.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

namespace mc::sim {
namespace {

constexpr uintptr_t kCopyAt    = 0x007ECAB8u;
constexpr uint32_t  kTimedSize = 16u * 1024u; // smaller ones are too many and too short to time

struct Totals {
	uint32_t calls = 0u, bytes = 0u, worstBytes = 0u;
	int64_t  source = 0, target = 0, copy = 0, worst = 0;
};
Totals  g_totals;    // [SimThread]
DWORD   g_thread = 0; // [startup] the one the game runs on

int64_t Now()
{
	LARGE_INTEGER t{};
	QueryPerformanceCounter(&t);
	return t.QuadPart;
}

// Models are read on the game thread; the rare read of another thread is copied without being timed.
void __cdecl StreamCopy(uint8_t *dst, const uint8_t *src, uint32_t size)
{
	if (dst < src + size && src < dst + size) {
		__movsb(dst, src, size); // overlapping blocks have to be copied in the game's own order
		return;
	}
	if (size < kTimedSize || GetCurrentThreadId() != g_thread) {
		WideCopy(dst, src, size);
		return;
	}
	const int64_t start = Now();
	ReadPages(src, size);
	const int64_t read = Now();
	WritePages(dst, size);
	const int64_t written = Now();
	WideCopy(dst, src, size);
	const int64_t end = Now();
	++g_totals.calls;
	g_totals.bytes += size;
	g_totals.source += read - start;
	g_totals.target += written - read;
	g_totals.copy += end - written;
	if (end - start > g_totals.worst) {
		g_totals.worst      = end - start;
		g_totals.worstBytes = size;
	}
}

// In: edi = target, esi = source, eax = bytes. The code after it needs none of the registers a function may change.
__declspec(naked) void HkStreamCopy()
{
	__asm {
		push eax
		push esi
		push edi
		call StreamCopy
		add  esp, 12
		ret
	}
}

} // namespace

bool InstallStreamCopy()
{
	// shr ecx, 2; rep movsd; mov ecx, eax; and ecx, 3; rep movsb
	static constexpr uint8_t kExpect[12] = { 0xC1, 0xE9, 0x02, 0xF3, 0xA5, 0x8B, 0xC8, 0x83, 0xE1, 0x03, 0xF3, 0xA4 };
	uint8_t       code[12] = { 0xE8u, 0, 0, 0, 0, 0x90u, 0x90u, 0x90u, 0x90u, 0x90u, 0x90u, 0x90u };
	const int32_t rel      = static_cast<int32_t>(reinterpret_cast<uintptr_t>(&HkStreamCopy) - (kCopyAt + 5u));
	memcpy(code + 1, &rel, 4);
	g_thread = GetCurrentThreadId();
	if (!PatchBytes(kCopyAt, kExpect, code, sizeof(code))) {
		LogInfo("StreamCopy: other code at 0x%08X, left alone", static_cast<unsigned>(kCopyAt));
		return false;
	}
	LogInfo("StreamCopy: active");
	return true;
}

bool DescribeStreamCopy(char *out, uint32_t size)
{
	const Totals t = g_totals;
	g_totals       = {};
	LARGE_INTEGER f{};
	if (!out || !size || !t.calls || !QueryPerformanceFrequency(&f) || f.QuadPart <= 0) return false;
	const double ms = 1000.0 / static_cast<double>(f.QuadPart);
	if (static_cast<double>(t.source + t.target + t.copy) * ms < 4.0) return false;
	return snprintf(out, size, "%u blocks, %.1f MB, pages of the source %.1fms, of the target %.1fms, copy %.1fms, worst %.1fms for %u KB",
	                t.calls, t.bytes / 1048576.0, static_cast<double>(t.source) * ms, static_cast<double>(t.target) * ms,
	                static_cast<double>(t.copy) * ms, static_cast<double>(t.worst) * ms, t.worstBytes / 1024u) > 0;
}

} // namespace mc::sim
