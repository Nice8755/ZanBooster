// zan_sky.hpp (4.20.63): ลายเมฆ / ดาวกลางคืนของ Zan เอง (สร้างจากสูตร ไม่ได้ก๊อปรูปจากมอดอื่น)
// ทำงานกับรูปเต็มชั้นแรก (rgba float) แล้วตัวเสริมบีบกลับลงทุกชั้นด้วย zroad::encode_mip (ทีละชั้น)
#pragma once
#include "zan_road.hpp"

namespace zsky {
using namespace zroad;

// ลายฟุ้งหลายชั้น (ต่อกันได้ไร้รอยต่อ)
inline float fbm(float u, float v, int base, int oct, uint32_t seed)
{
	float s = 0, a = .5f, t = 0;
	for (int o = 0; o < oct; ++o) { const int f = base << o; s += a * vnoise(u, v, f, f, seed + o * 131); t += a; a *= .5f; }
	return s / t;
}

// เมฆ: mode 1 คมชัด (เพิ่มรายละเอียดขอบเมฆ) · 2 นุ่มฟู สว่าง · 3 พายุเข้ม · 4 ทองยามเย็น · 4.20.68: 5 ชมพูส้มยามเย็น 6 ขาวฟู 7 เงินแสงจันทร์
// เก็บรูปทรงเมฆเดิมไว้ (ความสว่างเดิมเป็นตัวคุม) แค่เพิ่มรายละเอียดและโทน
inline void clouds(uint32_t W, uint32_t H, std::vector<float> &px, int mode, float amt, uint32_t seed)
{
	for (uint32_t y = 0; y < H; ++y)
		for (uint32_t x = 0; x < W; ++x) {
			float *p = &px[(size_t(y) * W + x) * 4];
			const float u = (x + .5f) / W, v = (y + .5f) / H, L = lum(p);
			const float d = fbm(u, v, 16, 4, seed) - .5f, e = L * (1 - L) * 4; // รายละเอียดเฉพาะช่วงขอบ/เนื้อเมฆ
			float n[3] = { p[0], p[1], p[2] };
			float k = 1;
			if (mode == 1) k = 1 + d * .8f * e;
			else if (mode == 2) k = 1 + d * .45f * e + .10f * L;
			else if (mode == 3) k = (1 + d * .9f * e) * (.62f + .18f * L);
			else if (mode == 4) k = 1 + d * .6f * e;
			else if (mode == 5) k = 1 + d * .55f * e;
			else if (mode == 6) k = 1 + d * .35f * e + .16f * L;
			else if (mode == 7) k = (1 + d * .7f * e) * (.80f + .12f * L);
			for (int c = 0; c < 3; ++c) n[c] *= k;
			if (mode == 1) { const float m = lum(n); for (int c = 0; c < 3; ++c) n[c] = m + (n[c] - m) * .85f + (n[c] - .5f) * .12f; }
			if (mode == 3) { n[0] *= .92f; n[1] *= .96f; n[2] *= 1.04f; }
			if (mode == 4) { const float w = sstep(.35f, .95f, L) * .55f; n[0] += (n[0] * 1.10f + .04f - n[0]) * w; n[1] += (n[1] * .92f - n[1]) * w; n[2] += (n[2] * .72f - n[2]) * w; }
			// 4.20.68 สีเมฆใหม่ (รูปทรง/จำนวนเมฆเดิมของเกม เปลี่ยนแค่สีกับรายละเอียด)
			if (mode == 5) { // ชมพูส้มยามเย็น: ส่วนสว่างอมส้ม ส่วนเงาอมชมพูม่วง
				const float hi = sstep(.45f, .95f, L), lo = 1 - hi;
				n[0] *= 1.08f + .02f * hi; n[1] *= .86f * hi + .74f * lo; n[2] *= .70f * hi + .92f * lo;
			}
			if (mode == 6) { const float m = lum(n); for (int c = 0; c < 3; ++c) n[c] = m + (n[c] - m) * .55f; n[2] *= 1.02f; } // ขาวฟูสะอาด
			if (mode == 7) { const float m = lum(n); for (int c = 0; c < 3; ++c) n[c] = m + (n[c] - m) * .35f; n[0] *= .86f; n[1] *= .94f; n[2] *= 1.10f; } // เงินอมฟ้าแสงจันทร์
			for (int c = 0; c < 3; ++c) p[c] += (std::min(1.f, std::max(0.f, n[c])) - p[c]) * amt;
		}
}

// ดาวกลางคืน: mode 1 ทางช้างเผือก · 2 กาแล็กซี่ (ฝุ่นฟ้าอมม่วงบาง ๆ) · 3 ดาวแน่น
// ใช้ค่าที่สว่างกว่าระหว่างรูปเดิมกับลายใหม่ (ดาวเดิมไม่หาย)
inline void stars(uint32_t W, uint32_t H, std::vector<float> &px, int mode, float amt, uint32_t seed)
{
	const float dens = mode == 3 ? .010f : .004f;
	for (uint32_t y = 0; y < H; ++y)
		for (uint32_t x = 0; x < W; ++x) {
			float *p = &px[(size_t(y) * W + x) * 4];
			const float u = (x + .5f) / W, v = (y + .5f) / H;
			float band = 0;
			if (mode != 3) {
				const float c = v - .5f - .22f * std::sin(u * 6.2831853f);
				band = std::exp(-c * c / (mode == 2 ? .035f : .020f));
			}
			const float dust = fbm(u, v, 8, 5, seed) , lane = fbm(u, v, 24, 4, seed + 77);
			float g[3] = { 0, 0, 0 };
			if (band > 0) {
				const float b = band * (.35f + .65f * sstep(.3f, .72f, dust)) * (1 - .6f * sstep(.55f, .75f, lane));
				if (mode == 1) { g[0] = b * .34f; g[1] = b * .31f; g[2] = b * .29f; }
				else { g[0] = b * .22f; g[1] = b * .22f; g[2] = b * .36f; }
			}
			const float r = rnd(x, y, seed + 9), dd = dens * (1 + 5 * band);
			if (r < dd) {
				const float s = std::pow(1 - r / dd, 3.f) * .9f + .1f, t = rnd(x, y, seed + 21);
				g[0] += s * (t < .3f ? .80f : 1.f); g[1] += s * .95f; g[2] += s * (t > .7f ? .85f : 1.f);
			}
			for (int c = 0; c < 3; ++c) p[c] += (std::max(p[c], std::min(1.f, g[c])) - p[c]) * amt;
		}
}

// 4.20.64 ออโรร่าในรูปท้องฟ้ากลางคืนของเกม (อยู่บนฟ้าจริง หลังเมฆ/ตึก ไม่ใช่วาดทับจอ)
// ม่านแสงเขียวล่าง ฟ้าบน เป็นริ้วแนวตั้ง · คลื่นตามแนวนอนใช้ความถี่เต็มรอบ รูปต่อกันไร้รอย
// 4.21.00 t = จังหวะ 0..1 (วนครบรอบ ต่อกันไม่สะดุด) ให้ม่านแสงไหลช้า ๆ · ริ้วน้อยลง กว้างขึ้น (เดิม 48-64 ริ้ว ยืดบนฟ้าแล้วเป็นเส้นถี่เฉียง)
inline void aurora(uint32_t W, uint32_t H, std::vector<float> &px, float amt, uint32_t seed, float t = 0)
{
	const float TAU = 6.2831853f, ph = (seed % 1000) * .001f * TAU;
	for (uint32_t y = 0; y < H; ++y)
		for (uint32_t x = 0; x < W; ++x) {
			float *p = &px[(size_t(y) * W + x) * 4];
			const float u = (x + .5f) / W, v = (y + .5f) / H;
			float g[3] = { 0, 0, 0 };
			for (int i = 0; i < 2; ++i) {
				const float v0 = .52f + .10f * std::sin(TAU * u + ph + i * 2.1f + TAU * t) + .04f * std::sin(TAU * 3 * u + ph * 2 + i - TAU * 2 * t) - .07f * i;
				const float dy = v - v0;
				const float band = dy > 0 ? std::exp(-dy * dy * 500.f) : std::exp(dy * 5.f); // ขอบล่างคม ม่านจางขึ้นด้านบน
				const float r = std::pow(.5f + .5f * std::sin(TAU * (10 + 4 * i) * u + 2 * std::sin(TAU * 3 * u + ph + i + TAU * t) - TAU * 3 * t), 2.f);
				const float n = fbm(u, v, 8, 3, seed + 31 * i);
				const float w = band * (.7f + .3f * r) * (.6f + .4f * n) * (i ? .5f : .75f); // 4.21.01 ริ้วนุ่มลง
				const float top = std::min(1.f, std::max(0.f, -dy * 6.f)); // สูงขึ้น = ฟ้าอมม่วงอ่อน
				g[0] += w * (.18f + .10f * top); g[1] += w * (.95f - .45f * top); g[2] += w * (.50f + .45f * top);
			}
			for (int c = 0; c < 3; ++c) { const float o = 1 - (1 - p[c]) * (1 - std::min(1.f, g[c] * .38f)); p[c] += (o - p[c]) * amt; } // 4.21.01 จางลงครึ่งนึง = แสงบาง ๆ หลังดาว ไม่ใช่แผ่นสีบนฟ้า
		}
}

} // namespace zsky
