// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Generated hook code of other modules is moved to pages of its own and goes on doing the same thing.
#pragma comment(lib, "build/obj/moderncore_test.lib")
#pragma comment(lib, "delayimp.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "kernel32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "winhttp.lib")
#include "sim/hook_stub.h"
#include "sim/hook_stub_policy.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <windows.h>
using namespace mc::sim;

static int g_failures = 0;
static void Check(bool ok, const char *what)
{
	if (ok) return;
	++g_failures;
	std::printf("FAIL %s\n", what);
}

constexpr uint8_t kRegisters[] = { 0x0D, 0x15, 0x1D, 0x25, 0x2D, 0x35, 0x3D };

struct Writer {
	std::vector<uint8_t> code;
	uint32_t             va = 0u;

	void Bytes(const char *bytes, size_t n) { code.insert(code.end(), bytes, bytes + n); }
	void Dword(uint32_t v)
	{
		uint8_t b[4];
		std::memcpy(b, &v, 4);
		code.insert(code.end(), b, b + 4);
	}
	void Branch(uint8_t op, uint32_t to)
	{
		code.push_back(op);
		Dword(to - (va + static_cast<uint32_t>(code.size()) + 4u));
	}
	void Registers(uint8_t accumulator, uint8_t others, uint32_t block)
	{
		code.push_back(accumulator);
		Dword(block);
		for (uint32_t i = 0u; i < sizeof(kRegisters); ++i) {
			code.push_back(others);
			code.push_back(kRegisters[i]);
			Dword(block + 4u * (i + 1u));
		}
	}
};

// The hook as the client's library writes it: registers and flags out, callback, registers and flags back, the
// instruction that was replaced, back to the hooked function.
static Writer Hook(uint32_t va, uint32_t block, uint32_t object, uint32_t callback, const char *replaced, size_t replacedSize, uint32_t back)
{
	Writer w;
	w.va = va;
	w.Registers(0xA3, 0x89, block);
	w.Bytes("\x9C\x8F\x05", 3); // pushfd; pop [flags]
	w.Dword(block + 0x20u);
	w.Bytes("\xB9", 1);
	w.Dword(object);
	w.Branch(0xE8, callback);
	w.Bytes("\xFF\x35", 2);
	w.Dword(block + 0x20u);
	w.Bytes("\x9D", 1);
	w.Registers(0xA1, 0x8B, block);
	w.Bytes(replaced, replacedSize);
	w.Branch(0xE9, back);
	return w;
}

static void TestMove()
{
	constexpr uint32_t kFrom = 0x02182300u, kBlock = 0x02182900u, kCallback = 0x62D22C88u, kBack = 0x469ECDu, kTo = 0x7A000000u;
	const Writer w = Hook(kFrom, kBlock, 0x02180000u, kCallback, "\x25\xFF\x7F\x00\x00", 5, kBack);
	std::vector<uint8_t> code = w.code;
	const uint32_t size = static_cast<uint32_t>(code.size());
	code.resize(kMaxHookStub, 0xCC);
	uint8_t moved[kMaxHookStub] = {};
	Check(HookStubBlock(code.data()) == kBlock, "the register block is found");
	Check(HookStubSize(code.data(), kMaxHookStub) == size, "the end of the code is found");
	Check(MoveHookStub(code.data(), kFrom, kMaxHookStub, moved, kTo) == size, "the code is moved");
	const Writer want = Hook(kTo, kBlock, 0x02180000u, kCallback, "\x25\xFF\x7F\x00\x00", 5, kBack);
	Check(std::memcmp(moved, want.code.data(), size) == 0, "it is what the library would have written there");
	Check(MoveHookStub(code.data(), kFrom, size, moved, kTo) == size, "memory that ends right behind the code");
	Check(MoveHookStub(code.data(), kFrom, size - 1u, moved, kTo) == 0u, "code that is cut off is refused");

	auto other = code;
	other[7] ^= 1u;
	Check(HookStubBlock(other.data()) == 0u, "stores to scattered addresses are something else");
	other = code;
	other[0] = 0xA1;
	Check(HookStubBlock(other.data()) == 0u, "loads are something else");
	other = code;
	other[kHookStubHead] = 0xCC;
	Check(HookStubSize(other.data(), kMaxHookStub) == 0u, "a breakpoint is refused");
	other = code;
	const uint32_t self = kFrom + 0x20u;
	std::memcpy(&other[kHookStubHead + 8u], &self, 4);
	Check(MoveHookStub(other.data(), kFrom, kMaxHookStub, moved, kTo) == 0u, "code that knows its own address is refused");

	Writer skip;
	skip.va = kFrom;
	skip.Registers(0xA3, 0x89, kBlock);
	skip.Bytes("\x74\x05", 2); // je over the jump
	skip.Branch(0xE9, kBack);
	skip.Bytes("\x40\xC3", 2);
	const uint32_t skipSize = static_cast<uint32_t>(skip.code.size());
	skip.code.resize(kMaxHookStub, 0xCC);
	Check(MoveHookStub(skip.code.data(), kFrom, kMaxHookStub, moved, kTo) == skipSize, "a branch inside keeps the rest of the code");
	Check(moved[kHookStubHead + 1u] == 5u, "and stays as it is");
}

static void TestFind()
{
	std::vector<uint8_t> code(4096u, 0x90);
	constexpr uint32_t kVa = 0x401000u, kHeap = 0x02180000u;
	std::vector<uint8_t> heap(4096u, 0x90);
	const Writer w = Hook(kHeap + 0x100u, kHeap + 0x800u, kHeap, 0x62D22C88u, "\x90\x90\x90\x90\x90", 5, kVa + 0x205u);
	std::memcpy(&heap[0x100], w.code.data(), w.code.size());
	const auto put = [&](uint32_t at, uint8_t op, uint32_t to) {
		code[at] = op;
		WriteRel32(&code[at + 1u], kVa + at + 5u, to);
	};
	put(0x200u, 0xE9, kHeap + 0x100u);
	put(0x300u, 0xE8, kHeap + 0x100u);
	put(0x400u, 0xE8, kHeap + 0x500u); // no hook there
	put(0x500u, 0xE8, kVa + 0x10u);    // the module's own function
	put(0x600u, 0xE9, 0x10000000u);    // not in the list of generated code
	const auto peek = [&](uint32_t address, uint32_t size) -> const uint8_t * {
		return address >= kHeap && address + size <= kHeap + heap.size() ? &heap[address - kHeap] : nullptr;
	};
	HookSite found[8];
	Check(FindHookSites(code.data(), kVa, 4096u, peek, found, 8u) == 2u, "both ways into the hook are found, nothing else");
	Check(found[0].at == kVa + 0x200u && found[1].at == kVa + 0x300u && found[1].stub == kHeap + 0x100u, "with their addresses");
	Check(FindHookSites(code.data(), kVa, 4096u, peek, found, 1u) == 1u, "a full list is not overrun");
}

// add eax, 1000 is five bytes long, just what a jump needs.
__declspec(naked) static int __cdecl Hooked(int)
{
	__asm {
		mov  eax, [esp + 4]
		add  eax, 1000
		ret
	}
}

struct Log { uint32_t calls, lastEax; const uint32_t *block; };

static void __fastcall Callback(Log *log)
{
	++log->calls;
	log->lastEax = log->block[0];
}

static void TestInProcess()
{
	uint8_t *const site = reinterpret_cast<uint8_t *>(&Hooked) + 4;
	if (reinterpret_cast<uint8_t *>(&Hooked)[0] == 0xE9u || site[0] != 0x05u) {
		Check(false, "the function under test has another shape");
		return;
	}
	auto *page = static_cast<uint8_t *>(VirtualAlloc(nullptr, 4096u, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
	auto *log  = reinterpret_cast<Log *>(page + 0x900u);
	log->block = reinterpret_cast<const uint32_t *>(page + 0x800u);
	const auto va = [](const void *p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); };
	const Writer w = Hook(va(page + 0x100u), va(log->block), va(log), va(reinterpret_cast<const void *>(&Callback)), "\x05\xE8\x03\x00\x00", 5, va(site + 5));
	std::memcpy(page + 0x100u, w.code.data(), w.code.size());
	DWORD old = 0u;
	VirtualProtect(site, 5u, PAGE_EXECUTE_READWRITE, &old);
	site[0] = 0xE9u;
	WriteRel32(site + 1, va(site + 5), va(page + 0x100u));
	VirtualProtect(site, 5u, old, &old);
	FlushInstructionCache(GetCurrentProcess(), nullptr, 0u);
	int (__cdecl *volatile call)(int) = &Hooked;
	Check(call(5) == 1005 && log->calls == 1u && log->lastEax == 5u, "the hook works before");
	Check(MoveHookStubsNow() == 1u, "one hook is moved");
	const uint32_t now = va(site + 5) + static_cast<uint32_t>(ReadRel32(site + 1));
	Check(site[0] == 0xE9u && now != va(page + 0x100u) && (now & ~0xFFFu) != va(page), "the jump leads to another page");
	std::memset(page + 0x100u, 0xCC, w.code.size()); // nothing may use the old code any more
	Check(call(7) == 1007 && log->calls == 2u && log->lastEax == 7u, "the hook works after");
	Check(MoveHookStubsNow() == 0u, "a moved hook is not moved again");
	Check(call(8) == 1008 && log->calls == 3u, "and still works");
}

int main()
{
	TestMove();
	TestFind();
	TestInProcess();
	std::printf("hook_stub failures=%d\n", g_failures);
	return g_failures ? 1 : 0;
}
