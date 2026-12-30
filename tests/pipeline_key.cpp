// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
#include "gfx/pipeline_key.h"

#include <cstdio>
#include <cstring>

using namespace mc::gfx;

static int g_failures = 0;

static void Check(bool ok, const char *what)
{
	if (ok) return;
	std::printf("FAIL: %s\n", what);
	++g_failures;
}

static PipelineKey Draw(uint64_t vs, uint64_t ps)
{
	PipelineKey k{};
	k.vertexShader = vs;
	k.pixelShader  = ps;
	k.topology = 3u;
	k.samples = 1u;
	k.colors = 1u;
	k.colorFormat[0] = 87u;
	k.sampleMask = 0xFFFFFFFFu;
	return k;
}

static PipelineList Next(const PipelineList &list)
{
	const auto bytes = list.Write();
	PipelineList next;
	next.Read(bytes.data(), bytes.size());
	return next;
}

int main()
{
	Check(BuiltInShaderName("PsMain", "ps_5_0") == BuiltInShaderName("PsMain", "ps_5_0"), "the same entry has the same name");
	Check(BuiltInShaderName("PsMain", "ps_5_0") != BuiltInShaderName("PsMain", "ps_4_0"), "another profile is another name");
	Check(BuiltInShaderName("Ps", "Mainps_5_0") != BuiltInShaderName("PsMain", "ps_5_0"), "the border between the two counts");
	Check(GameShaderName(7u, true, false) != GameShaderName(7u, true, true) && GameShaderName(7u, true, false) != GameShaderName(7u, false, false),
	      "the forms of one game shader differ");
	Check(PipelineTopologyClass(4u) == 3u && PipelineTopologyClass(5u) == 3u && PipelineTopologyClass(3u) == 2u && PipelineTopologyClass(1u) == 1u,
	      "strips and lists are one class");
	Check(PipelineTopologyClass(0u) == 0u && PipelineTopologyClass(33u) == 0u, "patches are not remembered");

	PipelineKey bad = Draw(1u, 2u);
	bad.samples = 3u;
	Check(!IsPlausiblePipelineKey(bad), "a sample count no card has");
	bad = Draw(1u, 2u);
	bad.elements = 1u;
	Check(!IsPlausiblePipelineKey(bad), "a vertex element without a name");
	memset(bad.element[0].semantic, 'A', sizeof(bad.element[0].semantic));
	Check(!IsPlausiblePipelineKey(bad), "a name without an end");
	bad = Draw(1u, 2u);
	bad.colors = 0u;
	Check(!IsPlausiblePipelineKey(bad), "nothing to draw into");
	bad.depthFormat = 45u;
	Check(IsPlausiblePipelineKey(bad), "depth alone is fine");
	Check(!IsPlausiblePipelineKey(Draw(0u, 2u)), "no vertex shader");

	PipelineList list;
	Check(list.Seen(Draw(1u, 2u)), "a new combination changes the list");
	Check(!list.Seen(Draw(1u, 2u)), "the second time it does not");
	Check(list.Seen(Draw(1u, 3u)) && list.Entries().size() == 2u, "another shader is another combination");
	Check(!list.Seen(Draw(0u, 3u)) && list.Entries().size() == 2u, "nonsense is not taken");

	PipelineList second = Next(list);
	Check(second.Session() == list.Session() + 1u && second.Entries().size() == 2u, "the list survives a start");
	Check(second.Entries()[0].key == Draw(1u, 2u), "unchanged");
	Check(second.Seen(Draw(1u, 2u)), "first use in a session is worth writing");

	for (uint32_t i = 0u; i < PipelineList::kForgetAfter; ++i) {
		second = Next(second);
		second.Seen(Draw(1u, 2u));
	}
	second = Next(second);
	Check(second.Entries().size() == 1u && second.Entries()[0].key == Draw(1u, 2u), "what is not met for long is forgotten");

	const PipelineKey one = Draw(1u, 2u);
	Check(second.MarkBroken(PipelineHash(&one, sizeof(one))) && !second.MarkBroken(12345u), "the broken one is found by its hash");
	second = Next(second);
	Check((second.Entries()[0].flags & PipelineList::kBroken) != 0u, "and stays marked");
	second.Seen(one);
	Check((second.Entries()[0].flags & PipelineList::kBroken) != 0u, "also when the game uses it");

	auto bytes = list.Write();
	bytes[bytes.size() / 2u] ^= 1u;
	PipelineList damaged;
	damaged.Read(bytes.data(), bytes.size());
	Check(damaged.Entries().empty() && damaged.Session() == 1u, "a damaged file is an empty list");
	bytes = list.Write();
	damaged.Read(bytes.data(), bytes.size() - 1u);
	Check(damaged.Entries().empty(), "a short file is an empty list");
	damaged.Read(nullptr, 0u);
	Check(damaged.Entries().empty(), "no file is an empty list");

	PipelineList full;
	for (uint32_t i = 0u; i < PipelineList::kMaxKeys; ++i) full.Seen(Draw(1u, 100u + i));
	Check(!full.Seen(Draw(1u, 5u)) && full.Entries().size() == PipelineList::kMaxKeys, "a list full of this session's own takes no more");
	full = Next(full);
	full.Seen(Draw(1u, 100u));
	Check(full.Seen(Draw(1u, 5u)) && full.Entries().size() == PipelineList::kMaxKeys, "the oldest makes room");
	Check(full.Entries()[0].key == Draw(1u, 100u), "not the one in use");

	std::printf("pipeline_key: %d failures\n", g_failures);
	return g_failures == 0 ? 0 : 1;
}
