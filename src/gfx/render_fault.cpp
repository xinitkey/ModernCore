// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "render_fault.h"

#include "../core/log.h"
#include "../core/sentinel.h"

#include <intrin.h>
#include <stdio.h>

namespace mc::gfx {

namespace {

constexpr DWORD kReadableCode = PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;

struct CodeRange {
	uintptr_t lo = 0u, hi = 0u;
	bool      code = false;

	bool Holds(uintptr_t v)
	{
		if (v >= lo && v < hi) return code;
		MEMORY_BASIC_INFORMATION mbi{};
		if (!VirtualQuery(reinterpret_cast<const void *>(v), &mbi, sizeof(mbi))) { lo = hi = 0u; return false; }
		lo   = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
		hi   = lo + mbi.RegionSize;
		code = mbi.State == MEM_COMMIT && (mbi.Protect & kReadableCode) != 0u && (mbi.Protect & PAGE_GUARD) == 0u;
		return code;
	}
};

// True when the bytes before a return address are a call.
bool FollowsCall(uintptr_t ret, uintptr_t lo)
{
	if (ret - lo < 7u) return false;
	const auto *p = reinterpret_cast<const uint8_t *>(ret);
	auto indirect = [&](int back) { return p[-back] == 0xFFu && (p[-back + 1] & 0x38u) == 0x10u; };
	return p[-5] == 0xE8u || indirect(2) || indirect(3) || indirect(4) || indirect(6) || indirect(7);
}

} // namespace

uintptr_t ImageOf(const void *addr)
{
	MEMORY_BASIC_INFORMATION mbi{};
	return addr && VirtualQuery(addr, &mbi, sizeof(mbi)) ? reinterpret_cast<uintptr_t>(mbi.AllocationBase) : 0u;
}

FaultOwner OwnerOfFault(const RenderFault &fault, uintptr_t metalDriverImage)
{
	const uintptr_t image = ImageOf(reinterpret_cast<const void *>(fault.address));
	if (!image) return FaultOwner::Other;
	if (image == ImageOf(reinterpret_cast<const void *>(&ImageOf))) return FaultOwner::ModernCore;
	return image == metalDriverImage ? FaultOwner::MetalDriver : FaultOwner::Other;
}

void CaptureRenderFault(const EXCEPTION_POINTERS *ep, RenderFault &out)
{
	out = {};
	if (!ep || !ep->ExceptionRecord || !ep->ContextRecord) return;
	const EXCEPTION_RECORD &rec = *ep->ExceptionRecord;
	const CONTEXT          &ctx = *ep->ContextRecord;
	out.code    = rec.ExceptionCode;
	out.address = reinterpret_cast<uintptr_t>(rec.ExceptionAddress);
	if (rec.NumberParameters >= 2u) {
		out.access = static_cast<DWORD>(rec.ExceptionInformation[0]);
		out.target = static_cast<uintptr_t>(rec.ExceptionInformation[1]);
	}
	out.eax = ctx.Eax; out.ebx = ctx.Ebx; out.ecx = ctx.Ecx; out.edx = ctx.Edx;
	out.esi = ctx.Esi; out.edi = ctx.Edi; out.ebp = ctx.Ebp; out.esp = ctx.Esp;
	if (out.code == EXCEPTION_STACK_OVERFLOW) return;

	const uintptr_t stackHi = __readfsdword(4), stackLo = __readfsdword(8);
	uintptr_t p = (static_cast<uintptr_t>(ctx.Esp) + 3u) & ~static_cast<uintptr_t>(3u);
	if (p < stackLo || p >= stackHi) return;
	const uintptr_t end = (stackHi - p > 16384u) ? p + 16384u : stackHi;
	CodeRange range;
	for (; p + 4u <= end && out.callerCount < RenderFault::kMaxCallers; p += 4u) {
		const uintptr_t v = *reinterpret_cast<const uintptr_t *>(p);
		if (v >= 0x10000u && range.Holds(v) && FollowsCall(v, range.lo)) out.callers[out.callerCount++] = v;
	}
}

void LogRenderFault(const RenderFault &f, const char *what)
{
	char at[MAX_PATH + 32] = {};
	AppendModForAddr(at, sizeof(at), f.address);
	LogError("RENDER_FAULT: code=0x%08lX at=%s %s=0x%08X %s freeVA=%uMB", f.code, at,
	         f.access == 1u ? "write" : f.access == 8u ? "execute" : "read", static_cast<unsigned>(f.target), what,
	         SentinelQueryFreeVaMB());
	LogError("RENDER_FAULT: eax=%08lX ebx=%08lX ecx=%08lX edx=%08lX esi=%08lX edi=%08lX ebp=%08lX esp=%08lX",
	         f.eax, f.ebx, f.ecx, f.edx, f.esi, f.edi, f.ebp, f.esp);
	for (uint32_t i = 0; i < f.callerCount; ++i) {
		AppendModForAddr(at, sizeof(at), f.callers[i]);
		LogError("RENDER_FAULT:   from %s", at);
	}
}

} // namespace mc::gfx
