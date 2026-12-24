// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>

namespace mc::sim {

// A script sound from 2000 on is bank (id - 2000) / 200 + 147, sound (id - 2000) % 200. The game gets the bank by multiplying with
// 0.005f, which is a little less than 1/200, and rounding down. Direct3D 9 normally leaves the FPU in single precision, where the
// product of a multiple of 200 rounds up to the whole number. This mod asks for D3DCREATE_FPU_PRESERVE, and in double precision the
// first sound of some banks comes from the bank before: Arizona's engine start (121400) became the endless acceleration of a car.
inline constexpr uintptr_t kScriptBankMath        = 0x004D9D3Du; // eax = id - 2000, continues at 0x4D9D5E with the quotient in eax
inline constexpr uint8_t   kScriptBankMathGame[]  = { 0x89u, 0x44u, 0x24u, 0x08u, 0xDBu, 0x44u, 0x24u, 0x08u, 0x83u, 0xECu };
inline constexpr uint8_t   kScriptBankMathExact[] = {
	0x99u,                               // cdq
	0xB9u, 0xC8u, 0x00u, 0x00u, 0x00u,   // mov ecx, 200
	0xF7u, 0xF9u,                        // idiv ecx
	0xEBu, 0x17u,                        // jmp 0x4D9D5E
};
static_assert(sizeof(kScriptBankMathGame) == sizeof(kScriptBankMathExact));

bool InstallExactScriptSoundBank();

} // namespace mc::sim
