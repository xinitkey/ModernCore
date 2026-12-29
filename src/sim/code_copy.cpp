// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "code_copy.h"
#include "code_copy_policy.h"

#include "../core/log.h"
#include "../core/patch.h"

#include <stdio.h>
#include <windows.h>

namespace mc::sim {

namespace {

struct CodeCopy {
	const char *name;
	uint32_t    start, size;
	SoftSpot    soft;
	uint8_t     first[3];
	bool        byCallers = false; // not even a jump may stay in its own place: whoever calls it is sent to the copy
	uint32_t    pointer   = 0u;    // the table entry with its address
	uint32_t    calls[2]  = {};    // calls of it outside of the functions copied here

	SoftSpot      softNow{};          // `soft`, or nothing while a jump stands there
	uint32_t      head     = 0u;
	uint8_t      *original = nullptr; // runs the function in its own place
	uint8_t      *code     = nullptr; // runs the copy
	uint8_t      *entry    = nullptr; // decides which
	uint32_t      ran = 0u, ranOriginal = 0u, noted = 0u;
	bool          hasOther = false;
	SettledChange change{};
	InsertRoom    room{};
	uint8_t       taken[kMaxCodeSize]{}; // what was copied, with the head from before our jump
	uint8_t       other[kMaxCodeSize]{}; // the code at the last mismatch

	const uint8_t *Live() const { return reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(start)); }
};

// fst dword ptr [esi+55Ch], the heading the player turns to
constexpr uint8_t kStoreHeading[kStoreSize] = { 0xD9u, 0x96u, 0x5Cu, 0x05u, 0x00u, 0x00u };

// SA-MP puts two stores back before it runs the player and blanks them out after, both on the page of the last three
// functions. Rosetta translates that page anew every time, a quarter to half a millisecond per tick.
// Both cloud functions share a page that something in Arizona's set of add-ons writes to in every frame.
CodeCopy g_copies[] = {
	{ "CPed::ProcessControl", 0x005E8CD0u, 0x861u, 0x624u, { 0x83u, 0xECu, 0x14u } },
	{ "CClouds::Render", 0x00713950u, 0xCF1u, kNoSoftCall, { 0x83u, 0xECu, 0x68u } },
	{ "CClouds::RenderSkyPolys", 0x00714650u, 0xE5Du, kNoSoftCall, { 0xA1u, 0x3Cu, 0xF0u } },
	{ "PlayerControlDucked", 0x00687F30u, 0x497u, { 0x2D0u, kStoreHeading }, { 0x83u, 0xECu, 0x18u }, true },
	{ "PlayerControlZelda", 0x006883D0u, 0x43Bu, { 0xF4u, kStoreHeading }, { 0x6Au, 0xFFu, 0xE9u }, true, 0u, { 0x00634EBAu, 0x006350AAu } },
	{ "PlayerOnFoot::ProcessPed", 0x00688810u, 0x112u, kNoSoftCall, { 0x56u, 0x8Bu, 0x74u }, true, 0x00870908u },
};

const uint8_t *ReadCode(uint32_t va, uint32_t bytes)
{
	const auto *code = reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(va));
	return IsReadableRange(code, bytes) ? code : nullptr;
}

uint32_t Va(const void *p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }

uint32_t PlaceOf(uint32_t va)
{
	for (const CodeCopy &c : g_copies)
		if (c.byCallers && c.entry && c.start == va) return Va(c.entry);
	return va;
}

bool Build(CodeCopy &c, const uint8_t *from)
{
	const SoftSpot soft  = SoftSpotNow(from, c.soft);
	const uint32_t range = g_codeCopyRangeCount.load(std::memory_order_relaxed);
	if (range >= kMaxCodeCopyRanges) return false;
	const uint32_t stubAt = (c.size + 15u) & ~15u;
	const uint32_t insertAt = stubAt + kThunkRoom, room = insertAt + kMaxInserts * kMaxInsertSize;
	auto *mem = static_cast<uint8_t *>(VirtualAlloc(nullptr, room, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
	if (!mem) return false;
	memset(mem, 0xCC, room);
	InsertRoom inserts;
	inserts.read  = &ReadCode;
	inserts.place = &PlaceOf;
	inserts.dst   = mem + insertAt;
	inserts.dstVa = Va(mem + insertAt);
	const CopyReport r = CopyCode(from, c.start, c.size, soft, mem, Va(mem), Va(mem + stubAt), &inserts);
	if (r.result != CopyResult::Ok) {
		LogWarn("CODE_COPY: %s cannot be moved (reason %u at +0x%X)", c.name, static_cast<unsigned>(r.result), r.offset);
		VirtualFree(mem, 0u, MEM_RELEASE);
		return false;
	}
	if (soft.store) EmitSoftStore(mem + stubAt, c.start + soft.at, soft.store);
	else if (soft.Any()) EmitSoftCall(mem + stubAt, c.start + soft.at);
	DWORD old = 0u;
	if (!VirtualProtect(mem, room, PAGE_EXECUTE_READ, &old)) {
		VirtualFree(mem, 0u, MEM_RELEASE);
		return false;
	}
	FlushInstructionCache(GetCurrentProcess(), mem, room);
	memcpy(c.taken, from, c.size);
	c.softNow = soft;
	c.room = inserts;
	g_codeCopyRanges[range] = { Va(mem), c.size, c.start };
	g_codeCopyRangeCount.store(range + 1u, std::memory_order_release);
	c.code = mem; // an earlier copy stays: a call may still be inside it
	LogInfo("CODE_COPY: %s runs from a copy (%u instructions, %u calls moved, %u inserts of other modules)", c.name, r.instructions,
	        r.moved, inserts.count);
	if (r.leaves) LogInfo("CODE_COPY: %s leaves the copy at 0x%08X", c.name, r.leaves);
	return true;
}

void NoteDifference(CodeCopy &c)
{
	if (c.noted >= 4u) return;
	const uint8_t *live = c.Live();
	for (uint32_t i = c.head; i < c.size; ++i) {
		if (live[i] == c.taken[i] || (c.softNow.Any() && i >= c.softNow.at && i < c.softNow.at + c.softNow.Size() && IsSoftKnown(live + c.softNow.at, c.softNow))) continue;
		char           now[3u * 8u + 1u]{}, was[3u * 8u + 1u]{};
		const uint32_t count = c.size - i < 8u ? c.size - i : 8u;
		for (uint32_t k = 0u; k < count; ++k) {
			snprintf(now + 3u * k, 4u, "%02X ", live[i + k]);
			snprintf(was + 3u * k, 4u, "%02X ", c.taken[i + k]);
		}
		LogInfo("CODE_COPY: %s was changed at 0x%08X: %sinstead of %s", c.name, c.start + i, now, was);
		++c.noted;
		return;
	}
}

void *UseOriginal(CodeCopy &c)
{
	const uint8_t *live = c.Live();
	const SoftSpot soft = SoftSpotNow(live, c.soft);
	const bool     same = c.hasOther && IsSameCode(live, c.other, c.size, c.head, soft);
	if (!same) {
		NoteDifference(c);
		memcpy(c.other, live, c.size);
		memcpy(c.other, c.taken, c.head);
		c.hasOther = true;
	}
	if (c.change.Differs(same) && (!soft.Any() || IsSoftKnown(live + soft.at, soft)) && Build(c, c.other)) {
		++c.ran;
		return c.code;
	}
	++c.ranOriginal;
	return c.original;
}

bool AreInsertsSame(const InsertRoom &room)
{
	for (uint32_t i = 0u; i < room.count; ++i) {
		const CodeInsert &insert = room.inserts[i];
		if (memcmp(reinterpret_cast<const void *>(static_cast<uintptr_t>(insert.from)), insert.taken, insert.size) != 0) return false;
	}
	return true;
}

void *__cdecl PickCode(CodeCopy *c)
{
	if (!AreInsertsSame(c->room)) {
		++c->ranOriginal;
		return c->original;
	}
	if (!IsSameCode(c->Live(), c->taken, c->size, c->head, c->softNow)) return UseOriginal(*c);
	c->change.Matched();
	++c->ran;
	return c->code;
}

void SendCallers(CodeCopy &c)
{
	const uint32_t to = Va(c.entry);
	if (c.pointer && !PatchBytes(c.pointer, &c.start, &to, sizeof(to)))
		LogInfo("CODE_COPY: %s is called by another module, left alone", c.name);
	for (const uint32_t call : c.calls) {
		if (!call) continue;
		uint8_t now[kCallSize] = { 0xE8u }, then[kCallSize] = { 0xE8u };
		WriteRel32(now + 1u, call + kCallSize, c.start);
		WriteRel32(then + 1u, call + kCallSize, to);
		if (!PatchBytes(call, now, then, kCallSize)) LogInfo("CODE_COPY: the call of %s at 0x%08X is another one here", c.name, call);
	}
}

bool InstallOne(CodeCopy &c, uint8_t *entry, uint8_t *original)
{
	const uint8_t *live = c.Live();
	if (!IsReadableRange(live, c.size) || memcmp(live, c.first, sizeof(c.first)) != 0) {
		LogInfo("CODE_COPY: %s starts differently here, left alone", c.name);
		return false;
	}
	if (c.byCallers) {
		if (!Build(c, live)) return false;
		c.original = reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(c.start));
		EmitEntry(entry, Va(entry), Va(&c), static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&PickCode)));
		FlushInstructionCache(GetCurrentProcess(), entry, kThunkRoom);
		c.entry = entry;
		SendCallers(c);
		return true;
	}
	c.head = RoomForJump(live, 32u);
	if (!c.head || c.head > 12u || !Build(c, live)) return false;
	EmitEntry(entry, Va(entry), Va(&c), static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&PickCode)));
	MoveHead(live, c.start, c.head, original, Va(original));
	c.original = original;
	FlushInstructionCache(GetCurrentProcess(), entry, 2u * kThunkRoom);
	uint8_t jump[12];
	memset(jump, 0x90, sizeof(jump));
	jump[0] = 0xE9u;
	WriteRel32(jump + 1u, c.start + kCallSize, Va(entry));
	return PatchBytes(c.start, c.taken, jump, c.head);
}

} // namespace

bool InstallCodeCopies()
{
	static bool s_done = false;
	if (s_done || !IsGta10US()) return s_done;
	constexpr uint32_t kCount = sizeof(g_copies) / sizeof(g_copies[0]);
	auto *mem = static_cast<uint8_t *>(VirtualAlloc(nullptr, kCount * 2u * kThunkRoom, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
	if (!mem) return false;
	uint32_t installed = 0u;
	for (uint32_t i = 0u; i < kCount; ++i)
		if (InstallOne(g_copies[i], mem + 2u * i * kThunkRoom, mem + (2u * i + 1u) * kThunkRoom)) ++installed;
	DWORD old = 0u;
	VirtualProtect(mem, kCount * 2u * kThunkRoom, PAGE_EXECUTE_READ, &old);
	s_done = installed != 0u;
	return s_done;
}

bool DescribeCodeCopies(char *out, uint32_t size)
{
	uint32_t at = 0u;
	if (!out || !size) return false;
	out[0] = 0;
	for (CodeCopy &c : g_copies) {
		if (!c.ran && !c.ranOriginal) continue;
		const int n = snprintf(out + at, size - at, "%s%s copy=%u original=%u", at ? ", " : "", c.name, c.ran, c.ranOriginal);
		if (n < 0 || static_cast<uint32_t>(n) >= size - at) break;
		at += static_cast<uint32_t>(n);
		c.ran = c.ranOriginal = 0u;
	}
	return at != 0u;
}

} // namespace mc::sim
