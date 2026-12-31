// ModernCore by Softik Inquisitor (https://github.com/xKumorio/ModernCore), modified in the xinitkey/ModernCore fork.
// SPDX-License-Identifier: CC-BY-NC-SA-4.0 (see LICENSE).
// Under Wine asking for the cursor can take as long as several pictures. Nobody who draws may wait for it.
#pragma comment(lib, "user32.lib")
#include "core/cursor_state.h"

#include <cstdio>

namespace {

int g_failures = 0;
void Check(bool ok, const char *what)
{
	if (ok) return;
	++g_failures;
	std::printf("FAIL: %s\n", what);
}

std::atomic<int>  g_place{ 1 };
std::atomic<bool> g_showing{ true };
std::atomic<int>  g_asked{ 0 };

mc::CursorState SlowAnswer()
{
	mc::CursorState s;
	s.ok      = true;
	s.showing = g_showing.load();
	s.shape   = reinterpret_cast<HCURSOR>(static_cast<uintptr_t>(16u));
	s.at      = { g_place.load(), 7 };
	++g_asked;
	Sleep(60u);
	return s;
}

double Ms()
{
	LARGE_INTEGER f, t;
	QueryPerformanceFrequency(&f);
	QueryPerformanceCounter(&t);
	return 1000.0 * static_cast<double>(t.QuadPart) / static_cast<double>(f.QuadPart);
}

template<class Fn> bool Within(DWORD ms, Fn &&done)
{
	for (const DWORD start = GetTickCount(); GetTickCount() - start < ms; Sleep(1u))
		if (done()) return true;
	return done();
}

} // namespace

int main()
{
	mc::CursorState hidden;
	hidden.ok = hidden.showing = true;
	Check(!hidden.Visible(), "a cursor without a shape is not seen");

	static mc::CursorWatch watch(&SlowAnswer);
	Check(watch.Read().at.x == 1, "the very first question gets a true answer");
	Check(Within(3000u, [] { const int before = g_asked.load(); watch.Read(); return g_asked.load() == before; }), "the thread takes over");

	g_place = 25;
	Check(Within(3000u, [] { return watch.Read().at.x == 25; }), "a moved cursor is noticed");
	g_showing = false;
	Check(Within(3000u, [] { return !watch.Read().Visible(); }), "a hidden cursor is noticed");

	double longest = 0.0;
	int slow = 0;
	const int before = g_asked.load();
	for (int i = 0; i < 300; ++i) {
		const double start = Ms();
		watch.Read();
		const double took = Ms() - start;
		if (took > longest) longest = took;
		slow += took > 30.0 ? 1 : 0;
		Sleep(1u);
	}
	std::printf("300 questions: the longest took %.2f ms, the system was asked %d times\n", longest, g_asked.load() - before);
	Check(slow <= 3, "nobody waits for the slow answer"); // a busy computer may still hold this thread up now and then
	Check(g_asked.load() - before < 100, "many questions, few answers from the system");

	const mc::CursorState real = mc::ReadCursorState(), direct = mc::AskCursorState();
	Check(real.ok == direct.ok, "Windows is asked directly");
	if (!g_failures) std::puts("cursor_state: OK");
	return g_failures ? 1 : 0;
}
