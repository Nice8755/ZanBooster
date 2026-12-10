// ภาพตัวอย่างผิวถนน/ทางเดินของ Zan (zan_pave.hpp) โดยไม่ต้องเปิดเกม: รูปละแบบ มองตรงและมองเอียงแบบเดินบนพื้น
#include "../addon/zan_pave.hpp"
#include <cstdio>
#include <string>
static void bmp(const std::string &f, int W, int H, const std::vector<float> &p)
{
	const int rw = (W * 3 + 3) & ~3; std::vector<uint8_t> d(54 + size_t(rw) * H); d[0] = 'B'; d[1] = 'M';
	auto u = [&](int o, uint32_t v) { for (int i = 0; i < 4; ++i) d[o + i] = uint8_t(v >> (8 * i)); };
	u(2, uint32_t(d.size())); u(10, 54); u(14, 40); u(18, W); u(22, H); d[26] = 1; d[28] = 24;
	for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) for (int c = 0; c < 3; ++c) d[54 + size_t(H - 1 - y) * rw + x * 3 + c] = uint8_t(std::min(1.f, std::max(0.f, p[(size_t(y) * W + x) * 4 + 2 - c])) * 255);
	FILE *o = fopen(f.c_str(), "wb"); if (o) { fwrite(d.data(), 1, d.size(), o); fclose(o); }
}
int main()
{
	std::vector<int> ids; for (int i = 0; i < zpave::WALK_N; ++i) ids.push_back(zpave::WALK0 + i); ids.push_back(8); for (int i = 0; i < zpave::ROAD_N; ++i) ids.push_back(zpave::ROAD0 + i);
	const int N = 512;
	for (int s : ids) {
		std::vector<float> t(size_t(N) * N * 4, 1.f); const bool road = zpave::is_road(s);
		for (int y = 0; y < N; ++y) for (int x = 0; x < N; ++x) { // พื้นเดิมจำลอง: ถนนมีรอยปะ จุดด่าง + เส้นขาว
			const float v = road ? (x > 40 && x < 56 ? .75f : (x > 200 && x < 330 && y > 150 && y < 300 ? .10f : .20f + .1f * zroad::rnd(x, y, 3))) : .5f;
			for (int c = 0; c < 3; ++c) t[(size_t(y) * N + x) * 4 + c] = v;
		}
		zpave::lay(s, N, N, t, zpave::base_of(s), 1, 12345);
		{ std::vector<uint8_t> bc(size_t(N / 4) * (N / 4) * 8); for (size_t i = 0; i < bc.size(); i += 8) { bc[i] = 255; bc[i + 1] = 255; } zroad::encode_mip(t, N, N, bc.data(), N / 4 * 8, zroad::fmt::bc1); zroad::decode(bc.data(), N / 4 * 8, N, N, zroad::fmt::bc1, t);
		if (road) { double m[3] = {}; for (int y = 0; y < N; ++y) for (int x = 100; x < N; ++x) for (int c = 0; c < 3; ++c) m[c] += t[(size_t(y) * N + x) * 4 + c]; printf("surf %d mean %.1f %.1f %.1f\n", s, m[0] / N / (N - 100) * 255, m[1] / N / (N - 100) * 255, m[2] / N / (N - 100) * 255); } }
		bmp("pv-" + std::to_string(s) + ".bmp", N, N, t);
		const int PW = 480, PH = 270; std::vector<float> o(size_t(PW) * PH * 4, 1.f); // เอียง: กล้องสูง 1.7 ม. รูป 1 แผ่น = 3 ม.
		for (int y = 0; y < PH; ++y) for (int x = 0; x < PW; ++x) {
			float a[3] = {};
			for (int q = 0; q < 64; ++q) {
				const float sx = (x + (q % 8 + .5f) / 8 - PW / 2) / PH, sy = (y + (q / 8 + .5f) / 8 + 18) / PH, z = 1.7f * .9f / sy, wx = sx * z / .9f;
				const int tx = int((wx / 3 + 50.2f) * N) & (N - 1), ty = int(z / 3 * N) & (N - 1); const float *p = &t[(size_t(ty) * N + tx) * 4];
				for (int c = 0; c < 3; ++c) a[c] += p[c] / 64;
			}
			for (int c = 0; c < 3; ++c) o[(size_t(y) * PW + x) * 4 + c] = a[c];
		}
		bmp("pp-" + std::to_string(s) + ".bmp", PW, PH, o);
	}
	printf("ok\n");
}
