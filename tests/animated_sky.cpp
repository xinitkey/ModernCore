// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "../src/core/sky.h"
#include "../src/gfx/sky_frame.h"
#include "../src/gfx/sky_volume.h"
#include <stdio.h>
#include <vector>
#include <initializer_list>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main()
{
	using namespace mc::sky;
	CHECK(Parse("off", 7) == 0 && Parse("0", 9) == 0);
	CHECK(Parse("next", 0) == 1 && Parse("prev", 0) == 30);
	CHECK(Parse("prev", 1) == 30 && Parse("NEXT", 30) == 1);
	CHECK(Parse("HeRe", 3) == 3 && Parse("here", 0) == kInvalid);
	CHECK(Parse("list", 4) == kList && Parse("", 6) == kList);
	for (int i = 1; i <= 30; ++i) {
		char id[8]{};
		snprintf(id, sizeof(id), "%d", i);
		CHECK(Parse(id, 0) == i && Parse(kNames[i], 0) == i);
	}
	for (auto text : {"31", "99", "001", "123", "00", "1x", "01", "+1", "9999999999999999", "-1", "next sky", "1 2"})
		CHECK(Parse(text, 7) == kInvalid);
	CHECK(Current() == 0u);
	Set(2);
	auto before = Request();
	CHECK(Current() == 2u);
	Set(2);
	CHECK(Request() != before && Current() == 2u);
	CHECK(Parse("TEMPEST", 0) == 3 && Parse("fjord", 0) == 30);
	Set(30);
	CHECK(Current() == 30u);
	Set(31);
	CHECK(Current() == 0u);

	using namespace mc::gfx;
	SkyPose pose{};
	SkyFrame frame{};
	SkyCamera c{{1,0,0}, {0,0,1}, {0,1,0}, 1,2,0,0,0,0,800,600};
	CHECK(MakeSkyFrame(frame, pose, c, 3, 1000));
	CHECK(frame.dx[3] == 3 && frame.heading[1] == 1);
	CHECK(fabsf(frame.ray[0]+frame.dx[0]*400.0f) < 0.0001f);
	CHECK(fabsf(frame.ray[2]+frame.dy[2]*300.0f) < 0.0001f);
	c.forward[0] = 1; c.forward[1] = 0;
	CHECK(MakeSkyFrame(frame, pose, c, 3, 2250));
	CHECK(frame.heading[1] == 1 && frame.ray[3] == 1.25f);
	CHECK(MakeSkyFrame(frame, pose, c, 259, 2300));
	CHECK(frame.heading[0] == 1 && frame.dx[3] == 3 && frame.ray[3] == 0);
	CHECK(!MakeSkyFrame(frame, pose, c, 0, 2400));
	c.width = 0;
	CHECK(!MakeSkyFrame(frame, pose, c, 9, 2500));
	c.width = 800;
	c.sx = 0;
	CHECK(!MakeSkyFrame(frame, pose, c, 10, 2600));
	c.sx = 1;
	c.forward[0] = 0; c.forward[1] = 0; c.forward[2] = 1;
	CHECK(MakeSkyFrame(frame, pose, c, 266, 3200));
	CHECK(frame.heading[0] == 0 && frame.heading[1] == 1);
	CHECK(MakeSkyFrame(frame, pose, c, 30, 3300) && frame.dx[3] == 30);
	CHECK(!MakeSkyFrame(frame, pose, c, 31, 3300));
	using namespace mc::gfx::cloud;
	std::vector<uint32_t> texels(kTexels);
	BuildVolume(texels.data());
	uint64_t sums[4]{};
	uint32_t wrap = 0, inner = 0;
	for (uint32_t i = 0; i < kTexels; ++i) {
		for (unsigned j = 0; j < 4; ++j)
			sums[j] += (texels[i] >> (8 * j)) & 255u;
		if (i % kSide == 0) {
			const int a = static_cast<int>(texels[i] & 255u);
			wrap += static_cast<uint32_t>(abs(a - static_cast<int>(texels[i+kSide-1] & 255u)));
			inner += static_cast<uint32_t>(abs(a - static_cast<int>(texels[i+1] & 255u)));
		}
	}
	for (auto n : sums) CHECK(n > kTexels*36u && n < kTexels*224u);
	CHECK(inner > 0 && wrap < inner*2 && inner < wrap*2);
	CHECK(Voxel(0, 0, 0) == Voxel(kSide, kSide, kSide));
	CHECK(texels.back() == Voxel(kSide-1, kSide-1, kSide-1));
	puts("PASS: repeatable cloud density, erosion, fine detail and tiling");
	puts("PASS: sky commands, wrap, aliases, reset, projection, heading lock, time and re-centering");
	return 0;
}
