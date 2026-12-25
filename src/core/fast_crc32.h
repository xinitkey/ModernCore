// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <array>
#include <stdint.h>
#include <string.h>

namespace mc {

// The checksum of zlib and PNG, eight bytes at a time. The one in the game takes them one by one, 400 MB/s under Rosetta,
// and the pictures of Arizona RP go through it on the game thread. Same arguments and answers as crc32() of zlib.
using Crc32Tables = std::array<std::array<uint32_t, 256>, 8>;

constexpr Crc32Tables MakeCrc32Tables()
{
	Crc32Tables t{};
	for (uint32_t i = 0u; i < 256u; ++i) {
		uint32_t v = i;
		for (int bit = 0; bit < 8; ++bit) v = (v >> 1u) ^ ((v & 1u) ? 0xEDB88320u : 0u);
		t[0][i] = v;
	}
	for (uint32_t i = 0u; i < 256u; ++i)
		for (uint32_t k = 1u; k < 8u; ++k) t[k][i] = (t[k - 1u][i] >> 8u) ^ t[0][t[k - 1u][i] & 0xFFu];
	return t;
}

inline constexpr Crc32Tables kCrc32Tables = MakeCrc32Tables();

inline uint32_t FastCrc32(uint32_t crc, const uint8_t *data, uint32_t size)
{
	if (!data) return 0u;
	const Crc32Tables &t = kCrc32Tables;
	crc = ~crc;
	for (; size >= 8u; size -= 8u, data += 8) {
		uint32_t a = 0u, b = 0u;
		memcpy(&a, data, 4);
		memcpy(&b, data + 4, 4);
		a ^= crc;
		crc = t[7][a & 0xFFu] ^ t[6][(a >> 8u) & 0xFFu] ^ t[5][(a >> 16u) & 0xFFu] ^ t[4][a >> 24u] ^
		      t[3][b & 0xFFu] ^ t[2][(b >> 8u) & 0xFFu] ^ t[1][(b >> 16u) & 0xFFu] ^ t[0][b >> 24u];
	}
	for (; size > 0u; --size, ++data) crc = (crc >> 8u) ^ t[0][(crc ^ *data) & 0xFFu];
	return ~crc;
}

} // namespace mc
