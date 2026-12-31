// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// The whole way of a shadow: commands of the game, the kept geometry, the maps of the sun, the light, the picture.
#pragma comment(lib, "build/obj/moderncore_test.lib")
#pragma comment(lib, "delayimp.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "kernel32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "d3dcompiler.lib")
#include "core/config.h"
#include "core/lighting.h"
#include "gfx/d3d11_cmd_stream.h"
#include <wrl/client.h>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace mc::gfx;
using Microsoft::WRL::ComPtr;

namespace {

constexpr uint32_t kW = 320u, kH = 200u;
int g_fails = 0;

void Check(bool ok, const char *fmt, ...)
{
	if (ok) return;
	++g_fails;
	va_list args;
	va_start(args, fmt);
	std::printf("[FAIL] ");
	std::vprintf(fmt, args);
	std::printf("\n");
	va_end(args);
}

struct Vec { float x, y, z; };
Vec operator-(Vec a, Vec b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec Unit(Vec a) { const float l = std::sqrt(Dot(a, a)); return { a.x / l, a.y / l, a.z / l }; }

// The camera of the game: z is up in the world, the picture is not mirrored.
struct Camera {
	Vec eye{}, right{}, up{}, forward{};
	float zoom = 1.0f;
	Camera(Vec from, Vec to, float z) : eye(from), zoom(z)
	{
		forward = Unit(to - from);
		right = Unit({ forward.y, -forward.x, 0.0f });
		up = { right.y * forward.z - right.z * forward.y, right.z * forward.x - right.x * forward.z, right.x * forward.y - right.y * forward.x };
	}
	D3DMATRIX View() const
	{
		D3DMATRIX v{};
		v._11 = right.x; v._21 = right.y; v._31 = right.z; v._41 = -Dot(right, eye);
		v._12 = up.x; v._22 = up.y; v._32 = up.z; v._42 = -Dot(up, eye);
		v._13 = forward.x; v._23 = forward.y; v._33 = forward.z; v._43 = -Dot(forward, eye);
		v._44 = 1.0f;
		return v;
	}
	D3DMATRIX Proj() const
	{
		constexpr float n = 0.3f, f = 1000.0f;
		D3DMATRIX p{};
		p._11 = zoom * static_cast<float>(kH) / static_cast<float>(kW); p._22 = zoom;
		p._33 = f / (f - n); p._34 = 1.0f; p._43 = -n * f / (f - n);
		return p;
	}
	int Pixel(Vec p) const
	{
		const Vec d = p - eye;
		const float z = Dot(d, forward);
		if (z < 0.5f) return -1;
		const float x = Dot(d, right) / z * zoom * static_cast<float>(kH) / static_cast<float>(kW), y = Dot(d, up) / z * zoom;
		if (std::fabs(x) > 0.96f || std::fabs(y) > 0.96f) return -1;
		return static_cast<int>((0.5f - 0.5f * y) * kH) * static_cast<int>(kW) + static_cast<int>((0.5f + 0.5f * x) * kW);
	}
};

constexpr Vec kLamp{ -23, -16, 7 };

struct Scene {
	ComPtr<ID3D11Device> dev;
	ComPtr<ID3D11DeviceContext> ctx;
	ComPtr<ID3D11Texture2D> color, depth, stage, leaves;
	ComPtr<ID3D11RenderTargetView> rtv;
	ComPtr<ID3D11DepthStencilView> dsv;
	ComPtr<ID3D11ShaderResourceView> depthSrv, leavesSrv;
	D3D11Executor exec;
	FrameCmdBuffer buf;
	uint32_t seq = 500u;
	float night = 0.0f;
	bool lamp = false;
	float rain = 0.0f;
	std::vector<uint8_t> px;

	bool Create()
	{
		const D3D_FEATURE_LEVEL fls[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
		if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, fls, 2, D3D11_SDK_VERSION, &dev, nullptr, &ctx))) return false;
		D3D11_TEXTURE2D_DESC td{ kW, kH, 1u, 1u, DXGI_FORMAT_B8G8R8A8_UNORM, { 1u, 0u }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, 0u, 0u };
		if (FAILED(dev->CreateTexture2D(&td, nullptr, &color)) || FAILED(dev->CreateRenderTargetView(color.Get(), nullptr, &rtv))) return false;
		td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0u; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		if (FAILED(dev->CreateTexture2D(&td, nullptr, &stage))) return false;
		td.Usage = D3D11_USAGE_DEFAULT; td.CPUAccessFlags = 0u; td.Format = DXGI_FORMAT_R32G8X24_TYPELESS;
		td.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
		D3D11_DEPTH_STENCIL_VIEW_DESC dd{};
		dd.Format = DXGI_FORMAT_D32_FLOAT_S8X24_UINT; dd.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
		D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
		sd.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS; sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; sd.Texture2D.MipLevels = 1u;
		if (FAILED(dev->CreateTexture2D(&td, nullptr, &depth)) || FAILED(dev->CreateDepthStencilView(depth.Get(), &dd, &dsv)) ||
		    FAILED(dev->CreateShaderResourceView(depth.Get(), &sd, &depthSrv))) return false;
		// Leaves on the left half of the picture, holes on the right one.
		std::vector<uint32_t> tex(64u * 64u);
		for (uint32_t i = 0; i < tex.size(); ++i) tex[i] = (i % 64u) < 32u ? 0xFF408040u : 0x00408040u;
		const D3D11_SUBRESOURCE_DATA init{ tex.data(), 64u * 4u, 0u };
		D3D11_TEXTURE2D_DESC ld{ 64u, 64u, 1u, 1u, DXGI_FORMAT_B8G8R8A8_UNORM, { 1u, 0u }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0u, 0u };
		if (FAILED(dev->CreateTexture2D(&ld, &init, &leaves)) || FAILED(dev->CreateShaderResourceView(leaves.Get(), nullptr, &leavesSrv))) return false;
		return exec.Init(dev.Get(), ctx.Get());
	}

	static RetainedDrawSubmit Draw(uint32_t start, uint32_t count, uint32_t base, Vec at, Vec size, bool still)
	{
		RetainedDrawSubmit d{};
		d.worldRow0[0] = size.x; d.worldRow1[1] = size.y; d.worldRow2[2] = size.z;
		d.worldRow0[3] = at.x; d.worldRow1[3] = at.y; d.worldRow2[3] = at.z;
		d.boundSphere[0] = at.x; d.boundSphere[1] = at.y; d.boundSphere[2] = at.z + 0.5f * size.z;
		d.boundSphere[3] = 0.5f * std::sqrt(size.x * size.x + size.y * size.y + size.z * size.z);
		d.indexStart = start; d.indexCount = count; d.baseVertex = base;
		d.matColor = 0xFFFFFFFFu;
		d.flags = 32u;
		d.pass = RetainedPass::SolidOpaque;
		d.cullMode = 1u;
		d.stillWorld = still ? 1u : 0u;
		return d;
	}
	RetainedDrawSubmit Ground() const { return Draw(0u, 6u, 0u, { 0, 0, 0 }, { 400, 400, 1 }, true); }
	RetainedDrawSubmit House() const { return Draw(6u, 36u, 4u, { 0, 0, 0 }, { 10, 10, 20 }, true); }
	RetainedDrawSubmit Car(float x) const { return Draw(6u, 36u, 4u, { x, -16, 0 }, { 2, 4, 3 }, false); }
	RetainedDrawSubmit Tree() const
	{
		RetainedDrawSubmit d = Draw(0u, 6u, 0u, { -24, 10, 8 }, { 10, 10, 1 }, true);
		d.boundSphere[2] = 8.0f;
		d.flags = 32u | 1u | 8u | 64u; d.alphaRef = 0.4f; d.pass = RetainedPass::AlphaCutout;
		d.srcTex = leaves.Get(); d.srcSrv = leavesSrv.Get(); d.texKey = 77u; d.texRev = 1u; d.texValidMips = 1u;
		return d;
	}

	float strength = 1.0f; // of the sun
	std::vector<RetainedDrawSubmit> bodies; // drawn by somebody else, only their shadows are ours
	float bodyEye = 0.0f;                   // how far the camera they were drawn for stands from the one of the picture
	void Tick(const Camera &cam, const std::vector<RetainedDrawSubmit> &draws, bool upload = false, float carStep = 0.0f)
	{
		buf.Reset(++seq);
		if (lamp) {
			WorldLightFrame &l = buf.RetainedDrawsMut().worldLights;
			l.count = 1u; l.sampled = true;
			l.grid.xy[0] = l.grid.xy[1] = -200.0f; l.grid.xy[2] = l.grid.xy[3] = 16.0f / 400.0f;
			for (auto &cell : l.grid.cells) { cell[0] = 1u; cell[1] = cell[2] = cell[3] = 0u; }
			l.grid.lights[0] = { { kLamp.x, kLamp.y, kLamp.z, 1.0f / (18.0f * 18.0f) }, { 1.0f, 0.85f, 0.6f, 0.0f }, {} };
		}
		buf.Emit(CmdOp::ResetState, uint32_t{ 0u });
		buf.Emit(CmdOp::SetTargets, CmdSetTargets{ rtv.Get(), dsv.Get(), nullptr, depthSrv.Get(), kW, kH });
		buf.Emit(CmdOp::SetViewport, CmdSetViewport{ D3DVIEWPORT9{ 0u, 0u, kW, kH, 0.0f, 1.0f } });
		CmdClear clear{};
		clear.rtv = rtv.Get(); clear.dsv = dsv.Get();
		clear.flags = D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL;
		clear.color = 0xFF806040u; clear.z = 1.0f;
		buf.Emit(CmdOp::Clear, clear);
		if (upload) {
			std::vector<CanonicalRigidVertex> v;
			std::vector<uint32_t> idx;
			const auto vertex = [&](float x, float y, float z, float u, float w) {
				CanonicalRigidVertex c{};
				c.pos[0] = x; c.pos[1] = y; c.pos[2] = z; c.dayCol = c.nightCol = 0xFF909090u; c.uv0[0] = u; c.uv0[1] = w;
				v.push_back(c);
			};
			vertex(-.5f, -.5f, 0, 0, 0); vertex(.5f, -.5f, 0, 1, 0); vertex(.5f, .5f, 0, 1, 1); vertex(-.5f, .5f, 0, 0, 1);
			for (uint32_t i : { 0u, 1u, 2u, 0u, 2u, 3u }) idx.push_back(i);
			for (int i = 0; i < 8; ++i) vertex((i & 1) ? .5f : -.5f, (i & 2) ? .5f : -.5f, (i & 4) ? 1.0f : 0.0f, 0, 0);
			for (uint32_t i : { 0u,1u,3u, 0u,3u,2u, 4u,5u,7u, 4u,7u,6u, 0u,1u,5u, 0u,5u,4u, 2u,3u,7u, 2u,7u,6u, 0u,2u,6u, 0u,6u,4u, 1u,3u,7u, 1u,7u,5u }) idx.push_back(i);
			const uint32_t vo = buf.AllocArena(v.data(), static_cast<uint32_t>(v.size() * sizeof(v[0])));
			buf.Emit(CmdOp::RetainedUploadVerts, CmdRetainedUploadVerts{ 0u, static_cast<uint32_t>(v.size()), vo });
			const uint32_t io = buf.AllocArena(idx.data(), static_cast<uint32_t>(idx.size() * sizeof(idx[0])));
			buf.Emit(CmdOp::RetainedUploadIndices, CmdRetainedUploadIndices{ 0u, static_cast<uint32_t>(idx.size()), io });
		}
		if (carStep != 0.0f) {
			GpuMotionDelta m[2]{};
			m[0].backQuat[3] = m[1].backQuat[3] = 1.0f;
			m[1].negDeltaPos[0] = -carStep; m[1].pivot[3] = 8.0f;
			const uint32_t mo = buf.AllocArena(m, sizeof(m));
			buf.Emit(CmdOp::RetainedUploadMotion, CmdRetainedUploadMotion{ mo, 2u });
		}
		RetainedFrameEnv env{};
		env.view = cam.View(); env.proj = cam.Proj();
		env.camPos[0] = cam.eye.x; env.camPos[1] = cam.eye.y; env.camPos[2] = cam.eye.z;
		env.dnBalance = night;
		env.wetRoads = rain;
		const Vec sun = Unit({ .55f, .1f, -.7f });
		env.sunDir[0] = sun.x; env.sunDir[1] = sun.y; env.sunDir[2] = sun.z;
		for (int i = 0; i < 3; ++i) { env.sunColor[i] = strength; env.ambientColor[i] = .5f; env.fogColor[i] = .6f; }
		env.fogStart = 500.0f; env.fogEnd = 900.0f;
		env.rtWidth = kW; env.rtHeight = kH;
		const uint32_t first = buf.RetainedDrawsMut().size();
		buf.RetainedDrawsMut().AppendRaw(draws.data(), static_cast<uint32_t>(draws.size()));
		buf.Emit(CmdOp::RetainedBatch, CmdRetainedBatch{ env, first, static_cast<uint32_t>(draws.size()) });
		const float eye[3] = { cam.eye.x + bodyEye, cam.eye.y, cam.eye.z };
		for (const RetainedDrawSubmit &b : bodies) buf.ShadowOnlyMut().Add(eye, b);
		exec.Execute(buf, false, nullptr, rtv.Get());
	}
	void Again(const Camera &cam, float alpha)
	{
		const D3DMATRIX view = cam.View();
		exec.Execute(buf, true, &view, rtv.Get(), nullptr, nullptr, alpha);
	}
	void Read()
	{
		px.assign(size_t{ kW } * kH * 4u, 0u);
		ctx->CopyResource(stage.Get(), color.Get());
		D3D11_MAPPED_SUBRESOURCE ms{};
		if (FAILED(ctx->Map(stage.Get(), 0, D3D11_MAP_READ, 0, &ms))) { Check(false, "reading the picture"); return; }
		for (uint32_t y = 0; y < kH; ++y) memcpy(px.data() + size_t{ y } * kW * 4u, static_cast<const uint8_t *>(ms.pData) + size_t{ y } * ms.RowPitch, size_t{ kW } * 4u);
		ctx->Unmap(stage.Get(), 0);
	}
	// The mean of nine pixels around a place in the world.
	float At(const Camera &cam, Vec p) const
	{
		const int i = cam.Pixel(p);
		if (i < 0) { Check(false, "(%.0f %.0f %.0f) is outside the picture", p.x, p.y, p.z); return -1.0f; }
		float sum = 0.0f;
		for (int dy = -1; dy <= 1; ++dy)
			for (int dx = -1; dx <= 1; ++dx) sum += px[(static_cast<size_t>(i + dy * static_cast<int>(kW) + dx)) * 4u + 1u];
		return sum / 9.0f;
	}
};

} // namespace

int main()
{
	SetEnvironmentVariableW(L"LOCALAPPDATA", nullptr);
	mc::g_cfg.ambientOcclusion = 0u;
	mc::lighting::Set(true);
	mc::lighting::SetShadows(true);
	auto *made = new Scene();
	Scene &s = *made;
	if (!s.Create()) { std::printf("sun_shadow_scene: no device\n"); return 1; }

	const Camera above({ -4, -40, 30 }, { -4, 0, 0 }, 2.0f);
	const Vec shade{ 12, 1, 0 }, sunny{ 12, 18, 0 }, west{ -12, -2, 0 };
	std::vector<RetainedDrawSubmit> town{ s.Ground(), s.House(), s.Car(-20.0f), s.Tree() };
	const Vec carShade{ -17.6f, -15.8f, 0 };
	// The sun moves a shadow by 0.79 m to the east and 0.14 m to the north for each metre of height.
	const Vec leafShade{ -24 + 6.3f - 2.5f, 11.1f, 0 }, holeSun{ -24 + 6.3f + 2.5f, 11.1f, 0 };

	s.Tick(above, town, true);
	for (int i = 0; i < 6; ++i) s.Tick(above, town);
	s.Read();
	const std::vector<uint8_t> day = s.px;
	const float lit = s.At(above, sunny);
	std::printf("lit %.0f west %.0f house %.0f car %.0f leaves %.0f hole %.0f\n", lit, s.At(above, west), s.At(above, shade),
	            s.At(above, carShade), s.At(above, leafShade), s.At(above, holeSun));
	Check(lit > 100.0f, "the ground in the sun is bright: %.0f", lit);
	Check(std::fabs(s.At(above, west) - lit) < 14.0f, "the side of the sun has no shadow");
	Check(s.At(above, shade) < 0.80f * lit, "the house throws a shadow");
	Check(s.At(above, carShade) < 0.86f * lit, "the car throws a shadow");
	Check(s.At(above, leafShade) < 0.80f * lit, "leaves throw a shadow");
	Check(s.At(above, holeSun) > 0.93f * lit, "the holes between them do not");

	// A few frames in which nothing says how strong the sun is: the shadows are back with the sun, not a second later.
	s.strength = 0.0f;
	for (int i = 0; i < 5; ++i) s.Tick(above, town);
	s.strength = 1.0f;
	s.Tick(above, town);
	s.Read();
	Check(s.At(above, shade) < 0.80f * lit && s.At(above, sunny) > 0.93f * lit, "shadows are back at once after a short darkness: %.0f of %.0f",
	      s.At(above, shade), lit);

	// The pictures between two ticks, the first ones drawn anew, the others from a recorded list.
	town[2].motionId = 1u;
	s.Tick(above, town, false, 6.0f);
	for (int i = 0; i < 5; ++i) s.Again(above, 1.0f);
	s.Read();
	Check(s.At(above, shade) < 0.80f * lit && s.At(above, carShade) < 0.86f * lit, "shadows between two ticks");
	for (int i = 0; i < 3; ++i) s.Again(above, 0.0f);
	s.Read();
	Check(s.At(above, { carShade.x - 6.0f, carShade.y, 0 }) < 0.86f * lit && s.At(above, carShade) > 0.90f * lit,
	      "the shadow of a moving car goes with it: %.0f %.0f of %.0f", s.At(above, { carShade.x - 6.0f, carShade.y, 0 }), s.At(above, carShade), lit);

	// The camera turns away from the house. The game does not draw it any more, its shadow is still on the road.
	const Camera road({ 14, -12, 16 }, { 14, 0, 0 }, 2.0f);
	const std::vector<RetainedDrawSubmit> ground{ s.Ground() };
	for (int i = 0; i < 12; ++i) s.Tick(road, ground);
	s.Read();
	const float roadLit = s.At(road, { 14, -8, 0 });
	Check(s.At(road, shade) < 0.80f * roadLit, "a house behind the camera throws its shadow: %.0f of %.0f", s.At(road, shade), roadLit);
	// Now it ought to be in the picture and is not: it is gone.
	for (int i = 0; i < 30; ++i) s.Tick(above, ground);
	s.Read();
	Check(std::fabs(s.At(above, shade) - lit) < 14.0f, "a house that is gone takes its shadow away: %.0f of %.0f", s.At(above, shade), lit);

	town[2].motionId = 0u;
	mc::lighting::SetShadows(false);
	for (int i = 0; i < 3; ++i) s.Tick(above, town);
	s.Read();
	const float plain = s.At(above, sunny);
	Check(std::fabs(s.At(above, shade) - plain) < 14.0f, "without the maps the ground is even: %.0f of %.0f", s.At(above, shade), plain);
	const std::vector<uint8_t> off = s.px;
	mc::lighting::SetShadows(true);
	for (int i = 0; i < 8; ++i) s.Tick(above, town);
	s.Read();
	Check(s.px == day, "shadows switched on again give the same picture");

	// The client of a server draws the car itself: its shape is noted for the shadows and must not show up in the picture.
	const std::vector<RetainedDrawSubmit> noCar{ town[0], town[1], town[3] };
	for (int i = 0; i < 3; ++i) s.Tick(above, noCar);
	s.Read();
	const float noShade = s.At(above, carShade);
	Check(noShade > 0.90f * lit, "no car, no shadow: %.0f of %.0f", noShade, lit);
	s.bodies = { s.Car(-20.0f) };
	for (int i = 0; i < 2; ++i) s.Tick(above, noCar);
	s.Read();
	Check(s.At(above, carShade) < 0.86f * lit, "a car drawn by the client throws a shadow too: %.0f of %.0f", s.At(above, carShade), lit);
	s.bodyEye = 6.0f;
	s.Tick(above, noCar);
	s.Read();
	Check(s.At(above, carShade) > 0.90f * lit, "a car in a mirror or a window of the interface throws none here");
	s.bodyEye = 0.0f;
	mc::lighting::SetShadows(false);
	s.Tick(above, noCar);
	s.Read();
	const std::vector<uint8_t> withBody = s.px;
	s.bodies.clear();
	s.Tick(above, noCar);
	s.Read();
	Check(s.px == withBody, "the shape itself is never drawn");
	mc::lighting::SetShadows(true);
	for (int i = 0; i < 8; ++i) s.Tick(above, town);

	// By night the moon throws them, from the south. The house hides its own from the usual camera.
	const Camera north({ -2, 50, 30 }, { -2, 14, 0 }, 2.0f);
	const Vec moonShade{ -2, 14, 0 }, moonLit{ 12, 18, 0 };
	s.night = 1.0f;
	mc::lighting::SetShadows(false);
	for (int i = 0; i < 3; ++i) s.Tick(north, town);
	s.Read();
	Check(std::fabs(s.At(north, moonShade) - s.At(north, moonLit)) < 10.0f, "a night without the maps is even");
	mc::lighting::SetShadows(true);
	float before = -1.0f, step = 0.0f;
	for (int i = 0; i < 90; ++i) {
		s.Tick(north, town);
		if (i % 6) continue;
		s.Read();
		const float now = s.At(north, moonShade);
		if (before >= 0.0f) step = (std::fmax)(step, std::fabs(now - before));
		before = now;
	}
	s.Read();
	std::printf("moon: lit %.0f house %.0f, longest step %.0f\n", s.At(north, moonLit), s.At(north, moonShade), step);
	Check(s.At(north, moonShade) < 0.80f * s.At(north, moonLit), "the moon throws shadows");
	Check(step < 14.0f, "they come softly: %.0f", step);

	// A street lamp beside the car. The same place on its other side is just as far from the lamp.
	const Camera street({ -22, -36, 12 }, { -22, -16, 0 }, 1.2f);
	const Vec behindCar{ -17.4f, -16, 0 }, openRoad{ -28.6f, -16, 0 };
	for (int i = 0; i < 4; ++i) s.Tick(street, town);
	s.Read();
	const float unlit = s.At(street, openRoad);
	Check(std::fabs(s.At(street, behindCar) - unlit) < 10.0f, "without a lamp both places are the same: %.0f %.0f", s.At(street, behindCar), unlit);
	s.lamp = true;
	for (int i = 0; i < 40; ++i) s.Tick(street, town);
	s.Read();
	const float road2 = s.At(street, openRoad);
	std::printf("lamp: road %.0f, before %.0f, behind the car %.0f\n", road2, unlit, s.At(street, behindCar));
	Check(road2 > unlit + 12.0f, "a lamp lights the road: %.0f, without it %.0f", road2, unlit);
	Check(s.At(street, behindCar) < road2 - 8.0f, "a car throws a shadow in the light of a lamp");
	for (int i = 0; i < 6; ++i) s.Again(street, 1.0f);
	s.Read();
	Check(s.At(street, behindCar) < road2 - 8.0f && std::fabs(s.At(street, openRoad) - road2) < 6.0f, "and between two ticks");
	town[2] = s.Car(-60.0f);
	for (int i = 0; i < 4; ++i) s.Tick(street, town);
	s.Read();
	Check(std::fabs(s.At(street, behindCar) - road2) < 10.0f, "a car that drove away takes its shadow with it");
	// Rain: only what the game calls asphalt shines.
	s.Read();
	const std::vector<uint8_t> dry = s.px;
	const auto changed = [&] { size_t n = 0; for (size_t i = 0; i < dry.size(); ++i) n += std::abs(static_cast<int>(dry[i]) - static_cast<int>(s.px[i])) > 3; return n; };
	s.rain = 1.0f;
	for (int i = 0; i < 3; ++i) s.Tick(street, town);
	s.Read();
	Check(changed() == 0u, "rain leaves everything else matte: %u", static_cast<uint32_t>(changed()));
	town[0].stillWorld = 3u;
	for (int i = 0; i < 3; ++i) s.Tick(street, town);
	s.Read();
	std::printf("rain: %u values changed of %u\n", static_cast<uint32_t>(changed()), static_cast<uint32_t>(dry.size()));
	Check(changed() > dry.size() / 8u, "wet asphalt is another road: %u", static_cast<uint32_t>(changed()));
	const std::vector<uint8_t> shining = s.px;
	for (int i = 0; i < 6; ++i) s.Again(street, 1.0f);
	s.Read();
	size_t moved = 0;
	for (size_t i = 0; i < shining.size(); ++i) moved += std::abs(static_cast<int>(shining[i]) - static_cast<int>(s.px[i])) > 6;
	Check(moved < shining.size() / 100u, "and stays so between two ticks: %u", static_cast<uint32_t>(moved));
	Check(off != day, "the shadows are a difference");

	s.exec.Shutdown();
	std::printf("sun_shadow_scene: %d failure(s)\n", g_fails);
	return g_fails ? 1 : 0;
}
