// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once

#include <stdint.h>
#include <math.h>

namespace mc::gfx::cloud {

// Immutable, periodic data for hardware trilinear sampling. Coordinates use a power-of-two
// lattice so the last cell interpolates into the first one on all three axes.
inline constexpr uint32_t kSide = 64u;
inline constexpr uint32_t kTexels = kSide * kSide * kSide;

inline uint32_t MixBits(uint32_t x)
{
	x ^= x >> 16;
	x *= 0x7feb352du;
	x ^= x >> 15;
	x *= 0x846ca68bu;
	return x ^ (x >> 16);
}
inline uint32_t Cell(int x, int y, int z, int mask)
{
	const int key = (x & mask) | ((y & mask) << 6) | ((z & mask) << 12);
	return MixBits(static_cast<uint32_t>(key) + 517u);
}
inline float Value(int x, int y, int z, int mask)
{
	return static_cast<float>(Cell(x,y,z,mask) >> 8) * (1.0f / 16777216.0f);
}
inline float Ease(float a) { return a*a*(3.0f-2.0f*a); }
inline float Blend(float a, float b, float t) { return a+(b-a)*t; }
inline float Noise(float x, float y, float z, int n)
{
	const int ix = static_cast<int>(x), iy = static_cast<int>(y), iz = static_cast<int>(z);
	const float fx = Ease(x-static_cast<float>(ix)), fy = Ease(y-static_cast<float>(iy));
	const auto row = [&](int j, int k) {
		return Blend(Value(ix,j,k,n-1),Value(ix+1,j,k,n-1),fx);
	};
	return Blend(Blend(row(iy,iz),row(iy+1,iz),fy),
	             Blend(row(iy,iz+1),row(iy+1,iz+1),fy),Ease(z-static_cast<float>(iz)));
}
inline float Lobes(float x, float y, float z)
{
	const int ix = static_cast<int>(x), iy = static_cast<int>(y), iz = static_cast<int>(z);
	float nearest = 1.0f;
	for (int k=iz-1; k<=iz+1; ++k)
		for (int j=iy-1; j<=iy+1; ++j)
			for (int i=ix-1; i<=ix+1; ++i) {
				const auto cell = Cell(i,j,k,7);
				const auto delta = [](uint32_t h) { return .08f+.84f*static_cast<float>(h&255u)/255.0f; };
				const float dx=x-static_cast<float>(i)-delta(cell);
				const float dy=y-static_cast<float>(j)-delta(cell>>8);
				const float dz=z-static_cast<float>(k)-delta(cell>>16);
				nearest = fminf(nearest,dx*dx+dy*dy+dz*dz);
			}
	return 1.0f-sqrtf(nearest);
}
inline uint32_t Voxel(uint32_t i, uint32_t j, uint32_t k)
{
	const float x = (static_cast<float>(i%kSide)+.5f)/64.0f;
	const float y = (static_cast<float>(j%kSide)+.5f)/64.0f;
	const float z = (static_cast<float>(k%kSide)+.5f)/64.0f;
	const float a = Noise(x*4+.31f,y*4+.59f,z*4+.82f,4);
	const float b = Noise(x*8+5.71f,y*8+2.13f,z*8+7.44f,8);
	const float c = Noise(x*16+3.29f,y*16+.51f,z*16+5.33f,16);
	const float d = Noise(x*32+.6f,y*32+9.25f,z*32+.74f,32);
	const auto pack = [](float v) { return static_cast<uint32_t>(v*255.0f+.5f); };
	return pack(.55f*a+.26f*b+.13f*c+.06f*d) | (pack(Lobes(8*x,8*y,8*z))<<8)
		| (pack(.58f*c+.42f*d)<<16) | (pack(b)<<24);
}
inline void BuildVolume(uint32_t *dst)
{
	for (uint32_t z=0; z<kSide; ++z)
		for (uint32_t y=0; y<kSide; ++y)
			for (uint32_t x=0; x<kSide; ++x)
				*dst++ = Voxel(x,y,z);
}
} // namespace mc::gfx::cloud
