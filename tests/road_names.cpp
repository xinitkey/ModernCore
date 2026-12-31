// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Asphalt is told from everything else by the names of the game's pictures.
#include "retained/road_names.h"
#include <cstdio>
#include <memory>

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
	if (!cache->Is(5u, "roadnew4_256") || !cache->Is(5u, "asked only once") || cache->Is(5u + 2048u, "wood") || !cache->Is(5u, "roadnew4_256")) { ++fails; std::printf("[FAIL] cache\n"); }
	std::printf("road_names: %d failure(s)\n", fails);
	return fails ? 1 : 0;
}
