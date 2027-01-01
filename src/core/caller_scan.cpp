// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "caller_scan.h"
#include "patch.h"
#include "../sim/code_copy.h"

#include <initializer_list>
#include <intrin.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

namespace mc {

namespace {

bool IsPrecededByX86Call(uintptr_t cand, uintptr_t regionBase)
{
	if (cand < regionBase + 7u) return false;
	const auto *p = reinterpret_cast<const uint8_t *>(cand);
	if (p[-5] == 0xE8u) {
		int32_t rel = 0;
		memcpy(&rel, p - 4, sizeof(rel));
		const uintptr_t tgt = cand + static_cast<uintptr_t>(rel);
		if (tgt >= 0x10000u && tgt < 0x7FFF0000u) return true;
	}
	if (p[-2] == 0xFFu && ((p[-1] & 0xF8u) == 0xD0u || ((p[-1] & 0xF8u) == 0x10u && (p[-1] & 7u) != 4u && (p[-1] & 7u) != 5u)))
		return true;
	if (p[-3] == 0xFFu && (p[-2] == 0x14u || ((p[-2] & 0xF8u) == 0x50u && (p[-2] & 7u) != 4u)))
		return true;
	if (p[-4] == 0xFFu && p[-3] == 0x54u) return true;
	if (p[-6] == 0xFFu && (p[-5] == 0x15u || ((p[-5] & 0xF8u) == 0x90u && (p[-5] & 7u) != 4u)))
		return true;
	return (p[-7] == 0xFFu && p[-6] == 0x94u);
}

const char *ModuleName(HMODULE module, char (&path)[MAX_PATH])
{
	path[0] = '\0';
	GetModuleFileNameA(module, path, MAX_PATH);
	const char *base = strrchr(path, '\\');
	return base ? base + 1 : path;
}

bool IsSystemModule(const char *name)
{
	for (const char *system : { "ntdll.dll", "kernel32.dll", "kernelbase.dll", "user32.dll", "win32u.dll", "gdi32.dll", "gdi32full.dll", "ucrtbase.dll" })
		if (_stricmp(name, system) == 0) return true;
	return false;
}

HMODULE ModuleOf(uintptr_t address)
{
	HMODULE module = nullptr;
	GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(address), &module);
	return module;
}

// The pages last asked about, most addresses in a row are from the same ones.
struct CodeRegion {
	uintptr_t base = 0u, end = 0u;
	bool      code = false;

	bool Holds(uintptr_t address) // and it may be read and run
	{
		if (address >= base && address < end) return code;
		MEMORY_BASIC_INFORMATION mbi{};
		if (!VirtualQuery(reinterpret_cast<LPCVOID>(address), &mbi, sizeof(mbi))) return false;
		base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
		end  = base + mbi.RegionSize;
		const DWORD may = mbi.Protect; // with PAGE_GUARD it equals none of these
		code = may == PAGE_EXECUTE_READ || may == PAGE_EXECUTE_READWRITE || may == PAGE_EXECUTE_WRITECOPY;
		return code;
	}
};

void NameReturnAddresses(char *out, size_t cap, const uintptr_t *words, size_t count, int maxNames, HMODULE leftOut)
{
	if (!out || cap == 0) return;
	out[0] = '\0';
	CodeRegion region;
	size_t     pos   = 0;
	int        found = 0;
	for (size_t i = 0; i < count && found < maxNames; ++i) {
		const uintptr_t cand = sim::OriginalCodeAddress(words[i]);
		if (cand < 0x10000u) continue;
		const HMODULE hm = ModuleOf(cand);
		if (!hm || hm == leftOut) continue;
		if (!region.Holds(cand) || !IsPrecededByX86Call(cand, region.base)) continue;
		char        path[MAX_PATH];
		const char *base = ModuleName(hm, path);
		if (IsSystemModule(base)) continue;
		const int n = _snprintf_s(out + pos, cap - pos, _TRUNCATE, "%s%s+0x%X", found ? " <- " : "", base, static_cast<unsigned>(cand - reinterpret_cast<uintptr_t>(hm)));
		if (n < 0) return; // full
		pos += static_cast<size_t>(n);
		++found;
	}
	if (found == 0) _snprintf_s(out, cap, _TRUNCATE, "unknown");
}

} // namespace

void FormatExternalCaller(char *out, size_t cap, const void *stackFrom)
{
	const auto     *sp        = static_cast<const uintptr_t *>(stackFrom ? stackFrom : _AddressOfReturnAddress());
	const uintptr_t stackBase = __readfsdword(0x04u), from = reinterpret_cast<uintptr_t>(sp);
	const size_t    left      = stackBase > from ? (stackBase - from) / sizeof(uintptr_t) : 0u;
	NameReturnAddresses(out, cap, sp, left < 160u ? left : 160u, 4, ModuleOf(reinterpret_cast<uintptr_t>(&FormatExternalCaller)));
}

void FormatReturnAddresses(char *out, size_t cap, const uintptr_t *words, size_t count, int maxNames)
{
	NameReturnAddresses(out, cap, words, count, maxNames, nullptr);
}

void FormatReturnAddressesIn(char *out, size_t cap, const uintptr_t *words, size_t count, int maxNames, const wchar_t *module)
{
	if (!out || cap == 0) return;
	out[0] = '\0';
	uintptr_t from = 0u, to = 0u;
	if (!GetModuleImageRange(GetModuleHandleW(module), from, to)) return;
	CodeRegion region;
	size_t     pos  = 0;
	uintptr_t  last = 0u;
	for (size_t i = 0; i < count && maxNames > 0; ++i) {
		if (words[i] < from || words[i] >= to || words[i] == last) continue;
		if (!region.Holds(words[i]) || !IsPrecededByX86Call(words[i], region.base)) continue;
		last        = words[i];
		const int n = _snprintf_s(out + pos, cap - pos, _TRUNCATE, "%s%X", pos ? " " : "", static_cast<unsigned>(last - from));
		if (n < 0) return; // full
		pos += static_cast<size_t>(n);
		--maxNames;
	}
}

void FormatCodeAddress(char *out, size_t cap, uintptr_t address)
{
	const HMODULE module = ModuleOf(address);
	char          path[MAX_PATH];
	if (module) _snprintf_s(out, cap, _TRUNCATE, "%s+0x%X", ModuleName(module, path), static_cast<unsigned>(address - reinterpret_cast<uintptr_t>(module)));
	else _snprintf_s(out, cap, _TRUNCATE, "0x%08X", static_cast<unsigned>(address));
}

} // namespace mc
