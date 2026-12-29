// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// A function that another module keeps patching runs from a copy: same results as the original in every state of the patch,
// and the original itself as soon as its bytes are not the copied ones.
#include "sim/code_copy.h"
#include "sim/code_copy_policy.h"

#include <windows.h>
#include <cstdio>
#include <cstring>
#include <initializer_list>

using namespace mc::sim;

static int g_failed = 0;
static void Check(bool ok, const char *what)
{
	if (ok) return;
	++g_failed;
	std::printf("FAILED: %s\n", what);
}

static uint32_t Va(const void *p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }

static void TestLengths()
{
	struct Case { uint8_t bytes[12]; uint32_t length; };
	static const Case kCases[] = {
		{ { 0x55 }, 1 }, { { 0x8B, 0x44, 0x24, 0x08 }, 4 }, { { 0x8B, 0x04, 0x8D, 1, 2, 3, 4 }, 7 }, { { 0xD9, 0x05, 1, 2, 3, 4 }, 6 },
		{ { 0xC7, 0x44, 0x24, 0x10, 1, 2, 3, 4 }, 8 }, { { 0x66, 0xC7, 0x00, 1, 2 }, 5 }, { { 0xF6, 0x46, 0x1C, 0x80 }, 4 },
		{ { 0xF7, 0xD8 }, 2 }, { { 0xF7, 0x00, 1, 2, 3, 4 }, 6 }, { { 0x0F, 0x84, 1, 2, 3, 4 }, 6 }, { { 0x0F, 0xB6, 0x4E, 0x04 }, 4 },
		{ { 0x64, 0xA1, 0, 0, 0, 0 }, 6 }, { { 0xE8, 1, 2, 3, 4 }, 5 }, { { 0xC2, 0x04, 0x00 }, 3 }, { { 0xDF, 0xE0 }, 2 },
		{ { 0xF3, 0xA5 }, 2 }, { { 0x81, 0xEC, 1, 2, 3, 4 }, 6 }, { { 0x69, 0xC0, 1, 2, 3, 4 }, 6 },
		{ { 0x0F, 0x38, 0x00 }, 0 }, { { 0x67, 0x8B, 0x00 }, 0 }, { { 0xF4 }, 0 },
	};
	for (const Case &c : kCases) {
		if (DecodeInstruction(c.bytes, 12u).length == c.length) continue;
		std::printf("%02X %02X: got %u, want %u\n", c.bytes[0], c.bytes[1], DecodeInstruction(c.bytes, 12u).length, c.length);
		Check(false, "instruction length");
	}
	static const uint8_t kCut[] = { 0xE8, 1, 2 };
	Check(DecodeInstruction(kCut, 3u).length == 0u, "an instruction cut off by the end is refused");
}

static void TestRefusals()
{
	uint8_t out[64];
	const auto copy = [&](const uint8_t *code, uint32_t size) { return CopyCode(code, 0x1000u, size, kNoSoftCall, out, 0x9000u, 0u).result; };
	static const uint8_t kShortOut[] = { 0x74, 0x40, 0xC3 }, kNoEnd[] = { 0x90, 0x90 }, kOverlap[] = { 0x74, 0x01, 0xB8, 0xC3, 0x90, 0x90, 0x90, 0xC3 };
	static const uint8_t kFar[] = { 0xE9, 0xFB, 0x0F, 0x00, 0x00 };
	Check(copy(kShortOut, 3u) == CopyResult::ShortJumpOut, "a short jump out of the function is refused");
	Check(copy(kNoEnd, 2u) == CopyResult::RunsPastTheEnd, "a function that runs past its end is refused");
	Check(copy(kOverlap, 8u) == CopyResult::OverlappingInstructions, "two readings of the same bytes are refused");
	Check(copy(kFar, 5u) == CopyResult::Ok && 0x9005u + static_cast<uint32_t>(ReadRel32(out + 1)) == 0x2000u, "a jump out still reaches its target");
	Check(CopyCode(kFar, 0u, 0u, kNoSoftCall, out, 0u, 0u).result == CopyResult::BadSize &&
	      CopyCode(kFar, 0u, kMaxCodeSize + 1u, kNoSoftCall, out, 0u, 0u).result == CopyResult::BadSize, "bad sizes are refused");
}

static void TestSettling()
{
	SettledChange c;
	int           rebuilds = 0;
	for (uint32_t i = 0u; i < 5000u; ++i) { if (c.Differs(false)) ++rebuilds; }
	Check(rebuilds == 0, "code that changes all the time is not copied again");
	for (uint32_t i = 0u; i < 5000u; ++i) { if (c.Differs(true)) ++rebuilds; if (i % 100u == 0u) c.Matched(); }
	Check(rebuilds == 0, "a patch that comes and goes is not copied");
	for (uint32_t i = 0u; i < 5000u; ++i) { if (c.Differs(true)) ++rebuilds; }
	Check(rebuilds == static_cast<int>(SettledChange::kMaxRebuilds), "a patch that stays is copied, a limited number of times");
}

// The function under test, thiscall with a pointer to an int.
constexpr uint32_t kOuterAt = 6u, kSoftAt = 12u, kPlainAt = 19u;
static const uint8_t kBody[] = {
	0x53, 0x8B, 0xD9, 0x90, 0x90,       // push ebx; mov ebx, ecx; nop; nop
	0xE8, 0, 0, 0, 0,                   // call Outer: += 2
	0x8B, 0xCB,                         // mov ecx, ebx
	0xE8, 0, 0, 0, 0,                   // call Soft: += 100
	0x83, 0x3B, 0x05,                   // cmp dword ptr [ebx], 5
	0x7D, 0x02,                         // jge +2
	0xFF, 0x03,                         // inc dword ptr [ebx]
	0xEB, 0x03,                         // jmp +3
	0xE8, 0x12, 0x34,                   // left over from an instruction that a jump was written over
	0x8B, 0x03, 0x5B, 0xC3,             // mov eax, [ebx]; pop ebx; ret
};
constexpr uint32_t kSize = sizeof(kBody);

struct Picked { uint8_t *live, *copy, *original; const uint8_t *taken; int copies, originals; };
static void *__cdecl Pick(Picked *p)
{
	const bool same = IsSameCode(p->live, p->taken, kSize, 5u, kSoftAt);
	++(same ? p->copies : p->originals);
	return same ? p->copy : p->original;
}

static void TestRunning()
{
	using Fn = int(__fastcall *)(int *);
	auto *mem = static_cast<uint8_t *>(VirtualAlloc(nullptr, 0x4000u, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
	if (!mem) { Check(false, "memory"); return; }
	uint8_t *const live = mem, *const outer = mem + 0x1000, *const softFn = mem + 0x1010, *const other = mem + 0x1020;
	uint8_t *const copy = mem + 0x2000, *const stub = mem + 0x2100, *const entry = mem + 0x3000, *const original = mem + 0x3040;
	static const uint8_t kOuter[] = { 0x83, 0x01, 0x02, 0xC3 }, kSoft[] = { 0x83, 0x01, 0x64, 0xC3 }, kOther[] = { 0x83, 0x01, 0x0A, 0xC3 };
	memcpy(live, kBody, kSize);
	memcpy(outer, kOuter, 4u);
	memcpy(softFn, kSoft, 4u);
	memcpy(other, kOther, 4u);
	WriteRel32(live + kOuterAt, Va(live + kOuterAt + 4u), Va(outer));
	WriteRel32(live + kSoftAt + 1u, Va(live + kSoftAt + 5u), Va(softFn));
	uint8_t taken[kSize];
	memcpy(taken, live, kSize);
	const auto run = [](void *code, int start) { int v = start; return reinterpret_cast<Fn>(code)(&v); };
	Check(run(live, 0) == 102, "the function itself");

	const CopyReport r = CopyCode(live, Va(live), kSize, kSoftAt, copy, Va(copy), Va(stub));
	EmitSoftCall(stub, Va(live + kSoftAt));
	Check(r.result == CopyResult::Ok && r.moved == 1u && r.offset == kSize, "the function can be copied");
	Check(RoomForJump(live, kSize) == 5u, "room for the jump");
	Check(run(copy, 0) == 102 && run(copy, -7) == 95, "the copy does what the function does");
	uint8_t call[5];
	memcpy(call, live + kSoftAt, 5u);
	memset(live + kSoftAt, 0x90, 5u);
	Check(run(live, 0) == 3 && run(copy, 0) == 3, "the copy skips the call while it is blanked out");
	Check(IsSameCode(live, taken, kSize, 5u, kSoftAt), "a blanked out call is still the copied code");
	memcpy(live + kSoftAt, call, 5u);
	WriteRel32(live + kSoftAt + 1u, Va(live + kSoftAt + 5u), Va(other));
	Check(run(live, 0) == 12 && run(copy, 0) == 12, "the copy follows the call when it is pointed elsewhere");
	memcpy(live + kSoftAt, call, 5u);

	Picked picked = { live, copy, original, taken, 0, 0 };
	EmitEntry(entry, Va(entry), Va(&picked), static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&Pick)));
	MoveHead(live, Va(live), 5u, original, Va(original));
	live[0] = 0xE9u;
	WriteRel32(live + 1u, Va(live + 5u), Va(entry));
	Check(run(live, 0) == 102 && picked.copies == 1 && picked.originals == 0, "calls reach the copy");
	Check(run(original, 0) == 102, "the original still runs behind the jump");
	live[kPlainAt] = 0x65; // compares with 101 now
	Check(run(live, 0) == 102 && picked.originals == 1, "changed code runs in its own place");
	Check(run(live, -5) == 98 && picked.originals == 2, "with the change in effect");
	live[kPlainAt] = kBody[kPlainAt];
	Check(run(live, 0) == 102 && picked.copies == 2, "and the copy again once it is back");
	live[kSoftAt] = 0xE9u;
	Check(!IsSameCode(live, taken, kSize, 5u, kSoftAt), "a jump in place of the soft call is left to the original");
	VirtualFree(mem, 0u, MEM_RELEASE);
}

// The limit adjuster replaces a compare inside the function with a jump to its own code, which comes back with "push address; ret".
static const uint8_t *ReadAnything(uint32_t va, uint32_t) { return reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(va)); }

static uint32_t g_movedFrom, g_movedTo;

// A store that another module blanks out and puts back, and a call of a function that runs elsewhere itself.
static void TestStore()
{
	static const uint8_t kStore[kStoreSize] = { 0xD9, 0x96, 0x5C, 0x05, 0x00, 0x00 }; // fst dword ptr [esi+55Ch]
	static const uint8_t kFunc[] = {
		0x56, 0x8B, 0xF1,                   // push esi; mov esi, ecx
		0xE8, 0, 0, 0, 0,                   // call Inner
		0xD9, 0xE8,                         // fld1
		0xD9, 0x96, 0x5C, 0x05, 0x00, 0x00, // fst dword ptr [esi+55Ch]
		0xDD, 0xD8, 0x5E, 0xC3,             // fstp st(0); pop esi; ret
	};
	static const uint8_t kFirst[] = { 0xC7, 0x01, 0x01, 0, 0, 0, 0xC3 }, kMoved[] = { 0xC7, 0x01, 0x02, 0, 0, 0, 0xC3 }; // mov dword ptr [ecx], n; ret
	constexpr uint32_t   kBytes = sizeof(kFunc), kAt = 10u;
	const SoftSpot       spot{ kAt, kStore };
	auto *mem = static_cast<uint8_t *>(VirtualAlloc(nullptr, 0x3000u, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
	if (!mem) { Check(false, "memory"); return; }
	uint8_t *const live = mem, *const inner = mem + 0x100, *const moved = mem + 0x1100, *const copy = mem + 0x2000, *const stub = mem + 0x2100;
	memcpy(live, kFunc, kBytes);
	memcpy(inner, kFirst, sizeof(kFirst));
	memcpy(moved, kMoved, sizeof(kMoved));
	WriteRel32(live + 4u, Va(live + 8u), Va(inner));
	uint8_t taken[kBytes];
	memcpy(taken, live, kBytes);
	g_movedFrom = Va(inner);
	g_movedTo   = Va(moved);
	InsertRoom room;
	room.place = [](uint32_t va) { return va == g_movedFrom ? g_movedTo : va; };
	const CopyReport r = CopyCode(live, Va(live), kBytes, spot, copy, Va(copy), Va(stub), &room);
	EmitSoftStore(stub, Va(live + kAt), kStore);
	Check(r.result == CopyResult::Ok && r.offset == kBytes && r.moved == 1u, "a function with a store can be copied");

	static float object[0x560u / 4u];
	const auto run = [&](void *code) {
		memset(object, 0, sizeof(object));
		reinterpret_cast<void(__fastcall *)(float *)>(code)(object);
		uint32_t called = 0u;
		memcpy(&called, object, 4u);
		return static_cast<int>(called) * 10 + static_cast<int>(object[0x55Cu / 4u]);
	};
	Check(run(live) == 11, "the function stores");
	Check(run(copy) == 21, "the copy stores too and calls the moved function");
	memset(live + kAt, 0x90, kStoreSize);
	Check(run(copy) == 20, "the copy leaves the store out while it is blanked out");
	Check(IsSameCode(live, taken, kBytes, 0u, spot), "a blanked out store is still the copied code");
	live[kAt + 2u] = 0x11u;
	Check(!IsSameCode(live, taken, kBytes, 0u, spot), "half a store is other code");
	Check(SoftSpotNow(live, spot).Any(), "and no jump");
	live[kAt] = 0xE9u;
	const SoftSpot none = SoftSpotNow(live, spot);
	Check(!none.Any() && !IsSameCode(live, taken, kBytes, 0u, none), "a jump in place of the store is another function");
	uint8_t jumping[kBytes];
	memcpy(jumping, live, kBytes);
	Check(IsSameCode(live, jumping, kBytes, 0u, none), "which stays the same while the jump stands");
	live[kAt + 1u] ^= 1u;
	Check(!IsSameCode(live, jumping, kBytes, 0u, none), "and leads to the same place");
	memcpy(live + kAt, kStore, kStoreSize);
	Check(SoftSpotNow(live, spot).Any(), "the store is back");
	live[1] ^= 1u;
	Check(!IsSameCode(live, taken, kBytes, 0u, spot), "a change next to the store is seen");
	const CopyReport over = CopyCode(live, Va(live), kAt + 5u, spot, copy, Va(copy), Va(stub));
	Check(over.result != CopyResult::Ok, "a store past the end is refused");
	VirtualFree(mem, 0u, MEM_RELEASE);
}

enum class Return { Push, Jump, PushAfterHop, Variable };

static void TestInsert(Return kind)
{
	using Fn = int(__fastcall *)(int *);
	constexpr uint32_t kJumpAt = 3u, kSmall = 8u, kBig = 11u, kFuncSize = 15u;
	auto *mem = static_cast<uint8_t *>(VirtualAlloc(nullptr, 0x4000u, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
	if (!mem) { Check(false, "memory"); return; }
	uint8_t *const live = mem, *const hop = mem + 0x1000, *const insert = mem + 0x1100, *const copy = mem + 0x2000, *const room = mem + 0x3000;
	const uint8_t body[kFuncSize] = {
		0x53, 0x8B, 0xD9,       // push ebx; mov ebx, ecx
		0xE9, 0, 0, 0, 0,       // jmp insert
		0x83, 0x03, 0x0A,       // add dword ptr [ebx], 10
		0x8B, 0x03, 0x5B, 0xC3, // mov eax, [ebx]; pop ebx; ret
	};
	memcpy(live, body, kFuncSize);
	WriteRel32(live + kJumpAt + 1u, Va(live + kSmall), Va(kind == Return::PushAfterHop ? hop : insert));
	hop[0] = 0xE9u;
	WriteRel32(hop + 1u, Va(hop + 5u), Va(insert));
	uint32_t n = 0u;
	const auto put  = [&](std::initializer_list<uint8_t> bytes) { for (const uint8_t b : bytes) insert[n++] = b; };
	const auto back = [&](uint32_t offset) {
		const uint32_t to = Va(live + offset);
		if (kind == Return::Jump) { put({ 0xE9u, 0, 0, 0, 0, 0x90u }); WriteRel32(insert + n - 5u, Va(insert + n - 1u), to); return; }
		put({ 0x68u, 0, 0, 0, 0, 0xC3u });
		memcpy(insert + n - 5u, &to, 4u);
	};
	put({ 0x83u, 0x3Bu, 0x05u, 0x7Du, 0x06u }); // cmp dword ptr [ebx], 5; jge +6
	back(kSmall);
	if (kind == Return::Variable) {
		const uint32_t to = Va(live + kBig), at = Va(mem + 0x1200);
		memcpy(mem + 0x1200, &to, 4u);
		put({ 0xFFu, 0x25u, 0, 0, 0, 0 }); // jmp dword ptr [at]
		memcpy(insert + n - 4u, &at, 4u);
	} else {
		back(kBig);
	}

	InsertRoom inserts;
	inserts.read  = &ReadAnything;
	inserts.dst   = room;
	inserts.dstVa = Va(room);
	const CopyReport r = CopyCode(live, Va(live), kFuncSize, kNoSoftCall, copy, Va(copy), 0u, &inserts);
	Check(r.result == CopyResult::Ok, "a function with an insert is copied");
	int low = 1, high = 7;
	if (kind == Return::Variable) {
		Check(inserts.count == 0u && r.leaves == Va(live + kJumpAt), "an insert that may return anywhere stays where it is");
		Check(reinterpret_cast<Fn>(copy)(&low) == 11 && reinterpret_cast<Fn>(copy)(&high) == 7, "and still works");
	} else {
		Check(inserts.count == 1u && r.leaves == 0u, "the insert comes along");
		Check(inserts.inserts[0].from == Va(insert) && inserts.inserts[0].size >= 16u && inserts.inserts[0].size <= n, "its place and size are known");
		live[kSmall + 2u] = 100u; // whoever still ran the original after the insert would add this
		FlushInstructionCache(GetCurrentProcess(), mem, 0x4000u);
		Check(reinterpret_cast<Fn>(copy)(&low) == 11 && reinterpret_cast<Fn>(copy)(&high) == 7, "it returns into the copy");
		int again = 1;
		Check(reinterpret_cast<Fn>(live)(&again) == 101, "the original is untouched");
	}
	VirtualFree(mem, 0u, MEM_RELEASE);
}

static void TestAddresses()
{
	g_codeCopyRanges[0] = { 0x20000000u, 0x861u, 0x005E8CD0u };
	g_codeCopyRangeCount.store(1u);
	Check(OriginalCodeAddress(0x20000000u) == 0x005E8CD0u && OriginalCodeAddress(0x20000860u) == 0x005E9530u, "an address in a copy");
	Check(OriginalCodeAddress(0x20000861u) == 0x20000861u && OriginalCodeAddress(0x00713AC0u) == 0x00713AC0u, "any other address");
	g_codeCopyRangeCount.store(0u);
}

int main()
{
	TestLengths();
	TestRefusals();
	TestSettling();
	TestRunning();
	TestStore();
	TestAddresses();
	for (const Return kind : { Return::Push, Return::Jump, Return::PushAfterHop, Return::Variable }) TestInsert(kind);
	if (g_failed) std::printf("code copy: %d failed\n", g_failed);
	else std::printf("code copy: OK\n");
	return g_failed ? 1 : 0;
}
