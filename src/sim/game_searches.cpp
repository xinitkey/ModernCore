// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "game_searches.h"
#include "directory_search.h"
#include "road_search.h"
#include "shadow_triangles.h"

#include "../core/code_check.h"
#include "../core/gta_addrs.h"
#include "../core/log.h"
#include "../core/patch.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>

namespace mc::sim {
namespace {

struct Totals {
	uint32_t roads = 0u, nodes = 0u, names = 0u, entries = 0u, triangles = 0u, cut = 0u;
};
Totals g_totals; // only for the log

constexpr uint32_t kAreas = 72u; // CPathFind

template <class T> T At(const void *base, uint32_t offset)
{
	T value;
	memcpy(&value, static_cast<const uint8_t *>(base) + offset, sizeof(value));
	return value;
}

// CPathFind, 0x44FCE0. Only JoinCarWithRoadSystem asks, for every car the server creates, and only for roads (type 0).
RoadNodeId *__fastcall HkNearestRoad(const void *paths, void *, RoadNodeId *out, float x, float y, float z, uint32_t type, float dirX, float dirY)
{
	RoadSearch search(x, y, z, dirX, dirY);
	for (uint32_t area = 0u; area < kAreas; ++area) {
		const auto *nodes = At<const RoadNode *>(paths, 0x804u + area * 4u);
		if (!nodes) continue;
		const int32_t forCars = At<int32_t>(paths, 0x10C4u + area * 4u);
		const int32_t from = (type & 0xFFu) == 0u ? 0 : forCars, to = (type & 0xFFu) == 0u ? forCars : At<int32_t>(paths, 0xFA4u + area * 4u);
		search.Look(nodes, from, to, static_cast<uint16_t>(area));
		g_totals.nodes += static_cast<uint32_t>(to > from ? to - from : 0);
	}
	++g_totals.roads;
	*out = search.Found();
	return out;
}

struct Directory {
	const DirectoryEntry *entries;
	int32_t               capacity, count;
};

// CDirectory::FindItem(const char *).
const DirectoryEntry *__fastcall HkFindEntry(const Directory *directory, void *, const char *name)
{
	const auto same = [](const char *a, const char *b) { return reinterpret_cast<int(__cdecl *)(const char *, const char *)>(gta::kStricmp)(a, b) == 0; };
	if (directory->count <= 0) return nullptr;
	++g_totals.names;
	g_totals.entries += static_cast<uint32_t>(directory->count);
	if (IsPlainName(name)) return FindDirectoryEntry(directory->entries, directory->count, name, same);
	for (int32_t i = 0; i < directory->count; ++i)
		if (same(directory->entries[i].name, name)) return directory->entries + i;
	return nullptr;
}

// The stack of CastShadowEntityXYZ where its loop over the triangles begins.
int32_t __cdecl NextTriangle(const uint8_t *frame)
{
	const auto   *model = At<const void *>(frame, 0x28u);
	const int32_t i = At<int32_t>(frame, 0x34u), count = At<int32_t>(frame, 0x40u);
	const float   top = At<float>(frame, 0x2Cu);
	const ShadowBox box{ At<float>(frame, 0x18u), At<float>(frame, 0x1Cu), At<float>(frame, 0x20u), At<float>(frame, 0x24u), top - At<float>(frame, 0xC0u), top };
	const int32_t next = NextShadowTriangle(At<const ShadowTriangle *>(model, 0x18u), At<const ShadowPlane *>(model, 0x1Cu),
	                                        At<const ShadowCorner *>(model, 0x14u), i, count, box);
	g_totals.triangles += static_cast<uint32_t>(next - i);
	if (next < count) ++g_totals.cut;
	return next;
}

// Replaces the first two loads of the loop. They are made here, then the game goes on with this triangle. Without one it
// goes on behind the loop, where it loads all it needs again.
__declspec(naked) void HkTriangleLoop()
{
	__asm {
		mov  eax, esp
		push eax
		call NextTriangle
		add  esp, 4
		mov  dword ptr [esp + 0x34], eax
		cmp  eax, dword ptr [esp + 0x40]
		jge  none
		mov  ecx, dword ptr [esp + 0x28]
		mov  edx, 0x708BF8
		jmp  edx
	none:
		mov  edx, 0x709CCE
		jmp  edx
	}
}

bool IsKnown(uintptr_t at, size_t size, uint32_t sum)
{
	uint8_t code[1024];
	return size <= sizeof(code) && SafeReadBytes(reinterpret_cast<const void *>(at), code, size) && CodeSum(code, size) == sum;
}

// A jump over the first `size` bytes, the rest of them does nothing.
bool JumpTo(uintptr_t at, const void *to, size_t size)
{
	uint8_t       now[8], jump[8] = { 0xE9u, 0u, 0u, 0u, 0u, 0x90u, 0x90u, 0x90u };
	const int32_t rel = static_cast<int32_t>(reinterpret_cast<uintptr_t>(to) - (at + 5u));
	memcpy(jump + 1, &rel, 4);
	return size <= sizeof(now) && SafeReadBytes(reinterpret_cast<const void *>(at), now, size) && PatchBytes(at, now, jump, size);
}

} // namespace

void InstallGameSearches()
{
	static bool s_done = false;
	if (s_done || !IsGta10US()) return;
	s_done = true;
	const bool roads = IsKnown(gta::kNearestRoadAhead, 0x1F3u, 0x3BC6BD01u) && JumpTo(gta::kNearestRoadAhead, reinterpret_cast<const void *>(&HkNearestRoad), 5u);
	const bool names = IsKnown(gta::kDirectoryFindItem, 0x4Du, 0xE0185183u) && JumpTo(gta::kDirectoryFindItem, reinterpret_cast<const void *>(&HkFindEntry), 5u);
	const bool shadows = IsKnown(0x708B67u, 0x23Du, 0x9F62D713u) && IsKnown(0x709CB9u, 0x32u, 0x837A6CBDu) && IsKnown(0x40F5E0u, 0x60u, 0x28EC0684u) &&
	                     JumpTo(gta::kShadowTriangleLoop, reinterpret_cast<const void *>(&HkTriangleLoop), 8u);
	LogInfo("GAME_SEARCH: roads=%d file names=%d shadow triangles=%d (0 = other code there, left alone)", roads, names, shadows);
}

bool DescribeGameSearches(char *out, uint32_t size)
{
	const Totals t = g_totals;
	if (!out || !size || (t.roads | t.names | t.triangles) == 0u) return false;
	g_totals = {};
	return snprintf(out, size, "roads for cars=%u (%u nodes) file names=%u (%u entries) shadow triangles passed over=%u cut=%u",
	                t.roads, t.nodes, t.names, t.entries, t.triangles, t.cut) > 0;
}

} // namespace mc::sim
