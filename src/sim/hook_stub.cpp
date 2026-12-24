// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "hook_stub.h"
#include "hook_stub_policy.h"
#include "../core/log.h"
#include "../core/patch.h"
#include "../core/wine_env.h"

#include <algorithm>
#include <atomic>
#include <stdio.h>
#include <vector>
#include <windows.h>

namespace mc::sim {

namespace {

struct Region { uint32_t begin, end; };

enum class Scan : uint8_t { Idle, Running, Done };

constexpr uint32_t kMaxSites = 512u;
constexpr uint32_t kPageMask = ~0xFFFu;
constexpr ULONGLONG kScanAtMs[] = { 0u, 15000u, 60000u }; // the client goes on hooking while it joins the server

std::atomic<Scan> g_scan{ Scan::Idle };
HookSite          g_sites[kMaxSites];
uint32_t          g_siteCount = 0u;
uint32_t          g_scansDone = 0u;
ULONGLONG         g_firstMs   = 0u;
Region            g_own[sizeof(kScanAtMs) / sizeof(kScanAtMs[0])]; // where the copies are
uint32_t          g_ownCount  = 0u;

bool IsOwn(uint32_t address)
{
	for (uint32_t i = 0u; i < g_ownCount; ++i)
		if (address >= g_own[i].begin && address < g_own[i].end) return true;
	return false;
}

// Private memory that can be read, in address order. Not only what is marked executable: the game runs without data
// execution prevention, so hook code works in plain heap memory as well.
std::vector<Region> PrivateMemory()
{
	std::vector<Region> regions;
	MEMORY_BASIC_INFORMATION mbi{};
	for (uintptr_t at = 0x10000u; VirtualQuery(reinterpret_cast<LPCVOID>(at), &mbi, sizeof(mbi)) == sizeof(mbi);) {
		const uintptr_t end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
		if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && !IsOwn(static_cast<uint32_t>(at)))
			regions.push_back({ static_cast<uint32_t>(at), static_cast<uint32_t>(end) });
		if (end <= at) break;
		at = end;
	}
	return regions;
}

uint32_t ScanSections(HMODULE module, const std::vector<Region> &regions, HookSite *out, uint32_t room)
{
	const auto peek = [&](uint32_t address, uint32_t size) -> const uint8_t * {
		auto it = std::upper_bound(regions.begin(), regions.end(), address, [](uint32_t a, const Region &r) { return a < r.begin; });
		if (it == regions.begin()) return nullptr;
		--it;
		return address < it->end && it->end - address >= size ? reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(address)) : nullptr;
	};
	uint32_t count = 0u;
	__try {
		const auto *base = reinterpret_cast<const uint8_t *>(module);
		const auto *nt   = reinterpret_cast<const IMAGE_NT_HEADERS *>(base + reinterpret_cast<const IMAGE_DOS_HEADER *>(base)->e_lfanew);
		const auto *sec  = IMAGE_FIRST_SECTION(nt);
		for (WORD i = 0u; i < nt->FileHeader.NumberOfSections; ++i) {
			if (!(sec[i].Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
			uintptr_t       at  = reinterpret_cast<uintptr_t>(base) + sec[i].VirtualAddress;
			const uintptr_t end = at + sec[i].Misc.VirtualSize;
			for (MEMORY_BASIC_INFORMATION mbi{}; at < end && VirtualQuery(reinterpret_cast<LPCVOID>(at), &mbi, sizeof(mbi)) == sizeof(mbi);) {
				uintptr_t next = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
				if (next <= at) break;
				if (next > end) next = end;
				if (mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
					count += FindHookSites(reinterpret_cast<const uint8_t *>(at), static_cast<uint32_t>(at), static_cast<uint32_t>(next - at), peek,
					                       out + count, room - count);
				at = next;
			}
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) {
	}
	return count;
}

DWORD WINAPI ScanProc(LPVOID)
{
	const std::vector<Region> regions = PrivateMemory();
	uint32_t count = ScanSections(GetModuleHandleW(nullptr), regions, g_sites, kMaxSites);
	if (const HMODULE samp = GetModuleHandleW(L"samp.dll")) count += ScanSections(samp, regions, g_sites + count, kMaxSites - count);
	g_siteCount = count;
	g_scan.store(Scan::Done, std::memory_order_release);
	return 0;
}

uint32_t MoveFoundStubs()
{
	if (g_siteCount == 0u) {
		LogInfo("HOOK_STUBS: none found");
		return 0u;
	}
	struct Piece { HookSite site; uint32_t block, size, to; };
	if (g_ownCount == sizeof(g_own) / sizeof(g_own[0])) return 0u;
	std::vector<Piece> pieces;
	uint32_t sharing = 0u, unknown = 0u;
	for (uint32_t i = 0u; i < g_siteCount; ++i) {
		uint8_t head[kHookStubHead];
		if (!SafeReadBytes(reinterpret_cast<const void *>(static_cast<uintptr_t>(g_sites[i].stub)), head, sizeof(head))) continue;
		if (const uint32_t block = HookStubBlock(head)) pieces.push_back({ g_sites[i], block, 0u, 0u });
	}
	if (pieces.empty()) return 0u;
	// No page of the copies is ever written again, so they cannot disturb each other.
	const SIZE_T room = pieces.size() * kMaxHookStub;
	auto *mem = static_cast<uint8_t *>(VirtualAlloc(nullptr, room, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
	if (!mem) return 0u;
	uint32_t used = 0u;
	for (Piece &p : pieces) {
		for (const Piece &q : pieces)
			if ((q.site.stub & kPageMask) == (p.block & kPageMask) || (q.site.stub & kPageMask) == ((p.block + 0x20u) & kPageMask)) {
				++sharing;
				break;
			}
		uint8_t  code[kMaxHookStub];
		uint32_t avail = sizeof(code);
		while (avail > kHookStubHead && !SafeReadBytes(reinterpret_cast<const void *>(static_cast<uintptr_t>(p.site.stub)), code, avail))
			avail /= 2u; // the memory may end right behind the hook
		if (avail <= kHookStubHead) { ++unknown; continue; }
		const uint32_t to = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(mem)) + used;
		p.size = MoveHookStub(code, p.site.stub, avail, mem + used, to);
		if (p.size == 0u) { ++unknown; continue; }
		p.to = to;
		used += (p.size + 15u) & ~15u;
	}
	DWORD old = 0u;
	if (used == 0u || !VirtualProtect(mem, room, PAGE_EXECUTE_READ, &old)) {
		VirtualFree(mem, 0u, MEM_RELEASE);
		LogInfo("HOOK_STUBS: %u hooks, none could be moved", static_cast<uint32_t>(pieces.size()));
		return 0u;
	}
	FlushInstructionCache(GetCurrentProcess(), mem, room);
	g_own[g_ownCount++] = { static_cast<uint32_t>(reinterpret_cast<uintptr_t>(mem)), static_cast<uint32_t>(reinterpret_cast<uintptr_t>(mem) + room) };
	uint32_t moved = 0u;
	char     list[400];
	size_t   length = 0u;
	list[0] = '\0';
	for (const Piece &p : pieces) {
		if (p.size == 0u) continue;
		uint8_t now[kCallSize], then[kCallSize];
		if (!SafeReadBytes(reinterpret_cast<const void *>(static_cast<uintptr_t>(p.site.at)), now, sizeof(now)) || (now[0] & 0xFEu) != 0xE8u ||
		    p.site.at + kCallSize + static_cast<uint32_t>(ReadRel32(now + 1)) != p.site.stub) continue;
		then[0] = now[0];
		WriteRel32(then + 1, p.site.at + kCallSize, p.to);
		if (!PatchBytes(p.site.at, now, then, sizeof(then))) continue;
		++moved;
		const int n = _snprintf_s(list + length, sizeof(list) - length, _TRUNCATE, " %X", p.site.at);
		if (n > 0) length += static_cast<size_t>(n);
	}
	LogInfo("HOOK_STUBS: %u hooks of other modules, %u with their data on a page of running code, %u moved, %u not understood:%s",
	        static_cast<uint32_t>(pieces.size()), sharing, moved, unknown, list);
	return moved;
}

} // namespace

void TickHookStubs()
{
	if (g_scansDone >= sizeof(kScanAtMs) / sizeof(kScanAtMs[0])) return;
	switch (g_scan.load(std::memory_order_acquire)) {
	case Scan::Running:
		return;
	case Scan::Done:
		MoveFoundStubs();
		++g_scansDone;
		g_scan.store(Scan::Idle, std::memory_order_relaxed);
		return;
	case Scan::Idle:
		break;
	}
	const ULONGLONG now = GetTickCount64();
	if (g_firstMs == 0u) {
		g_firstMs = now;
		if (!IsRunningUnderWine()) g_scansDone = sizeof(kScanAtMs) / sizeof(kScanAtMs[0]);
		return;
	}
	if (now - g_firstMs < kScanAtMs[g_scansDone]) return;
	g_scan.store(Scan::Running, std::memory_order_relaxed);
	if (const HANDLE thread = CreateThread(nullptr, 0, ScanProc, nullptr, 0, nullptr)) {
		SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL);
		CloseHandle(thread);
	} else {
		g_scansDone = sizeof(kScanAtMs) / sizeof(kScanAtMs[0]);
		g_scan.store(Scan::Idle, std::memory_order_relaxed);
	}
}

uint32_t MoveHookStubsNow()
{
	if (g_scan.load(std::memory_order_acquire) != Scan::Idle || g_ownCount == sizeof(g_own) / sizeof(g_own[0])) return 0u;
	ScanProc(nullptr);
	g_scan.store(Scan::Idle, std::memory_order_relaxed);
	return MoveFoundStubs();
}

} // namespace mc::sim
