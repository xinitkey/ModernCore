// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// The faster copy moves exactly the bytes asked for, at every length and every alignment.
#include "core/wide_copy.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
using namespace mc;

static int g_failures = 0;
static void Check(bool ok, const char *what)
{
	if (ok) return;
	++g_failures;
	std::printf("FAIL %s\n", what);
}

int main()
{
	std::vector<uint8_t> source(20000u), target(20000u), expected(20000u);
	for (size_t i = 0u; i < source.size(); ++i) source[i] = static_cast<uint8_t>(i * 31u + (i >> 8u));
	bool same = true;
	const auto one = [&](uint32_t from, uint32_t to, uint32_t size) {
		std::memset(target.data(), 0xEE, target.size());
		std::memset(expected.data(), 0xEE, expected.size());
		std::memcpy(expected.data() + to, source.data() + from, size);
		WideCopy(target.data() + to, source.data() + from, size);
		same = same && target == expected;
	};
	for (uint32_t size = 0u; size < 200u; ++size)
		for (uint32_t shift = 0u; shift < 9u; ++shift) one(shift, 8u - shift, size);
	for (uint32_t size = 4090u; size < 4100u; ++size) one(3u, 1u, size);
	one(1u, 0u, 19999u);
	Check(same, "the bytes asked for and no others");

	const std::vector<uint8_t> before = source;
	ReadPages(source.data(), 0u);
	ReadPages(source.data(), 20000u);
	Check(source == before, "reading the pages changes nothing");
	std::memset(target.data(), 0xEE, target.size());
	WritePages(target.data() + 5u, 0u);
	Check(target[5] == 0xEEu, "no pages, no write");
	WritePages(target.data() + 5u, 8192u);
	uint32_t written = 0u;
	for (const uint8_t b : target) written += b == 0u ? 1u : 0u;
	Check(written == 3u && target[5] == 0u && target[4101] == 0u && target[8196] == 0u, "one byte of every page and the last one");
	std::printf("wide_copy failures=%d\n", g_failures);
	return g_failures ? 1 : 0;
}
