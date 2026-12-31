// Part of the xinitkey/ModernCore fork of ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore).
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Wine's compiler can fault on PsModernSoft. Verify the built plugin's lookup
// as well as the source list when the Windows build is available.
#if defined(_WIN32)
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
#include "gfx/d3d11_shaders.h"
#include "core/wine_env.h"
#include <cstring>
#if __has_include("../build/precompiled_shaders.h")
#define CHECK_DXBC_TABLE
#endif
#endif
#include <cstdio>
#include <fstream>
#include <iterator>
#include <set>
#include <string>

namespace {

std::set<std::string> Names(const char *path)
{
	std::ifstream in(path, std::ios::binary);
	const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	std::set<std::string> names;
	const std::string start = "\"PsModern";
	for (size_t at = text.find(start); at != std::string::npos; at = text.find(start, at + 1u)) {
		const size_t end = text.find('"', at + 1u);
		if (end == std::string::npos) break;
		names.insert(text.substr(at + 1u, end - at - 1u));
	}
	return names;
}

} // namespace

int main()
{
	const std::set<std::string> used = Names("src/gfx/light_pass.cpp");
	const std::set<std::string> built = Names("tools/gen_shaders.cpp");
	unsigned failures = 0;
	if (used.size() < 10u) { ++failures; std::printf("FAIL found only %u light shaders\n", static_cast<unsigned>(used.size())); }
	for (const std::string &name : used)
		if (built.count(name) == 0u) { ++failures; std::printf("FAIL %s is not compiled with the build\n", name.c_str()); }
#if defined(_WIN32)
	std::vector<uint8_t> bytes;
#ifdef CHECK_DXBC_TABLE
	for (const auto &name : used) {
		// No source: only a hit on the built-in bytecode can pass.
		bytes.clear();
		if (!mc::gfx::CompileHlsl("", 0u, name.c_str(), "ps_5_0", bytes, true) ||
		    bytes.size() < 32u || std::memcmp(bytes.data(), "DXBC", 4u) != 0) {
			++failures;
			std::printf("FAIL no embedded ps_5_0 bytecode for %s\n", name.c_str());
		}
	}
#else
	// Source-only builds may compile on native Windows. On Wine a cache miss
	// must fall back to GTA without entering the compiler.
	if (!mc::IsRunningUnderWine()) return failures ? 1 : 0;
#endif
	// The source is deliberately valid. Compiling it after a miss would succeed.
	const char probe[] = "float4 PsModernAbsent():SV_Target{return float4(1,0,0,1);}";
	bytes.assign(1u, 42u);
	if (mc::gfx::CompileHlsl(probe, sizeof(probe)-1u, "PsModernAbsent", "ps_5_0", bytes, true) || !bytes.empty()) {
		++failures;
		std::puts("FAIL missing lighting shader reached the compiler or left stale bytecode");
	}
#endif
	std::printf("precompiled_light: %u failures\n", failures);
	return failures ? 1 : 0;
}
