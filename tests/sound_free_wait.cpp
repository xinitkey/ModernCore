// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "../src/sim/sound_free_wait_policy.h"

#include <stdio.h>
#include <vector>

using namespace mc::sim;

namespace {

int g_failures = 0;

void Check(bool ok, const char *what)
{
	if (ok) return;
	++g_failures;
	printf("  FAILED: %s\n", what);
}

const uint8_t kSite[] = { 0x8B, 0x46, 0x20, 0xF7, 0xD8, 0x1B, 0xC0, 0x83, 0xE0, 0x1C, 0x83, 0xC0, 0x02,
                          0x03, 0xC8, 0x3B, 0xCB, 0x7E, 0x07, 0x51, 0xFF, 0x15, 0x90, 0xE0, 0x02, 0x10 };

std::vector<uint8_t> Code(size_t size, std::initializer_list<size_t> at)
{
	std::vector<uint8_t> code(size, uint8_t{ 0x8B }); // the first byte of the place, everywhere
	for (const size_t a : at) memcpy(code.data() + a, kSite, sizeof(kSite));
	return code;
}

} // namespace

int main()
{
	const auto one = Code(4096u, { 1000u });
	Check(FindSoundFreeSleep(one.data(), one.size()) == 1020u, "the call of Sleep is found");
	Check(one[1020] == 0xFFu && one[1021] == 0x15u, "it is the call");
	const auto end = Code(4096u, { 4096u - sizeof(kSite) });
	Check(FindSoundFreeSleep(end.data(), end.size()) == 4096u - 6u, "also at the very end");
	Check(FindSoundFreeSleep(end.data(), end.size() - 1u) == kNoSoundFreeSleep, "not when its address is cut off");
	const auto two = Code(4096u, { 100u, 2000u });
	Check(FindSoundFreeSleep(two.data(), two.size()) == kNoSoundFreeSleep, "two places are one too many");
	const auto none = Code(4096u, {});
	Check(FindSoundFreeSleep(none.data(), none.size()) == kNoSoundFreeSleep, "other code is left alone");
	auto other = one;
	other[1009] = 0x3Cu; // a version that waits longer
	Check(FindSoundFreeSleep(other.data(), other.size()) == kNoSoundFreeSleep, "another wait is left alone");
	Check(FindSoundFreeSleep(nullptr, 4096u) == kNoSoundFreeSleep && FindSoundFreeSleep(one.data(), 8u) == kNoSoundFreeSleep, "nothing to look at");

	Check(ShortSoundFreeWait(30u) == 4u, "used by another thread just now");
	Check(ShortSoundFreeWait(27u) == 1u, "3 ms ago");
	Check(ShortSoundFreeWait(26u) == 0u && ShortSoundFreeWait(3u) == 0u, "4 ms ago and more");
	Check(ShortSoundFreeWait(2u) == 2u && ShortSoundFreeWait(1u) == 1u, "a decoded sound waits as before");
	Check(ShortSoundFreeWait(31u) == 31u && ShortSoundFreeWait(1000u) == 1000u, "an unknown wait stays");
	printf("Sound free wait: %s\n", g_failures == 0 ? "PASS" : "FAIL");
	return g_failures != 0;
}
