// 4.21.30: paint specks inside a road picture must go, lane lines must stay (all sizes the game uses)
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include "../addon/zan_road.hpp"
#include "../addon/zan_pave.hpp"
int main()
{
	int bad = 0;
	for (uint32_t S : { 2048u, 1024u, 512u, 256u }) {
		std::vector<float> px(size_t(S) * S * 4, 1.f);
		for (uint32_t y = 0; y < S; ++y) for (uint32_t x = 0; x < S; ++x) for (int c = 0; c < 3; ++c) px[(size_t(y) * S + x) * 4 + c] = .22f + .05f * zroad::rnd(x, y, 5);
		auto rect = [&](float x0, float y0, float x1, float y1) { for (int y = int(y0 * S); y < int(y1 * S); ++y) for (int x = int(x0 * S); x < int(x1 * S); ++x) for (int c = 0; c < 3; ++c) px[(size_t((y + S) % S) * S + (x + S) % S) * 4 + c] = .85f; };
		rect(.10f, .20f, .13f, .70f);   // dash
		rect(.90f, -.20f, .93f, .15f);  // dash over the edge of the picture
		for (int i = 0; i < 60; ++i) { const float x = .2f + .6f * zroad::rnd(i, 1, 3), y = zroad::rnd(i, 2, 3) * .9f, r = .01f + .03f * zroad::rnd(i, 3, 3); rect(x, y, x + r, y + r * .6f); }
		const float base[3] = { .03f, .03f, .03f }, line[3] = { 1, .1f, 0 };
		zpave::lay(8, S, S, px, base, 1, 7, line);
		size_t red = 0; for (uint32_t y = 0; y < S; ++y) for (uint32_t x = uint32_t(S * .18f); x < uint32_t(S * .86f); ++x) red += px[(size_t(y) * S + x) * 4] > .3f;
		auto at = [&](float x, float y) { return px[(size_t(y * S) * S + size_t(x * S)) * 4]; };
		const bool ok = red == 0 && at(.115f, .45f) > .6f && at(.915f, .05f) > .6f && at(.915f, .95f) > .6f;
		printf("SPECK %u left=%zu line=%.2f edge=%.2f,%.2f %s\n", S, red, at(.115f, .45f), at(.915f, .05f), at(.915f, .95f), ok ? "PASS" : "FAIL"); bad += !ok;
	}
	return bad;
}
