// Part of the xinitkey/ModernCore fork of ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore).
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Every shader the light pass asks for has to be in the list of shaders compiled with the build. One that is not gets
// compiled in the game, and there the compiler can be another one: Wine's own crashes on PsModernSoft.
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
	if (used.size() < 4u) { ++failures; std::printf("FAIL found only %u light shaders\n", static_cast<unsigned>(used.size())); }
	for (const std::string &name : used)
		if (built.count(name) == 0u) { ++failures; std::printf("FAIL %s is not compiled with the build\n", name.c_str()); }
	std::printf("precompiled_light: %u failures\n", failures);
	return failures ? 1 : 0;
}
