// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "arizona_graphics.h"
#include "arizona_graphics_policy.h"
#include "../core/config.h"
#include "../core/gta_addrs.h"
#include "../core/log.h"
#include "../core/patch.h"

#include <windows.h>

namespace mc::sim {

namespace {

using GetSettingsFn = const ArizonaGfxSettings *(__cdecl *)();
using SetSettingsFn = void(__cdecl *)(const ArizonaGfxSettings *);

// [SimThread] only.
GetSettingsFn    g_get = nullptr;
SetSettingsFn    g_set = nullptr;
volatile uint8_t *g_exposure = nullptr;
bool             g_resolved = false, g_failed = false;
uint32_t         g_tries = 0u;
ULONGLONG        g_nextMs = 0u;
ForcedOffEffect  g_shadows, g_hdr;
ArizonaGfxState  g_state;

bool FindModuleCode(HMODULE mod, const uint8_t *&code, size_t &codeSize, uintptr_t &end)
{
	const auto *base = reinterpret_cast<const uint8_t *>(mod);
	const auto *dos  = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
	if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
	const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS32 *>(base + dos->e_lfanew);
	if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
	end = reinterpret_cast<uintptr_t>(base) + nt->OptionalHeader.SizeOfImage;
	const IMAGE_SECTION_HEADER *sec = IMAGE_FIRST_SECTION(nt);
	for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++sec) {
		if ((sec->Characteristics & IMAGE_SCN_MEM_EXECUTE) == 0u) continue;
		code     = base + sec->VirtualAddress;
		codeSize = sec->Misc.VirtualSize;
		return IsReadableRange(code, codeSize);
	}
	return false;
}

void Resolve()
{
	const HMODULE mod = GetModuleHandleW(L"arizona.asi");
	if (!mod) {
		if (++g_tries >= 60u) g_failed = true; // not Arizona, or its graphics module is missing
		return;
	}
	g_resolved = true;
	g_get = reinterpret_cast<GetSettingsFn>(GetProcAddress(mod, "arizona_settings_get"));
	g_set = reinterpret_cast<SetSettingsFn>(GetProcAddress(mod, "arizona_settings_set"));
	__try {
		const ArizonaGfxSettings *s = (g_get && g_set) ? g_get() : nullptr;
		if (!s || !IsReadableRange(s, sizeof(*s)) || !LooksLikeArizonaSettings(*s)) { g_get = nullptr; g_set = nullptr; }
		const uint8_t *code = nullptr;
		size_t    codeSize = 0u;
		uintptr_t end = 0u;
		if (FindModuleCode(mod, code, codeSize, end)) {
			const uint32_t flag = FindArizonaExposureFlag(code, codeSize);
			if (flag > reinterpret_cast<uintptr_t>(mod) && flag < end &&
			    IsReadableRange(reinterpret_cast<const void *>(static_cast<uintptr_t>(flag)), 1u) &&
			    *reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(flag)) <= 1u)
				g_exposure = reinterpret_cast<volatile uint8_t *>(static_cast<uintptr_t>(flag));
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		g_get = nullptr; g_set = nullptr; g_exposure = nullptr;
	}
	g_state.present = g_set != nullptr || g_exposure != nullptr;
	LogInfo("ArizonaGraphics: settings=%d exposure=%d", g_set ? 1 : 0, g_exposure ? 1 : 0);
}

void Apply()
{
	__try {
		int write = 0;
		if (g_get && g_set) {
			ArizonaGfxSettings s = *g_get();
			if (LooksLikeArizonaSettings(s)) {
				if (g_shadows.Step(!g_cfg.arizonaShadows, s.shadows, write)) {
					LogInfo("ArizonaGraphics: shadows %d -> %d", s.shadows, write);
					s.shadows = write;
					g_set(&s);
				}
				g_state.shadows = s.shadows;
			}
		}
		if (g_exposure) {
			if (g_hdr.Step(!g_cfg.arizonaHdr, *g_exposure, write)) {
				LogInfo("ArizonaGraphics: hdr %d -> %d", static_cast<int>(*g_exposure), write);
				*g_exposure = static_cast<uint8_t>(write);
			}
			g_state.hdr = *g_exposure;
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		g_get = nullptr; g_set = nullptr; g_exposure = nullptr; g_state = {}; g_failed = true;
		LogWarn("ArizonaGraphics: the client's settings are not accessible, leaving them alone");
	}
}

} // namespace

void TickArizonaGraphics()
{
	if (g_failed) return;
	const ULONGLONG now = GetTickCount64();
	if (now < g_nextMs) return;
	g_nextMs = now + 500u;
	// The client loads its other modules before the world exists; its setter calls into them.
	if (*reinterpret_cast<const volatile int *>(gta::kGameState) != 9) return;
	if (!g_resolved) Resolve();
	if (g_state.present) Apply();
}

void RequestArizonaGraphicsUpdate() { g_nextMs = 0u; }

ArizonaGfxState GetArizonaGraphicsState() { return g_state; }

} // namespace mc::sim
