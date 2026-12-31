// Copyright (c) 2026 Softik Inquisitor (https://t.me/softik_inquisitor). SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "../src/core/lighting.h"
#include "../src/gfx/light_frame.h"
#include <cstdio>
#include <cmath>

#define CHECK(x) do { if (!(x)) { std::printf("FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main()
{
	using namespace mc;
	using lighting::Status;
	CHECK(lighting::CurrentStatus() == Status::Off);
	lighting::Set(true);
	CHECK(lighting::CurrentStatus() == Status::Waiting);
	lighting::ReportWorldPass(true);
	CHECK(lighting::CurrentStatus() == Status::Drawn);
	lighting::ReportWorldPass(false);
	CHECK(lighting::CurrentStatus() == Status::Skipped && !lighting::Failed());
	lighting::SetFailed(true);
	CHECK(lighting::CurrentStatus() == Status::Fallback);
	lighting::Set(false);
	CHECK(lighting::CurrentStatus() == Status::Off);
	lighting::SetFailed(false);
	lighting::Set(true);
	CHECK(lighting::CurrentStatus() == Status::Waiting);
	lighting::Set(false);
	CHECK(!lighting::Enabled());
	CHECK(lighting::Parse("", false) == 1 && lighting::Parse("toggle", true) == 0);
	CHECK(lighting::Parse("MODERN", false) == 1 && lighting::Parse("default", true) == 0);
	CHECK(lighting::Parse("off", false) == 0 && lighting::Parse("ON", false) == 1);
	CHECK(lighting::Parse("10", false) < 0 && lighting::Parse("on off", true) < 0);
	lighting::Set(true);
	CHECK(lighting::Enabled() && !lighting::UsingGtaFallback());
	lighting::SetFailed(true);
	CHECK(lighting::UsingGtaFallback() && lighting::Enabled());
	lighting::Set(false);
	CHECK(!lighting::UsingGtaFallback()); // choosing GTA is not a failure
	lighting::SetFailed(false);
	lighting::Set(true);
	CHECK(!lighting::UsingGtaFallback()); // successful retry
	lighting::Set(false);

	using namespace gfx;
	LightCamera cam{{1,0,0},{0,0,1},{0,1,0},{-11,-33,-22},1,2,.02f,-.04f,1.001f,1,-.1001f};
	LightEnvironment env{};
	LightFrame a{}, b{};
	CHECK(MakeLightFrame(a, cam, env, 1920, 1080, 1, 0, 0));
	CHECK(a.sun[3] == 0 && a.origin[0] == 11 && a.origin[1] == 22 && a.origin[2] == 33);
	CHECK(std::abs(a.depth[0]/(1+a.depth[1])-.1f)<.0001f);
	CHECK(std::abs(a.depth[0]/a.depth[1]-100.1f)<.01f);
	CHECK(a.proj[0]==1 && a.proj[1]==.5f && a.proj[2]==.02f && a.proj[3]==-.04f);
	env.sunDir[2] = -2; env.sunColor[0]=1; env.sunColor[1]=.83f; env.sunColor[2]=.6f;
	env.ambientColor[0]=.3f; env.night=.1f;
	CHECK(MakeLightFrame(b, cam, env, 801, 603, 2, 6, 110));
	CHECK(b.sun[2] == 1 && b.sun[3] > 0 && b.proj[0]==.5f && b.proj[1]==.25f);
	CHECK(b.sky[1] > b.sky[0] && b.depth[2]<=110);
	for (unsigned i=0;i<=30;++i) {
		CHECK(MakeLightFrame(a, cam, env, 801, 603, 1, i, 0));
		CHECK(a.sky[0]>0 && a.sky[2]>0 && a.sky[0]<2 && a.sky[2]<2);
	}
	env.night=1;
	CHECK(MakeLightFrame(a, cam, env, 801, 603, 1, 6, 0) && a.sun[3]<b.sun[3]);
	CHECK(!MakeLightFrame(a, cam, env, 0, 603, 1, 0, 0));
	CHECK(!MakeLightFrame(a, cam, env, 801, 603, 0, 0, 0));
	auto invalid = cam;
	invalid.p22=1e30f;
	CHECK(!MakeLightFrame(a, invalid, env, 801, 603, 1, 0, 0));
	invalid=cam;
	invalid.right[0]=0;
	CHECK(!MakeLightFrame(a, invalid, env, 801, 603, 1, 0, 0));
	invalid.right[1]=1;
	CHECK(!MakeLightFrame(a, invalid, env, 801, 603, 1, 0, 0));
	auto rh = cam;
	rh.p34=-1; rh.p33=-rh.p33;
	CHECK(MakeLightFrame(a, rh, env, 801, 603, 1, 0, 0));
	CHECK(a.forward[1]==-1 && a.proj[2]==-.02f && a.origin[1]==22);
	cam.p34=0;
	CHECK(!MakeLightFrame(a, cam, env, 801, 603, 1, 0, 0));
	cam.p34=1; cam.up[1]=NAN;
	CHECK(!MakeLightFrame(a, cam, env, 801, 603, 1, 0, 0));
	// The game may brighten the finished picture after the light. Nothing known or nonsense means it does not.
	cam.up[1] = 0; env = {};
	CHECK(MakeLightFrame(a, cam, env, 801, 603, 1, 0, 0));
	CHECK(a.right[3] == 1 && a.up[3] == 1 && a.forward[3] == 1);
	env.gain[0] = 1.9f; env.gain[1] = .5f; env.gain[2] = 90.f;
	CHECK(MakeLightFrame(a, cam, env, 801, 603, 1, 0, 0));
	CHECK(a.right[3] == 1.9f && a.up[3] == 1 && a.forward[3] == 4);
	std::puts("PASS: lighting controls, camera, reverse Z, daylight, sky tints, invalid inputs");
}
