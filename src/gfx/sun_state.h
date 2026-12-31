// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#pragma once
// What retained_sun.cpp and retained_lamps.cpp share: the maps of the sun and of the street lamps.
#include "retained_gpu.h"
#include "lamps.h"
#include "sun_shadow.h"
#include "../core/local_live_pose_iface.h"
#include <algorithm>
#include <math.h>
#include <vector>

namespace mc::gfx {

constexpr uint32_t kSunMapSize      = 2048u;
constexpr uint32_t kSunMovingSize   = 1024u;   // drawn for every picture on the screen, so it is a small one
constexpr float    kSunNearHalf     = 46.0f;   // 4.5 cm a texel
constexpr float    kSunFarHalf      = 190.0f;  // 18.6 cm a texel
constexpr float    kSunMovingHalf   = 32.0f;   // 6 cm a texel
constexpr float    kSunMovingAhead  = 19.0f;
constexpr float    kSunDepth        = 260.0f;  // half of what a map covers along the light
constexpr float    kSunKeep         = 300.0f;  // casters further from the camera are forgotten
constexpr float    kSunEnd          = 165.0f;  // the shadows are gone at this distance from the camera
constexpr uint32_t kSunRunsPerTick  = 160u;    // a map is drawn over several ticks, never in one long one
constexpr uint32_t kSunNearWait     = 12u;     // ticks between two pictures of the still world if only something in it changed
constexpr uint32_t kSunFarWait      = 45u;
constexpr uint32_t kSunDarkTicks    = 90u;     // without the sun and the moon before the maps are given up
constexpr uint32_t kSunStillEvery   = 3u;      // houses do not walk: they are counted on every third tick
constexpr uint32_t kSunMovingMax    = 2048u;
constexpr uint32_t kSunRetries      = 4u;      // leaves whose picture was not here yet get another try
constexpr uint32_t kLampStillSize   = 1024u;   // 3.6 cm a texel on a road seven metres below
constexpr uint32_t kLampMovingSize  = 768u;
constexpr uint32_t kLampStillItems  = 2048u;
constexpr uint32_t kLampMovingItems = 256u;
constexpr uint32_t kLampSkinsMost   = 64u;
constexpr uint32_t kLampWait        = 12u;     // ticks between two pictures of the same lamp
constexpr uint32_t kRoadItems       = 1024u;
constexpr float    kRoadNear        = 0.4f;    // the asphalt is drawn once more as the camera sees it, between these distances
constexpr float    kRoadFar         = 130.0f;
constexpr float    kRoadDepthA      = kRoadFar / (kRoadFar - kRoadNear);
constexpr float    kRoadDepthB      = -kRoadNear * kRoadFar / (kRoadFar - kRoadNear);
constexpr float    kLampKeep        = 90.0f;   // at night only what stands near a lamp has to be remembered

// Adds the time spent in a scope: the shadows must not cost more of a tick than they are worth.
struct SunClock {
	int64_t &sum, &most;
	LARGE_INTEGER from{};
	SunClock(int64_t &total, int64_t &longest) : sum(total), most(longest) { QueryPerformanceCounter(&from); }
	~SunClock()
	{
		LARGE_INTEGER to{};
		QueryPerformanceCounter(&to);
		sum += to.QuadPart - from.QuadPart;
		most = (std::max)(most, static_cast<int64_t>(to.QuadPart - from.QuadPart));
	}
	SunClock(const SunClock &) = delete;
	SunClock &operator=(const SunClock &) = delete;
};

template <class T> inline void Drop(T *&p) { if (p) { p->Release(); p = nullptr; } }

inline bool SunPerspective(const D3DMATRIX &p) { return fabsf(p._34) > 0.5f && fabsf(p._44) < 0.5f; }


struct RetainedGpuRenderer::SunMap {
	struct Run {
		uint32_t indexStart, indexCount, baseVertex, first, count;
		uint16_t bucket; // TexArrayHandle::kInvalidBucket = solid
	};
	ID3D11Texture2D          *tex[2]{};
	ID3D11DepthStencilView   *dsv[2]{};
	ID3D11ShaderResourceView *srv[2]{};
	SunArea                   area[2]{};
	ID3D11Buffer             *items = nullptr, *cb = nullptr;
	ID3D11ShaderResourceView *itemsSrv = nullptr;
	uint32_t                  itemCap = 0, size = 0;
	std::vector<Run>          runs;
	size_t                    next     = 0;
	int                       front    = -1;   // the finished picture of the two, -1 = none yet
	bool                      building = false, dirty = true, live = false;
	uint32_t                  waited   = 0, retries = 0, bare = 0;
	float                     half     = 0.0f;
	const LampSlots::Slot    *lamp     = nullptr; // a lamp looks down here, not the sun
	const FrameCB            *eye      = nullptr; // the camera looks at the asphalt here
	uint32_t                  high     = 0;       // the height of the picture if it is no square
	uint32_t Back() const { return front == 0 ? 1u : 0u; }
	bool Touches(const float sphere[4]) const { return lamp ? lamp->Touches(sphere) : area[0].Touches(sphere); }
};

struct RetainedGpuRenderer::SunState {
	struct Pick { uint64_t key; uint32_t from; uint16_t bucket, slice; };

	SunMap                  still[2]; // near, far
	SunMap                  moving;
	SunCasterSet            set;
	std::vector<SunDraw>    movers;
	std::vector<uint32_t>   moverMotion;
	std::vector<Pick>       picks;
	std::vector<GpuDrawItem> scratch;
	std::vector<SunCasterSet::Range> lostIndices;
	std::vector<uint32_t>   lostBases;
	struct Batch { const RetainedDrawSubmit *items; uint32_t count; };
	std::vector<Batch>      batches;
	RetainedFrameEnv        env{};
	float                   camera[3]{};
	bool                    world = false, hasEnv = false, prepared = false, ready = false, movingAny = false, recorded = false;
	float                   power = 0.0f, moonFade = 0.0f;
	bool                    casting = false, moon = false; // the sun or the moon throws shadows, maybe with maps not drawn yet
	SunAxes                 axes{};
	ID3D11Buffer           *frameCb = nullptr; // what the light needs to read the maps
	ID3D11DepthStencilState *ds = nullptr;
	ID3D11RasterizerState  *rs = nullptr;
	ID3D11SamplerState     *compare = nullptr, *point = nullptr;
	struct Lamps {
		LampSlots                 slots;
		SunMap                    still[kShadowLamps], moving[kShadowLamps]; // each draws into its slice of the two pictures
		ID3D11Texture2D          *tex[2]{};
		ID3D11ShaderResourceView *srv[2]{};
		ID3D11RasterizerState    *rs = nullptr;
		const WorldLightFrame    *lights = nullptr; // of this tick, until PrepareSunTick
		std::vector<uint32_t>     motion;
		bool                      moves[kShadowLamps]{}, recorded[kShadowLamps]{};
		uint32_t                  builds = 0;
	} lamps;
	struct Roads {
		SunMap                  map; // half as wide and high as the picture on the screen
		FrameCB                 view{};
		std::vector<SunDraw>    seen;
		ID3D11RasterizerState  *rs = nullptr;
		bool                    failed = false, shown = false, recorded = false;
	} roads;
	bool sunReady = false, lampsReady = false; // either makes `ready`
	bool counting = true; // this tick looks at the still world too
	uint32_t turn = 0;
	uint32_t dark = 0; // ticks in a row without the sun and the moon
	uint32_t ticks = 0, builds[2] = {}, runsDrawn = 0, moversMost = 0, bodiesMost = 0; // a line in the log once a minute
	int64_t  spent = 0, longest = 0;
};

} // namespace mc::gfx
