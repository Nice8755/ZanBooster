// zan_clean.hpp (4.21.26): ถนนสะอาด · รายชื่อรูปที่เกมวางทับถนน (เศษขยะ ฝาท่อ รอยปะ คราบ) + แผ่นเส้น/ลูกศร + ตัวทำความสะอาด
// รายชื่อดูด้วยตาจากข้อมูลบนเครื่องเจ้าของ (Zan_Collect.bin) รหัส = tex_qhash เหมือนกันทุกเครื่อง · ไม่พึ่ง ReShade (tools/clean-test.cpp ใช้ร่วม)
#pragma once
#include <cmath>
#include <cstring>
#include "zan_pave.hpp"

namespace zclean {
enum { ROAD = 2, LINE = 8, JUNK = 1, SPECK = 3 }; // SPECK = ลบเฉพาะถ้าโปร่งใสเป็นส่วนใหญ่ (แผ่นจุดกระจาย) ทึบ = กระเบื้อง ไม่แตะ
enum { SURF_JUNK = 531, SURF_LINE = 532, SURF_SPECK = 533 };
struct ent { unsigned long long h; int k; };
static const ent LIST[] = {
	{ 0x2EBAA3EF5C12A9FDull, 1 },
	{ 0xF3303B59CE7262D8ull, 1 },
	{ 0x15FF4DD3FACB2C05ull, 1 },
	{ 0x9E0CC390B6CD289Bull, 1 },
	{ 0x9B03174125EAE1AEull, 1 },
	{ 0x155A0F037D128E22ull, 1 },
	{ 0x4E3E56EF8A46CC2Full, 1 },
	{ 0x77366F795C816ED1ull, 1 },
	{ 0xF19C75571BB91CFEull, 1 },
	{ 0x04A28004F6BD820Full, 1 },
	{ 0x58C221D2D5150902ull, 1 },
	{ 0x100C4DEFB00F1FDFull, 1 },
	{ 0xC9ABE6B07DC5978Full, 1 },
	{ 0xEB2E08EBA5EE0AF5ull, 1 },
	{ 0x94BBD241B994251Aull, 1 },
	{ 0xED13A15E258F73D9ull, 1 },
	{ 0x3C2D4EA77877207Dull, 1 },
	{ 0xA021B60CCBD484CAull, 1 },
	{ 0x6E211D1F8B3AC948ull, 1 },
	{ 0xBF51F3962FA7A995ull, 1 },
	{ 0xFD4B7A7701C5EB68ull, 3 },
	{ 0xA7371F054A356D24ull, 3 },
	{ 0xB3F88693B6BF6FBBull, 8 },
	{ 0x5E5314867C9A36A5ull, 8 },
	{ 0xFA896CA20F0D1A43ull, 8 },
	{ 0x929A9ADB22CC9A7Cull, 8 },
	{ 0x57BE95131C0B4D76ull, 8 },
	{ 0xB0C93E49440AEC3Dull, 8 },
	{ 0x9926910E72AF2E5Eull, 8 },
	{ 0x33DC8B8FE68477D1ull, 8 },
	{ 0x7B3412AE4B1EBA58ull, 8 },
	{ 0x177E70B395F9E1ADull, 8 },
	{ 0x67D1667A8DD7924Aull, 8 },
	{ 0xF7737361562FE776ull, 8 },
	{ 0xB63EF9BDEF486B42ull, 8 },
	{ 0x619329FC402BF113ull, 8 },
	{ 0xB3F6AD376F2DA1AFull, 8 },
	{ 0xCA2B4304B317AF67ull, 8 },
	{ 0x4B8EAD8FA29C7152ull, 8 },
	{ 0x71F5400BBEEC34AFull, 8 },
	{ 0x538A6866E24E99A7ull, 8 },
	{ 0x6688A6382C2F766Eull, 8 },
	{ 0xDDBEF55B209821CEull, 2 },
	{ 0xE6CBA3BBD40D514Cull, 2 },
	{ 0x02D5CC155C5871A6ull, 2 },
	{ 0x32D2473D93A6CAD7ull, 2 },
	{ 0x479A2C492EA35717ull, 2 },
	{ 0xE568645C4122CEEFull, 2 },
	{ 0xB50E9E8FE3C042ABull, 2 },
	{ 0x6669A2A6C8B78EDDull, 2 },
	{ 0x4BEA4016CBFEE4F3ull, 2 },
	{ 0x4AB0F75CEA61B89Full, 2 },
	{ 0x93DC50E3EC1A1367ull, 2 },
	{ 0xD79F791BA321132Full, 2 },
	{ 0x7AAB6872E59F673Cull, 2 },
	{ 0xEE4B06C1E8735944ull, 2 },
	{ 0xEF2B16320522E387ull, 2 },
	{ 0x1999C922987F0DBCull, 2 },
	{ 0x3E68A225AD0A8361ull, 2 },
	{ 0x43FFE403CFFDB4B1ull, 2 },
	{ 0x484D8B078343CE6Eull, 2 },
	{ 0x1F86F8746D80D5E2ull, 2 },
	{ 0x09DEFE7394B25727ull, 2 },
	{ 0x06728140E8423CC8ull, 2 },
	{ 0x9CF36AF26EF61989ull, 2 },
	{ 0xF0A97DA50CCE983Bull, 2 },
	{ 0x08BAF97A32AF4AF1ull, 2 },
	{ 0x3217B5AF03DDABB9ull, 2 },
	{ 0x79C4AA1EF956C3ABull, 2 },
};

// ===== ช่องโปร่งใสของ BC2/BC3 (เดิมตัวเสริมไม่เคยแตะ) =====
inline void alpha_get(const uint8_t *d, uint32_t pitch, uint32_t w, uint32_t h, bool bc2, std::vector<float> &a)
{
	a.assign(size_t(w) * h * 4, 1.f);
	for (uint32_t by = 0; by < (h + 3) / 4; ++by)
		for (uint32_t bx = 0; bx < (w + 3) / 4; ++bx) {
			const uint8_t *b = d + size_t(by) * pitch + size_t(bx) * 16; float v[16];
			if (bc2) for (int i = 0; i < 16; ++i) v[i] = ((b[i / 2] >> (i % 2 * 4)) & 15) / 15.f;
			else {
				float p[8]; p[0] = b[0] / 255.f; p[1] = b[1] / 255.f;
				if (b[0] > b[1]) for (int i = 1; i < 7; ++i) p[i + 1] = ((7 - i) * p[0] + i * p[1]) / 7;
				else { for (int i = 1; i < 5; ++i) p[i + 1] = ((5 - i) * p[0] + i * p[1]) / 5; p[6] = 0; p[7] = 1; }
				uint64_t x = 0; for (int i = 0; i < 6; ++i) x |= uint64_t(b[2 + i]) << (8 * i);
				for (int i = 0; i < 16; ++i) v[i] = p[(x >> (3 * i)) & 7];
			}
			for (int i = 0; i < 16; ++i) { const uint32_t X = bx * 4 + i % 4, Y = by * 4 + i / 4; if (X < w && Y < h) a[(size_t(Y) * w + X) * 4] = v[i]; }
		}
}
inline void alpha_put(const std::vector<float> &a, uint32_t w, uint32_t h, uint8_t *d, uint32_t pitch, bool bc2)
{
	for (uint32_t by = 0; by < (h + 3) / 4; ++by)
		for (uint32_t bx = 0; bx < (w + 3) / 4; ++bx) {
			uint8_t *b = d + size_t(by) * pitch + size_t(bx) * 16; int v[16], lo = 255, hi = 0;
			for (int i = 0; i < 16; ++i) { const float q = a[(size_t(std::min(h - 1, by * 4 + i / 4)) * w + std::min(w - 1, bx * 4 + i % 4)) * 4]; v[i] = int(std::min(1.f, std::max(0.f, q)) * 255 + .5f); lo = std::min(lo, v[i]); hi = std::max(hi, v[i]); }
			std::memset(b, 0, 8);
			if (bc2) { for (int i = 0; i < 16; ++i) b[i / 2] |= uint8_t(((v[i] * 15 + 127) / 255) << (i % 2 * 4)); continue; }
			b[0] = uint8_t(hi); b[1] = uint8_t(lo);
			if (hi == lo) continue; // ทุกจุดใช้ปลายแรก
			uint64_t x = 0;
			for (int i = 0; i < 16; ++i) { const int s = ((hi - v[i]) * 7 + (hi - lo) / 2) / (hi - lo); x |= uint64_t(s == 0 ? 0 : s == 7 ? 1 : s + 1) << (3 * i); } // 0 = ปลายสว่าง 1 = ปลายมืด 2-7 ไล่ระหว่างกลาง
			for (int i = 0; i < 6; ++i) b[2 + i] = uint8_t(x >> (8 * i));
		}
}
inline float alpha_mean(const std::vector<float> &a) { double s = 0; for (size_t i = 0; i < a.size(); i += 4) s += a[i]; return a.empty() ? 1.f : float(s * 4 / a.size()); }

// เส้น/ลูกศร: สีเดียวทั้งแผ่น ขอบคม รอยสึกหาย · คืน true = แก้ช่องโปร่งใสด้วย
inline bool lines(uint32_t W, uint32_t H, std::vector<float> &px, std::vector<float> *al, const float line[3], const float road[3], float amt, uint32_t seed)
{
	const size_t n = size_t(W) * H; const float lc[3] = { line[0] * zpave::PAINT, line[1] * zpave::PAINT, line[2] * zpave::PAINT };
	auto fill = [&] { for (size_t i = 0; i < n; ++i) for (int c = 0; c < 3; ++c) px[i * 4 + c] += (lc[c] - px[i * 4 + c]) * amt; };
	if (al == nullptr || alpha_mean(*al) > .93f) { // ทึบทั้งแผ่น: มีพื้นถนนอยู่ในรูปด้วย → แยกสีตีเส้นออกจากพื้น
		std::vector<float> m; const float t = zpave::paint_mask(W, H, px, m); double s = 0; for (float v : m) s += v; s /= double(n);
		if (t > .35f || s < .01) fill(); // ทั้งแผ่นคือเส้น
		else zpave::lay(8, W, H, px, road, amt, seed, line);
		return false;
	}
	std::vector<float> a(n), L(n), Lb, b, sa;
	for (size_t i = 0; i < n; ++i) { a[i] = (*al)[i * 4]; L[i] = std::max({ px[i * 4], px[i * 4 + 1], px[i * 4 + 2] }); if (i % 7 == 0 && a[i] > .04f) sa.push_back(a[i]); }
	if (sa.size() < 8) return false;
	std::sort(sa.begin(), sa.end()); const float top = std::max(.2f, sa[sa.size() * 9 / 10]);
	for (float &v : a) v = std::min(1.f, v / top);
	// เศษพื้นมืดรอบเส้นที่ติดมาในแผ่นเดียวกัน = โปร่งใส · แบ่งสว่าง/มืดแบบ Otsu จากรูปที่เบลอแล้ว (รอยสึกในเส้นไม่นับเป็นพื้น)
	zpave::blur(W, H, L, int(std::min(W, H)) / 160 + 1, Lb);
	double hist[64] = {}, tot = 0, all = 0; for (size_t i = 0; i < n; ++i) if (a[i] > .3f) { const int q = std::min(63, std::max(0, int(Lb[i] * 63))); hist[q] += 1; tot += 1; all += q; }
	double w0 = 0, s0 = 0, best = -1, m0 = 0, m1 = 0, sh = 0; int th = 0;
	for (int q = 0; q < 63 && tot > 0; ++q) {
		w0 += hist[q]; s0 += hist[q] * q; if (w0 <= 0 || w0 >= tot) continue;
		const double u0 = s0 / w0, u1 = (all - s0) / (tot - w0), v = w0 * (tot - w0) * (u1 - u0) * (u1 - u0);
		if (v > best) { best = v; th = q; m0 = u0; m1 = u1; sh = w0 / tot; }
	}
	if (best > 0 && sh > .08 && m1 > m0 * 1.4 + 2) { const float c = (th + .5f) / 63.f, d = float(m1 - m0) / 63.f * .15f; for (size_t i = 0; i < n; ++i) a[i] *= zroad::sstep(c - d, c + d, Lb[i]); }
	zpave::blur(W, H, a, std::min(W, H) >= 512 ? 2 : std::min(W, H) >= 128 ? 1 : 0, b);
	for (float &v : b) v = zroad::sstep(.34f, .52f, v);
	zpave::fill_holes(W, H, b);
	for (size_t i = 0; i < n; ++i) { const float w = b[i]; (*al)[i * 4] += (w - (*al)[i * 4]) * amt; }
	fill();
	return true;
}
} // namespace zclean
