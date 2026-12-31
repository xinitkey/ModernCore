// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Asphalt is told from everything else by the names of the game's pictures.
#include "retained/road_names.h"
#include "gfx/block_lightness.h"
#include <cstdio>
#include <memory>
#include <vector>

int main()
{
	using namespace mc::retained;
	int fails = 0;
	for (const char *n : { "Tar_1line256HV", "roadnew4_256", "snpedtest1", "vegasroad1_256", "craproad1_LAe", "hiwayinside2_256", "ws_carpark2", "plaintarmac1",
	                       "sl_freew2road1", "crossing_law", "ny_25_roads_2", "nova_hs_asph_1", "sf_junction1", "parking1plain" })
		if (!IsAsphaltName(n)) { ++fails; std::printf("[FAIL] %s is asphalt\n", n); }
	for (const char *n : { "broadway92body256a", "sidewalk4_LAe", "grasstype4", "cj_road_sign1", "carparkwall12_256", "carparkdoor1_256", "noparking2_128", "hotring92tyre32",
	                       "desertgravelgrassroad", "dirtyredwall512", "pavroadx2pav", "ce_roadverge", "ws_railroad", "snowroad", "", "star_w_prop_1", "freeway92metal128", "ws_roadwarnings", "concretenewb256", "stripes_tar_dirt" })
		if (IsAsphaltName(n)) { ++fails; std::printf("[FAIL] %s is no asphalt\n", n); }
	const auto cache = std::make_unique<AsphaltCache>();
	if (!cache->Is(5u, "roadnew4_256", 120u) || !cache->Is(5u, "asked only once", 0u) || cache->Is(5u + 2048u, "wood", 90u) || !cache->Is(5u, "roadnew4_256", 90u)) {
		++fails; std::printf("[FAIL] the answers for pictures are mixed up\n");
	}
	// The winter maps: the same name with snow in the picture.
	if (cache->Is(7u, "roadnew4_256", 210u) || cache->Is(5u, "roadnew4_256", 230u)) { ++fails; std::printf("[FAIL] a snowy road is no asphalt\n"); }
	const auto picture = [](uint32_t block, uint16_t a, uint16_t b, size_t blocks) {
		std::vector<uint8_t> v(block * blocks, 0xFFu);
		for (size_t n = 0; n < blocks; ++n) {
			uint8_t *c = v.data() + n * block + block - 8u;
			c[0] = static_cast<uint8_t>(a); c[1] = static_cast<uint8_t>(a >> 8); c[2] = static_cast<uint8_t>(b); c[3] = static_cast<uint8_t>(b >> 8);
		}
		return mc::gfx::BlockLightness(v.data(), v.size(), block);
	};
	for (uint32_t block : { 8u, 16u }) for (size_t blocks : { size_t(1), size_t(63), size_t(1000), size_t(4096) }) {
		const uint32_t grey = picture(block, 0x6B4D, 0x4A49, blocks), snow = picture(block, 0xFFFF, 0xDEFB, blocks), black = picture(block, 0u, 0u, blocks);
		if (grey < 70u || grey > 110u || snow < kSnowLightness || black != 1u) { ++fails; std::printf("[FAIL] lightness %u %u %u\n", grey, snow, black); }
	}
	if (const uint8_t few[7]{ 255u, 255u }; mc::gfx::BlockLightness(nullptr, 64u, 8u) || mc::gfx::BlockLightness(few, 7u, 8u) || mc::gfx::BlockLightness(few, 7u, 4u)) { ++fails; std::printf("[FAIL] nothing to measure\n"); }
	std::printf("road_names: %d failure(s)\n", fails);
	return fails ? 1 : 0;
}
