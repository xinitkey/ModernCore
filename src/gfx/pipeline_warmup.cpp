// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "pipeline_warmup.h"
#include "d3d11_presenter.h"
#include "pipeline_build.h"
#include "pipeline_learn.h"
#include "../core/config.h"
#include "../core/log.h"
#include "../core/thread_name.h"

#include <stdio.h>
#include <windows.h>

namespace mc::gfx {

namespace {

constexpr DWORD     kLookEveryMs = 1000u;
constexpr ULONGLONG kWriteEveryMs = 20000ull;
constexpr UINT      kAppleVendor = 0x106Bu;

wchar_t g_listPath[MAX_PATH]{}, g_markPath[MAX_PATH]{};

bool ReadWhole(const wchar_t *path, std::vector<uint8_t> &out)
{
	out.clear();
	const HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) return false;
	LARGE_INTEGER size{};
	bool ok = GetFileSizeEx(file, &size) && size.QuadPart > 0 && size.QuadPart < 4 * 1024 * 1024;
	if (ok) {
		out.resize(static_cast<size_t>(size.QuadPart));
		DWORD got = 0u;
		ok = ReadFile(file, out.data(), static_cast<DWORD>(out.size()), &got, nullptr) && got == out.size();
	}
	CloseHandle(file);
	return ok;
}

bool WriteWhole(const wchar_t *path, const void *data, size_t size)
{
	const HANDLE file = CreateFileW(path, GENERIC_WRITE, 0u, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) return false;
	DWORD done = 0u;
	const bool ok = WriteFile(file, data, static_cast<DWORD>(size), &done, nullptr) && done == size;
	CloseHandle(file);
	return ok;
}

void WriteList()
{
	std::vector<uint8_t> bytes;
	if (g_listPath[0] == L'\0' || !TakePipelinesToWrite(bytes)) return;
	wchar_t fresh[MAX_PATH]{};
	swprintf_s(fresh, _countof(fresh), L"%s.tmp", g_listPath);
	if (!WriteWhole(fresh, bytes.data(), bytes.size()) || !MoveFileExW(fresh, g_listPath, MOVEFILE_REPLACE_EXISTING)) DeleteFileW(fresh);
}

bool BuildGuarded(ID3D11Device *dev, ID3D11DeviceContext *ctx, const PipelineJob &job, bool &fault)
{
	__try {
		return BuildPipeline(dev, ctx, job.key, job.vertexOrCompute, job.pixel);
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		fault = true;
	}
	return false;
}

struct Totals {
	uint32_t built = 0u, failed = 0u;
	float    ms = 0.0f, longest = 0.0f;
};

// False when nothing more may be tried in this session.
bool PrepareWhatIsReady(PipelineJob &job, Totals &t)
{
	IDXGIFactory1       *factory = nullptr;
	ID3D11Device        *dev = nullptr;
	ID3D11DeviceContext *ctx = nullptr;
	D3D_FEATURE_LEVEL    level = D3D_FEATURE_LEVEL_11_0;
	bool fault = FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
	             FAILED(CreateHighPerfD3D11Device(factory, D3D11_CREATE_DEVICE_BGRA_SUPPORT, &dev, &ctx, &level)) || !dev || !ctx;
	LARGE_INTEGER freq{}, from{}, to{};
	QueryPerformanceFrequency(&freq);
	while (!fault) {
		// Should the game go down here, the next start finds this file and leaves the combination alone.
		const uint64_t hash = PipelineHash(&job.key, sizeof(job.key));
		WriteWhole(g_markPath, &hash, sizeof(hash));
		QueryPerformanceCounter(&from);
		const bool ok = BuildGuarded(dev, ctx, job, fault);
		QueryPerformanceCounter(&to);
		const float ms = static_cast<float>(static_cast<double>(to.QuadPart - from.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart));
		t.built += ok ? 1u : 0u;
		t.failed += ok ? 0u : 1u;
		t.ms += ms;
		if (ms > t.longest) t.longest = ms;
		if (fault) MarkPipelineBroken(hash);
		if (fault || !TakePipelineJob(job)) break;
	}
	DeleteFileW(g_markPath);
	if (!fault) { // what faulted may still hold its locks
		if (ctx) ctx->Release();
		if (dev) dev->Release();
		if (factory) factory->Release();
	}
	return !fault;
}

DWORD WINAPI WarmupThread(void *)
{
	mc::NameThread("ModernCore:Pipeline");
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	bool      mayBuild = true;
	ULONGLONG written = GetTickCount64();
	uint32_t  reported = KnownPipelines();
	for (;;) {
		PipelineJob job;
		if (mayBuild && TakePipelineJob(job)) {
			Totals t;
			mayBuild = PrepareWhatIsReady(job, t);
			LogInfo("PIPELINES: prepared=%u in %.0fms (longest %.0f) not possible=%u waiting for their shaders=%u%s", t.built, t.ms, t.longest,
			        t.failed, PipelineJobsLeft(), mayBuild ? "" : ", given up for this session");
		}
		const ULONGLONG now = GetTickCount64();
		if (now - written >= kWriteEveryMs) {
			written = now;
			WriteList();
			const uint32_t known = KnownPipelines();
			if (known != reported) LogInfo("PIPELINES: combinations known=%u, new=%d", known, static_cast<int>(known) - static_cast<int>(reported));
			reported = known;
		}
		Sleep(kLookEveryMs);
	}
}

bool IsAppleDevice(ID3D11Device *dev)
{
	IDXGIDevice      *dxgi = nullptr;
	IDXGIAdapter     *adapter = nullptr;
	DXGI_ADAPTER_DESC d{};
	if (SUCCEEDED(dev->QueryInterface(IID_PPV_ARGS(&dxgi))) && dxgi) {
		if (SUCCEEDED(dxgi->GetAdapter(&adapter)) && adapter) {
			adapter->GetDesc(&d);
			adapter->Release();
		}
		dxgi->Release();
	}
	return d.VendorId == kAppleVendor;
}

void LoadList()
{
	wchar_t base[MAX_PATH]{};
	const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH - 64u);
	if (n == 0u || n >= MAX_PATH - 64u) return;
	wchar_t dir[MAX_PATH]{};
	swprintf_s(dir, _countof(dir), L"%s\\ModernCore", base);
	CreateDirectoryW(dir, nullptr);
	swprintf_s(g_listPath, _countof(g_listPath), L"%s\\pipelines_v1.bin", dir);
	swprintf_s(g_markPath, _countof(g_markPath), L"%s\\pipelines_v1.busy", dir);

	std::vector<uint8_t> list, mark;
	uint64_t broken = 0u;
	if (ReadWhole(g_markPath, mark) && mark.size() == sizeof(broken)) memcpy(&broken, mark.data(), sizeof(broken));
	if (!mark.empty()) DeleteFileW(g_markPath);
	if (ReadWhole(g_listPath, list)) SetKnownPipelines(list.data(), list.size(), broken);
	if (KnownPipelines() > 0u)
		LogInfo("PIPELINES: %u combinations known from earlier starts%s", KnownPipelines(), broken ? ", one left out: the game went down while it was prepared" : "");
}

} // namespace

void StartPipelineWarmup(ID3D11Device *dev)
{
	static bool s_started = false; // [SimThread] the device may be made again after a loss
	if (!dev || !g_cfg.pipelineWarmup || !IsAppleDevice(dev)) {
		if (!s_started) DisablePipelineLearning();
		return;
	}
	if (!s_started) LoadList();
	if (!WatchPipelineObjects(dev)) {
		LogWarn("PIPELINES: the device cannot be watched, nothing is prepared ahead");
		DisablePipelineLearning();
		return;
	}
	if (s_started) return;
	s_started = true;
	const HANDLE thread = CreateThread(nullptr, 0, WarmupThread, nullptr, 0, nullptr);
	LogInfo("PIPELINES: %s", thread ? "combinations of shaders are learned and prepared ahead" : "could not start the thread");
	if (thread) CloseHandle(thread);
}

} // namespace mc::gfx
