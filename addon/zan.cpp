// Zan add-on for ReShade (Zan Booster Premium) · แท็บ "Zan" ในเมนู ReShade
// - ขั้น 1 ตัวจดพื้นผิว: ตอนเกมโหลดรูปพื้นผิว จำรหัสรูปไว้ ให้กดรูปแล้วเลือกว่าเป็น ถนน/ทางเดิน/ใบไม้ ... บันทึกลง Zan_Tex.ini ข้างไฟล์ตัวเสริม
// - ขั้น 2 Zan World: รูปที่จดไว้ แต่งสี/ความเข้มตามแบบที่เลือก ตอนเกมโหลดรูป (แก้ตัวรูปเอง ไม่ใช่ย้อมทับจอ) · ปิด = รูปเดิมของเกม
// - ข้อความในตัวเสริมเป็นอังกฤษ เพราะฟอนต์ของ ReShade ไม่มีอักษรไทย
// สร้างด้วย tools/build-addon.ps1 (หัวไฟล์ ReShade 6.3.3, ใช้ได้กับ ReShade 6.3.3 ขึ้นไป)
// ฐานจากตัวอย่าง texture_dump / texture_replace ของ ReShade (BSD-3-Clause OR MIT, Patrick Mours)

#define NOMINMAX
#define IMGUI_DISABLE_INCLUDE_IMCONFIG_H
#define ImTextureID ImU64
#include <imgui.h>
#include <reshade.hpp>
#include <windows.h>
#include <mutex>
#include <unordered_map>
#include <map>
#include <vector>
#include <string>
#include <algorithm>
#include <cstdio>
#include "zan_road.hpp"

using namespace reshade::api;

namespace {

struct tex_info {
	uint64_t hash = 0;
	uint32_t w = 0, h = 0;
	format fmt = format::unknown;
	uint64_t seq = 0;
	resource_view view = { 0 };
	int cat = 0; // 4.20.38 เดาจากสี: 0 อื่น ๆ, 1 พื้นเทา (ถนน/ทางเดิน), 2 สีเขียว (ใบไม้/หญ้า), 3 normal map (ไม่ใช่รูปสี)
};

const char *const KINDS[] = { "-", "Road", "Sidewalk", "Leaves", "Grass", "Tree bark", "Wall", "Other" };
constexpr int KIND_N = int(sizeof(KINDS) / sizeof(KINDS[0]));
constexpr size_t MAX_TEX = 4000;

std::mutex g_mtx;
std::unordered_map<uint64_t, tex_info> g_tex; // resource handle -> info
std::vector<resource_view> g_dead;           // ปล่อยตอนเฟรมถัดไป (ImGui อาจยังวาดรูปนี้อยู่)
std::map<uint64_t, int> g_marks;              // รหัสรูป -> ชนิด
std::map<uint64_t, std::string> g_markInfo;
uint64_t g_seq = 0;
bool g_record = false;
bool g_bigOnly = true;
int g_show = 0, g_page = 0;
std::wstring g_file;

uint64_t fnv(uint64_t h, const uint8_t *p, size_t n)
{
	for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; }
	return h;
}

// รหัสรูป: ขนาด + ชนิด + ข้อมูลรูปช่วงต้น/กลาง/ท้าย (เร็ว ไม่ทำให้เกมกระตุก)
uint64_t tex_hash(const resource_desc &d, const subresource_data &s)
{
	const size_t n = format_slice_pitch(d.texture.format, s.row_pitch, d.texture.height);
	const uint8_t *p = static_cast<const uint8_t *>(s.data);
	uint64_t h = 1469598103934665603ull;
	const uint32_t hdr[3] = { d.texture.width, d.texture.height, uint32_t(d.texture.format) };
	h = fnv(h, reinterpret_cast<const uint8_t *>(hdr), sizeof(hdr));
	if (p == nullptr || n == 0) return h;
	constexpr size_t C = 4096;
	if (n <= 3 * C) return fnv(h, p, n);
	h = fnv(h, p, C);
	h = fnv(h, p + n / 2 - C / 2, C);
	return fnv(h, p + n - C, C);
}

bool keep(device *dev, const resource_desc &d)
{
	if (d.type != resource_type::texture_2d || d.texture.samples != 1) return false;
	if ((d.usage & (resource_usage::shader_resource | resource_usage::depth_stencil | resource_usage::render_target)) != resource_usage::shader_resource) return false;
	if (d.heap != memory_heap::gpu_only && d.heap != memory_heap::unknown) return false;
	if ((d.flags & resource_flags::dynamic) == resource_flags::dynamic) return false;
	return d.texture.width >= 64 && d.texture.height >= 64;
}

const char *fmt_name(format f)
{
	switch (f) {
	case format::bc1_typeless: case format::bc1_unorm: case format::bc1_unorm_srgb: return "BC1";
	case format::bc2_typeless: case format::bc2_unorm: case format::bc2_unorm_srgb: return "BC2";
	case format::bc3_typeless: case format::bc3_unorm: case format::bc3_unorm_srgb: return "BC3";
	case format::bc4_typeless: case format::bc4_unorm: case format::bc4_snorm: return "BC4";
	case format::bc5_typeless: case format::bc5_unorm: case format::bc5_snorm: return "BC5";
	case format::bc7_typeless: case format::bc7_unorm: case format::bc7_unorm_srgb: return "BC7";
	case format::r8g8b8a8_typeless: case format::r8g8b8a8_unorm: case format::r8g8b8a8_unorm_srgb: return "RGBA8";
	case format::b8g8r8a8_typeless: case format::b8g8r8a8_unorm: case format::b8g8r8a8_unorm_srgb: return "BGRA8";
	default: return "other";
	}
}


// ===== ขั้น 2: Zan World · แต่งรูปพื้นผิวที่จดไว้ ตอนเกมโหลดรูป (ก่อนส่งให้การ์ดจอ) =====
// แก้ที่ตัวรูปพื้นผิวโดยตรง: รูปแบบบีบอัด BC1/BC2/BC3 (ที่เกมใช้เป็นส่วนใหญ่) แก้สีที่จุดหลักของแต่ละบล็อก 4x4 · RGBA8/BGRA8 แก้ทีละจุด
// รูปที่โหลดไปแล้วไม่เปลี่ยน → เปลี่ยนแบบแล้วต้องออกเข้าเซิร์ฟใหม่ (หรือไปที่ใหม่ให้เกมโหลดรูปใหม่)

struct look { float sat, tr, tg, tb, mix, cool, dark; };
struct style_set { const char *name; look l; int surf = 0; }; // surf 1-99 = ถนนของ Zan (zroad::SURFS[surf-1]) · 101+ = ทางเดินของ Zan (zroad::WALKS[surf-101])
//                                   sat   tint r g b       mix   cool  dark(+ = เข้ม, - = สว่าง)
const style_set ROAD[] = {
	{ "Original",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "Fresh asphalt",       { .45f, 0, 0, 0, 0, .04f, .32f } },
	{ "Black asphalt",       { .35f, 0, 0, 0, 0, .02f, .55f } },
	{ "Wet dark",            { .55f, 0, 0, 0, 0, .14f, .58f } },
	{ "Light grey",          { .30f, 0, 0, 0, 0, .02f, -.22f } },
	{ "Warm old road",       { .80f, .55f, .45f, .35f, .25f, 0, .10f } },
	{ "Zan Europe",          { 1, 0, 0, 0, 0, 0, 0 }, 1 },
	{ "Zan Japan",           { 1, 0, 0, 0, 0, 0, 0 }, 2 },
	{ "Zan USA concrete",    { 1, 0, 0, 0, 0, 0, 0 }, 3 },
	{ "Zan Thailand",        { 1, 0, 0, 0, 0, 0, 0 }, 4 },
	{ "Zan UK chip seal",    { 1, 0, 0, 0, 0, 0, 0 }, 5 },
	{ "Zan Korea new",       { 1, 0, 0, 0, 0, 0, 0 }, 6 },
	{ "Zan Russia worn",     { 1, 0, 0, 0, 0, 0, 0 }, 7 },
};
const style_set WALK[] = {
	{ "Original",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "Clean light",         { .60f, 0, 0, 0, 0, 0, -.22f } },
	{ "Warm stone",          { .90f, .85f, .72f, .58f, .35f, 0, -.05f } },
	{ "Cool grey",           { .25f, 0, 0, 0, 0, .10f, 0 } },
	{ "Dark stone",          { .50f, 0, 0, 0, 0, .03f, .30f } },
	{ "Zan Europe pavers",   { 1, 0, 0, 0, 0, 0, 0 }, 101 },
	{ "Zan Japan clean",     { 1, 0, 0, 0, 0, 0, 0 }, 102 },
	{ "Zan USA concrete",    { 1, 0, 0, 0, 0, 0, 0 }, 103 },
	{ "Zan Thailand tiles",  { 1, 0, 0, 0, 0, 0, 0 }, 104 },
	{ "Zan UK slabs",        { 1, 0, 0, 0, 0, 0, 0 }, 105 },
	{ "Zan Korea blocks",    { 1, 0, 0, 0, 0, 0, 0 }, 106 },
	{ "Zan Russia worn",     { 1, 0, 0, 0, 0, 0, 0 }, 107 },
};
const style_set LEAF[] = {
	{ "Original",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "Fresh green",         { 1.15f, .32f, .58f, .16f, .55f, 0, 0 } },
	{ "Deep green",          { 1.05f, .12f, .36f, .12f, .60f, 0, .12f } },
	{ "Autumn orange",       { 1.10f, .88f, .42f, .12f, .78f, 0, 0 } },
	{ "Golden yellow",       { 1.05f, .86f, .70f, .20f, .72f, 0, -.04f } },
	{ "Sakura pink",         { 1.00f, .96f, .58f, .74f, .78f, 0, -.06f } },
	{ "Red maple",           { 1.10f, .78f, .16f, .10f, .78f, 0, .04f } },
	{ "Winter white",        { .40f, .90f, .93f, .96f, .70f, 0, -.18f } },
};
const style_set PLAIN[] = {
	{ "Original",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "Darker",              { .85f, 0, 0, 0, 0, 0, .28f } },
	{ "Lighter",             { .85f, 0, 0, 0, 0, 0, -.20f } },
	{ "Warmer",              { 1, .70f, .52f, .36f, .30f, 0, 0 } },
	{ "Cooler",              { .80f, 0, 0, 0, 0, .12f, 0 } },
};
struct kind_styles { const style_set *s; int n; };
template <int N> constexpr kind_styles ks(const style_set (&a)[N]) { return { a, N }; }
// ตามลำดับ KINDS: -, Road, Sidewalk, Leaves, Grass, Tree bark, Wall, Other
const kind_styles KSTY[] = { ks(PLAIN), ks(ROAD), ks(WALK), ks(LEAF), ks(LEAF), ks(PLAIN), ks(PLAIN), ks(PLAIN) };

bool g_world = false;
int g_style[KIND_N] = {};
float g_amount[KIND_N] = { 1, 1, 1, 1, 1, 1, 1, 1 };
float g_roadDark = 0;
std::vector<uint16_t> g_lut[KIND_N]; // สี 565 เดิม -> สีใหม่ (ว่าง = ไม่แต่งชนิดนี้)

inline float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

void look_apply(const look &l, float amt, float extraDark, float &r, float &g, float &b)
{
	const float L = .299f * r + .587f * g + .114f * b;
	const float s = 1 + (l.sat - 1) * amt;
	r = L + (r - L) * s; g = L + (g - L) * s; b = L + (b - L) * s;
	if (l.mix > 0) {
		const float tl = std::max(.0001f, .299f * l.tr + .587f * l.tg + .114f * l.tb), k = L / tl, m = l.mix * amt;
		r += (l.tr * k - r) * m; g += (l.tg * k - g) * m; b += (l.tb * k - b) * m;
	}
	if (l.cool != 0) { const float c = l.cool * amt * L; b += c; r -= c * .5f; }
	const float d = l.dark * amt + extraDark;
	if (d > 0) { r *= 1 - d; g *= 1 - d; b *= 1 - d; }
	else if (d < 0) { r += (1 - r) * -d; g += (1 - g) * -d; b += (1 - b) * -d; }
	r = clamp01(r); g = clamp01(g); b = clamp01(b);
}

void lut_build() // เรียกตอนถือ g_mtx
{
	for (int k = 1; k < KIND_N; ++k) {
		g_lut[k].clear();
		if (!g_world || g_style[k] <= 0 || g_style[k] >= KSTY[k].n) continue;
		const look &l = KSTY[k].s[g_style[k]].l;
		const float extra = k == 1 ? g_roadDark : 0;
		g_lut[k].resize(65536);
		for (uint32_t c = 0; c < 65536; ++c) {
			float r = ((c >> 11) & 31) / 31.f, g = ((c >> 5) & 63) / 63.f, b = (c & 31) / 31.f;
			look_apply(l, g_amount[k], extra, r, g, b);
			g_lut[k][c] = uint16_t((uint32_t(r * 31 + .5f) << 11) | (uint32_t(g * 63 + .5f) << 5) | uint32_t(b * 31 + .5f));
		}
	}
}

// บล็อกสี BC (8 ไบต์): จุดหลัก 2 สี + ตำแหน่ง 2 บิต x16 · BC1 ต้องรักษาลำดับสี (มากกว่า = 4 สี, น้อยกว่าเท่ากับ = 3 สี + โปร่งใส)
void bc_color_block(uint8_t *cb, const uint16_t *lut, bool bc1)
{
	const uint16_t c0 = uint16_t(cb[0] | cb[1] << 8), c1 = uint16_t(cb[2] | cb[3] << 8);
	uint16_t n0 = lut[c0], n1 = lut[c1];
	uint32_t idx = uint32_t(cb[4]) | uint32_t(cb[5]) << 8 | uint32_t(cb[6]) << 16 | uint32_t(cb[7]) << 24;
	if (bc1) {
		if (c0 > c1) { // 4 สี
			if (n0 < n1) { std::swap(n0, n1); idx ^= 0x55555555u; }
			else if (n0 == n1) { if (n1 > 0) --n1; else ++n0; }
		} else if (n0 > n1) { // 3 สี + โปร่งใส: สลับแค่ตำแหน่ง 0 กับ 1
			std::swap(n0, n1);
			uint32_t o = 0;
			for (int i = 0; i < 16; ++i) { uint32_t v = (idx >> (2 * i)) & 3; if (v < 2) v ^= 1; o |= v << (2 * i); }
			idx = o;
		}
	}
	cb[0] = uint8_t(n0); cb[1] = uint8_t(n0 >> 8); cb[2] = uint8_t(n1); cb[3] = uint8_t(n1 >> 8);
	cb[4] = uint8_t(idx); cb[5] = uint8_t(idx >> 8); cb[6] = uint8_t(idx >> 16); cb[7] = uint8_t(idx >> 24);
}

enum class tkind { none, bc1, bc23, rgba, bgra };
tkind tex_kind(format f)
{
	if (f >= format::bc1_typeless && f <= format::bc1_unorm_srgb) return tkind::bc1;
	if (f >= format::bc2_typeless && f <= format::bc3_unorm_srgb) return tkind::bc23;
	if (f >= format::r8g8b8a8_typeless && f <= format::r8g8b8a8_unorm_srgb) return tkind::rgba;
	if (f >= format::b8g8r8a8_typeless && f <= format::b8g8r8a8_unorm_srgb) return tkind::bgra;
	return tkind::none;
}

// แต่ง 1 ชั้นของรูป (mip) ที่ data (แก้ในที่)
void restyle(uint8_t *data, uint32_t row_pitch, uint32_t w, uint32_t h, tkind t, const uint16_t *lut, const look &l, float amt, float extra)
{
	if (t == tkind::bc1 || t == tkind::bc23) {
		const uint32_t bx = (w + 3) / 4, by = (h + 3) / 4, bs = t == tkind::bc1 ? 8 : 16, off = t == tkind::bc1 ? 0 : 8;
		for (uint32_t y = 0; y < by; ++y)
			for (uint32_t x = 0; x < bx; ++x)
				bc_color_block(data + size_t(y) * row_pitch + size_t(x) * bs + off, lut, t == tkind::bc1);
	} else {
		const bool bgra = t == tkind::bgra;
		for (uint32_t y = 0; y < h; ++y) {
			uint8_t *p = data + size_t(y) * row_pitch;
			for (uint32_t x = 0; x < w; ++x, p += 4) {
				float r = p[bgra ? 2 : 0] / 255.f, g = p[1] / 255.f, b = p[bgra ? 0 : 2] / 255.f;
				look_apply(l, amt, extra, r, g, b);
				p[bgra ? 2 : 0] = uint8_t(r * 255 + .5f); p[1] = uint8_t(g * 255 + .5f); p[bgra ? 0 : 2] = uint8_t(b * 255 + .5f);
			}
		}
	}
}

thread_local std::vector<std::vector<uint8_t>> t_keep; // ข้อมูลรูปที่แต่งแล้ว ต้องอยู่จนเกมสร้างรูปเสร็จ (ปล่อยใน init_resource)
// 4.20.40 รหัส/ชนิดรูปจากข้อมูล "ก่อนแต่ง" (คิดใน create_resource) ส่งต่อให้ init_resource
// เดิม init_resource คิดรหัสจากรูปที่แต่งไปแล้ว → ถนนที่จดไว้ขึ้นว่ายังไม่จด และถ้ากดจดซ้ำจะได้รหัสที่ไม่มีวันตรง
struct pre_info { bool ok = false; uint64_t hash = 0; int cat = 0; uint32_t w = 0, h = 0; format fmt = format::unknown; };
thread_local pre_info t_pre;
int tex_guess(const resource_desc &d, const subresource_data &s);

// หาว่ารูปนี้ต้องแต่งไหม: คืนชนิด (0 = ไม่แต่ง) และสำเนาตาราง/ค่าแต่ง
int world_kind(uint64_t hash, std::vector<uint16_t> &lut, look &l, float &amt, float &extra, int &surf)
{
	std::lock_guard<std::mutex> lock(g_mtx);
	if (!g_world) return 0;
	auto m = g_marks.find(hash);
	if (m == g_marks.end() || g_lut[m->second].empty()) return 0;
	const int k = m->second;
	lut = g_lut[k]; l = KSTY[k].s[g_style[k]].l; amt = g_amount[k]; extra = k == 1 ? g_roadDark : 0; surf = KSTY[k].s[g_style[k]].surf;
	return k;
}

bool on_create_resource(device *dev, resource_desc &d, subresource_data *init, resource_usage)
{
	t_pre.ok = false;
	if ((!g_world && !g_record) || init == nullptr || init->data == nullptr || !keep(dev, d)) return false;
	const uint64_t hash = tex_hash(d, init[0]);
	t_pre.ok = true; t_pre.hash = hash; t_pre.cat = g_record ? tex_guess(d, init[0]) : 0; t_pre.w = d.texture.width; t_pre.h = d.texture.height; t_pre.fmt = d.texture.format;
	if (!g_world) return false;
	const tkind t = tex_kind(d.texture.format);
	if (t == tkind::none) return false;
	std::vector<uint16_t> lut; look l{}; float amt = 1, extra = 0; int surf = 0;
	if (!world_kind(hash, lut, l, amt, extra, surf)) return false;
	uint32_t levels = d.texture.levels;
	if (levels == 0) { levels = 1; for (uint32_t m = std::max(d.texture.width, d.texture.height); m > 1; m >>= 1) ++levels; }
	const uint32_t layers = std::max<uint32_t>(1, d.texture.depth_or_layers);
	const zroad::surf *zs = surf > 0 && surf <= zroad::SURF_N ? &zroad::SURFS[surf - 1] : surf > 100 && surf - 100 <= zroad::WALK_N ? &zroad::WALKS[surf - 101] : nullptr;
	if (zs != nullptr) { // พื้นผิวของ Zan: สร้างลายใหม่จากชั้นเต็ม แล้วบีบลงทุกชั้น
		const zroad::fmt zf = t == tkind::bc1 ? zroad::fmt::bc1 : t == tkind::bc23 ? zroad::fmt::bc23 : t == tkind::rgba ? zroad::fmt::rgba : zroad::fmt::bgra;
		const uint32_t W = d.texture.width, H = d.texture.height;
		std::vector<float> px;
		for (uint32_t a = 0; a < layers; ++a) {
			if (init[a * levels].data == nullptr) continue;
			zroad::decode(static_cast<const uint8_t *>(init[a * levels].data), init[a * levels].row_pitch, W, H, zf, px);
			zroad::make_surface(*zs, W, H, px, amt, uint32_t(hash) ^ (a * 977));
			if (extra != 0) for (size_t i = 0; i < px.size(); i += 4) for (int c = 0; c < 3; ++c) px[i + c] = extra > 0 ? px[i + c] * (1 - extra) : px[i + c] + (1 - px[i + c]) * -extra;
			for (uint32_t m = 0; m < levels; ++m) {
				subresource_data &s = init[a * levels + m];
				if (s.data == nullptr) continue;
				const uint32_t h = std::max(1u, H >> m);
				const size_t n = format_slice_pitch(d.texture.format, s.row_pitch, h);
				std::vector<uint8_t> buf(static_cast<const uint8_t *>(s.data), static_cast<const uint8_t *>(s.data) + n);
				zroad::encode_mip(px, W, H, m, buf.data(), s.row_pitch, zf);
				t_keep.push_back(std::move(buf));
				s.data = t_keep.back().data();
			}
		}
		return true;
	}
	for (uint32_t a = 0; a < layers; ++a) {
		for (uint32_t m = 0; m < levels; ++m) {
			subresource_data &s = init[a * levels + m];
			if (s.data == nullptr) continue;
			const uint32_t w = std::max(1u, d.texture.width >> m), h = std::max(1u, d.texture.height >> m);
			const size_t n = format_slice_pitch(d.texture.format, s.row_pitch, h);
			std::vector<uint8_t> buf(static_cast<const uint8_t *>(s.data), static_cast<const uint8_t *>(s.data) + n);
			restyle(buf.data(), s.row_pitch, w, h, t, lut.data(), l, amt, extra);
			t_keep.push_back(std::move(buf));
			s.data = t_keep.back().data();
		}
	}
	return true;
}

void world_save()
{
	char k[24], v[24];
	reshade::set_config_value(nullptr, "ZAN", "World", g_world ? "1" : "0");
	for (int i = 1; i < KIND_N; ++i) {
		snprintf(k, sizeof(k), "Style%d", i); snprintf(v, sizeof(v), "%d", g_style[i]); reshade::set_config_value(nullptr, "ZAN", k, v);
		snprintf(k, sizeof(k), "Amount%d", i); snprintf(v, sizeof(v), "%.2f", g_amount[i]); reshade::set_config_value(nullptr, "ZAN", k, v);
	}
	snprintf(v, sizeof(v), "%.2f", g_roadDark); reshade::set_config_value(nullptr, "ZAN", "RoadDark", v);
}

void world_load()
{
	char k[24], v[32]; size_t n;
	n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "World", v, &n)) g_world = v[0] == '1';
	for (int i = 1; i < KIND_N; ++i) {
		snprintf(k, sizeof(k), "Style%d", i); n = sizeof(v);
		if (reshade::get_config_value(nullptr, "ZAN", k, v, &n)) g_style[i] = std::max(0, std::min(atoi(v), KSTY[i].n - 1));
		snprintf(k, sizeof(k), "Amount%d", i); n = sizeof(v);
		if (reshade::get_config_value(nullptr, "ZAN", k, v, &n)) g_amount[i] = clamp01(float(atof(v)));
	}
	n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "RoadDark", v, &n)) g_roadDark = std::max(-.5f, std::min(float(atof(v)), .8f));
	lut_build();
}

// เมนูแท็บ Zan ส่วนแต่งพื้นผิว (เรียกตอนถือ g_mtx)
void draw_world()
{
	ImGui::SeparatorText("Zan World");
	bool ch = ImGui::Checkbox("Restyle marked textures", &g_world);
	ImGui::TextDisabled("%u textures marked. New looks show after you rejoin the server.", unsigned(g_marks.size()));
	if (g_world) {
		// ชุดประเทศ: ถนน + ทางเดิน + ใบไม้ ในทีเดียว (ตรงกับชุดในโปรแกรม)
		static const struct { const char *n; int road, walk, leaf, grass; } PACKS[] = {
			{ "Custom", -1, -1, -1, -1 }, { "Japan", 7, 6, 1, 1 }, { "Europe", 6, 5, 2, 2 }, { "USA", 8, 7, 1, 1 }, { "Thailand", 9, 8, 1, 1 },
			{ "UK", 10, 9, 2, 2 }, { "Korea", 11, 10, 1, 1 }, { "Russia", 12, 11, 3, 3 } };
		int pk = 0;
		for (int i = 1; i < int(sizeof(PACKS) / sizeof(PACKS[0])); ++i)
			if (g_style[1] == PACKS[i].road && g_style[2] == PACKS[i].walk && g_style[3] == PACKS[i].leaf) pk = i;
		const char *pn[8]; for (int i = 0; i < 8; ++i) pn[i] = PACKS[i].n;
		ImGui::SetNextItemWidth(200);
		if (ImGui::Combo("Country pack", &pk, pn, 8, -1) && pk > 0) {
			g_style[1] = PACKS[pk].road; g_style[2] = PACKS[pk].walk; g_style[3] = PACKS[pk].leaf; g_style[4] = PACKS[pk].grass;
			g_amount[1] = g_amount[2] = g_amount[3] = g_amount[4] = 1; ch = true;
		}
		int cnt[KIND_N] = {};
		for (auto &m : g_marks) ++cnt[m.second];
		for (int k = 1; k < KIND_N; ++k) {
			if (cnt[k] == 0 && k != 1 && k != 2 && k != 3) continue;
			ImGui::PushID(k);
			const char *items[16]; const int n = std::min(KSTY[k].n, 16);
			for (int i = 0; i < n; ++i) items[i] = KSTY[k].s[i].name;
			char label[48]; snprintf(label, sizeof(label), "%s (%d)", KINDS[k], cnt[k]);
			ImGui::SetNextItemWidth(200);
			ch |= ImGui::Combo(label, &g_style[k], items, n, -1);
			if (g_style[k] > 0) {
				ImGui::SetNextItemWidth(200);
				ch |= ImGui::SliderFloat("Strength", &g_amount[k], 0.f, 1.f, "%.2f", 0);
				if (k == 1) { ImGui::SetNextItemWidth(200); ch |= ImGui::SliderFloat("Road darkness", &g_roadDark, -.5f, .8f, "%.2f", 0); }
			}
			ImGui::PopID();
		}
		if (cnt[1] + cnt[2] + cnt[3] + cnt[4] == 0) {
			ImGui::TextColored(ImVec4(1.f, .75f, .3f, 1.f), "Nothing changes yet: no textures are marked.");
			ImGui::TextWrapped("1) Look at the pictures under Find textures below (Show: Grey ground lists likely road pictures, hover to see it big).  2) Click a road picture and pick Road (same for sidewalk / leaves).  3) Reconnect to the server. Only marked textures get the new look.");
		}
	}
	if (ch) { lut_build(); world_save(); }
	ImGui::Spacing();
}

// เดาชนิดรูปจากสีเฉลี่ย (สุ่มอ่าน 256 จุด) ให้หารูปถนนในรายการง่ายขึ้น
int tex_guess(const resource_desc &d, const subresource_data &s)
{
	const tkind t = tex_kind(d.texture.format);
	if (t == tkind::none || s.data == nullptr) return 0;
	const uint8_t *p = static_cast<const uint8_t *>(s.data);
	const uint32_t W = d.texture.width, H = d.texture.height;
	const bool bc = t == tkind::bc1 || t == tkind::bc23;
	const uint32_t cw = bc ? (W + 3) / 4 : W, ch = bc ? (H + 3) / 4 : H;
	double r = 0, g = 0, b = 0, sat = 0; int n = 0;
	for (int i = 0; i < 16; ++i)
		for (int j = 0; j < 16; ++j) {
			const uint32_t x = (cw * (2 * j + 1)) / 32, y = (ch * (2 * i + 1)) / 32;
			float c[3];
			if (bc) {
				float blk[16][4];
				zroad::bc_decode_color(p + size_t(y) * s.row_pitch + size_t(x) * (t == tkind::bc1 ? 8 : 16) + (t == tkind::bc1 ? 0 : 8), t == tkind::bc1, blk);
				c[0] = (blk[0][0] + blk[15][0]) / 2; c[1] = (blk[0][1] + blk[15][1]) / 2; c[2] = (blk[0][2] + blk[15][2]) / 2;
			} else {
				const uint8_t *q = p + size_t(y) * s.row_pitch + size_t(x) * 4; const bool bg = t == tkind::bgra;
				c[0] = q[bg ? 2 : 0] / 255.f; c[1] = q[1] / 255.f; c[2] = q[bg ? 0 : 2] / 255.f;
			}
			r += c[0]; g += c[1]; b += c[2];
			sat += std::max({ c[0], c[1], c[2] }) - std::min({ c[0], c[1], c[2] }); ++n;
		}
	r /= n; g /= n; b /= n; sat /= n;
	if (b > .7 && std::fabs(r - .5) < .2 && std::fabs(g - .5) < .2) return 3;
	const double L = (r + g + b) / 3;
	if (sat < .09 && L > .1 && L < .75) return 1;
	if (g > r + .02 && g > b + .04 && sat > .05) return 2;
	return 0;
}

void add_tex(resource res, const resource_desc &d, uint64_t hash, int cat)
{
	std::lock_guard<std::mutex> lock(g_mtx);
	tex_info &t = g_tex[res.handle];
	t.cat = cat;
	if (t.view.handle != 0 && t.hash != hash) { g_dead.push_back(t.view); t.view = { 0 }; }
	if (t.seq == 0 || t.hash != hash) t.seq = ++g_seq; // 4.20.39 ลำดับคงที่ รูปเดิมโหลดซ้ำไม่กระโดดขึ้นหน้าแรก (กดแล้วไม่โดนรูปอื่น)
	t.hash = hash; t.w = d.texture.width; t.h = d.texture.height; t.fmt = d.texture.format;
	if (g_tex.size() > MAX_TEX) { // ลืมรูปเก่าสุด
		std::vector<std::pair<uint64_t, uint64_t>> v;
		for (auto &e : g_tex) v.emplace_back(e.second.seq, e.first);
		std::sort(v.begin(), v.end());
		for (size_t i = 0; i < MAX_TEX / 4 && i < v.size(); ++i) {
			auto it = g_tex.find(v[i].second);
			if (it->second.view.handle != 0) g_dead.push_back(it->second.view);
			g_tex.erase(it);
		}
	}
}

void on_init_resource(device *dev, const resource_desc &d, const subresource_data *init, resource_usage, resource res)
{
	t_keep.clear(); // เกมสร้างรูปเสร็จแล้ว ปล่อยข้อมูลที่แต่งไว้
	const pre_info pre = t_pre;
	t_pre.ok = false;
	if (!g_record || init == nullptr || init->data == nullptr || !keep(dev, d)) return;
	if (pre.ok && pre.w == d.texture.width && pre.h == d.texture.height && pre.fmt == d.texture.format) add_tex(res, d, pre.hash, pre.cat); // รหัสของรูปเดิม (ก่อนแต่ง)
	else add_tex(res, d, tex_hash(d, init[0]), tex_guess(d, init[0]));
}

bool on_update_texture(device *dev, const subresource_data &data, resource dst, uint32_t sub, const subresource_box *box)
{
	if (!g_record || sub != 0 || data.data == nullptr) return false;
	const resource_desc d = dev->get_resource_desc(dst);
	if (!keep(dev, d)) return false;
	if (box != nullptr && (uint32_t(box->right - box->left) != d.texture.width || uint32_t(box->bottom - box->top) != d.texture.height)) return false;
	add_tex(dst, d, tex_hash(d, data), tex_guess(d, data));
	return false; // ไม่แก้อะไร
}

void on_destroy_resource(device *, resource res)
{
	std::lock_guard<std::mutex> lock(g_mtx);
	auto it = g_tex.find(res.handle);
	if (it == g_tex.end()) return;
	if (it->second.view.handle != 0) g_dead.push_back(it->second.view);
	g_tex.erase(it);
}

void marks_load()
{
	FILE *f = nullptr;
	if (_wfopen_s(&f, g_file.c_str(), L"r") != 0 || f == nullptr) return;
	char line[256];
	while (fgets(line, sizeof(line), f)) {
		unsigned long long h = 0; char kind[32] = {};
		if (sscanf_s(line, "%llx=%31s", &h, kind, unsigned(sizeof(kind))) == 2) {
			for (int k = 1; k < KIND_N; ++k) {
				std::string n = KINDS[k];
				n.erase(std::remove(n.begin(), n.end(), ' '), n.end());
				if (n == kind) { g_marks[h] = k; const char *rest = strchr(line, ' '); g_markInfo[h] = rest ? std::string(rest + 1, strcspn(rest + 1, "\r\n")) : ""; }
			}
		}
	}
	fclose(f);
}

std::string marks_text()
{
	std::string s = "[Zan textures]\n";
	char b[160];
	for (auto &m : g_marks) {
		std::string n = KINDS[m.second];
		n.erase(std::remove(n.begin(), n.end(), ' '), n.end());
		snprintf(b, sizeof(b), "%016llX=%s %s\n", (unsigned long long)m.first, n.c_str(), g_markInfo[m.first].c_str());
		s += b;
	}
	return s;
}

void marks_save()
{
	FILE *f = nullptr;
	if (_wfopen_s(&f, g_file.c_str(), L"w") != 0 || f == nullptr) return;
	const std::string s = marks_text();
	fwrite(s.data(), 1, s.size(), f);
	fclose(f);
}

void draw_overlay(effect_runtime *rt)
{
	device *const dev = rt->get_device();
	std::lock_guard<std::mutex> lock(g_mtx);
	for (resource_view v : g_dead) dev->destroy_resource_view(v);
	g_dead.clear();

	ImGui::TextUnformatted("Zan  |  Zan Booster Premium");
	draw_world();
	ImGui::SeparatorText("Find textures");

	if (ImGui::Checkbox("Find textures", &g_record)) {
		reshade::set_config_value(nullptr, "ZAN", "Record", g_record ? "1" : "0");
		if (!g_record) { for (auto &e : g_tex) if (e.second.view.handle != 0) dev->destroy_resource_view(e.second.view); g_tex.clear(); }
	}
	ImGui::SameLine();
	ImGui::TextDisabled("%u found  |  %u marked", unsigned(g_tex.size()), unsigned(g_marks.size()));
	if (!g_record) {
		ImGui::TextWrapped("Turn on, then reconnect to the server (or drive to a new area) so the game loads its textures. Click a picture and pick what it is.");
		return;
	}
	if (ImGui::Checkbox("Big only (512+)", &g_bigOnly)) g_page = 0;
	ImGui::SameLine();
	const char *shows[] = { "All", "Not marked", "Marked", "Grey ground (road / sidewalk)", "Green (leaves / grass)" };
	ImGui::SetNextItemWidth(230);
	if (ImGui::Combo("Show", &g_show, shows, 5, -1)) g_page = 0;
	ImGui::SameLine();
	if (ImGui::Button("Copy marks")) ImGui::SetClipboardText(marks_text().c_str());

	std::vector<std::pair<uint64_t, uint64_t>> list; // seq, handle (ใหม่สุดก่อน)
	for (auto &e : g_tex) {
		const tex_info &t = e.second;
		if (g_bigOnly && (t.w < 512 || t.h < 512)) continue;
		const bool marked = g_marks.count(t.hash) != 0;
		if ((g_show == 1 && marked) || (g_show == 2 && !marked) || (g_show == 3 && t.cat != 1) || (g_show == 4 && t.cat != 2)) continue;
		list.emplace_back(t.seq, e.first);
	}
	std::sort(list.rbegin(), list.rend());

	constexpr int PER = 40;
	const int pages = std::max(1, int((list.size() + PER - 1) / PER));
	g_page = std::min(g_page, pages - 1);
	if (ImGui::ArrowButton("##prev", ImGuiDir_Left) && g_page > 0) --g_page;
	ImGui::SameLine(); ImGui::Text("Page %d / %d (newest first)", g_page + 1, pages); ImGui::SameLine();
	if (ImGui::ArrowButton("##next", ImGuiDir_Right) && g_page < pages - 1) ++g_page;

	const float th = 112.0f;
	const int cols = std::max(1, int(ImGui::GetContentRegionAvail().x / (th + 8)));
	for (int i = g_page * PER, n = 0; i < int(list.size()) && n < PER; ++i, ++n) {
		tex_info &t = g_tex[list[i].second];
		if (t.view.handle == 0) {
			const resource r = { list[i].second };
			if (!dev->create_resource_view(r, resource_usage::shader_resource, resource_view_desc(format_to_default_typed(t.fmt, 0)), &t.view)) t.view = { 0 };
		}
		if (n % cols != 0) ImGui::SameLine();
		char id[40]; snprintf(id, sizeof(id), "##t%016llX", (unsigned long long)t.hash);
		auto mk = g_marks.find(t.hash);
		const ImVec4 bg = mk != g_marks.end() ? ImVec4(0.1f, 0.6f, 0.3f, 1.0f) : ImVec4(0, 0, 0, 0);
		if (t.view.handle != 0) {
			// จดแล้ว = รูปอมเขียว เห็นชัดว่าจดไปแล้ว
			if (ImGui::ImageButton(id, t.view.handle, ImVec2(th, th), ImVec2(0, 0), ImVec2(1, 1), bg, mk != g_marks.end() ? ImVec4(.45f, 1.f, .5f, 1.f) : ImVec4(1, 1, 1, 1))) ImGui::OpenPopup(id);
		} else if (ImGui::Button(id + 2, ImVec2(th, th))) ImGui::OpenPopup(id);
		if (ImGui::IsItemHovered() && ImGui::BeginTooltip()) { // รูปใหญ่ ดูง่ายว่าเป็นถนนไหม
			if (t.view.handle != 0) ImGui::Image(t.view.handle, ImVec2(320, 320), ImVec2(0, 0), ImVec2(1, 1), ImVec4(1, 1, 1, 1), ImVec4(0, 0, 0, 0));
			ImGui::Text("%016llX\n%u x %u %s\n%s", (unsigned long long)t.hash, t.w, t.h, fmt_name(t.fmt), mk != g_marks.end() ? KINDS[mk->second] : "not marked");
			ImGui::EndTooltip();
		}
		if (ImGui::BeginPopup(id, 0)) {
			for (int k = 0; k < KIND_N; ++k) {
				if (ImGui::Selectable(k == 0 ? "Not this (clear)" : KINDS[k], mk != g_marks.end() ? mk->second == k : k == 0, 0, ImVec2(0, 0))) {
					if (k == 0) { g_marks.erase(t.hash); g_markInfo.erase(t.hash); }
					else {
						g_marks[t.hash] = k;
						char inf[64]; snprintf(inf, sizeof(inf), "%ux%u %s", t.w, t.h, fmt_name(t.fmt));
						g_markInfo[t.hash] = inf;
					}
					marks_save();
				}
			}
			ImGui::EndPopup();
		}
	}
}

} // namespace

extern "C" __declspec(dllexport) const char *NAME = "Zan";
extern "C" __declspec(dllexport) const char *DESCRIPTION = "Zan Booster Premium";

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID)
{
	switch (reason) {
	case DLL_PROCESS_ATTACH: {
		if (!reshade::register_addon(mod)) return FALSE;
		wchar_t p[MAX_PATH] = L"";
		GetModuleFileNameW(mod, p, MAX_PATH);
		g_file = p;
		g_file = g_file.substr(0, g_file.find_last_of(L"\\/") + 1) + L"Zan_Tex.ini";
		marks_load();
		world_load();
		{ char v[8] = {}; size_t n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "Record", v, &n)) g_record = v[0] == '1'; }
		if (g_marks.empty()) { g_record = true; g_show = 3; } // ยังไม่ได้จดอะไรเลย = เปิดหารูปให้เอง และโชว์เฉพาะพื้นสีเทา (น่าจะเป็นถนน) ก่อน
		reshade::register_event<reshade::addon_event::create_resource>(on_create_resource);
		reshade::register_event<reshade::addon_event::init_resource>(on_init_resource);
		reshade::register_event<reshade::addon_event::update_texture_region>(on_update_texture);
		reshade::register_event<reshade::addon_event::destroy_resource>(on_destroy_resource);
		reshade::register_overlay("Zan", draw_overlay);
		break;
	}
	case DLL_PROCESS_DETACH:
		reshade::unregister_addon(mod);
		break;
	}
	return TRUE;
}
