// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include "code_copy_policy.h"

#include <stdint.h>
#include <string.h>

namespace mc::sim {

// Arizona's modules hook the game through small pieces of generated code that first store every register:
//   mov [block], eax; mov [block + 4], ecx; ... mov [block + 28], edi; ...; jmp back
// The code and the block both come from the heap and often share a page. Under Rosetta a write to a page with running
// code throws the translation of that page away: about 0.1 ms per call instead of 0.3 us, sometimes far more.
inline constexpr uint32_t kHookStubHead = 47u;  // the eight stores
inline constexpr uint32_t kMaxHookStub  = 512u;

// Address of the register block, or 0 when the code is not such a hook.
inline uint32_t HookStubBlock(const uint8_t *code)
{
	if (code[0] != 0xA3u) return 0u;
	uint32_t block = 0u;
	memcpy(&block, code + 1, 4);
	constexpr uint8_t kRegisters[] = { 0x0Du, 0x15u, 0x1Du, 0x25u, 0x2Du, 0x35u, 0x3Du };
	const uint8_t *p = code + 5;
	for (uint32_t i = 0u; i < sizeof(kRegisters); ++i, p += 6) {
		uint32_t to = 0u;
		memcpy(&to, p + 2, 4);
		if (p[0] != 0x89u || p[1] != kRegisters[i] || to != block + 4u * (i + 1u)) return 0u;
	}
	return block;
}

namespace hook_stub_detail {

inline bool IsRel32(const Instruction &ins)
{
	return ins.twoByte ? (ins.opcode >= 0x80u && ins.opcode <= 0x8Fu) : (ins.opcode == 0xE8u || ins.opcode == 0xE9u);
}

inline bool IsRel8(const Instruction &ins)
{
	return !ins.twoByte && ((ins.opcode >= 0x70u && ins.opcode <= 0x7Fu) || ins.opcode == 0xEBu ||
	                        (ins.opcode >= 0xE0u && ins.opcode <= 0xE3u));
}

inline bool EndsFlow(const Instruction &ins)
{
	if (ins.twoByte) return false;
	return ins.opcode == 0xE9u || ins.opcode == 0xEBu || ins.opcode == 0xC3u || ins.opcode == 0xC2u ||
	       (ins.opcode == 0xFFu && ((ins.modRm >> 3u) & 6u) == 4u);
}

// Where a branch goes, counted from the start of the code.
inline uint32_t BranchTarget(const uint8_t *code, uint32_t next, bool rel32)
{
	return next + static_cast<uint32_t>(rel32 ? ReadRel32(code + next - 4u) : static_cast<int8_t>(code[next - 1u]));
}

} // namespace hook_stub_detail

// Length of the hook code at `code`, 0 when it holds something unknown.
inline uint32_t HookStubSize(const uint8_t *code, uint32_t avail)
{
	using namespace hook_stub_detail;
	if (avail > kMaxHookStub) avail = kMaxHookStub;
	uint32_t at = 0u, furthest = 0u;
	while (at < avail) {
		const Instruction ins = DecodeInstruction(code + at, avail - at);
		if (!ins.length || (!ins.twoByte && ins.opcode == 0xCCu)) return 0u;
		at += ins.length;
		const bool rel32 = IsRel32(ins), call = !ins.twoByte && ins.opcode == 0xE8u;
		if ((rel32 && !call) || IsRel8(ins)) {
			const uint32_t target = BranchTarget(code, at, rel32);
			if (target < avail && target > furthest) furthest = target;
		}
		if (EndsFlow(ins) && at > furthest) return at; // a branch to `at` means the code goes on
	}
	return 0u;
}

// Copies hook code from srcVa to dstVa. Returns its length, or 0 when it cannot be moved.
inline uint32_t MoveHookStub(const uint8_t *src, uint32_t srcVa, uint32_t avail, uint8_t *dst, uint32_t dstVa)
{
	using namespace hook_stub_detail;
	const uint32_t size = HookStubSize(src, avail);
	if (!size) return 0u;
	memcpy(dst, src, size);
	for (uint32_t at = 0u; at < size;) {
		const Instruction ins  = DecodeInstruction(src + at, size - at);
		const uint32_t    next = at + ins.length;
		if (IsRel32(ins)) {
			const uint32_t target = BranchTarget(src, next, true);
			if (target >= size) WriteRel32(dst + next - 4u, dstVa + next, srcVa + target);
		} else if (IsRel8(ins)) {
			if (BranchTarget(src, next, false) >= size) return 0u;
		} else {
			for (uint32_t i = at + ins.opcodeAt + 1u; i + 4u <= next; ++i) {
				uint32_t value = 0u;
				memcpy(&value, src + i, 4);
				if (value - srcVa < size) return 0u; // it knows its own address
			}
		}
		at = next;
	}
	return size;
}

struct HookSite {
	uint32_t at   = 0u; // the call or jump in the hooked module
	uint32_t stub = 0u;
};

// Finds the calls and jumps in `code` (running at `va`) that lead to such hooks. `peek(address, size)` returns readable
// memory outside every module, or nullptr.
template<class Peek> uint32_t FindHookSites(const uint8_t *code, uint32_t va, uint32_t size, const Peek &peek, HookSite *out, uint32_t room)
{
	uint32_t count = 0u;
	for (uint32_t i = 0u; i + kCallSize <= size && count < room; ++i) {
		if ((code[i] & 0xFEu) != 0xE8u) continue;
		const uint32_t target = va + i + kCallSize + static_cast<uint32_t>(ReadRel32(code + i + 1u));
		if (target - va < size) continue;
		const uint8_t *stub = peek(target, kHookStubHead);
		if (stub && HookStubBlock(stub) != 0u) out[count++] = { va + i, target };
	}
	return count;
}

} // namespace mc::sim
