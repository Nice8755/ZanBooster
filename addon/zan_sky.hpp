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
				// 4.21.20 สมจริงขึ้น: เดิมเป็นก้อนฟุ้งสีน้ำตาลมีรูดำ (ดูเหมือนเมฆสกปรก) → แสงจาง ๆ เนียน สีขาวอมฟ้า แกนกลางอุ่นนิด
				// ริ้วฝุ่นมืดเป็นแนวยาวตามแถบ (ไม่ใช่จุดด่าง) และดาวเม็ดเล็กหนาแน่นในแถบ
				const float c = v - .5f - .22f * std::sin(u * 6.2831853f);
				const float rift = std::exp(-(c + .012f * (lane - .5f) * 4) * (c + .012f * (lane - .5f) * 4) / .0012f) * (mode == 1 ? .55f : .25f);
				const float b = band * (.55f + .45f * dust) * (1 - rift);
				const float core = std::exp(-c * c / .004f);
				if (mode == 1) { g[0] = b * (.11f + .04f * core); g[1] = b * (.115f + .025f * core); g[2] = b * .14f; }
				else { g[0] = b * .12f; g[1] = b * .12f; g[2] = b * .20f; }
			}
			const float r = rnd(x, y, seed + 9), dd = dens * (1 + 12 * band);
			if (r < dd) {
				const float s = std::pow(1 - r / dd, 3.f) * .9f + .1f, t = rnd(x, y, seed + 21), f = r < dens ? 1.f : .45f; // ดาวในแถบส่วนใหญ่เป็นเม็ดจาง
				g[0] += f * s * (t < .3f ? .80f : 1.f); g[1] += f * s * .95f; g[2] += f * s * (t > .7f ? .85f : 1.f);
			}
			for (int c = 0; c < 3; ++c) p[c] += (std::max(p[c], std::min(1.f, g[c])) - p[c]) * amt;
		}
}

// 4.20.64 ออโรร่าในรูปท้องฟ้ากลางคืนของเกม (อยู่บนฟ้าจริง หลังเมฆ/ตึก ไม่ใช่วาดทับจอ)
// ม่านแสงเขียวล่าง ฟ้าบน เป็นริ้วแนวตั้ง · คลื่นตามแนวนอนใช้ความถี่เต็มรอบ รูปต่อกันไร้รอย
// 4.21.00 t = จังหวะ 0..1 (วนครบรอบ ต่อกันไม่สะดุด) ให้ม่านแสงไหลช้า ๆ · ริ้วน้อยลง กว้างขึ้น (เดิม 48-64 ริ้ว ยืดบนฟ้าแล้วเป็นเส้นถี่เฉียง)
inline void aurora(uint32_t W, uint32_t H, std::vector<float> &px, float amt, uint32_t seed, float t = 0)
{
	// 4.21.20 ม่านแสงแบบจริง (เดิมเป็นแถบหนาฟุ้งเป็นก้อน สีฟ้าอมเขียวทั้งแถบ): ม่านบางพับไปมา ขอบล่างคมสว่าง
	// มีริ้วแสงละเอียดตั้งฉากกับม่าน (ไม่ใช่ลายเมฆ) ล่างเขียว บนจางเป็นม่วงแดงอ่อน ๆ และไม่ได้สว่างเท่ากันทั้งเส้น
	const float TAU = 6.2831853f, ph = (seed % 1000) * .001f * TAU;
	// ลายเส้นเดียวแบบวนรอบ (ต่อกันไร้รอยที่ขอบรูป)
	auto n1 = [](float x, int per, uint32_t s) {
		const float fl = std::floor(x); const int i = int(fl); const float f = x - fl, e = f * f * (3 - 2 * f);
		const int a = ((i % per) + per) % per, b = (a + 1) % per;
		return rnd(uint32_t(a), 7, s) + (rnd(uint32_t(b), 7, s) - rnd(uint32_t(a), 7, s)) * e; };
	// 4.21.25 เคลื่อนไหวแบบจริง: ม่านแทบอยู่กับที่ รูปทรงค่อย ๆ เปลี่ยน แสงสว่างขึ้นแล้วจางเป็นช่วง ๆ (เดิมคลื่นทั้งเส้นวิ่งรอบฟ้า)
	// mo = ลายที่ค่อย ๆ กลายเป็นลายอื่นแล้ววนกลับมาต่อกันพอดี ไม่มีการเลื่อนซ้ายขวา
	const float w1 = t * TAU, c1 = std::cos(w1), s1 = std::sin(w1);
	auto mo = [&](float x, int per, uint32_t s, int k, float off) {
		const float an = w1 * k + off;
		return .5f + .75f * ((n1(x, per, s) - .5f) * std::cos(an) + (n1(x + .37f, per, s + 977) - .5f) * std::sin(an)) + .25f * (n1(x, per, s + 313) - .5f); };
	for (uint32_t y = 0; y < H; ++y)
		for (uint32_t x = 0; x < W; ++x) {
			float *p = &px[(size_t(y) * W + x) * 4];
			const float u = (x + .5f) / W, v = (y + .5f) / H;
			float g[3] = { 0, 0, 0 };
			for (int i = 0; i < 2; ++i) {
				// แนวม่าน: คลื่นใหญ่ช้า + พับเล็ก ๆ
				const float v0 = .56f - .09f * i + .07f * std::sin(TAU * u + ph + i * 2.4f) + .025f * std::sin(TAU * 4 * u + ph * 3 + i * 1.3f)
					+ .030f * (c1 * std::sin(TAU * 2 * u + ph * 2 + i) + s1 * std::sin(TAU * 3 * u + ph + i * 1.7f))
					+ .012f * (n1(u * 24 + i * 5, 24, seed + 3 + i) - .5f);
				const float dy = v0 - v; // บวก = สูงกว่าขอบล่าง
				const float h = .16f + .10f * mo(u * 6, 6, seed + 11 + i, 1, i * 2.f); // ความสูงม่านไม่เท่ากัน
				const float body = dy < 0 ? std::exp(-dy * dy * 2600.f) : std::exp(-dy / h) * (1 - .55f * std::exp(-dy * 90.f)) + .55f * std::exp(-dy * 90.f);
				// ริ้วแสง: สองชั้น ละเอียด + กลาง (ขยับช้า ๆ ตามจังหวะ)
				// ริ้วอยู่กับที่ (เลื่อนทีละจังหวะแล้วกระตุก) ม่านกับความแรงตามแนวยาวไหลแทน · เลื่อนครบรอบพอดี = วนต่อกันไม่สะดุด
				const float r1 = mo(u * 96, 96, seed + 21 + i, 4, 1.f), r2 = mo(u * 34, 34, seed + 41 + i, 3, i * 1.f);
				const float rays = .35f + .65f * std::pow(std::max(0.f, r1 * .55f + r2 * .45f), 2.2f) * 1.6f;
				// ความแรงตามแนวยาว: มีช่วงจาง/ขาด ไม่ใช่สว่างทั้งเส้น
				const float along = sstep(.25f, .75f, mo(u * 5 + i * 2, 5, seed + 61 + i, 2, i * 2.f));
				const float w = body * rays * (.15f + .85f * along) * (i ? .55f : 1.f);
				const float top = sstep(.02f, .20f, dy); // สูงขึ้น = เขียวจางลง ม่วงแดงอ่อน
				const float edge = std::exp(-std::fabs(dy) * 140.f); // ขอบล่างขาวอมเขียว
				g[0] += w * (.20f + .45f * top + .25f * edge); g[1] += w * (1.f - .80f * top + .10f * edge); g[2] += w * (.42f + .05f * top + .20f * edge);
			}
			for (int c = 0; c < 3; ++c) { const float o = 1 - (1 - p[c]) * (1 - std::min(1.f, g[c] * .36f)); p[c] += (o - p[c]) * amt; }
		}
}

} // namespace zsky
