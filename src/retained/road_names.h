// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
#include <cstdint>

// Which pictures of the game are asphalt. Only that gets a gloss in the rain.
namespace mc::retained {

inline bool NameHas(const char *name, uint32_t len, const char *part)
{
	for (uint32_t i = 0; i < len; ++i) {
		uint32_t k = 0;
		while (part[k] && i + k < len && name[i + k] == part[k]) ++k;
		if (!part[k]) return true;
	}
	return false;
}

inline bool IsAsphaltName(const char *raw)
{
	char name[32]{};
	uint32_t len = 0;
	for (; len < 31u && raw[len]; ++len) name[len] = raw[len] >= 'A' && raw[len] <= 'Z' ? static_cast<char>(raw[len] + 32) : raw[len];
	static constexpr const char *kYes[] = { "road", "tarmac", "tar_", "hiway", "highway", "freeway", "freew2", "frway", "crossing", "junction", "carpark", "parking",
	                                        "snpedtest", "asph", "asfalt", "doroga" };
	static constexpr const char *kNo[]  = { "broad", "rail", "sign", "hut", "door", "wall", "grass", "dirt", "sand", "gravel", "mud", "offroad", "desert", "tyre",
	                                        "verge", "blend", "kerb", "fence", "roof", "light", "lamp", "tunnel", "noparking", "ambulance", "snow", "dam_", "pav", "star_", "way92", "post", "warning" };
	bool yes = false;
	for (const char *p : kYes) yes = yes || NameHas(name, len, p);
	if (!yes) return false;
	for (const char *p : kNo) if (NameHas(name, len, p)) return false;
	return true;
}

// [SimThread] The answer for a picture is asked for in every drawing, so it is remembered.
// The roads of the winter maps under snow measure 176 to 245, asphalt 80 to 160. 0 = not measured, then the name decides.
inline constexpr uint8_t kSnowLightness = 176u;

class AsphaltCache {
public:
	bool Is(uint64_t id, const char *name, uint8_t lightness)
	{
		Place &p = m_place[id & (kPlaces - 1u)];
		if (p.id != id) p = { id, IsAsphaltName(name) };
		return p.yes && lightness < kSnowLightness;
	}
private:
	static constexpr uint32_t kPlaces = 2048u;
	struct Place { uint64_t id = ~0ull; bool yes = false; };
	Place m_place[kPlaces];
};

} // namespace mc::retained
