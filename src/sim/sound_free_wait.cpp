// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "sound_free_wait.h"
#include "sound_free_wait_policy.h"
#include "../core/log.h"
#include "../core/patch.h"

#include <intrin.h>
#include <stdio.h>
#include <windows.h>

namespace mc::sim {

namespace {

using SleepFn = void(__stdcall *)(DWORD);

// Written once before the import points here.
SleepFn   g_origSleep  = nullptr;
uintptr_t g_freeReturn = 0u;
DWORD     g_thread     = 0u;
// [SimThread] only.
uint32_t  g_waits = 0u, g_sparedMs = 0u, g_tries = 0u;
bool      g_finished = false;
ULONGLONG g_nextMs   = 0u;

void __stdcall HkSleep(DWORD ms)
{
	if (reinterpret_cast<uintptr_t>(_ReturnAddress()) == g_freeReturn && GetCurrentThreadId() == g_thread) {
		const DWORD enough = ShortSoundFreeWait(ms);
		++g_waits;
		g_sparedMs += ms - enough;
		if (enough == 0u) return;
		ms = enough;
	}
	g_origSleep(ms);
}

bool Install(HMODULE mod)
{
	// The library unpacks itself into its first section, which is not marked as code.
	const auto *const base = reinterpret_cast<const uint8_t *>(mod);
	const auto *const nt   = reinterpret_cast<const IMAGE_NT_HEADERS32 *>(base + reinterpret_cast<const IMAGE_DOS_HEADER *>(base)->e_lfanew);
	if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.NumberOfSections == 0u) return false;
	const IMAGE_SECTION_HEADER *const first = IMAGE_FIRST_SECTION(nt);
	const uint8_t *const code = base + first->VirtualAddress;
	const size_t         size = first->Misc.VirtualSize;
	if (!IsReadableRange(code, size)) return false;
	const size_t call = FindSoundFreeSleep(code, size);
	if (call == kNoSoundFreeSleep) return false;
	uint32_t slot = 0u, sleep = 0u;
	memcpy(&slot, code + call + 2u, 4);
	const uint32_t begin = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(base));
	if (slot - begin >= nt->OptionalHeader.SizeOfImage || !SafeReadBytes(reinterpret_cast<const void *>(static_cast<uintptr_t>(slot)), &sleep, 4) ||
	    !IsExecutableCodeAddr(sleep)) return false;
	g_origSleep  = reinterpret_cast<SleepFn>(static_cast<uintptr_t>(sleep));
	g_freeReturn = reinterpret_cast<uintptr_t>(code + call + 6u);
	g_thread     = GetCurrentThreadId();
	const uint32_t hook = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&HkSleep));
	return PatchBytes(slot, &sleep, &hook, 4);
}

} // namespace

void TickSoundFreeWait()
{
	if (g_finished) return;
	const ULONGLONG now = GetTickCount64();
	if (now < g_nextMs) return;
	g_nextMs = now + 500u;
	const HMODULE mod = GetModuleHandleW(L"bass.dll");
	if (!mod) {
		g_finished = ++g_tries >= 60u;
		return;
	}
	g_finished = true;
	bool done = false;
	__try {
		done = Install(mod);
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		done = false;
	}
	LogInfo("SoundFree: %s", done ? "a stopped sound is freed without standing still for 30 ms" : "unknown version of bass.dll, left alone");
}

bool DescribeSoundFreeWait(char *out, uint32_t size)
{
	if (!out || !size || g_waits == 0u) return false;
	const int n = snprintf(out, size, "freed right after another thread used them=%u, spared=%u ms", g_waits, g_sparedMs);
	g_waits = g_sparedMs = 0u;
	return n > 0;
}

} // namespace mc::sim
