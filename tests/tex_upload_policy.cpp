// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Which pictures take the way over staging textures, and which sources are refused.
#include "gfx/tex_upload_policy.h"
#include <cstdint>
#include <cstdio>
using namespace mc::gfx;

static int g_failures = 0;
static void Check(bool ok, const char *what)
{
	if (ok) return;
	++g_failures;
	std::printf("FAIL %s\n", what);
}

int main()
{
	constexpr uint64_t kLarge = 512u * 256u * 4u;
	Check(UploadThroughStaging(false, true, false, false, kLarge, 512u, 256u), "a large picture on an ordinary driver");
	Check(!UploadThroughStaging(false, true, false, true, kLarge, 512u, 256u), "never with DXMT");
	Check(!UploadThroughStaging(false, true, true, false, kLarge, 512u, 256u), "nor on a virtual GPU");
	Check(!UploadThroughStaging(true, true, false, false, kLarge, 512u, 256u), "nor compressed");
	Check(!UploadThroughStaging(false, false, false, false, kLarge, 512u, 256u), "nor in another format");
	Check(!UploadThroughStaging(false, true, false, false, 65535u, 128u, 127u), "nor a small one");
	Check(UploadThroughStaging(false, true, false, false, 65536u, 128u, 128u), "the smallest large one");
	Check(!UploadThroughStaging(false, true, false, false, kLarge, 4097u, 256u), "nor one beyond the ring");

	Check(UploadSourceFits(0x10000u, 2048u, 2048u, 256u), "an ordinary source");
	Check(!UploadSourceFits(0x10000u, 2047u, 2048u, 256u), "rows on top of each other");
	Check(!UploadSourceFits(0x10000u, 2048u, 2048u, 0u), "no rows");
	Check(UploadSourceFits(UINTPTR_MAX - 4095u, 2048u, 2048u, 2u), "up to the last byte");
	Check(!UploadSourceFits(UINTPTR_MAX - 4094u, 2048u, 2048u, 2u), "one byte beyond");
	std::printf("tex_upload_policy failures=%d\n", g_failures);
	return g_failures ? 1 : 0;
}
