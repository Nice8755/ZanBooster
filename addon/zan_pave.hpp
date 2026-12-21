// zan_pave.hpp (4.21.04): ผิวถนนเรียบเนียน + ลายทางเดินของ Zan (คำนวณขึ้นเอง ไม่ใช้รูปของใคร) · ต่อขอบรูปได้ไม่มีรอย
// ใช้ทั้งในตัวเสริมและตัวทำภาพตัวอย่าง (tools/pave-preview.cpp) ไม่พึ่ง ReShade
#pragma once
#include "zan_road.hpp"

namespace zpave {

enum { WALK0 = 511, WALK_N = 9, ROAD0 = 521, ROAD_N = 6 }; // surf 511-519 ทางเดิน · 521-526 ถนน · 8 = ถนนเนียนดำ
inline bool is_walk(int s) { return s >= WALK0 && s < WALK0 + WALK_N; }
inline bool is_road(int s) { return s == 8 || (s >= ROAD0 && s < ROAD0 + ROAD_N); }

// สีพื้นของแต่ละแบบ
inline const float *base_of(int s)
{
	static const float W[WALK_N][3] = {
		{ .60f, .59f, .57f }, { .56f, .55f, .54f }, { .50f, .49f, .47f }, { .55f, .55f, .56f }, { .54f, .30f, .23f },
		{ .55f, .53f, .50f }, { .57f, .55f, .52f }, { .47f, .47f, .48f }, { .55f, .53f, .50f } };
	static const float R[ROAD_N + 1][3] = {
		{ .070f, .072f, .078f }, { .135f, .137f, .143f }, { .150f, .150f, .152f }, { .100f, .102f, .108f }, { .215f, .210f, .205f }, { .430f, .425f, .410f }, { .255f, .255f, .262f } };
	if (is_walk(s)) return W[s - WALK0];
	return R[s >= ROAD0 && s < ROAD0 + ROAD_N ? s - ROAD0 + 1 : 0];
}

// ===== ดูว่ารูปนี้ใช้ปูลายทับได้ไหม =====
// ตัวหาเองจับผิดได้ (หน้าผา ผนัง เสื้อผ้า) ปูลายทับแล้วเห็นชัดว่าผิด → รูปที่ไม่ได้จดเองต้องเรียบสม่ำเสมอแบบพื้นจริง
struct stat { float r = 0, g = 0, b = 0, m = .02f, sd = 0, full = 0, rs = 0, row = 0, col = 0; bool normal = false, data = false; };
inline stat look_at(uint32_t W, uint32_t H, const std::vector<float> &px)
{
	stat s; double g[16][16] = {}, c[3] = {}, l2 = 0; int cnt[16][16] = {};
	for (uint32_t y = 0; y < H; ++y)
		for (uint32_t x = 0; x < W; ++x) {
			const float *p = &px[(size_t(y) * W + x) * 4]; const float L = zroad::lum(p);
			c[0] += p[0]; c[1] += p[1]; c[2] += p[2]; l2 += double(L) * L;
			const uint32_t a = y * 16 / H, b = x * 16 / W; g[a][b] += L; ++cnt[a][b];
		}
	const double n = double(W) * H;
	s.r = float(c[0] / n); s.g = float(c[1] / n); s.b = float(c[2] / n);
	const double m = .299 * s.r + .587 * s.g + .114 * s.b; s.m = std::max(.02f, float(m));
	s.full = float(std::sqrt(std::max(0., l2 / n - m * m)));
	double v = 0, z[4][4] = {}, rr = 0, cc = 0;
	for (int i = 0; i < 16; ++i) {
		double a = 0, b = 0;
		for (int j = 0; j < 16; ++j) {
			const double q = cnt[i][j] ? g[i][j] / cnt[i][j] : m, t = cnt[j][i] ? g[j][i] / cnt[j][i] : m;
			v += (q - m) * (q - m) / 256; z[i / 4][j / 4] += q / 16; a += q / 16; b += t / 16;
		}
		rr += (a - m) * (a - m) / 16; cc += (b - m) * (b - m) / 16;
	}
	double zv = 0; for (auto &a : z) for (double q : a) zv += (q - m) * (q - m) / 16;
	s.sd = float(std::sqrt(v)); s.rs = float(std::sqrt(zv)); s.row = float(std::sqrt(rr)); s.col = float(std::sqrt(cc));
	s.normal = s.b > .7f && std::fabs(s.r - .5f) < .15f && std::fabs(s.g - .5f) < .15f; // รูปความนูน
	s.data = s.b - s.g > .18f;                                                           // รูปข้อมูลสีม่วง/น้ำเงิน ไม่ใช่สีพื้น
	return s;
}
inline bool walk_ok(const stat &s)
{
	const float m = s.m, ch = (std::max({ s.r, s.g, s.b }) - std::min({ s.r, s.g, s.b })) / m;
	return m > .22f && m < .80f && s.sd < .13f * m && s.rs < .07f * m && s.full < .26f * m && ch > .006f && ch < .19f && s.b < s.r + .09f * m && s.row < .055f * m && s.col < .055f * m;
}
inline bool road_ok(const stat &s)
{
	const float m = s.m, ch = (std::max({ s.r, s.g, s.b }) - std::min({ s.r, s.g, s.b })) / m;
	return m > .05f && m < .55f && s.sd < .24f * m && s.rs < .19f * m && s.full < .45f * m && ch < .24f && s.g < s.r + .05f * m;
}

// ===== ลาย: คืนระยะถึงรอยต่อ (หน่วย = ด้านสั้นของรูป) + เลขแผ่น =====
struct cell { float d = 1; uint32_t id = 0; };
inline int wrap(int a, int n) { a %= n; return a < 0 ? a + n : a; }
// แผ่นสี่เหลี่ยมเรียงเป็นแถว สลับแนวแถวเว้นแถว (off)
inline cell bond(float u, float v, int cols, int rows, float off, int ax, int ay)
{
	const float y = v * rows; const int r = int(std::floor(y));
	const float x = u * cols + (wrap(r, 2) ? off : 0.f); const int c = int(std::floor(x));
	const float fx = x - c, fy = y - r;
	cell o; o.d = std::min(std::min(fx, 1 - fx) / cols, std::min(fy, 1 - fy) / rows); o.id = uint32_t(wrap(c, cols * ax)) * 4099u + uint32_t(wrap(r, rows * ay)); return o;
}
// สานตะกร้า: ช่องละ 2 ก้อน สลับนอน/ตั้ง
inline cell weave(float u, float v, int n, int ax, int ay)
{
	const float x = u * n, y = v * n; const int c = int(std::floor(x)), r = int(std::floor(y)); float fx = x - c, fy = y - r;
	if (wrap(c + r, 2)) std::swap(fx, fy);
	const float h = fy * 2; const int k = h >= 1 ? 1 : 0; const float f2 = h - k;
	cell o; o.d = std::min(std::min(fx, 1 - fx), std::min(f2, 1 - f2) * .5f) / n; o.id = (uint32_t(wrap(c, n * ax)) * 4099u + uint32_t(wrap(r, n * ay))) * 2 + k; return o;
}
// ก้อนตามจุดศูนย์กลาง: แถวเยื้อง ไม่ขยับ = หกเหลี่ยม · ขยับสุ่ม = หินธรรมชาติ
inline cell stones(float u, float v, int cols, int rows, float jit, float stag, uint32_t seed, int ax, int ay)
{
	const int r0 = int(std::floor(v * rows)), c0 = int(std::floor(u * cols));
	float px[25], py[25], best = 1e9f; uint32_t id[25]; int bi = 0, n = 0;
	for (int j = -2; j <= 2; ++j)
		for (int i = -2; i <= 2; ++i, ++n) {
			const int r = r0 + j, c = c0 + i; const uint32_t wr = uint32_t(wrap(r, rows * ay)), wc = uint32_t(wrap(c, cols * ax));
			px[n] = (c + .5f + (wrap(r, 2) ? stag : 0.f) + (zroad::rnd(wc, wr, seed) - .5f) * jit) / cols;
			py[n] = (r + .5f + (zroad::rnd(wc, wr, seed + 9) - .5f) * jit) / rows; id[n] = wc * 4099u + wr;
			const float dx = px[n] - u, dy = py[n] - v, d = dx * dx + dy * dy; if (d < best) { best = d; bi = n; }
		}
	cell o; o.id = id[bi];
	for (int k = 0; k < 25; ++k) {
		if (k == bi) continue;
		const float ex = px[k] - px[bi], ey = py[k] - py[bi], l = std::sqrt(ex * ex + ey * ey); if (l < 1e-6f) continue;
		const float dx = px[k] - u, dy = py[k] - v; o.d = std::min(o.d, (dx * dx + dy * dy - best) / (2 * l));
	}
	return o;
}

constexpr float PAINT = .88f; // ความสว่างสีตีเส้น (ขาวเต็ม 1 = เรืองแสงตอนกลางวัน)
// เฉลี่ยกรอบ (2r+1) ต่อขอบรูป
inline void blur(uint32_t W, uint32_t H, const std::vector<float> &a, int r, std::vector<float> &o)
{
	o = a; if (r <= 0) return;
	const int w = int(W), h = int(H); const float k = 1.f / (2 * r + 1); std::vector<float> t(a.size());
	for (int y = 0; y < h; ++y) { // ผลรวมเลื่อน: เร็วเท่ากันทุกขนาดกรอบ
		const float *p = &a[size_t(y) * w]; double s = 0; for (int d = -r; d <= r; ++d) s += p[wrap(d, w)];
		for (int x = 0; x < w; ++x) { t[size_t(y) * w + x] = float(s) * k; s += p[wrap(x + r + 1, w)] - p[wrap(x - r, w)]; }
	}
	std::vector<double> c(w, 0.); for (int d = -r; d <= r; ++d) { const float *p = &t[size_t(wrap(d, h)) * w]; for (int x = 0; x < w; ++x) c[x] += p[x]; }
	for (int y = 0; y < h; ++y) {
		const float *in = &t[size_t(wrap(y + r + 1, h)) * w], *ot = &t[size_t(wrap(y - r, h)) * w];
		for (int x = 0; x < w; ++x) { o[size_t(y) * w + x] = float(c[x]) * k; c[x] += in[x] - ot[x]; }
	}
}
// จุดไหนเป็นสีตีเส้นในรูปถนน (0-1) · คืนความสว่างพื้น (ส่วนมืด 30%)
inline float paint_mask(uint32_t W, uint32_t H, const std::vector<float> &px, std::vector<float> &paint)
{
	const size_t n = size_t(W) * H;
	uint32_t hist[64] = {}; std::vector<float> L(n);
	for (size_t i = 0; i < n; ++i) { L[i] = zroad::lum(&px[i * 4]); ++hist[std::min(63, std::max(0, int(L[i] * 63)))]; }
	size_t acc = 0; int q = 0; while (q < 63 && (acc += hist[q]) < n * 3 / 10) ++q;
	const float lv = q / 63.f, t0 = std::max(.40f, lv * 1.7f), t1 = t0 + .14f; paint.assign(n, 0);
	for (uint32_t y = 0; y < H; ++y)
		for (uint32_t x = 0; x < W; ++x) {
			float l = 0, ye = 0;
			for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) { const size_t k = size_t((y + H + j) % H) * W + (x + W + i) % W; l += L[k] / 9; ye += (px[k * 4] - px[k * 4 + 2]) / 9; }
			paint[size_t(y) * W + x] = std::max(zroad::sstep(t0, t1, l), zroad::sstep(.17f, .27f, ye) * zroad::sstep(lv + .06f, lv + .16f, l));
		}
	return lv;
}
// รอยแตก/รูเล็ก ๆ ในเส้นเต็ม (มุมและช่องว่างระหว่างเส้นคู่ไม่เปลี่ยน)
inline void fill_holes(uint32_t W, uint32_t H, std::vector<float> &m)
{
	std::vector<float> b; blur(W, H, m, int(std::min(W, H)) / 85 + 1, b);
	for (size_t i = 0; i < m.size(); ++i) m[i] = std::max(m[i], zroad::sstep(.60f, .74f, b[i]));
}
// 4.21.30 ก้อนที่ไม่ใช่เส้นหายไป (ภาพเจ้าของ: จุดสีเส้นกระจายเต็มถนน = เศษขาว/รอยสีเก่าในรูปถนน) · ก้อนต่อข้ามขอบรูปนับเป็นก้อนเดียว
// rel > 0 = ทิ้งก้อนที่เล็กกว่า rel เท่าของก้อนใหญ่สุด (แผ่นเส้น/ลูกศร) · 0 = เก็บเฉพาะที่ยาวพอเป็นเส้น (เทียบขนาดรูป)
inline void drop_specks(uint32_t W, uint32_t H, std::vector<float> &m, float rel = 0)
{
	struct blob { size_t from, n; int w, h; };
	const int w = int(W), h = int(H); const size_t all = size_t(W) * H; const float S = float(std::min(W, H));
	std::vector<uint8_t> seen(all, 0); std::vector<std::pair<int, int>> pt; std::vector<blob> bl; size_t top = 0;
	for (size_t i = 0; i < all; ++i) {
		if (seen[i] || m[i] < .12f) continue;
		blob b = { pt.size(), 0, 0, 0 }; int x0 = int(i % W), x1 = x0, y0 = int(i / W), y1 = y0;
		seen[i] = 1; pt.emplace_back(x0, y0);
		for (size_t k = b.from; k < pt.size(); ++k) {
			const std::pair<int, int> p = pt[k];
			x0 = std::min(x0, p.first); x1 = std::max(x1, p.first); y0 = std::min(y0, p.second); y1 = std::max(y1, p.second);
			for (int j = -1; j <= 1; ++j) for (int d = -1; d <= 1; ++d) {
				const size_t q = size_t(wrap(p.second + j, h)) * W + wrap(p.first + d, w);
				if (!seen[q] && m[q] >= .12f) { seen[q] = 1; pt.emplace_back(p.first + d, p.second + j); }
			}
		}
		b.n = pt.size() - b.from; b.w = x1 - x0 + 1; b.h = y1 - y0 + 1; top = std::max(top, b.n); bl.push_back(b);
	}
	for (const blob &b : bl) {
		const float lo = float(std::max(b.w, b.h)), sh = float(std::min(b.w, b.h));
		const bool keep = rel > 0 ? b.n >= rel * top : (lo >= .17f * S && b.n >= .002f * all) || (lo >= .10f * S && sh * 5 <= lo);
		if (!keep) for (size_t k = b.from; k < b.from + b.n; ++k) m[size_t(wrap(pt[k].second, h)) * W + wrap(pt[k].first, w)] = 0;
	}
}
// 4.21.26 เศษขาว/จุดเล็ก ๆ หายไป รอยสึกในเส้นเต็ม ขอบคม
inline void tidy(uint32_t W, uint32_t H, std::vector<float> &m)
{
	std::vector<float> b; blur(W, H, m, int(std::min(W, H)) >= 1024 ? 4 : int(std::min(W, H)) / 200 + 1, b);
	for (size_t i = 0; i < m.size(); ++i) m[i] = zroad::sstep(.42f, .58f, b[i]);
	fill_holes(W, H, m);
	drop_specks(W, H, m);
}

// ปูพื้นทั้งรูป · ถนน (paint): สีตีเส้นที่อยู่ในรูปถนนเองยังอยู่ รอยแตก/รอยปะ/คราบหายหมด
inline void lay(int s, uint32_t W, uint32_t H, std::vector<float> &px, const float base[3], float amt, uint32_t seed, const float *line = nullptr)
{
	const uint32_t S = std::max(1u, std::min(W, H)); const int ax = int(std::max(1u, W / S)), ay = int(std::max(1u, H / S));
	const bool road = is_road(s); const size_t n = size_t(W) * H; const float e = 1.f / S;
	// สีตีเส้น: สว่างกว่าพื้นถนนชัดเจน (เทียบกับส่วนมืด 30% ไม่ใช่ค่าเฉลี่ย รูปทางม้าลายขาวครึ่งรูปก็ยังถูก) หรือเหลือง · ดูเฉลี่ย 3x3 เม็ดหินเดี่ยว ๆ ไม่นับ
	std::vector<float> paint;
	if (road) paint_mask(W, H, px, paint);
	if (road && line) tidy(W, H, paint);
	// ลักษณะของแต่ละแบบ: ความกว้างร่อง ความต่างสีต่อแผ่น เม็ดละเอียด เม็ดใหญ่ ด่างกว้าง ความเข้มร่อง
	struct par { float w, var, g1, g2, bl, j; };
	static const par PW[WALK_N] = { { .0035f, .05f, .07f, .05f, .07f, .50f }, { .0038f, .10f, .08f, .05f, .05f, .54f }, { .0050f, .22f, .10f, .08f, .05f, .56f }, { .0028f, .06f, .10f, .16f, .04f, .55f }, { .0040f, .16f, .09f, .07f, .05f, 1.28f },
		{ .0035f, .09f, .08f, .05f, .05f, .50f }, { .0032f, .08f, .08f, .05f, .05f, .52f }, { .0035f, .14f, .09f, .06f, .05f, .48f }, { 0, .34f, .06f, .04f, .06f, .78f } };
	static const par PR[ROAD_N + 1] = { { 0, 0, .045f, .02f, .02f, 1 }, { 0, 0, .12f, .06f, .03f, 1 }, { 0, 0, .26f, .22f, .04f, 1 }, { 0, 0, .05f, .03f, .08f, 1 }, { 0, .55f, .08f, .05f, .04f, .62f }, { .0025f, .04f, .05f, .03f, .06f, .62f }, { .0042f, .26f, .10f, .08f, .04f, .40f } };
	const int id = road ? (s == 8 ? 0 : s - ROAD0 + 1) : s - WALK0; const par P = road ? PR[id] : PW[id];
	const uint32_t f1x = std::max(2u, W / 2), f1y = std::max(2u, H / 2), f2x = std::max(2u, W / 5), f2y = std::max(2u, H / 5);
	for (uint32_t y = 0; y < H; ++y)
		for (uint32_t x = 0; x < W; ++x) {
			const float u = (x + .5f) * e, v = (y + .5f) * e, un = (x + .5f) / W, vn = (y + .5f) / H;
			cell c; bool tiled = true; float w = P.w;
			if (road) switch (id) {
				case 4: c = stones(u, v, 96, 96, .9f, .5f, seed, ax, ay); w = 0; break;
				case 5: c = bond(u, v, 2, 2, 0, ax, ay); break;
				case 6: c = bond(u, v + .004f * std::sin(6.2831853f * 4 * u), 10, 14, .5f, ax, ay); break;
				default: tiled = false;
			} else switch (id) {
				case 0: c = bond(u, v, 2, 2, 0, ax, ay); break;
				case 1: c = stones(u, v, 7, 8, 0, .5f, 1, ax, ay); break;
				case 2: c = stones(u, v, 8, 10, .62f, .5f, seed, ax, ay); break;
				case 3: c = bond(u, v, 3, 4, .5f, ax, ay); break;
				case 4: c = bond(u, v, 6, 16, .5f, ax, ay); break;
				case 5: c = weave(u, v, 6, ax, ay); break;
				case 6: c = bond(u, v + .016f * std::sin(6.2831853f * 4 * u), 5, 12, .5f, ax, ay); break;
				case 7: c = bond(u, v, 5, 10, .5f, ax, ay); break;
				default: c = stones(u, v, 56, 56, .95f, .5f, seed, ax, ay); w = 0; break;
			}
			const float g1 = zroad::vnoise(un, vn, f1x, f1y, seed + 21) - .5f, g2 = zroad::vnoise(un, vn, f2x, f2y, seed + 22) - .5f;
			const float bl = zroad::vnoise(un, vn, 3u * ax, 3u * ay, seed + 23) * .6f + zroad::vnoise(un, vn, 9u * ax, 9u * ay, seed + 24) * .4f - .5f;
			float k = (1 + 2 * P.g1 * g1) * (1 + 2 * P.g2 * g2) * (1 + 2 * P.bl * bl), jm = 0;
			float tone[3] = { 1, 1, 1 };
			if (tiled) {
				const float a = zroad::rnd(c.id, 7, seed) - .5f, b = zroad::rnd(c.id, 8, seed) - .5f; // แต่ละแผ่นสีไม่เท่ากันนิดหน่อย
				k *= 1 + P.var * a * 1.6f; tone[0] = 1 + P.var * .14f * b; tone[2] = 1 - P.var * .14f * b;
				if (w > 0) { jm = 1 - zroad::sstep(w * .6f, w * .6f + std::max(w * .7f, 1.3f * e), c.d); k *= .90f + .10f * zroad::sstep(w, w * 3.2f, c.d); } // ร่อง + ขอบลบมุมเข้มนิด
				else k *= P.j + (1 - P.j) * zroad::sstep(0, .0055f, c.d);
			}
			// 4.21.18 สมจริงขึ้น: เม็ดหิน (มวลรวม) สว่าง/มืดประปรายแบบยางมะตอย-คอนกรีตจริง · แผ่นทางเดินบางแผ่นมีคราบจาง ๆ · ร่องสกปรกไม่เท่ากันตลอดแนว
			const float ch = zroad::rnd(x, y, seed + 31), chipA = road ? (tiled ? .10f : .22f) : (id == 4 || id == 8 ? 0.f : .08f);
			const bool asph = road && !tiled; // ยางมะตอยมืด: เม็ดหินเป็นสีเทาอ่อนจริง ๆ (บวกเพิ่ม ไม่ใช่คูณ ไม่งั้นมองไม่เห็นบนพื้นดำ)
			const float lift = asph && s != 8 ? (ch > .95f ? .030f + .6f * (ch - .95f) : ch > .90f ? .012f : 0.f) : 0.f;
			if (chipA > 0 && !asph) k *= ch > .955f ? 1 + chipA * (.6f + 4 * (ch - .955f) / .045f * .1f) : ch < .035f ? 1 - chipA * .7f : 1.f;
			if (tiled && !road && zroad::rnd(c.id, 9, seed) > .82f) k *= 1 - .09f * zroad::sstep(-.1f, .3f, bl);
			float *o = &px[(size_t(y) * W + x) * 4];
			for (int q = 0; q < 3; ++q) {
				float nc = base[q] * k * tone[q] + lift * (1 + .04f * (q - 1));
				if (jm > 0) { const float jc = (P.j > 1 ? .52f * (1 + .2f * g1) - .03f * q : base[q] * P.j * (1 + .3f * g1)) * (1 + .30f * g2); nc += (jc - nc) * jm; }
				if (road && line) nc += (line[q] * PAINT * (1 + .04f * g1) - nc) * paint[size_t(y) * W + x]; // 4.21.26 เส้นในรูปถนน = สีเดียวกับหลอดสีเส้น
				else if (road) nc += (std::min(1.f, o[q] * 1.05f) * (ch < .06f ? .82f : 1.f) * (1 + .10f * g1) - nc) * paint[size_t(y) * W + x]; // สีตีเส้นเห็นเม็ดหินลอดขึ้นมา (สีสึกนิด ๆ)
				nc = std::min(1.f, std::max(0.f, nc)); o[q] += (nc - o[q]) * amt;
			}
		}
}

// รูปความนูนของพื้นที่จดไว้: ลดรอยแตก/รอยปะเดิม ให้แสงตกบนพื้นเรียบ
inline void flatten(std::vector<float> &px, float a)
{
	for (size_t i = 0; i < px.size(); i += 4) { px[i] += (.5f - px[i]) * a; px[i + 1] += (.5f - px[i + 1]) * a; px[i + 2] += (1 - px[i + 2]) * a; }
}

} // namespace zpave
