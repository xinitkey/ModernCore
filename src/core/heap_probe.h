// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <windows.h>
#include <stddef.h>

namespace mc {

// How long the process heap takes for a block of this size, there and back. Wine keeps the free blocks of a size class in
// one list and walks it for every block above 16 KB, so this tells how long that list has become.
inline float ProbeHeapUs(size_t bytes)
{
	LARGE_INTEGER t0{}, t1{}, fq{};
	const HANDLE heap = GetProcessHeap();
	QueryPerformanceFrequency(&fq);
	QueryPerformanceCounter(&t0);
	void *const p = HeapAlloc(heap, 0, bytes);
	if (p) HeapFree(heap, 0, p);
	QueryPerformanceCounter(&t1);
	return p && fq.QuadPart > 0 ? static_cast<float>(static_cast<double>(t1.QuadPart - t0.QuadPart) * 1e6 / static_cast<double>(fq.QuadPart)) : -1.0f;
}

} // namespace mc
