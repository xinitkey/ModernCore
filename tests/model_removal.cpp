// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// The model table is read from the running code of CStreaming::RemoveModel.
#include "sim/model_removal_policy.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
using namespace mc::sim;

static int g_failures = 0;
static void Check(bool ok, const char *what)
{
	if (ok) return;
	++g_failures;
	std::printf("FAIL %s\n", what);
}

// Only the bytes the reader looks at.
static std::vector<uint8_t> Code(uint32_t table, uint32_t firstTxd)
{
	std::vector<uint8_t> code(0x190u, 0x90);
	std::memcpy(&code[0x05], "\x57\x8D\x3C\xB6\xC1\xE7\x02\x8A\x87", 9);
	std::memcpy(&code[0x0E], &table, 4);
	std::memcpy(&code[0x12], "\x84\xC0", 2);
	std::memcpy(&code[0x26], "\x81\xFE", 2);
	std::memcpy(&code[0x28], &firstTxd, 4);
	return code;
}

int main()
{
	const RemoveModelSite stock = ReadRemoveModelSite(Code(0x8E4CD0u, 20000u).data());
	Check(stock.stateTable == 0x8E4CD0u && stock.firstTxd == 20000u, "the stock layout");
	auto hooked = Code(0x12345670u, 26000u);
	std::memcpy(&hooked[0], "\xE9\x01\x02\x03\x04", 5);
	const RemoveModelSite moved = ReadRemoveModelSite(hooked.data());
	Check(moved.stateTable == 0x12345670u && moved.firstTxd == 26000u, "a moved table behind another module's jump");
	constexpr size_t kLooked[] = { 0x05, 0x0C, 0x12, 0x26 };
	for (const size_t at : kLooked) {
		auto bad = Code(0x8E4CD0u, 20000u);
		bad[at] ^= 0x40u;
		Check(ReadRemoveModelSite(bad.data()).stateTable == 0u, "changed code is refused");
	}
	std::printf("model_removal failures=%d\n", g_failures);
	return g_failures ? 1 : 0;
}
