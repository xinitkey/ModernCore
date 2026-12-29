// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// The model table is read from the running code of CStreaming::RemoveModel.
#include "sim/model_removal_policy.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
using namespace mc::sim;

static int g_failures = 0;
static void Check(bool ok, const char *what)
{
	if (ok) return;
	++g_failures;
	std::printf("FAIL %s\n", what);
}

// Only the bytes the reader looks at.
static std::vector<uint8_t> Code(uint32_t table, uint32_t firstTxd)
{
	std::vector<uint8_t> code(0x190u, 0x90);
	std::memcpy(&code[0x05], "\x57\x8D\x3C\xB6\xC1\xE7\x02\x8A\x87", 9);
	std::memcpy(&code[0x0E], &table, 4);
	std::memcpy(&code[0x12], "\x84\xC0", 2);
	std::memcpy(&code[0x26], "\x81\xFE", 2);
	std::memcpy(&code[0x28], &firstTxd, 4);
	return code;
}

// CStreaming::RemoveLeastUsedModel of the 1.0 US game, as far as it is looked at.
static std::vector<uint8_t> LeastUsedCode()
{
	std::vector<uint8_t> code(kLeastUsedSize, 0x90);
	const auto put = [&](size_t at, const char *bytes, size_t size) { std::memcpy(&code[at], bytes, size); };
	put(0x00, "\xA1\x5C\x4C\x8E\x00\x66\x8B\x40\x02\x66\x3D\xFF\xFF\x53\x56\x57\x75\x04\x33\xFF\xEB\x0F\x8B\x15\xB4\x54\x96\x00", 28);
	put(0x1C, "\x0F\xBF\xC0\x8D\x0C\x80\x8D\x3C\x8A\x3B\x3D\x60\x4C\x8E\x00", 15);
	put(0x40, "\x8B\xCF\x81\xE9\xC0\x4C\x8E\x00", 8);
	put(0x85, "\x81\xFE\x20\x4E\x00\x00\x7D\x17\x8B\x04\xB5\xC8\xB0\xA9\x00\x66\x83\x78\x08\x00\x0F\x84", 22);
	return code;
}

// A small copy of the game's bookkeeping. The list runs from the newest model to the oldest.
struct Game {
	static constexpr uint32_t kModels = 3000u, kStart = 3000u, kEnd = 3001u;
	std::vector<uint8_t>              table = std::vector<uint8_t>((kModels + 2u) * kStreamEntrySize, 0);
	std::vector<std::vector<uint8_t>> infos = std::vector<std::vector<uint8_t>>(kModels, std::vector<uint8_t>(16u, 0));
	std::vector<const uint8_t *>      infoPointers;
	std::vector<uint16_t>             removed;

	Game()
	{
		for (const auto &info : infos) infoPointers.push_back(info.data());
		Link(kStart, kEnd);
	}
	int16_t Read(uint32_t id, uint32_t at) const { int16_t v = 0; std::memcpy(&v, &table[id * kStreamEntrySize + at], 2); return v; }
	void    Write(uint32_t id, uint32_t at, uint32_t v) { const auto s = static_cast<int16_t>(v); std::memcpy(&table[id * kStreamEntrySize + at], &s, 2); }
	void    Link(uint32_t newer, uint32_t older) { Write(newer, 0u, older); Write(older, 2u, newer); }
	void    Use(uint32_t id, uint8_t users) { infos[id][8] = users; }
	void    Load(uint32_t id, bool kept)
	{
		table[id * kStreamEntrySize + 0x10u] = 1u;
		if (kept) return;
		const auto newest = static_cast<uint32_t>(Read(kStart, 0u));
		Link(id, newest);
		Link(kStart, id);
	}
	void Remove(uint32_t id, bool kept)
	{
		table[id * kStreamEntrySize + 0x10u] = 0u;
		if (!kept) Link(static_cast<uint32_t>(Read(id, 2u)), static_cast<uint32_t>(Read(id, 0u)));
		removed.push_back(static_cast<uint16_t>(id));
	}
};

static void CheckCleaningInParts()
{
	constexpr uint32_t kLimit = 1024u << 20;
	Check(ChooseCleaning(511u << 20, kLimit, true) == Cleaning::skipped, "nothing is done while there is memory");
	Check(ChooseCleaning(512u << 20, kLimit, true) == Cleaning::inParts, "from a half on in parts");
	Check(ChooseCleaning(512u << 20, kLimit, false) == Cleaning::whole, "at once when the list is not known");
	Check(ChooseCleaning(768u << 20, kLimit, true) == Cleaning::whole, "at once when the memory gets short");
	Check(ChooseCleaning(0u, 0u, true) == Cleaning::whole, "at once without a limit");
	Check(IsCleaningEnough(383u << 20, kLimit) && !IsCleaningEnough(384u << 20, kLimit), "until three eighths are left");

	const LoadedLayout known = ReadLoadedLayout(LeastUsedCode().data());
	Check(known.table == 0x8E4CC0u && known.poolVar == 0x9654B4u && known.startVar == 0x8E4C60u && known.endVar == 0x8E4C5Cu &&
	      known.infos == 0xA9B0C8u && known.firstTxd == 20000u, "the addresses in the game's code");
	for (const size_t at : { 0x00u, 0x08u, 0x1Du, 0x26u, 0x41u, 0x85u, 0x8Bu, 0x97u }) {
		auto bad = LeastUsedCode();
		bad[at] ^= 0x40u;
		Check(ReadLoadedLayout(bad.data()).table == 0u, "changed code of the list is refused");
	}

	Game game;
	for (uint32_t id = 1000u; id < 1040u; ++id) game.Load(id, false);
	game.Load(400u, false); // a car
	game.Use(1001u, 1u);
	game.Use(1005u, 2u);
	uint16_t     ids[kCleanedPerTick];
	UnusedModels unused;
	unused.Take(game.table.data(), game.infoPointers.data(), Game::kModels);
	Check(unused.Has(1000u) && !unused.Has(1001u) && !unused.Has(400u) && !unused.Has(1040u), "what was unused at that moment");
	game.Load(1040u, false); // comes in while the cleaning goes on
	const auto pick = [&] { return PickOldestUnused(game.table.data(), game.infoPointers.data(), unused, Game::kStart, Game::kEnd, ids); };
	UnusedPick part = pick();
	const uint16_t oldest[kCleanedPerTick] = { 1000, 1002, 1003, 1004, 1006, 1007, 1008, 1009 };
	Check(part.valid && part.count == kCleanedPerTick && std::memcmp(ids, oldest, sizeof(oldest)) == 0, "the oldest unused ones go first");
	uint32_t ticks = 0u;
	for (; part.valid && part.count > 0u && ticks < 100u; part = pick(), ++ticks)
		for (uint32_t i = 0u; i < part.count; ++i) game.Remove(ids[i], false);
	Check(game.removed.size() == 38u && ticks == 5u, "all unused ones in the end, eight per tick");
	Check(game.table[400u * kStreamEntrySize + 0x10u] == 1u && game.table[1001u * kStreamEntrySize + 0x10u] == 1u, "cars and what is in use stay");
	Check(game.table[1040u * kStreamEntrySize + 0x10u] == 1u, "and what was loaded after the client asked");
	unused.Forget(1000u);
	game.Load(1000u, false);
	Check(pick().count == 0u, "what went and came back is wanted by somebody");

	game.Write(1001u, 2u, 1005u); // a ring instead of a list
	game.Write(1005u, 2u, 1001u);
	Check(!pick().valid, "a broken list is noticed");
	game.Write(1001u, 2u, 0xFFFFu);
	Check(!pick().valid, "and one that ends too early");

	Game         kept;
	UnusedModels keptUnused;
	kept.Load(1500u, true);
	kept.Load(1501u, true);
	kept.Load(1502u, true);
	const auto pass = [&] {
		uint32_t taken = 0u, at = kFirstCleanedModel;
		keptUnused.Take(kept.table.data(), kept.infoPointers.data(), Game::kModels);
		while (at < Game::kModels) {
			const uint32_t count = PickKeptUnused(kept.table.data(), kept.infoPointers.data(), keptUnused, Game::kModels, at, ids);
			for (uint32_t i = 0u; i < count; ++i) kept.Remove(ids[i], true);
			taken += count;
		}
		return taken;
	};
	Check(pass() == 0u, "what a script keeps gets time to be used");
	kept.Use(1501u, 1u);
	keptUnused.Forget(1502u); // loaded again in between
	Check(pass() == 1u && kept.removed.size() == 1u && kept.removed[0] == 1500u, "and goes when it is still unused the next time");
	kept.Use(1501u, 0u);
	Check(pass() == 1u && kept.removed[1] == 1502u, "being used or loaded again in between counts");
	Check(pass() == 1u && kept.removed[2] == 1501u, "for one more time");
}

int main()
{
	const RemoveModelSite stock = ReadRemoveModelSite(Code(0x8E4CD0u, 20000u).data());
	Check(stock.stateTable == 0x8E4CD0u && stock.firstTxd == 20000u, "the stock layout");
	auto hooked = Code(0x12345670u, 26000u);
	std::memcpy(&hooked[0], "\xE9\x01\x02\x03\x04", 5);
	const RemoveModelSite moved = ReadRemoveModelSite(hooked.data());
	Check(moved.stateTable == 0x12345670u && moved.firstTxd == 26000u, "a moved table behind another module's jump");
	constexpr size_t kLooked[] = { 0x05, 0x0C, 0x12, 0x26 };
	for (const size_t at : kLooked) {
		auto bad = Code(0x8E4CD0u, 20000u);
		bad[at] ^= 0x40u;
		Check(ReadRemoveModelSite(bad.data()).stateTable == 0u, "changed code is refused");
	}
	Check(!IsCleaningWorthIt(300u << 20, 1024u << 20), "plenty of memory left, the client's cleaning is skipped");
	Check(IsCleaningWorthIt(512u << 20, 1024u << 20) && IsCleaningWorthIt(900u << 20, 1024u << 20), "half of it taken, it is done");
	Check(IsCleaningWorthIt(0u, 0u), "without a limit nothing is skipped");
	const uint8_t jump[] = { 0xE9, 0x6B, 0x76, 0x15, 0x01 }, code[] = { 0x56, 0x57, 0xBE, 0x32, 0x00 };
	Check(ReadJump(jump, 0x40CF80u) == 0x15645F0u && ReadJump(code, 0x40CF80u) == 0u, "the way into the game's function");
	CheckCleaningInParts();
	std::printf("model_removal failures=%d\n", g_failures);
	return g_failures ? 1 : 0;
}
