// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Moves one function of the game to another place. Plain byte work, so it can be tested without the game.
#pragma once

#include <stdint.h>
#include <string.h>

namespace mc::sim {

inline constexpr uint32_t kMaxCodeSize = 4096u;
inline constexpr uint32_t kCallSize    = 5u;
inline constexpr uint32_t kNoSoftCall  = UINT32_MAX;
inline constexpr uint32_t kStoreSize   = 6u;

// The one place of a function that another module blanks out and puts back: a call, or a store of six bytes.
struct SoftSpot {
	uint32_t       at    = kNoSoftCall;
	const uint8_t *store = nullptr; // the store as it is when it is there, nullptr for a call

	constexpr SoftSpot() = default;
	constexpr SoftSpot(uint32_t callAt, const uint8_t *storeBytes = nullptr) : at(callAt), store(storeBytes) {}
	uint32_t Size() const { return store ? kStoreSize : kCallSize; }
	bool     Any() const { return at != kNoSoftCall; }
};

namespace code_detail {

inline constexpr uint32_t kModRm = 1u, kImm8 = 2u, kImm16 = 4u, kImmFull = 8u, kAddr32 = 16u, kUnknown = 32u;

inline uint32_t OperandsOfPlain(uint8_t op)
{
	if (op < 0x40u) {
		const uint32_t low = op & 7u;
		return low < 4u ? kModRm : low == 4u ? kImm8 : low == 5u ? kImmFull : 0u;
	}
	if (op < 0x62u) return 0u;
	if (op == 0x68u || op == 0xA9u || (op >= 0xB8u && op <= 0xBFu)) return kImmFull;
	if (op == 0x69u || op == 0x81u || op == 0xC7u) return kModRm | kImmFull;
	if (op == 0x6Bu || op == 0x80u || op == 0x82u || op == 0x83u || op == 0xC0u || op == 0xC1u || op == 0xC6u) return kModRm | kImm8;
	if (op == 0x6Au || op == 0xA8u || (op >= 0x70u && op <= 0x7Fu) || (op >= 0xB0u && op <= 0xB7u) ||
	    (op >= 0xE0u && op <= 0xE3u) || op == 0xEBu) return kImm8;
	if ((op >= 0x84u && op <= 0x8Fu) || (op >= 0xD0u && op <= 0xD3u) || (op >= 0xD8u && op <= 0xDFu) ||
	    op == 0xF6u || op == 0xF7u || op == 0xFEu || op == 0xFFu) return kModRm;
	if (op >= 0xA0u && op <= 0xA3u) return kAddr32;
	if (op == 0xE8u || op == 0xE9u) return kAddr32;
	if (op == 0xC2u) return kImm16;
	if ((op >= 0x90u && op <= 0x99u) || (op >= 0x9Bu && op <= 0x9Fu) || (op >= 0xA4u && op <= 0xAFu) ||
	    op == 0xC3u || op == 0xC9u || op == 0xCCu || op == 0xF5u || (op >= 0xF8u && op <= 0xFDu)) return 0u;
	return kUnknown;
}

inline uint32_t OperandsOfTwoByte(uint8_t op)
{
	if (op >= 0x80u && op <= 0x8Fu) return kAddr32;
	if (op == 0x31u || op == 0x77u || op == 0xA2u || (op >= 0xC8u && op <= 0xCFu)) return 0u;
	if ((op >= 0x70u && op <= 0x73u) || op == 0xA4u || op == 0xACu || op == 0xBAu || op == 0xC2u ||
	    (op >= 0xC4u && op <= 0xC6u)) return kModRm | kImm8;
	if ((op >= 0x10u && op <= 0x17u) || op == 0x1Fu || (op >= 0x28u && op <= 0x2Fu) || (op >= 0x40u && op <= 0x6Fu) ||
	    (op >= 0x74u && op <= 0x76u) || op == 0x7Eu || op == 0x7Fu || (op >= 0x90u && op <= 0x9Fu) ||
	    op == 0xA3u || op == 0xA5u || op == 0xABu || op == 0xADu || op == 0xAFu || op == 0xB0u || op == 0xB1u || op == 0xB3u ||
	    op == 0xB6u || op == 0xB7u || (op >= 0xBBu && op <= 0xC1u) || (op >= 0xD0u && op <= 0xFEu)) return kModRm;
	return kUnknown;
}

} // namespace code_detail

struct Instruction {
	uint32_t length   = 0u; // 0: not one we know
	uint32_t opcodeAt = 0u;
	uint8_t  opcode   = 0u; // the second byte of a two-byte opcode
	bool     twoByte  = false;
	uint8_t  modRm    = 0u;
};

inline Instruction DecodeInstruction(const uint8_t *p, uint32_t avail)
{
	using namespace code_detail;
	Instruction ins;
	uint32_t    at      = 0u;
	bool        shortOp = false;
	for (; at < avail; ++at) {
		const uint8_t b = p[at];
		if (b == 0x66u) shortOp = true;
		else if (b != 0x26u && b != 0x2Eu && b != 0x36u && b != 0x3Eu && b != 0x64u && b != 0x65u && b != 0xF0u && b != 0xF2u && b != 0xF3u) break;
	}
	if (at >= avail || at > 4u) return ins;
	uint8_t op = p[at];
	if (op == 0x0Fu) {
		if (++at >= avail) return ins;
		op          = p[at];
		ins.twoByte = true;
	}
	ins.opcodeAt = at;
	ins.opcode   = op;
	const uint32_t what = ins.twoByte ? OperandsOfTwoByte(op) : OperandsOfPlain(op);
	if (what == kUnknown || (shortOp && what == kAddr32 && !(op >= 0xA0u && op <= 0xA3u))) return ins;
	++at;
	uint32_t imm = (what & kImm8) ? 1u : (what & kImm16) ? 2u : (what & kAddr32) ? 4u : (what & kImmFull) ? (shortOp ? 2u : 4u) : 0u;
	if (what & kModRm) {
		if (at >= avail) return ins;
		ins.modRm = p[at++];
		const uint32_t mod = ins.modRm >> 6u, rm = ins.modRm & 7u, reg = (ins.modRm >> 3u) & 7u;
		uint32_t disp = mod == 1u ? 1u : mod == 2u ? 4u : 0u;
		if (mod != 3u && rm == 4u) {
			if (at >= avail) return ins;
			if (mod == 0u && (p[at] & 7u) == 5u) disp = 4u;
			++at;
		} else if (mod == 0u && rm == 5u) {
			disp = 4u;
		}
		at += disp;
		if (!ins.twoByte && reg < 2u && (op == 0xF6u || op == 0xF7u)) imm = op == 0xF6u ? 1u : shortOp ? 2u : 4u;
	}
	at += imm;
	if (at <= avail) ins.length = at;
	return ins;
}

enum class CopyResult : uint8_t { Ok, BadSize, UnknownInstruction, OverlappingInstructions, ShortJumpOut, RunsPastTheEnd, TooManyBranches };

struct CopyReport {
	CopyResult result       = CopyResult::BadSize;
	uint32_t   offset       = 0u; // where it stopped, or the end of the last instruction reached
	uint32_t   instructions = 0u;
	uint32_t   moved        = 0u; // calls and jumps that had to be pointed again
	uint32_t   leaves       = 0u; // address of a jump out of the function that was left as it is, the last one
};

inline int32_t ReadRel32(const uint8_t *p) { int32_t v; memcpy(&v, p, 4u); return v; }
inline void    WriteRel32(uint8_t *p, uint32_t from, uint32_t to) { const uint32_t v = to - from; memcpy(p, &v, 4u); }

inline constexpr uint32_t kMaxInsertSize = 128u;
inline constexpr uint32_t kMaxInserts    = 4u;

// Code of another module that a jump in the function leads to and that comes back into the function, as the limit adjuster
// does with "push address; ret". Left where it is it would return to the original and the rest would run there.
struct CodeInsert {
	uint32_t from = 0u, size = 0u;
	uint8_t  taken[kMaxInsertSize]{};
};

struct InsertRoom {
	const uint8_t *(*read)(uint32_t va, uint32_t bytes) = nullptr; // nullptr when that much cannot be read there
	uint8_t       *dst   = nullptr; // room for kMaxInserts of kMaxInsertSize bytes each
	uint32_t       dstVa = 0u, count = 0u;
	uint32_t (*place)(uint32_t va) = nullptr; // where the function at va runs now
	CodeInsert     inserts[kMaxInserts]{};
};

// Copies one insert. comesBack(offset) is told every place of the function it returns to. False: leave it where it is.
template <class ComesBack>
inline bool CopyInsert(const uint8_t *src, uint32_t srcVa, uint32_t funcVa, uint32_t funcSize, uint32_t funcDstVa,
                       uint8_t *dst, uint32_t dstVa, uint32_t &size, const ComesBack &comesBack)
{
	bool     seen[kMaxInsertSize] = {}, inside[kMaxInsertSize] = {}, returns = false;
	uint32_t open[16], openCount = 0u, end = 0u;
	open[openCount++] = 0u;
	memcpy(dst, src, kMaxInsertSize);
	while (openCount) {
		uint32_t at = open[--openCount];
		for (;;) {
			if (at >= kMaxInsertSize) return false;
			if (seen[at]) break;
			const Instruction ins = DecodeInstruction(src + at, kMaxInsertSize - at);
			if (!ins.length) return false;
			for (uint32_t i = 0u; i < ins.length; ++i) {
				if (inside[at + i]) return false;
				inside[at + i] = true;
			}
			seen[at] = true;
			const uint32_t next = at + ins.length;
			if (next > end) end = next;
			const uint8_t op = ins.opcode;
			if (!ins.twoByte && op == 0x68u && ins.length == kCallSize && next < kMaxInsertSize && src[next] == 0xC3u) {
				const uint32_t back = static_cast<uint32_t>(ReadRel32(src + at + 1u)) - funcVa;
				if (back >= funcSize || inside[next]) return false;
				dst[at] = 0xE9u;
				WriteRel32(dst + at + 1u, dstVa + next, funcDstVa + back);
				seen[next] = inside[next] = returns = true;
				if (next + 1u > end) end = next + 1u;
				if (!comesBack(back)) return false;
				break;
			}
			const bool jcc32 = ins.twoByte && op >= 0x80u && op <= 0x8Fu;
			const bool rel32 = jcc32 || (!ins.twoByte && (op == 0xE8u || op == 0xE9u));
			const bool rel8  = !ins.twoByte && ((op >= 0x70u && op <= 0x7Fu) || (op >= 0xE0u && op <= 0xE3u) || op == 0xEBu);
			if (rel32 || rel8) {
				const uint32_t target = next + static_cast<uint32_t>(rel32 ? ReadRel32(src + next - 4u) : static_cast<int8_t>(src[next - 1u]));
				const uint32_t back   = srcVa + target - funcVa;
				if (op == 0xE8u && !ins.twoByte) {
					WriteRel32(dst + next - 4u, dstVa + next, srcVa + target);
				} else if (target < kMaxInsertSize) {
					if (openCount == sizeof(open) / sizeof(open[0])) return false;
					open[openCount++] = target;
				} else if (rel8) {
					return false;
				} else if (back < funcSize) {
					WriteRel32(dst + next - 4u, dstVa + next, funcDstVa + back);
					returns = true;
					if (!comesBack(back)) return false;
				} else {
					WriteRel32(dst + next - 4u, dstVa + next, srcVa + target);
				}
			}
			// A jump through a variable may come back anywhere, a plain return ends the function as it did before.
			if (!ins.twoByte && op == 0xFFu && ((ins.modRm >> 3u) & 6u) == 4u) return false;
			if (!ins.twoByte && (op == 0xE9u || op == 0xEBu || op == 0xC3u || op == 0xC2u || op == 0xCCu)) break;
			at = next;
		}
	}
	size = end;
	return returns;
}

// Copies the function at src (running at srcVa) so that it runs at dstVa. Follows the branches from the entry instead of
// reading straight on: a jump that a mod wrote over half of an instruction leaves bytes behind that are not code.
// The call or store at `soft` becomes a call of softStub, which decides at run time.
inline CopyReport CopyCode(const uint8_t *src, uint32_t srcVa, uint32_t size, SoftSpot soft, uint8_t *dst, uint32_t dstVa, uint32_t softStub,
                           InsertRoom *room = nullptr)
{
	CopyReport report;
	if (!src || !dst || !size || size > kMaxCodeSize || (soft.Any() && soft.at + soft.Size() > size)) return report;
	enum : uint8_t { kUnseen, kStart, kInside };
	uint8_t  seen[kMaxCodeSize] = {};
	uint16_t open[512];
	uint32_t openCount = 0u, end = 0u;
	open[openCount++] = 0u;
	memcpy(dst, src, size);
	const auto stop = [&](CopyResult r, uint32_t at) { report.result = r; report.offset = at; return report; };
	const auto takeInsert = [&](uint32_t va) -> uint32_t {
		if (!room || !room->read || room->count == kMaxInserts) return 0u;
		const uint8_t *code = room->read(va, kMaxInsertSize);
		for (uint32_t hops = 0u; code && code[0] == 0xE9u && hops < 4u; ++hops) {
			va += kCallSize + static_cast<uint32_t>(ReadRel32(code + 1u));
			code = room->read(va, kMaxInsertSize);
		}
		if (!code) return 0u;
		const uint32_t openBefore = openCount, at = room->count * kMaxInsertSize;
		CodeInsert    &insert     = room->inserts[room->count];
		const auto     comesBack  = [&](uint32_t offset) {
			if (openCount == sizeof(open) / sizeof(open[0])) return false;
			open[openCount++] = static_cast<uint16_t>(offset);
			return true;
		};
		if (!CopyInsert(code, va, srcVa, size, dstVa, room->dst + at, room->dstVa + at, insert.size, comesBack)) {
			openCount = openBefore;
			return 0u;
		}
		insert.from = va;
		memcpy(insert.taken, code, insert.size);
		++room->count;
		return room->dstVa + at;
	};
	while (openCount) {
		uint32_t at = open[--openCount];
		for (;;) {
			if (at >= size) return stop(CopyResult::RunsPastTheEnd, at);
			if (seen[at] == kStart) break;
			const bool        isSoft = at == soft.at;
			const Instruction ins    = isSoft ? Instruction{} : DecodeInstruction(src + at, size - at);
			const uint32_t    length = isSoft ? soft.Size() : ins.length;
			if (!length) return stop(CopyResult::UnknownInstruction, at);
			for (uint32_t i = 0u; i < length; ++i)
				if (seen[at + i] != kUnseen) return stop(CopyResult::OverlappingInstructions, at);
			memset(seen + at, kInside, length);
			seen[at] = kStart;
			++report.instructions;
			const uint32_t next = at + length;
			if (next > end) end = next;
			if (isSoft) {
				dst[at] = 0xE8u;
				WriteRel32(dst + at + 1u, dstVa + at + kCallSize, softStub);
				if (soft.store) dst[at + kCallSize] = 0x90u;
				at = next;
				continue;
			}
			const uint8_t op     = ins.opcode;
			const bool    jcc32  = ins.twoByte && op >= 0x80u && op <= 0x8Fu;
			const bool    rel32  = jcc32 || (!ins.twoByte && (op == 0xE8u || op == 0xE9u));
			const bool    rel8   = !ins.twoByte && ((op >= 0x70u && op <= 0x7Fu) || (op >= 0xE0u && op <= 0xE3u) || op == 0xEBu);
			if (rel32 || rel8) {
				const int32_t  rel    = rel32 ? ReadRel32(src + next - 4u) : static_cast<int8_t>(src[next - 1u]);
				const uint32_t target = next + static_cast<uint32_t>(rel);
				if (target < size) {
					if (op != 0xE8u || ins.twoByte) {
						if (openCount == sizeof(open) / sizeof(open[0])) return stop(CopyResult::TooManyBranches, at);
						open[openCount++] = static_cast<uint16_t>(target);
					}
				} else if (rel8) {
					return stop(CopyResult::ShortJumpOut, at);
				} else {
					uint32_t to = srcVa + target;
					if (op == 0xE9u && !ins.twoByte) {
						const uint32_t insert = takeInsert(to);
						if (insert) to = insert;
						else report.leaves = srcVa + at;
					}
					if (op == 0xE8u && !ins.twoByte && room && room->place) to = room->place(to);
					WriteRel32(dst + next - 4u, dstVa + next, to);
					++report.moved;
				}
			}
			const bool leaves = !ins.twoByte && (op == 0xE9u || op == 0xEBu || op == 0xC3u || op == 0xC2u || op == 0xCCu ||
			                                     (op == 0xFFu && ((ins.modRm >> 3u) & 6u) == 4u));
			if (leaves) break;
			at = next;
		}
	}
	return stop(CopyResult::Ok, end);
}

// First whole instructions that make room for a jump, 0 when that cannot be told.
inline uint32_t RoomForJump(const uint8_t *code, uint32_t avail)
{
	uint32_t at = 0u;
	while (at < kCallSize) {
		const Instruction ins = DecodeInstruction(code + at, avail - at);
		const bool        rel8 = !ins.twoByte && ((ins.opcode >= 0x70u && ins.opcode <= 0x7Fu) || (ins.opcode >= 0xE0u && ins.opcode <= 0xE3u) || ins.opcode == 0xEBu);
		if (!ins.length || rel8 || ins.opcode == 0xE9u || ins.opcode == 0xC3u || ins.opcode == 0xC2u) return 0u;
		at += ins.length;
	}
	return at;
}

// The original keeps working behind the jump that replaces its first instructions: those instructions, then a jump to the rest.
// Writes head + kCallSize bytes.
inline void MoveHead(const uint8_t *src, uint32_t srcVa, uint32_t head, uint8_t *dst, uint32_t dstVa)
{
	memcpy(dst, src, head);
	for (uint32_t at = 0u; at < head;) {
		const Instruction ins  = DecodeInstruction(src + at, head - at);
		if (!ins.length) break;
		const uint32_t next = at + ins.length;
		if ((ins.twoByte && ins.opcode >= 0x80u && ins.opcode <= 0x8Fu) || (!ins.twoByte && ins.opcode == 0xE8u))
			WriteRel32(dst + next - 4u, dstVa + next, srcVa + next + static_cast<uint32_t>(ReadRel32(src + next - 4u)));
		at = next;
	}
	dst[head] = 0xE9u;
	WriteRel32(dst + head + 1u, dstVa + head + kCallSize, srcVa + head);
}

inline constexpr uint32_t kThunkRoom = 64u; // enough for either piece below

// Where the soft call of a copy goes: skipped while the original has it blanked out, else to wherever the original points it now.
inline void EmitSoftCall(uint8_t *p, uint32_t site)
{
	const uint32_t operand = site + 1u, next = site + kCallSize;
	uint32_t       n       = 0u;
	p[n++] = 0x80u; p[n++] = 0x3Du; memcpy(p + n, &site, 4u); n += 4u; p[n++] = 0xE8u; // cmp byte ptr [site], E8h
	p[n++] = 0x75u; p[n++] = 0x0Cu;                                                    // jne ret
	p[n++] = 0xA1u; memcpy(p + n, &operand, 4u); n += 4u;                              // mov eax, [site + 1]
	p[n++] = 0x05u; memcpy(p + n, &next, 4u); n += 4u;                                 // add eax, site + 5
	p[n++] = 0xFFu; p[n++] = 0xE0u;                                                    // jmp eax
	p[n]   = 0xC3u;                                                                    // ret
}

// Where the soft store of a copy goes: done while the original has it in place. Changes the flags, so it only fits a store
// whose flags nobody reads.
inline void EmitSoftStore(uint8_t *p, uint32_t site, const uint8_t *store)
{
	uint32_t n = 0u;
	p[n++] = 0x66u; p[n++] = 0x81u; p[n++] = 0x3Du; memcpy(p + n, &site, 4u); n += 4u; // cmp word ptr [site],
	p[n++] = store[0]; p[n++] = store[1];                                              //     its first two bytes
	p[n++] = 0x75u; p[n++] = static_cast<uint8_t>(kStoreSize);                         // jne ret
	memcpy(p + n, store, kStoreSize); n += kStoreSize;
	p[n] = 0xC3u;                                                                      // ret
}

// Runs in place of the function's first instructions: asks pick(arg) where to go on. Keeps ecx and edx, eax holds nothing yet.
inline void EmitEntry(uint8_t *p, uint32_t va, uint32_t arg, uint32_t pick)
{
	uint32_t n = 0u;
	p[n++] = 0x51u;                                         // push ecx
	p[n++] = 0x52u;                                         // push edx
	p[n++] = 0x68u; memcpy(p + n, &arg, 4u); n += 4u;       // push arg
	p[n++] = 0xE8u; WriteRel32(p + n, va + n + 4u, pick); n += 4u; // call pick
	p[n++] = 0x83u; p[n++] = 0xC4u; p[n++] = 0x04u;         // add esp, 4
	p[n++] = 0x5Au;                                         // pop edx
	p[n++] = 0x59u;                                         // pop ecx
	p[n++] = 0xFFu; p[n]   = 0xE0u;                         // jmp eax
}

// Another module blanks the soft call out and puts it back around every use, both forms are the code we copied.
inline bool IsSoftCallKnown(const uint8_t *call)
{
	static constexpr uint8_t kBlank[kCallSize] = { 0x90u, 0x90u, 0x90u, 0x90u, 0x90u };
	return call[0] == 0xE8u || memcmp(call, kBlank, kCallSize) == 0;
}

inline bool IsSoftKnown(const uint8_t *spot, const SoftSpot &soft)
{
	static constexpr uint8_t kBlank[kStoreSize] = { 0x90u, 0x90u, 0x90u, 0x90u, 0x90u, 0x90u };
	if (!soft.store) return IsSoftCallKnown(spot);
	return memcmp(spot, soft.store, kStoreSize) == 0 || memcmp(spot, kBlank, kStoreSize) == 0;
}

// Another module may also put a jump there for good. Then nothing is special about the spot any more: the jump is followed or
// left like every other one, and what stands there has to stay the same.
inline SoftSpot SoftSpotNow(const uint8_t *live, const SoftSpot &soft)
{
	return soft.store && live[soft.at] == 0xE9u ? SoftSpot{} : soft;
}

// True while the live function is the one that was copied. The head holds our own jump and is left out.
inline bool IsSameCode(const uint8_t *live, const uint8_t *copied, uint32_t size, uint32_t head, SoftSpot soft)
{
	if (!soft.Any()) return memcmp(live + head, copied + head, size - head) == 0;
	const uint32_t after = soft.at + soft.Size();
	return IsSoftKnown(live + soft.at, soft) && memcmp(live + head, copied + head, soft.at - head) == 0 &&
	       memcmp(live + after, copied + after, size - after) == 0;
}

// Tells a patch that stays from one that is put in for a moment.
class SettledChange {
public:
	static constexpr uint32_t kSettledCalls = 120u;
	static constexpr uint32_t kMaxRebuilds  = 8u;

	void Matched() { m_calls = 0u; }
	// `same`: the code is what it was at the previous mismatch. True when it is time to copy again.
	bool Differs(bool same)
	{
		m_calls = same ? m_calls + 1u : 1u;
		if (m_calls < kSettledCalls || m_rebuilds >= kMaxRebuilds) return false;
		m_calls = 0u;
		++m_rebuilds;
		return true;
	}

private:
	uint32_t m_calls = 0u, m_rebuilds = 0u;
};

} // namespace mc::sim
