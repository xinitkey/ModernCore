// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "sim/other_bytes.h"
#include <cstdio>
#include <cstring>

using mc::sim::OtherBytes;

static int failures;
static void Check(bool value, const char *message)
{
	if (!value) { ++failures; std::printf("FAIL %s\n", message); }
}

int main()
{
	const uint8_t expected[4] = { 0x83, 0xF9, 0x1E, 0x00 };
	const uint8_t wider[4]    = { 0x83, 0xF9, 0x3C, 0x00 };
	const uint8_t last[4]     = { 0x83, 0xF9, 0x1E, 0xE9 };
	OtherBytes o;
	Check(!o.Describe(expected, expected, 4u) && !std::strcmp(o.text, "83 F9 1E 00"), "the same bytes are nothing to tell");
	Check(o.Describe(wider, expected, 4u) && !std::strcmp(o.text, "83 F9 3C*00"), "the byte that differs is marked");
	Check(o.Describe(last, expected, 4u) && !std::strcmp(o.text, "83 F9 1E E9*"), "the last one too");
	Check(!o.Describe(expected, expected, 0u) && !o.text[0], "no bytes, no text");
	uint8_t many[64] = {}, zero[64] = {};
	many[63] = 1u;
	Check(!o.Describe(many, zero, 64u) && std::strlen(o.text) == OtherBytes::kMost * 3u - 1u, "a long run is cut, not written past the end");
	many[OtherBytes::kMost - 1u] = 0xFFu;
	Check(o.Describe(many, zero, 64u) && std::strlen(o.text) == OtherBytes::kMost * 3u, "a full line still ends");
	if (!failures) std::puts("Other bytes: PASS");
	return failures ? 1 : 0;
}
