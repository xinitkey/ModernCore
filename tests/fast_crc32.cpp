// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// The faster checksum gives the answers of the one it replaces.
#include "core/fast_crc32.h"
#include <cstdint>
#include <cstdio>
#include <vector>
using namespace mc;

static int g_failures = 0;
static void Check(bool ok, const char *what)
{
	if (ok) return;
	++g_failures;
	std::printf("FAIL %s\n", what);
}

static uint32_t OneByOne(uint32_t crc, const uint8_t *data, uint32_t size)
{
	crc = ~crc;
	for (uint32_t i = 0u; i < size; ++i) {
		crc ^= data[i];
		for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1u) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
	}
	return ~crc;
}

int main()
{
	const uint8_t digits[] = { '1', '2', '3', '4', '5', '6', '7', '8', '9' };
	const uint8_t end[]    = { 'I', 'E', 'N', 'D' };
	Check(FastCrc32(0u, digits, 9u) == 0xCBF43926u, "the known answer");
	Check(FastCrc32(0u, end, 4u) == 0xAE426082u, "the last block of every PNG");
	Check(FastCrc32(123u, nullptr, 0u) == 0u, "no data asks for the first value");
	Check(FastCrc32(123u, digits, 0u) == 123u, "nothing changes nothing");

	std::vector<uint8_t> data(4096u);
	uint32_t seed = 7u;
	for (uint8_t &b : data) b = static_cast<uint8_t>((seed = seed * 1664525u + 1013904223u) >> 24u);
	bool same = true, parts = true;
	for (uint32_t start = 0u; start < 9u; ++start)
		for (uint32_t size = 0u; size < 70u; ++size) same = same && FastCrc32(size, data.data() + start, size) == OneByOne(size, data.data() + start, size);
	const uint32_t whole = OneByOne(0u, data.data(), 4096u);
	same = same && FastCrc32(0u, data.data(), 4096u) == whole;
	for (uint32_t cut = 0u; cut <= 4096u; cut += 37u)
		parts = parts && FastCrc32(FastCrc32(0u, data.data(), cut), data.data() + cut, 4096u - cut) == whole;
	Check(same, "every length and start");
	Check(parts, "in two parts as in one");
	std::printf("fast_crc32 failures=%d\n", g_failures);
	return g_failures ? 1 : 0;
}
