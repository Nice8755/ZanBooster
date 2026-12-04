// zan_fx.hpp (4.20.68): ลายพิเศษของ Zan วาดลงรูปของเกม (สร้างจากสูตร ไม่ได้ก๊อปรูปจากม็อดอื่น)
// หิมะ / ใบไม้ร่วงบนพื้น / ถนนเปียกเงา · ทำกับรูปเต็มชั้นแรก (rgba float) ต่อกันไร้รอย (ลายวนรอบขอบรูป)
#pragma once
#include <algorithm>
#include "zan_sky.hpp"

namespace zfx {
using namespace zroad;

inline uint32_t hh(uint32_t x, uint32_t y, uint32_t s)
{
	uint32_t h = x * 374761393u + y * 668265263u + s * 2246822519u;
	h = (h ^ (h >> 13)) * 1274126177u;
	return h ^ (h >> 16);
}
inline float hf(uint32_t x, uint32_t y, uint32_t s) { return (hh(x, y, s) & 0xFFFFFF) / 16777216.f; }
inline float lum3(const float *p) { return .299f * p[0] + .587f * p[1] + .114f * p[2]; }

// หิมะปกคลุม: เป็นหย่อม ๆ ตามลายฟุ้ง (ขอบนุ่ม) ยังเห็นลายเดิมจาง ๆ ใต้หิมะ · amt 0-1
inline void snow(uint32_t W, uint32_t H, std::vector<float> &px, float amt, uint32_t seed)
{
	for (uint32_t y = 0; y < H; ++y)
		for (uint32_t x = 0; x < W; ++x) {
			float *p = &px[(size_t(y) * W + x) * 4];
			const float u = (x + .5f) / W, v = (y + .5f) / H;
			const float n = zsky::fbm(u, v, 4, 5, seed), fine = zsky::fbm(u, v, 32, 3, seed + 911);
			const float cover = sstep(.36f, .56f, n * .82f + fine * .18f) * amt;
			if (cover <= 0) continue;
			const float L = lum3(p), w = .80f + .14f * fine + .10f * (L - .35f);
			const float s[3] = { w * .96f, w * .985f, std::min(1.f, w * 1.02f) }; // ขาวอมฟ้านิด ๆ แบบหิมะจริง
			for (int c = 0; c < 3; ++c) p[c] += (s[c] - p[c]) * cover * .92f;
		}
}

// ใบไม้ร่วงโรยบนพื้น: ใบรีหมุนสุ่ม สีส้ม แดง น้ำตาล เหลือง มีเส้นกลางใบ + เงาจาง ๆ · density 0-1
inline void leaves(uint32_t W, uint32_t H, std::vector<float> &px, float amt, uint32_t seed)
{
	const int cells = std::max(4, int(std::min(W, H) / 40));
	const float pal[5][3] = { { .78f, .34f, .08f }, { .66f, .16f, .06f }, { .52f, .30f, .12f }, { .86f, .62f, .14f }, { .58f, .22f, .10f } };
	const std::vector<float> src(px);
	for (uint32_t y = 0; y < H; ++y)
		for (uint32_t x = 0; x < W; ++x) {
			float *p = &px[(size_t(y) * W + x) * 4];
			const float gu = (x + .5f) / W * cells, gv = (y + .5f) / H * cells;
			const int cx = int(gu), cy = int(gv);
			float best = 0, shade = 0; int pick = -1; float rib = 0, tone = 1;
			for (int dy = -1; dy <= 1; ++dy)
				for (int dx = -1; dx <= 1; ++dx) {
					const uint32_t ix = uint32_t((cx + dx + cells) % cells), iy = uint32_t((cy + dy + cells) % cells);
					if (hf(ix, iy, seed) > .30f + .55f * amt) continue; // ช่องนี้ไม่มีใบ
					const float ox = cx + dx + .2f + .6f * hf(ix, iy, seed + 1), oy = cy + dy + .2f + .6f * hf(ix, iy, seed + 2);
					const float ang = hf(ix, iy, seed + 3) * 6.2831853f, r = .30f + .22f * hf(ix, iy, seed + 4);
					const float ddx = gu - ox, ddy = gv - oy, ca = std::cos(ang), sa = std::sin(ang);
					const float a = ddx * ca + ddy * sa, b = -ddx * sa + ddy * ca;
					// รูปใบ: รีแหลมหัวท้าย
					const float t = a / r, wdt = .42f * (1 - t * t);
					if (std::fabs(t) < 1 && std::fabs(b) < r * wdt) {
						const float edge = 1 - std::fabs(b) / (r * wdt);
						if (edge > best) { best = edge; pick = int(hh(ix, iy, seed + 5) % 5); rib = std::fabs(b) < r * .035f ? 1.f : 0.f; tone = .80f + .35f * hf(ix, iy, seed + 6); }
					} else {
						// เงาใต้ใบ (เลื่อนลงขวานิด)
						const float sb = -(ddx - .06f) * sa + (ddy - .06f) * ca, sa2 = (ddx - .06f) * ca + (ddy - .06f) * sa, st = sa2 / r;
						if (std::fabs(st) < 1 && std::fabs(sb) < r * .42f * (1 - st * st)) shade = std::max(shade, .22f);
					}
				}
			if (pick >= 0) {
				const float L = lum3(&src[(size_t(y) * W + x) * 4]);
				const float k = tone * (.85f + .3f * L) * (rib > 0 ? .72f : 1.f) * (.86f + .14f * std::min(1.f, best * 3));
				for (int c = 0; c < 3; ++c) p[c] = std::min(1.f, pal[pick][c] * k);
			} else if (shade > 0) {
				for (int c = 0; c < 3; ++c) p[c] *= 1 - shade;
			}
		}
}

// ถนนเปียกทั้งเส้น (ไม่มีแอ่ง): เข้มลง สีอิ่มขึ้น คอนทราสต์นิด ๆ แบบพื้นที่มีฟิล์มน้ำบาง ๆ ทั่วทั้งถนน · w 0-1
inline void wet(float w, float &r, float &g, float &b)
{
	if (w <= 0) return;
	const float L = .299f * r + .587f * g + .114f * b, d = 1 - .34f * w, c = 1 + .18f * w;
	// 4.20.76 เพิ่มสีเฉพาะถนนที่มีสีจริง · ถนนเทา (สีต่างกันนิดเดียวจากการบีบรูป) ไม่ขยาย ไม่งั้นออกชมพูม่วง
	const float ch = std::max({ r, g, b }) - std::min({ r, g, b }), sg = ch <= .05f ? 0.f : ch >= .14f ? 1.f : (ch - .05f) / .09f;
	const float s = 1 + .30f * w * sg;
	float o[3] = { L + (r - L) * s, L + (g - L) * s, L + (b - L) * s };
	for (float &v : o) { v *= d; v = .18f + (v - .18f) * c; v = v < 0 ? 0 : v > 1 ? 1 : v; }
	r = o[0]; g = o[1]; b = o[2];
}

// รูปความเงาของถนน (specular): ดันขึ้นหาค่าสูงสุด เกมสะท้อนแสงไฟ/ฟ้าบนถนนเองด้วยระบบของเกม · w 0-1
inline void gloss(float w, float &r, float &g, float &b)
{
	if (w <= 0) return;
	const float k = .88f * w;
	r += (1 - r) * k; g += (1 - g) * k; b += (1 - b) * k;
}

} // namespace zfx
