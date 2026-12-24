// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// The bank of a script sound must not depend on the precision of the FPU.
#include "sim/script_sound_bank.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <windows.h>

using namespace mc::sim;

int main()
{
	int failed = 0;
	const auto check = [&](bool ok, const char *what) { if (!ok) { ++failed; std::printf("FAILED: %s\n", what); } };

	const double product = static_cast<double>(121400 - 2000) * static_cast<double>(0.005f);
	check(std::floor(product) == 596.0, "in double precision the game's way misses the bank");
	check(static_cast<float>(product) == 597.0f, "in single precision it does not");

	// The patched piece between "mov eax, [esp+4]; add eax, -2000" and "add eax, 147; ret", as far apart as in the game.
	constexpr size_t kSkipped = 0x17u;
	const uint8_t head[] = { 0x8Bu, 0x44u, 0x24u, 0x04u, 0x05u, 0x30u, 0xF8u, 0xFFu, 0xFFu }, tail[] = { 0x05u, 0x93u, 0x00u, 0x00u, 0x00u, 0xC3u };
	auto *code = static_cast<uint8_t *>(VirtualAlloc(nullptr, 0x1000u, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
	if (!code) return 1;
	memset(code, 0xCC, 0x1000u);
	memcpy(code, head, sizeof(head));
	memcpy(code + sizeof(head), kScriptBankMathExact, sizeof(kScriptBankMathExact));
	memcpy(code + sizeof(head) + sizeof(kScriptBankMathExact) + kSkipped, tail, sizeof(tail));
	FlushInstructionCache(GetCurrentProcess(), code, 0x1000u);
	const auto bank = reinterpret_cast<int(__cdecl *)(int)>(code);
	int wrong = 0;
	for (int id = 2000; id < 200000; ++id) wrong += bank(id) != (id - 2000) / 200 + 147;
	check(wrong == 0, "every sound gets its own bank");
	check(bank(121400) == 744 && bank(121399) == 743 && bank(2000) == 147, "known sounds");
	VirtualFree(code, 0u, MEM_RELEASE);
	std::printf(failed ? "script sound bank: %d FAILED\n" : "script sound bank: OK\n", failed);
	return failed;
}
