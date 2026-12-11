// zan_road.hpp · พื้นผิวถนนของ Zan (สร้างเอง ไม่ใช้รูปของใคร) · ใช้ทั้งในตัวเสริมและตัวทดสอบ/ทำภาพตัวอย่าง (ไม่พึ่ง ReShade)
// วิธี: แกะรูปถนนเดิม (BC1/BC2/BC3/RGBA) → สร้างลายยางมะตอยใหม่ตามแบบประเทศ ที่ต่อขอบกันได้ (tile)
//       เก็บของเดิมไว้: เส้นจราจร/ทางม้าลาย (จุดที่สว่างกว่าถนนมาก) + รอยใหญ่ (คราบล้อ รอยปะ) ตามค่า keep
//       แล้วบีบอัดกลับเป็นรูปแบบเดิมทุกชั้นย่อ (mip)
#pragma once
#include <cstdint>
#include <cstring>
#include <cmath>
#include <vector>
#include <algorithm>

namespace zroad {

struct surf {
	const char *name;
	float base[3];     // สีพื้นยางมะตอย (0-1)
	float grain;       // ความหยาบของเม็ดหิน
	float fine;        // ขนาดเม็ด: 1 = ละเอียดสุด (เต็มพิกเซล) 0.25 = เม็ดใหญ่
	float stones;      // ความถี่ของหินเม็ดสว่าง (0-1)
	float stone[3];    // สีหินเม็ดสว่าง
	float blotch;      // คราบ/ด่างใหญ่
	float patch;       // รอยปะซ่อม (0 = ไม่มี)
	float keep;        // เก็บรอยใหญ่ของถนนเดิม (0-1)
	float joints = 0;  // เก็บร่องรอยต่อแผ่น/เส้นมืดของรูปเดิม (ทางเดิน: 1)
};

// แบบถนนของ Zan (ตั้งค่าเองจากลักษณะทั่วไปของถนนแต่ละที่ ไม่ได้คัดลอกจากม็อดไหน)
const surf SURFS[] = {
	//  name                 base                  grain fine  stones stone              blotch patch keep
	{ "Europe",            { .235f, .240f, .250f }, .30f, .85f, .10f, { .55f, .55f, .56f }, .10f, .00f, .45f },
	{ "Japan",             { .150f, .155f, .170f }, .16f, 1.0f, .03f, { .40f, .40f, .42f }, .05f, .00f, .35f },
	{ "USA concrete",      { .560f, .540f, .500f }, .14f, .70f, .05f, { .72f, .70f, .66f }, .22f, .00f, .55f },
	{ "Thailand",          { .330f, .320f, .300f }, .34f, .60f, .12f, { .58f, .55f, .50f }, .26f, .35f, .60f },
	{ "UK chip seal",      { .275f, .255f, .245f }, .42f, .62f, .26f, { .52f, .44f, .38f }, .12f, .10f, .45f },
	{ "Korea new",         { .190f, .195f, .205f }, .22f, .90f, .06f, { .48f, .48f, .50f }, .06f, .00f, .40f },
	{ "Russia worn",       { .300f, .300f, .295f }, .38f, .55f, .14f, { .55f, .54f, .52f }, .30f, .55f, .65f },
	{ "Clean black",       { .070f, .072f, .078f }, .10f, 1.0f, .02f, { .26f, .26f, .28f }, .00f, .00f, .00f }, // 4.20.96 เจ้าของ: ดำเข้ม สะอาด ไม่มีคราบ
};
constexpr int SURF_N = int(sizeof(SURFS) / sizeof(SURFS[0]));

// ทางเดินของ Zan (คู่กับถนนแต่ละประเทศ) · เก็บร่องรอยต่อแผ่นของรูปเดิม เปลี่ยนเนื้อวัสดุและสี
const surf WALKS[] = {
	//  name                 base                  grain fine  stones stone              blotch patch keep joints
	{ "Europe pavers",     { .460f, .460f, .470f }, .22f, .80f, .06f, { .62f, .62f, .63f }, .12f, .00f, .55f, 1 },
	{ "Japan clean",       { .620f, .610f, .590f }, .10f, 1.0f, .02f, { .70f, .70f, .68f }, .06f, .00f, .50f, 1 },
	{ "USA concrete",      { .600f, .580f, .540f }, .14f, .70f, .04f, { .70f, .68f, .64f }, .20f, .00f, .55f, 1 },
	{ "Thailand tiles",    { .550f, .420f, .360f }, .20f, .70f, .05f, { .66f, .56f, .50f }, .28f, .20f, .60f, 1 },
	{ "UK slabs",          { .500f, .490f, .470f }, .20f, .75f, .05f, { .62f, .61f, .58f }, .16f, .00f, .55f, 1 },
	{ "Korea blocks",      { .520f, .500f, .500f }, .14f, .85f, .03f, { .64f, .62f, .62f }, .08f, .00f, .50f, 1 },
	{ "Russia worn",       { .450f, .440f, .420f }, .30f, .60f, .10f, { .58f, .57f, .55f }, .30f, .45f, .65f, 1 },
};
constexpr int WALK_N = int(sizeof(WALKS) / sizeof(WALKS[0]));

inline uint32_t hash2(uint32_t x, uint32_t y, uint32_t s)
{
	uint32_t h = x * 374761393u + y * 668265263u + s * 2246822519u;
	h = (h ^ (h >> 13)) * 1274126177u;
	return h ^ (h >> 16);
}
inline float rnd(uint32_t x, uint32_t y, uint32_t s) { return (hash2(x, y, s) & 0xFFFFFF) / float(0xFFFFFF); }

// value noise ที่วนรอบตัวเอง (cells ช่องต่อความกว้างรูป) → ต่อขอบรูปได้ไม่มีรอยต่อ
inline float vnoise(float u, float v, uint32_t cx, uint32_t cy, uint32_t s)
{
	const float x = u * cx, y = v * cy;
	const float fx0 = std::floor(x), fy0 = std::floor(y);
	const uint32_t ix = uint32_t(int64_t(fx0) % cx), iy = uint32_t(int64_t(fy0) % cy);
	const uint32_t jx = (ix + 1) % cx, jy = (iy + 1) % cy;
	float fx = x - fx0, fy = y - fy0;
	fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
	const float a = rnd(ix, iy, s), b = rnd(jx, iy, s), c = rnd(ix, jy, s), d = rnd(jx, jy, s);
	return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
}
inline uint32_t cells(uint32_t size, float frac) { return std::max<uint32_t>(1, uint32_t(size * frac)); }
inline float sstep(float a, float b, float x) { float t = std::min(1.f, std::max(0.f, (x - a) / (b - a))); return t * t * (3 - 2 * t); }
inline float lum(const float *c) { return .299f * c[0] + .587f * c[1] + .114f * c[2]; }

// สร้างพื้นผิวใหม่ระดับเต็ม: rgba เข้า/ออก (float 0-1, 4 ช่อง) w x h
inline void make_surface(const surf &S, uint32_t w, uint32_t h, std::vector<float> &px, float amt, uint32_t seed)
{
	const size_t n = size_t(w) * h;
	// ความสว่างเฉลี่ยรวม + ความสว่างเฉลี่ยรายช่อง (รอยใหญ่ของถนนเดิม)
	const uint32_t gx = std::max(1u, w / 16), gy = std::max(1u, h / 16), bw = std::max(1u, w / gx), bh = std::max(1u, h / gy);
	std::vector<float> low(size_t(gx) * gy, 0);
	double tot = 0;
	for (uint32_t y = 0; y < h; ++y)
		for (uint32_t x = 0; x < w; ++x) {
			const float L = lum(&px[(size_t(y) * w + x) * 4]);
			tot += L; low[size_t(std::min(gy - 1, y / bh)) * gx + std::min(gx - 1, x / bw)] += L;
		}
	const float avg = std::max(.02f, float(tot / n));
	for (float &v : low) v /= float(bw * bh);
	auto lowAt = [&](float u, float v) { // อ่านแบบเกลี่ย วนขอบ
		const float x = u * gx - .5f, y = v * gy - .5f, fx0 = std::floor(x), fy0 = std::floor(y), fx = x - fx0, fy = y - fy0;
		const uint32_t ix = uint32_t((int64_t(fx0) % gx + gx) % gx), iy = uint32_t((int64_t(fy0) % gy + gy) % gy), jx = (ix + 1) % gx, jy = (iy + 1) % gy;
		const float a = low[size_t(iy) * gx + ix], b = low[size_t(iy) * gx + jx], c = low[size_t(jy) * gx + ix], d = low[size_t(jy) * gx + jx];
		return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy;
	};
	const uint32_t c1x = cells(w, S.fine * .5f), c1y = cells(h, S.fine * .5f);
	const uint32_t c2x = cells(w, S.fine * .25f), c2y = cells(h, S.fine * .25f);
	const uint32_t c3x = cells(w, S.fine * .0625f), c3y = cells(h, S.fine * .0625f);
	const uint32_t csx = cells(w, S.fine * .33f), csy = cells(h, S.fine * .33f);
	for (uint32_t y = 0; y < h; ++y) {
		for (uint32_t x = 0; x < w; ++x) {
			float *o = &px[(size_t(y) * w + x) * 4];
			const float u = (x + .5f) / w, v = (y + .5f) / h, L = lum(o);
			// เม็ดหินหลายขนาด
			const float g = (.5f * vnoise(u, v, c1x, c1y, seed) + .3f * vnoise(u, v, c2x, c2y, seed + 1) + .2f * vnoise(u, v, c3x, c3y, seed + 2) - .5f) * 2;
			// คราบใหญ่ + รอยปะ
			const float bl = vnoise(u, v, 5, 5, seed + 3) * .6f + vnoise(u, v, 11, 11, seed + 4) * .4f - .5f;
			const float pz = S.patch > 0 ? sstep(.62f, .66f, vnoise(u, v, 3, 3, seed + 5) * .7f + vnoise(u, v, 7, 7, seed + 6) * .3f) * S.patch : 0;
			// หินเม็ดสว่าง
			const uint32_t sx = uint32_t(u * csx) % csx, sy = uint32_t(v * csy) % csy;
			const float st = rnd(sx, sy, seed + 7) > 1 - S.stones ? sstep(.2f, .9f, rnd(sx, sy, seed + 8)) : 0;
			// รอยใหญ่ของถนนเดิม (คราบล้อ แสงเงาที่อบไว้)
			// 4.20.43 ถนน: ไม่เก็บอะไรของเดิม (เดิมเก็บทางม้าลาย/เส้นขาว/รอยสว่างไว้ → ยังเห็นถนนเดิมเป็นแถบขาว) · ทางเดิน: เก็บร่องรอยต่อแผ่นเหมือนเดิม
			const bool walk = S.joints > 0;
			const float ratio = walk ? std::min(1.6f, std::max(.55f, lowAt(u, v) / avg)) : std::min(1.15f, std::max(.85f, lowAt(u, v) / avg));
			const float lay = 1 + (ratio - 1) * S.keep;
			const float lo = std::max(.01f, lowAt(u, v));
			const float mk = walk ? std::max(sstep(avg * 1.55f + .05f, avg * 2.1f + .1f, L), S.joints * sstep(.22f, .42f, (lo - L) / lo)) : 0.f;
			const float k = lay * (1 + S.grain * g) * (1 + S.blotch * bl) * (1 - .22f * pz);
			for (int c = 0; c < 3; ++c) {
				float nc = S.base[c] * k;
				nc += (S.stone[c] - nc) * st * .8f;
				nc = std::min(1.f, std::max(0.f, nc));
				nc += (o[c] - nc) * mk;
				o[c] += (nc - o[c]) * amt;
			}
		}
	}
}

// ---------- BC1 แกะ/บีบ ----------
inline void c565(uint16_t c, float *o) { o[0] = ((c >> 11) & 31) / 31.f; o[1] = ((c >> 5) & 63) / 63.f; o[2] = (c & 31) / 31.f; }
inline uint16_t to565(const float *c)
{
	auto q = [](float v, int m) { return uint32_t(std::min(1.f, std::max(0.f, v)) * m + .5f); };
	return uint16_t(q(c[0], 31) << 11 | q(c[1], 63) << 5 | q(c[2], 31));
}
// แกะบล็อกสี → 16 จุด rgba · คืน true ถ้ามีจุดโปร่งใส (BC1 แบบ 3 สี)
inline bool bc_decode_color(const uint8_t *b, bool bc1, float out[16][4])
{
	const uint16_t c0 = uint16_t(b[0] | b[1] << 8), c1 = uint16_t(b[2] | b[3] << 8);
	float p[4][4]; c565(c0, p[0]); c565(c1, p[1]); p[0][3] = p[1][3] = 1;
	const bool four = !bc1 || c0 > c1;
	for (int c = 0; c < 3; ++c) {
		if (four) { p[2][c] = (2 * p[0][c] + p[1][c]) / 3; p[3][c] = (p[0][c] + 2 * p[1][c]) / 3; }
		else { p[2][c] = (p[0][c] + p[1][c]) / 2; p[3][c] = 0; }
	}
	p[2][3] = 1; p[3][3] = four ? 1.f : 0.f;
	const uint32_t idx = uint32_t(b[4]) | uint32_t(b[5]) << 8 | uint32_t(b[6]) << 16 | uint32_t(b[7]) << 24;
	bool tr = false;
	for (int i = 0; i < 16; ++i) { const int k = (idx >> (2 * i)) & 3; std::memcpy(out[i], p[k], sizeof(float) * 4); tr |= out[i][3] == 0; }
	return tr;
}
// บีบ 16 จุดเป็นบล็อกสีแบบ 4 สี (ปลายสองข้างตามแกนความสว่าง ขยับเข้าเล็กน้อย)
inline void bc_encode_color(const float in[16][4], uint8_t *b)
{
	int lo = 0, hi = 0; float l0 = 9, l1 = -9;
	for (int i = 0; i < 16; ++i) { const float L = lum(in[i]); if (L < l0) { l0 = L; lo = i; } if (L > l1) { l1 = L; hi = i; } }
	float a[3], z[3];
	for (int c = 0; c < 3; ++c) { const float d = (in[hi][c] - in[lo][c]) / 16; a[c] = in[hi][c] - d; z[c] = in[lo][c] + d; }
	uint16_t c0 = to565(a), c1 = to565(z);
	// 4.21.04 ถนนดำเนียน: สีเทาเข้มปัดลง 565 แล้วอมเขียว/เป็นจ้ำ (ขั้นสีห่าง) → ปลายสองข้างเป็นเทาแท้คร่อมค่าจริง แล้วให้ 4 ระดับในบล็อกไล่แทน
	if (l1 < .20f && l1 - l0 < .10f) {
		float sp = 0; for (int i = 0; i < 16; ++i) sp = std::max(sp, std::max({ in[i][0], in[i][1], in[i][2] }) - std::min({ in[i][0], in[i][1], in[i][2] }));
		if (sp < .025f) {
			const uint32_t g0 = uint32_t(std::max(0.f, l0 * 31)), g1 = std::max(g0 + 1, uint32_t(std::ceil(l1 * 31 - .15f)));
			auto gray = [](uint32_t n) { return uint16_t(n << 11 | (n * 63 + 15) / 31 << 5 | n); };
			c0 = gray(g1); c1 = gray(g0);
		}
	}
	if (c0 < c1) std::swap(c0, c1);
	uint32_t idx = 0;
	if (c0 != c1) {
		float p[4][3]; c565(c0, p[0]); c565(c1, p[1]);
		for (int c = 0; c < 3; ++c) { p[2][c] = (2 * p[0][c] + p[1][c]) / 3; p[3][c] = (p[0][c] + 2 * p[1][c]) / 3; }
		for (int i = 0; i < 16; ++i) {
			int best = 0; float bd = 1e9f;
			for (int k = 0; k < 4; ++k) { float d = 0; for (int c = 0; c < 3; ++c) { const float e = in[i][c] - p[k][c]; d += e * e; } if (d < bd) { bd = d; best = k; } }
			idx |= uint32_t(best) << (2 * i);
		}
	}
	b[0] = uint8_t(c0); b[1] = uint8_t(c0 >> 8); b[2] = uint8_t(c1); b[3] = uint8_t(c1 >> 8);
	b[4] = uint8_t(idx); b[5] = uint8_t(idx >> 8); b[6] = uint8_t(idx >> 16); b[7] = uint8_t(idx >> 24);
}

enum class fmt { bc1, bc23, rgba, bgra };

// แกะชั้นเต็ม (mip 0) เป็น rgba float
inline void decode(const uint8_t *d, uint32_t pitch, uint32_t w, uint32_t h, fmt f, std::vector<float> &px)
{
	px.assign(size_t(w) * h * 4, 1.f);
	if (f == fmt::bc1 || f == fmt::bc23) {
		const uint32_t bs = f == fmt::bc1 ? 8 : 16, off = f == fmt::bc1 ? 0 : 8;
		float blk[16][4];
		for (uint32_t by = 0; by < (h + 3) / 4; ++by)
			for (uint32_t bx = 0; bx < (w + 3) / 4; ++bx) {
				bc_decode_color(d + size_t(by) * pitch + size_t(bx) * bs + off, f == fmt::bc1, blk);
				for (int i = 0; i < 16; ++i) {
					const uint32_t x = bx * 4 + i % 4, y = by * 4 + i / 4;
					if (x < w && y < h) std::memcpy(&px[(size_t(y) * w + x) * 4], blk[i], sizeof(float) * 4);
				}
			}
	} else {
		const bool bg = f == fmt::bgra;
		for (uint32_t y = 0; y < h; ++y)
			for (uint32_t x = 0; x < w; ++x) {
				const uint8_t *p = d + size_t(y) * pitch + size_t(x) * 4; float *o = &px[(size_t(y) * w + x) * 4];
				o[0] = p[bg ? 2 : 0] / 255.f; o[1] = p[1] / 255.f; o[2] = p[bg ? 0 : 2] / 255.f; o[3] = p[3] / 255.f;
			}
	}
}

// เขียนชั้น mip m (ย่อจากชั้นเต็มแบบเฉลี่ย) ลงข้อมูลเดิมของชั้นนั้น · เก็บช่องโปร่งใสเดิมไว้ (อัลฟา BC2/BC3 และบล็อก BC1 ที่มีจุดโปร่งใส)
// 4.20.43 ย่อครึ่ง (ชั้นถัดไป) จากชั้นก่อนหน้า · เดิมย่อทุกชั้นจากชั้นเต็ม = ทำงานซ้ำ ~10 เท่า (ถนนขึ้นช้า)
inline void half(const std::vector<float> &a, uint32_t w, uint32_t h, std::vector<float> &o)
{
	const uint32_t nw = std::max(1u, w / 2), nh = std::max(1u, h / 2);
	o.assign(size_t(nw) * nh * 4, 1.f);
	for (uint32_t y = 0; y < nh; ++y)
		for (uint32_t x = 0; x < nw; ++x) {
			const uint32_t x0 = std::min(w - 1, x * 2), x1 = std::min(w - 1, x * 2 + 1), y0 = std::min(h - 1, y * 2), y1 = std::min(h - 1, y * 2 + 1);
			float *q = &o[(size_t(y) * nw + x) * 4];
			for (int c = 0; c < 3; ++c)
				q[c] = (a[(size_t(y0) * w + x0) * 4 + c] + a[(size_t(y0) * w + x1) * 4 + c] + a[(size_t(y1) * w + x0) * 4 + c] + a[(size_t(y1) * w + x1) * 4 + c]) * .25f;
		}
}

// เขียนชั้นหนึ่งจากรูปขนาดเท่าชั้นนั้น (lv = mw x mh)
inline void encode_mip(const std::vector<float> &lv, uint32_t mw, uint32_t mh, uint8_t *d, uint32_t pitch, fmt f)
{
	auto at = [&](uint32_t x, uint32_t y, float *o) { const float *p = &lv[(size_t(y) * mw + x) * 4]; o[0] = p[0]; o[1] = p[1]; o[2] = p[2]; };
	if (f == fmt::bc1 || f == fmt::bc23) {
		const uint32_t bs = f == fmt::bc1 ? 8 : 16, off = f == fmt::bc1 ? 0 : 8;
		float blk[16][4], tmp[16][4];
		for (uint32_t by = 0; by < (mh + 3) / 4; ++by)
			for (uint32_t bx = 0; bx < (mw + 3) / 4; ++bx) {
				uint8_t *b = d + size_t(by) * pitch + size_t(bx) * bs + off;
				if (f == fmt::bc1 && bc_decode_color(b, true, tmp)) continue; // มีจุดโปร่งใส: ไม่แตะ
				for (int i = 0; i < 16; ++i) { at(std::min(mw - 1, bx * 4 + i % 4), std::min(mh - 1, by * 4 + i / 4), blk[i]); blk[i][3] = 1; }
				bc_encode_color(blk, b);
			}
	} else {
		const bool bg = f == fmt::bgra; float c[3];
		for (uint32_t y = 0; y < mh; ++y)
			for (uint32_t x = 0; x < mw; ++x) {
				uint8_t *p = d + size_t(y) * pitch + size_t(x) * 4; at(x, y, c);
				p[bg ? 2 : 0] = uint8_t(c[0] * 255 + .5f); p[1] = uint8_t(c[1] * 255 + .5f); p[bg ? 0 : 2] = uint8_t(c[2] * 255 + .5f);
			}
	}
}

} // namespace zroad
