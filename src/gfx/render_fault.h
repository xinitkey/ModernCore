// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include "render_fault_policy.h"

#include <windows.h>
#include <stdint.h>

namespace mc::gfx {

struct RenderFault {
	static constexpr uint32_t kMaxCallers = 14u;
	DWORD     code = 0u, access = 0u; // access: 0 read, 1 write, 8 execute
	uintptr_t address = 0u, target = 0u;
	DWORD     eax = 0u, ebx = 0u, ecx = 0u, edx = 0u, esi = 0u, edi = 0u, ebp = 0u, esp = 0u;
	uintptr_t callers[kMaxCallers] = {};
	uint32_t  callerCount = 0u;
};

// Runs in the exception filter, while the stack that failed is still there. Takes no locks and no memory.
void CaptureRenderFault(const EXCEPTION_POINTERS *ep, RenderFault &out);
void LogRenderFault(const RenderFault &fault, const char *what);

// Start of the module (or other allocation) that owns an address, 0 for none.
uintptr_t ImageOf(const void *addr);
FaultOwner OwnerOfFault(const RenderFault &fault, uintptr_t metalDriverImage);

} // namespace mc::gfx
