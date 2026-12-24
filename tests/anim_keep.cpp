// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Animation blocks that are removed and asked for again in a circle stay loaded; everything else is removed as before.
#include "sim/anim_keep_policy.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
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

constexpr uint32_t kLimit = 1024u << 20, kUsed = 300u << 20;

static void Put32(std::vector<uint8_t> &code, size_t at, uint32_t v) { std::memcpy(code.data() + at, &v, 4); }
static void Put(std::vector<uint8_t> &code, size_t at, const char *bytes, size_t n) { std::memcpy(code.data() + at, bytes, n); }

// Only the bytes the reader looks at.
static std::vector<uint8_t> RemoveModelCode(uint32_t table, uint32_t first, uint32_t end)
{
	std::vector<uint8_t> code(0x190u, 0x90u);
	Put(code, 0x05, "\x57\x8D\x3C\xB6\xC1\xE7\x02\x8A\x87", 9);
	Put32(code, 0x0E, table);
	Put(code, 0x12, "\x84\xC0", 2);
	Put(code, 0xD6, "\x81\xFE", 2);
	Put32(code, 0xD8, first);
	Put(code, 0xF1, "\x81\xFE", 2);
	Put32(code, 0xF3, end);
	Put(code, 0x182, "\x0F\xBF\x87", 3);
	Put32(code, 0x185, table - 0x10u);
	return code;
}

static void TestKeeper()
{
	const auto k = std::make_unique<AnimKeeper>();
	uint32_t now = 5000u;
	for (int i = 0; i < 3; ++i) {
		Check(!k->OnRemove(7u, now, kUsed, kLimit), "the first removals go through");
		k->OnLoaded(7u, now += 1500u);
	}
	Check(k->OnRemove(7u, now += 100u, kUsed, kLimit), "a block that came back three times stays");
	Check(k->OnRemove(7u, now += 100u, kUsed, kLimit), "and keeps staying");
	Check(!k->OnRemove(8u, now, kUsed, kLimit), "other blocks are not affected");
	Check(!k->OnRemove(7u, now, kLimit / 2u, kLimit), "it goes when half of the memory is used");
	k->OnLoaded(7u, now += 1000u);
	Check(k->OnRemove(7u, now, kUsed, kLimit), "it is still known as a returning block");
	Check(!k->OnRemove(7u, now += AnimKeeper::kForgetMs + 1u, kUsed, kLimit), "it is forgotten after two quiet minutes");

	for (int i = 0; i < 6; ++i) {
		Check(!k->OnRemove(9u, now, kUsed, kLimit), "slow returns never keep a block");
		k->OnLoaded(9u, now += AnimKeeper::kReturnMs + 1u);
	}
	for (int i = 0; i < 6; ++i) k->OnLoaded(10u, now += 10u);
	Check(!k->OnRemove(10u, now, kUsed, kLimit), "loading without a removal does not count");
	k->OnLoaded(AnimKeeper::kMaxBlocks, now);
	Check(!k->OnRemove(AnimKeeper::kMaxBlocks, now, kUsed, kLimit), "a block outside the table is left to the game");
}

static void TestUnlink()
{
	uint8_t table[6 * kStreamEntrySize];
	std::memset(table, 0, sizeof(table));
	const auto link = [&](uint32_t id, int16_t next, int16_t prev) {
		std::memcpy(table + id * kStreamEntrySize, &next, 2);
		std::memcpy(table + id * kStreamEntrySize + 2, &prev, 2);
	};
	const auto is = [&](uint32_t id, int16_t next, int16_t prev) {
		int16_t have[2];
		std::memcpy(have, table + id * kStreamEntrySize, 4);
		return have[0] == next && have[1] == prev;
	};
	// head 4 <-> 1 <-> 2 <-> tail 5; model 3 is in no list
	link(4u, 1, -1); link(1u, 2, 4); link(2u, 5, 1); link(5u, -1, 2); link(3u, -1, -1);
	Check(UnlinkStreamEntry(table, 3u) && is(3u, -1, -1), "a model in no list is fine as it is");
	Check(UnlinkStreamEntry(table, 1u), "a listed model is taken out");
	Check(is(1u, -1, -1) && is(4u, 2, -1) && is(2u, 5, 4) && is(5u, -1, 2), "its neighbours are joined");
	link(1u, 2, 4);
	Check(!UnlinkStreamEntry(table, 1u) && is(1u, 2, 4) && is(2u, 5, 4), "links that do not agree are not touched");
	link(1u, 2, -1);
	Check(!UnlinkStreamEntry(table, 1u), "a half linked model is refused");
}

static void TestSite()
{
	const RemoveModelSite stock = ReadRemoveModelSite(RemoveModelCode(0x8E4CD0u, 25575u, 25755u).data());
	Check(stock.stateTable == 0x8E4CD0u && stock.firstAnim == 25575u && stock.animCount == 180u, "the stock layout");
	const RemoveModelSite moved = ReadRemoveModelSite(RemoveModelCode(0x12345670u, 31000u, 31400u).data());
	Check(moved.stateTable == 0x12345670u && moved.firstAnim == 31000u && moved.animCount == 400u, "a moved table and new ranges");
	auto code = RemoveModelCode(0x8E4CD0u, 25575u, 25755u);
	Put(code, 0, "\xE9\x01\x02\x03\x04", 5);
	Check(ReadRemoveModelSite(code.data()).stateTable != 0u, "another module's jump at the start is accepted");
	for (const size_t at : { size_t(0x05), size_t(0x0C), size_t(0x12), size_t(0xD6), size_t(0xF1), size_t(0x182), size_t(0x185) }) {
		auto bad = RemoveModelCode(0x8E4CD0u, 25575u, 25755u);
		bad[at] ^= 0x40u;
		Check(ReadRemoveModelSite(bad.data()).stateTable == 0u, "changed code is refused");
	}
	Check(ReadRemoveModelSite(RemoveModelCode(0x8E4CD0u, 25755u, 25575u).data()).stateTable == 0u, "an empty range is refused");
	Check(ReadRemoveModelSite(RemoveModelCode(0x8E4CD0u, 40000u, 40100u).data()).stateTable == 0u, "ids over 16 bits are refused");
}

int main()
{
	TestKeeper();
	TestUnlink();
	TestSite();
	if (g_failures == 0) std::printf("anim_keep: all checks passed\n");
	return g_failures == 0 ? 0 : 1;
}
