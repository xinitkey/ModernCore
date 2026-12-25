// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// The table of model names answers like the game's own search, without searching for names that do not exist.
#include "sim/model_name_index.h"
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>
using namespace mc::sim;

static int g_failures = 0;
static void Check(bool ok, const char *what)
{
	if (ok) return;
	++g_failures;
	std::printf("FAIL %s\n", what);
}

struct Description { uint32_t unused = 0u, key = 0u; };

// What the game does.
static void *Search(void *const *list, uint32_t key, int32_t first, int32_t last)
{
	for (int32_t i = first; i <= last; ++i)
		if (list[i] && static_cast<const Description *>(list[i])->key == key) return list[i];
	return nullptr;
}

static void TestLikeTheGame()
{
	constexpr int32_t kCount = 3000;
	std::vector<Description> all(kCount);
	std::vector<void *> list(kCount, nullptr);
	uint32_t seed = 12345u;
	const auto next = [&] { return seed = seed * 1664525u + 1013904223u, seed >> 8u; };
	for (int32_t i = 0; i < kCount; ++i) {
		all[static_cast<size_t>(i)].key = next() % 2000u * 65537u; // many twice, many in one chain
		if (next() % 4u != 0u) list[static_cast<size_t>(i)] = &all[static_cast<size_t>(i)];
	}
	ModelNameIndex index;
	bool same = true, numbered = true;
	for (uint32_t round = 0u; round < 20000u; ++round) {
		const uint32_t key   = next() % 2200u * 65537u;
		const int32_t  first = static_cast<int32_t>(next() % kCount), last = first + static_cast<int32_t>(next() % 500u);
		int32_t        at    = -1;
		void *const    found = index.Find(list.data(), kCount, key, first, last, 1000u, &at);
		same     = same && found == Search(list.data(), key, first, last < kCount ? last : kCount - 1);
		numbered = numbered && (!found || list[static_cast<size_t>(at)] == found);
	}
	Check(same, "the same answers as the game's search");
	Check(numbered, "with the right number");
	Check(index.rebuilds == 1u && index.misses > 1000u, "thousands of missing names, one pass over the list");
}

static void TestChanges()
{
	Description a{ 0u, 11u }, b{ 0u, 22u }, c{ 0u, 33u };
	std::vector<void *> list{ &a, nullptr, &b, nullptr };
	ModelNameIndex index;
	const auto find = [&](uint32_t key, uint32_t now) { return index.Find(list.data(), 4, key, 0, 3, now, nullptr); };
	Check(find(11u, 0u) == &a && find(33u, 0u) == nullptr, "before");
	list[3] = &c;
	Check(find(33u, 0u) == &c, "a new description is found at once");
	list[0] = nullptr;
	Check(find(11u, 0u) == nullptr, "a removed one is not found");
	b.key = 44u;
	Check(find(22u, 0u) == nullptr, "nor the old name of a renamed one");
	Check(find(44u, ModelNameIndex::kTrustMs + 1u) == &b, "its new name is found soon after");
	const uint32_t before = index.rebuilds;
	for (int i = 0; i < 50; ++i) find(77u, ModelNameIndex::kTrustMs + 2u);
	Check(index.rebuilds == before, "a name that does not exist costs nothing more");
	index.Forget();
	Check(find(33u, 0u) == &c, "after forgetting the table");
}

static void TestFiles()
{
	Description a{ 0u, 11u }, b{ 0u, 22u }, c{ 0u, 33u };
	std::vector<void *> list{ &a, nullptr };
	ModelNameIndex index;
	const auto find = [&](uint32_t key, uint32_t file, uint32_t now) { return index.Find(list.data(), 2, key, 0, 1, now, nullptr, file); };
	Check(find(22u, 5u, 0u) == nullptr && index.rebuilds == 1u, "the first name of a file makes the table");
	list[1] = &b;
	Check(find(22u, 5u, 0u) == nullptr && index.rebuilds == 1u, "the list is not looked at again for the same file");
	Check(find(22u, 6u, 0u) == &b, "it is for the next file");
	list[1] = nullptr;
	Check(find(33u, 6u, ModelNameIndex::kTrustMs * 2u) == nullptr && index.rebuilds == 2u, "nor does the table grow old within a file");
	list[1] = &c;
	Check(find(33u, 0u, 0u) == &c, "without a file it is always looked at");
	Check(find(44u, 7u, 0u) == nullptr, "a file whose first name is missing");
	index.Forget();
	Check(find(33u, 7u, 0u) == &c, "after forgetting the table");
}

static void TestLimits()
{
	Description a{ 0u, 11u };
	std::vector<void *> list{ &a, &a, reinterpret_cast<void *>(uintptr_t{ 0x1234u }) };
	ModelNameIndex index;
	int32_t at = -1;
	Check(index.Find(list.data(), 3, 11u, -5, 100, 0u, &at) == &a && at == 0, "a range beyond the list");
	Check(index.Find(list.data(), 3, 11u, 1, 1, 0u, &at) == &a && at == 1, "a range of one");
	Check(index.Find(list.data(), 3, 11u, 2, 1, 0u, &at) == nullptr, "an empty range");
	Check(index.Find(nullptr, 3, 11u, 0, 2, 0u, &at) == nullptr && index.Find(list.data(), 0, 11u, 0, 2, 0u, &at) == nullptr, "no list");
	std::vector<void *> longer{ nullptr, nullptr, nullptr, &a };
	Check(index.Find(longer.data(), 4, 11u, 0, 3, 0u, &at) == &a && at == 3, "another list");
}

static void TestKey()
{
	uint32_t table[256];
	for (uint32_t i = 0u; i < 256u; ++i) {
		uint32_t v = i;
		for (int bit = 0; bit < 8; ++bit) v = (v >> 1u) ^ ((v & 1u) ? 0xEDB88320u : 0u);
		table[i] = v;
	}
	uint32_t small1 = 0u, large = 0u, digits = 0u;
	Check(ModelNameKey(table, "123456789", digits) && digits == ~0xCBF43926u, "the usual checksum without its last step");
	Check(ModelNameKey(table, "lamppost_z{", small1) && ModelNameKey(table, "LAMPPOST_Z{", large) && small1 == large, "small letters count as large ones");
	Check(!ModelNameKey(table, "caf\xE9", small1), "other letters are left to the game");
	Check(ModelNameKey(table, "", small1) && small1 == ~0u, "an empty name");
}

int main()
{
	TestLikeTheGame();
	TestChanges();
	TestFiles();
	TestLimits();
	TestKey();
	std::printf("model_name_index failures=%d\n", g_failures);
	return g_failures ? 1 : 0;
}
