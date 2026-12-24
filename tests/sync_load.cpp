// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Of the models in the loading queue only those somebody asked for are marked urgent.
#include "sim/sync_load_policy.h"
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

struct Queue {
	static constexpr uint32_t kStart = 90u, kEnd = 91u;
	std::vector<uint8_t> table = std::vector<uint8_t>(100u * kQueueEntrySize, 0);
	uint32_t             last   = kStart;
	int32_t              urgent = 0;
	uint16_t             ids[kMaxAskedFor] = {};

	Queue() { Link(kStart, static_cast<int16_t>(kEnd)); }
	void Link(uint32_t from, int16_t to) { std::memcpy(&table[from * kQueueEntrySize + 2u], &to, 2); }
	uint8_t &Flags(uint32_t id) { return table[id * kQueueEntrySize + 6u]; }
	uint8_t &State(uint32_t id) { return table[id * kQueueEntrySize + 16u]; }
	void Add(uint32_t id, uint8_t flags)
	{
		Link(last, static_cast<int16_t>(id));
		Link(id, static_cast<int16_t>(kEnd));
		Flags(id) = flags;
		State(id) = 2u;
		if (flags & kUrgent) ++urgent;
		last = id;
	}
	UrgentPick Mark() { return MarkAskedFor(table.data(), kStart, kEnd, urgent, ids); }
};

static void TestMark()
{
	Queue q;
	for (uint32_t id = 1u; id <= 40u; ++id) q.Add(id, 0u);
	q.Add(50u, 4u);         // a script needs it
	q.Add(51u, 2u | 0x20u); // the game needs it
	q.Add(52u, 8u);         // an animation that has to stay
	q.Add(53u, kUrgent);    // urgent already
	q.Add(54u, 0x20u);      // part of a scene being loaded
	const UrgentPick pick = q.Mark();
	Check(pick.valid && pick.asked == 4u && pick.others == 41u, "what was asked for is told from the background");
	Check(q.urgent == 4, "the count of urgent models follows, none counted twice");
	Check((q.Flags(50u) & kUrgent) && (q.Flags(51u) & kUrgent) && (q.Flags(52u) & kUrgent) && q.Flags(51u) == (2u | 0x20u | kUrgent), "they are marked");
	Check(q.Flags(1u) == 0u && q.Flags(54u) == 0x20u, "the others are not");
	Check(q.ids[0] == 50u && q.ids[3] == 53u, "their numbers are kept");
	Check(CountNotLoaded(q.table.data(), q.ids, pick.asked) == 4u, "all still missing");
	for (uint32_t i = 0u; i < 3u; ++i) q.State(q.ids[i]) = kStateLoaded;
	q.State(53u) = 3u;
	Check(CountNotLoaded(q.table.data(), q.ids, pick.asked) == 1u, "a model that is only being read is missing");
}

static void TestNothingToGain()
{
	Queue empty;
	Check(empty.Mark().valid && empty.Mark().asked == 0u, "an empty queue");
	Queue q;
	q.Add(7u, 4u);
	const UrgentPick pick = q.Mark();
	Check(pick.valid && pick.others == 0u && q.urgent == 0 && q.Flags(7u) == 4u, "without a background nothing is marked");
}

static void TestDamagedQueue()
{
	Queue open;
	open.Add(1u, 0u);
	open.Add(2u, 4u);
	open.Link(2u, -1);
	Check(!open.Mark().valid && open.urgent == 0 && open.Flags(2u) == 4u, "a queue without an end is left alone");
	Queue ring;
	ring.Add(1u, 0u);
	ring.Add(2u, 0u);
	ring.Link(2u, 1);
	Check(!ring.Mark().valid && ring.urgent == 0, "so is a ring");
	Queue q;
	Check(!MarkAskedFor(q.table.data(), 0x8000u, Queue::kEnd, q.urgent, q.ids).valid, "and entries outside the table");
}

static void Put(std::vector<uint8_t> &code, uint32_t at, const char *bytes, size_t size) { std::memcpy(&code[at], bytes, size); }

static void TestLayout()
{
	std::vector<uint8_t> all(kLoadAllSize, 0x90), request(kRequestSize, 0x90);
	Put(all, 0x31u, "\xA1\x54\x4C\x8E\x00\x66\x8B\x40\x02\x66\x3D\xFF\xFF\x75\x04\x33\xC0\xEB\x0F\x8B\x15\xB4\x54\x96\x00", 25);
	Put(all, 0x4Au, "\x0F\xBF\xC0\x8D\x0C\x80\x8D\x04\x8A\x3B\x05\x58\x4C\x8E\x00", 15);
	Put(all, 0xCFu, "\x8A\x44\x24\x10\x84\xC0\x74\x09\xA1\xA0\x4B\x8E\x00", 13);
	Put(request, 0x55u, "\x8D\xB7\xC0\x4C\x8E\x00\x0A\xD3\x88\x56\x06", 11);
	Put(request, 0x11Bu, "\x81\xFD\x20\x4E\x00\x00\x7D\x31\x8B\x2C\xAD\xC8\xB0\xA9\x00\x0F\xBF\x4D\x0A\x53\x51\xE8\xEB\xE7\xFF\xFF", 26);
	const QueueLayout stock = ReadQueueLayout(all.data(), request.data());
	Check(stock.table == 0x8E4CC0u && stock.startVar == 0x8E4C54u && stock.endVar == 0x8E4C58u && stock.poolVar == 0x9654B4u &&
	      stock.urgentVar == 0x8E4BA0u, "the stock queue");
	Check(stock.infos == 0xA9B0C8u && stock.firstTxd == 20000u && 0x4087E0u + stock.requestTxd == 0x407100u, "the stock descriptions");
	auto other = request;
	other[0x12Au] = 0xE9;
	Check(ReadQueueLayout(all.data(), other.data()).table == 0x8E4CC0u && ReadQueueLayout(all.data(), other.data()).infos == 0u,
	      "changed descriptions only cost the textures");
	constexpr size_t kLooked[] = { 0x31, 0x36, 0x44, 0x4A, 0x54, 0xCF, 0xD7 };
	for (const size_t at : kLooked) {
		auto bad = all;
		bad[at] ^= 0x40u;
		Check(ReadQueueLayout(bad.data(), request.data()).table == 0u, "changed code is refused");
	}
	other = request;
	other[0x5Bu] ^= 1u;
	Check(ReadQueueLayout(all.data(), other.data()).table == 0u, "in the other function as well");
}

int main()
{
	TestMark();
	TestNothingToGain();
	TestDamagedQueue();
	TestLayout();
	std::printf("sync_load failures=%d\n", g_failures);
	return g_failures ? 1 : 0;
}
