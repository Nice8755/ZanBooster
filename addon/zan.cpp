// Zan add-on for ReShade (Zan Booster Premium) · แท็บ "Zan" ในเมนู ReShade
// - จดรูปพื้นผิว: ตอนเกมโหลดรูป จำรหัสรูปไว้ ให้กดรูปแล้วเลือกว่าเป็น ถนน/ทางเดิน/ใบไม้ ... บันทึกลง Zan_Tex.ini ข้างไฟล์ตัวเสริม
// - Zan World: รูปที่จดไว้ แต่งสี/ลายตามแบบที่เลือก
//   · ตอนเกมโหลดรูป = แก้ข้อมูลรูปก่อนส่งให้การ์ดจอ (ไม่กินเครื่อง)
//   · 4.20.40 เปลี่ยนแบบระหว่างเล่น = สร้างรูปใหม่ไว้ข้าง ๆ แล้วสลับให้ตอนเกมวาด เห็นผลทันที ไม่ต้องออกเข้าเซิร์ฟใหม่
//     (เกมสร้างรูปแบบแก้ไม่ได้ จึงสลับตอนวาดแทน · ใช้เฉพาะตอนมีรูปที่เปลี่ยนแบบค้างอยู่ ไม่งั้นไม่ดักการวาดเลย)
// - 4.20.40 ข้อความเป็นภาษาไทย (โปรแกรมตั้งฟอนต์ไทยให้ ReShade เอง ดู app/zanthai.go)
// - ปิดตัวเสริม = รูปเดิมของเกมทั้งหมด ไม่มีไฟล์เกมถูกแก้
// สร้างด้วย tools/build-addon.ps1 (หัวไฟล์ ReShade 6.3.3, ใช้ได้กับ ReShade 6.3.3 ขึ้นไป)
// ฐานจากตัวอย่าง texture_dump / texture_replace ของ ReShade (BSD-3-Clause OR MIT, Patrick Mours)

#define NOMINMAX
#define IMGUI_DISABLE_INCLUDE_IMCONFIG_H
#define ImTextureID ImU64
#include <imgui.h>
#include <reshade.hpp>
#include <windows.h>
#include <mutex>
#include <shared_mutex>
#include <condition_variable>
#include <thread>
#include <deque>
#include <unordered_set>
#include <atomic>
#include <memory>
#include <chrono>
#include <unordered_map>
#include <map>
#include <vector>
#include <string>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include "zan_road.hpp"
#include "zan_sky.hpp"
#include "zan_fx.hpp"
#include "zan_pave.hpp"
#include "zan_roads.hpp"
#include "zan_clean.hpp"
#include "zan_petals.hpp"
#include "zan_fullsky.hpp"
#include "zan_light.hpp"
#include <wincodec.h>
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "uuid.lib")
#include <shlobj.h>

using namespace reshade::api;

namespace {

struct tex_info {
	uint64_t hash = 0;
	uint32_t w = 0, h = 0;
	format fmt = format::unknown;
	uint64_t seq = 0;
	resource_view view = { 0 };
	bool sky = false; // 4.20.63 น่าจะเป็นรูปท้องฟ้า (เมฆ ดาว ดวงจันทร์)
	int cat = 0; // 4.20.38 เดาจากสี: 0 อื่น ๆ, 1 พื้นเทา (ถนน/ทางเดิน), 2 สีเขียว (ใบไม้/หญ้า), 3 normal map (ไม่ใช่รูปสี)
};

// ชื่อในไฟล์ Zan_Tex.ini (ห้ามแปล ไฟล์เดิมของลูกค้าใช้ชื่อนี้) · ชื่อที่โชว์อยู่ใน KINDS_TH
// 4.20.46 ต่อท้าย: เส้นเลน (8) ลูกศรแยกเลน (9) · ห้ามแทรกกลาง (ini เก็บเป็นเลข)
// 4.20.63 ต่อท้าย: เมฆ (10) ดาว (11) ดวงจันทร์ (12) รถ (13) · 4.20.64 สายฟ้า (14) · เปลี่ยนเฉพาะรูปที่จด (ไม่หาเอง)
const char *const KINDS[] = { "-", "Road", "Sidewalk", "Leaves", "Grass", "Tree bark", "Wall", "Other", "Line", "Arrow", "Clouds", "Stars", "Moon", "Car", "Lightning", "Water", "Lights", "Sun flare", "Smoke", "Car lights", "Blood", "Sign", "Road gloss", "Windows", "Pole" };
const char *const KINDS_TH[] = { "-", "ถนน", "ทางเดิน", "ใบไม้", "หญ้า", "เปลือกไม้", "กำแพง", "อื่น ๆ", "เส้นถนน / ทางม้าลาย", "ลูกศร / ตัวหนังสือบนถนน", "เมฆ", "ดาวกลางคืน", "ดวงจันทร์", "รถ", "สายฟ้า", "น้ำ", "ไฟถนน / โคมไฟ", "แสงดวงอาทิตย์ / แสงเลนส์", "ควันล้อ / ฝุ่น", "ไฟหน้า / ไฟท้ายรถ", "เลือด", "ป้ายถนน", "ความเงาถนน", "ไฟหน้าต่างตึก", "เสาไฟ / เสาเหล็ก" };
constexpr int KIND_N = int(sizeof(KINDS) / sizeof(KINDS[0]));
constexpr size_t MAX_TEX = 4000;

// 4.21.19 เกมเด้ง (std::system_error "ล็อกซ้ำ"): ตอนตัวเสริมสั่งการ์ดจอโดยถือล็อกอยู่ D3D11 อาจลบรูปเก่าที่ค้างไว้ในคำสั่งนั้นเลย
// → ReShade เรียก on_destroy_* ในเธรดเดียวกัน → ขอล็อกที่ตัวเองถืออยู่ = เกมล้ม (ออโรร่าทิ้งรูปเก่าทุก 450 ms เลยเจอบ่อย)
// ล็อกพวกนี้จำว่าเธรดนี้ถืออยู่กี่อัน (t_hold) · ถืออยู่ = จดไว้ก่อน (gone_push) แล้วค่อยลืมรูปตอนไม่ได้ถือ (gone_drain)
thread_local int t_hold = 0;
struct hmutex {
	std::mutex m;
	void lock() { m.lock(); ++t_hold; }
	void unlock() { --t_hold; m.unlock(); }
};
struct hshared {
	std::shared_mutex m;
	void lock() { m.lock(); ++t_hold; }
	void unlock() { --t_hold; m.unlock(); }
	void lock_shared() { m.lock_shared(); ++t_hold; }
	void unlock_shared() { --t_hold; m.unlock_shared(); }
};
struct gone_t { device *dev; uint64_t h; bool view; };
std::mutex g_goneMtx; // ล็อกสั้น ๆ ห้ามสั่งการ์ดจอตอนถือ
std::deque<gone_t> g_gone;
std::atomic<int> g_goneN{ 0 };
std::atomic<uint32_t> g_lateN{ 0 }, g_errN{ 0 }; // ตรวจอาการ
char g_errWhat[80] = "-";
hmutex g_drainMtx;
void gone_push(device *dev, uint64_t h, bool view)
{
	std::lock_guard<std::mutex> l(g_goneMtx);
	g_gone.push_back({ dev, h, view });
	++g_goneN; ++g_lateN;
}
// เกมลบไปแล้วแต่ยังไม่ได้ลืม → ห้ามเอาไปใช้
bool is_gone(uint64_t h, bool view)
{
	if (g_goneN.load() == 0) return false;
	std::lock_guard<std::mutex> l(g_goneMtx);
	for (auto &g : g_gone) if (g.h == h && g.view == view) return true;
	return false;
}
void gone_drain();
void err_note(const char *what)
{
	std::lock_guard<std::mutex> l(g_goneMtx);
	++g_errN;
	strncpy_s(g_errWhat, what, _TRUNCATE);
}
// ข้อผิดพลาดของตัวเสริมต้องไม่ทำให้เกมล้ม: ข้ามครั้งนั้นไป แล้วจดลง Zan_Log.txt
template <auto F> struct safe_cb;
template <typename R, typename... A, R (*F)(A...)> struct safe_cb<F> {
	static R call(A... a)
	{
		try { return F(a...); }
		catch (const std::exception &e) { err_note(e.what()); }
		catch (...) { err_note("?"); }
		if constexpr (!std::is_void_v<R>) return R{};
	}
};
hmutex g_mtx;
std::unordered_map<uint64_t, tex_info> g_tex; // resource handle -> info
std::vector<resource_view> g_dead;           // ปล่อยตอนเฟรมถัดไป (ImGui อาจยังวาดรูปนี้อยู่)
std::map<uint64_t, int> g_marks;              // รหัสรูป -> ชนิด (0 = "ไม่ใช่ถนน" กันตัวหาเองจับผิด)
std::unordered_map<uint64_t, int> g_auto;     // 4.20.41 รหัสรูปที่ตัวเสริมหาเจอเอง -> ชนิด (1 ถนน · 4.20.43 3 ใบไม้ 4 หญ้า)
bool g_autoTree = true;                       // 4.20.43 ใบไม้/หญ้าทั้งเมือง
bool g_autoRoad = true;                       // ถนนทั้งเมือง: เปลี่ยนทุกรูปที่เดาว่าเป็นถนน ไม่ต้องจดเอง

std::unordered_map<uint64_t, int> g_builtin; // 4.20.54 รายชื่อถนนที่ตรวจแล้ว (zan_roads.hpp) ติดมากับตัวเสริม
size_t g_sharedN = 0; // 4.20.99 จำนวนรายการจากรายการถนนออนไลน์ (Zan_Shared.txt)
bool g_exact = false; // 4.20.54 แม่นแบบม็อด: ถนน/ทางเดินเปลี่ยนเฉพาะรูปในรายชื่อ (ไม่เดาเอง) · ใบไม้/หญ้ายังหาเองเหมือนเดิม

// ชนิดของรูปนี้ (เรียกตอนถือ g_mtx): จดเอง > รายชื่อ > หาเอง · 0 = ไม่แต่ง
// 4.20.85 เจ้าของสั่งเอาส่วนรถออก: รถ (13) ควันล้อ (18) ไฟรถ (19) ไม่เปลี่ยนแล้ว (เลขหมวดยังอยู่ เพราะ ini เก็บเป็นเลข)
// 4.21.04 เจ้าของสั่งเหลือแค่ ถนน (1 + เส้น 8 ลูกศร 9 ความเงา 22) ทางเดิน (2) ใบไม้ (3) · หมวดอื่นไม่เปลี่ยนแล้ว เป็นของเกมเหมือนเดิม
// 4.21.07 เจ้าของสั่งเพิ่มผนังตึก/บ้าน (6)
// 4.21.10 เจ้าของ (คลิปเมืองเทา): หญ้า (4) กลับมาเปลี่ยนได้ + เสาไฟ (24 จดรูปก่อน)
// 4.21.15 เจ้าของ (คลิป DIMx): เมฆ (10) ดาว/ออโรร่า (11) น้ำ (15) ไฟถนน (16) กลับมาเปลี่ยนได้ (ต้องจดรูปก่อน ทีมงานจดให้)
inline bool car_kind(int k) { return k > 0 && !(k == 1 || k == 2 || k == 3 || k == 4 || k == 6 || k == 8 || k == 9 || k == 10 || k == 11 || k == 15 || k == 16 || k == 22 || k == 24); }
int kind_raw(uint64_t hash);
std::unordered_map<uint64_t, int> g_pair; // 4.21.07 รู้จากการวาดจริง: 22 = รูปความเงา/ความนูนของถนน · 6 = ผนัง · 0 = ไม่ใช่รูปสี (pr_tick)
int kind_of(uint64_t hash) { const int k = kind_raw(hash); return car_kind(k) ? 0 : k; }
std::unordered_map<uint64_t, int> g_clean; // 4.21.26 ถนนสะอาด (zan_clean.hpp): เศษ/ฝาท่อ = ลบ · เส้น/ลูกศร = หมวดเส้นแม้จดเป็นถนนไว้
inline int clean_of(uint64_t hash) { auto c = g_clean.find(hash); return c == g_clean.end() ? 0 : c->second; }
int kind_raw(uint64_t hash)
{
	auto m = g_marks.find(hash);
	const int cl = clean_of(hash);
	if (m != g_marks.end() && !(cl != 0 && (m->second == 1 || m->second == 8 || m->second == 9))) return m->second;
	if (cl != 0) return m == g_marks.end() && !g_autoRoad ? 0 : cl == zclean::LINE ? 8 : 1;
	auto pr = g_pair.find(hash);
	if (pr != g_pair.end()) return (pr->second == 22 && !g_autoRoad) || (pr->second == 3 && !g_autoTree) ? 0 : pr->second;
	auto b = g_builtin.find(hash);
	if (b != g_builtin.end()) { // 4.20.71 รายชื่อในตัว: ถนน/ทางเดิน/ความเงาตามสวิตช์ถนน · ใบไม้/หญ้าตามสวิตช์ต้นไม้ · หมวดอื่น (ฟ้า น้ำ ไฟ รถ) ใช้เสมอ
		const int k = b->second;
		if (k == 1 || k == 2 || k == 22) return g_autoRoad ? k : 0;
		if (k == 3 || k == 4) return g_autoTree ? k : 0;
		return k;
	}
	auto a = g_auto.find(hash);
	if (a == g_auto.end()) return 0;
	if (a->second == 3 || a->second == 4) return g_autoTree ? a->second : 0;
	if (g_exact) return 0; // แม่นแบบม็อด: ไม่เดาถนนเอง
	return g_autoRoad ? a->second : 0; // ถนน ทางเดิน
}
bool g_marksDirty = false; // 4.20.78 ย้ายรหัสรูปที่จดไว้ → บันทึกใหม่
bool listed(uint64_t hash) { return g_marks.count(hash) != 0 || g_builtin.count(hash) != 0 || g_pair.count(hash) != 0; } // จดเอง/อยู่ในรายชื่อ
std::map<uint64_t, std::string> g_markInfo;
uint64_t g_seq = 0;
bool g_adv = false; // 4.20.46 ส่วนหารูป (ขั้นสูง) ซ่อนไว้ เปิดด้วย Advanced=1
bool g_record = false;
bool g_bigOnly = true;
int g_show = 0, g_page = 0;
std::wstring g_file;
thread_local bool t_self = false; // ตัวเสริมสร้าง/ลบรูปเอง: ไม่ต้องจด ไม่แต่งซ้ำ และไม่รอล็อกที่ตัวเองถืออยู่ (กันเกมค้าง)
struct self_scope { bool prev; self_scope() : prev(t_self) { t_self = true; } ~self_scope() { t_self = prev; } };

uint64_t fnv(uint64_t h, const uint8_t *p, size_t n)
{
	for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; }
	return h;
}

// รหัสรูป: ขนาด + ชนิด + ข้อมูลรูปช่วงต้น/กลาง/ท้าย (เร็ว ไม่ทำให้เกมกระตุก)
uint64_t hash_level(format fmt, uint32_t w, uint32_t hgt, const subresource_data &s)
{
	const size_t n = format_slice_pitch(fmt, s.row_pitch, hgt);
	const uint8_t *p = static_cast<const uint8_t *>(s.data);
	uint64_t h = 1469598103934665603ull;
	const uint32_t hdr[3] = { w, hgt, uint32_t(fmt) };
	h = fnv(h, reinterpret_cast<const uint8_t *>(hdr), sizeof(hdr));
	if (p == nullptr || n == 0) return h;
	constexpr size_t C = 4096;
	if (n <= 3 * C) return fnv(h, p, n);
	h = fnv(h, p, C);
	h = fnv(h, p + n / 2 - C / 2, C);
	return fnv(h, p + n - C, C);
}
// รหัสเดิม (ถึง 4.20.77): คิดจากชั้นเต็ม → เครื่องที่ตั้งพื้นผิวต่ำ เกมโหลดรูปเล็กกว่า รหัสไม่ตรง · ใช้ย้ายรูปที่จดไว้เดิมมาเป็นรหัสใหม่
uint64_t tex_hash(const resource_desc &d, const subresource_data &s) { return hash_level(d.texture.format, d.texture.width, d.texture.height, s); }
uint32_t tex_levels(const resource_desc &d);
// 4.20.78 รหัสรูปไม่ขึ้นกับคุณภาพพื้นผิว: คิดจากชั้นย่อที่ด้านยาว ≤ 128 (เกมตัดเฉพาะชั้นใหญ่ ชั้นเล็กข้อมูลเหมือนกันทุกเครื่อง)
// รายชื่อในตัว (zan_roads.hpp) ใช้รหัสนี้ → เจ้าของจดครั้งเดียว ลูกค้าทุกเครื่องทุกการตั้งค่าได้ด้วย
uint32_t hash_mip(const resource_desc &d)
{
	const uint32_t levels = tex_levels(d);
	uint32_t m = 0;
	while (m + 1 < levels && std::max(d.texture.width >> m, d.texture.height >> m) > 128) ++m;
	return m;
}
uint64_t tex_qhash(const resource_desc &d, const subresource_data *init)
{
	const uint32_t m = hash_mip(d);
	if (m == 0 || init[m].data == nullptr) return hash_level(d.texture.format, d.texture.width, d.texture.height, init[0]) ^ 0x5A51ull;
	return hash_level(d.texture.format, std::max(1u, d.texture.width >> m), std::max(1u, d.texture.height >> m), init[m]) ^ 0x5A51ull;
}

bool keep(device *dev, const resource_desc &d)
{
	if (d.type != resource_type::texture_2d || d.texture.samples != 1) return false;
	if ((d.usage & (resource_usage::shader_resource | resource_usage::depth_stencil | resource_usage::render_target)) != resource_usage::shader_resource) return false;
	if (d.heap != memory_heap::gpu_only && d.heap != memory_heap::unknown) return false;
	if ((d.flags & resource_flags::dynamic) == resource_flags::dynamic) return false;
	return d.texture.width >= 16 && d.texture.height >= 16; // 4.20.66 เดิม 64 · ไฟถนน/แสงดวงอาทิตย์/ดวงจันทร์เป็นรูปเล็ก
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


// ===== Zan World · แต่งรูปพื้นผิวที่จดไว้ =====
// แก้ที่ตัวรูปพื้นผิวโดยตรง: รูปแบบบีบอัด BC1/BC2/BC3 (ที่เกมใช้เป็นส่วนใหญ่) แก้สีที่จุดหลักของแต่ละบล็อก 4x4 · RGBA8/BGRA8 แก้ทีละจุด

struct look { float sat, tr, tg, tb, mix, cool, dark, wet = 0, gloss = 0; }; // 4.20.68 wet = ถนนเปียกทั้งเส้น · gloss = รูปความเงา (spec) ของถนน
struct style_set { const char *name; look l; int surf = 0; bool cust = false; }; // cust = 4.20.67 สีจากวงล้อ (g_color) // surf 1-99 = ถนนของ Zan (zroad::SURFS[surf-1]) · 101+ = ทางเดินของ Zan (zroad::WALKS[surf-101]) · 201+ เมฆ (zsky::clouds) · 301+ ดาว (zsky::stars)
// ลำดับในตารางห้ามสลับ (ReShade.ini เก็บเป็นเลขลำดับ และหน้าโปรแกรมใช้เลขเดียวกัน)
//                                   sat   tint r g b       mix   cool  dark(+ = เข้ม, - = สว่าง)
const style_set ROAD[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "ยางมะตอยใหม่",          { .45f, 0, 0, 0, 0, .04f, .32f } },
	{ "ยางมะตอยดำ",            { .35f, 0, 0, 0, 0, .02f, .55f } },
	{ "ถนนเปียก โทนเข้ม",       { .55f, 0, 0, 0, 0, .14f, .58f } },
	{ "เทาอ่อน",               { .30f, 0, 0, 0, 0, .02f, -.22f } },
	{ "ถนนเก่า โทนอุ่น",        { .80f, .55f, .45f, .35f, .25f, 0, .10f } },
	{ "Zan ยุโรป",             { 1, 0, 0, 0, 0, 0, 0 }, 1 },
	{ "Zan ญี่ปุ่น",             { 1, 0, 0, 0, 0, 0, 0 }, 2 },
	{ "Zan อเมริกา คอนกรีต",    { 1, 0, 0, 0, 0, 0, 0 }, 3 },
	{ "Zan ไทย",               { 1, 0, 0, 0, 0, 0, 0 }, 4 },
	{ "Zan อังกฤษ หินโรย",      { 1, 0, 0, 0, 0, 0, 0 }, 5 },
	{ "Zan เกาหลี ถนนใหม่",     { 1, 0, 0, 0, 0, 0, 0 }, 6 },
	{ "Zan รัสเซีย ถนนเก่า",     { 1, 0, 0, 0, 0, 0, 0 }, 7 },
	{ "Zan หิมะ",              { 1, 0, 0, 0, 0, 0, 0 }, 401 }, // 4.20.68
	{ "ดำสนิท เรียบเนียน",       { 1, 0, 0, 0, 0, 0, 0 }, 8 }, // 4.20.96 ต่อท้ายเท่านั้น (ini เก็บเป็นเลข) · 4.21.04 ผิวเรียบทั้งเส้น (zan_pave.hpp)
	{ "ยางมะตอยใหม่",          { 1, 0, 0, 0, 0, 0, 0 }, 521 }, // 4.21.04
	{ "ยางมะตอยเม็ดหยาบ",      { 1, 0, 0, 0, 0, 0, 0 }, 522 },
	{ "ยางมะตอยเคลือบ",        { 1, 0, 0, 0, 0, 0, 0 }, 523 },
	{ "หินโรย",                { 1, 0, 0, 0, 0, 0, 0 }, 524 },
	{ "คอนกรีตเรียบ",          { 1, 0, 0, 0, 0, 0, 0 }, 525 },
	{ "หินแกรนิตก้อน",         { 1, 0, 0, 0, 0, 0, 0 }, 526 },
};
const style_set WALK[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "สว่าง สะอาด",           { .60f, 0, 0, 0, 0, 0, -.22f } },
	{ "หิน โทนอุ่น",            { .90f, .85f, .72f, .58f, .35f, 0, -.05f } },
	{ "เทา โทนเย็น",           { .25f, 0, 0, 0, 0, .10f, 0 } },
	{ "หินสีเข้ม",              { .50f, 0, 0, 0, 0, .03f, .30f } },
	{ "Zan ยุโรป แผ่นปู",       { 1, 0, 0, 0, 0, 0, 0 }, 101 },
	{ "Zan ญี่ปุ่น สะอาด",       { 1, 0, 0, 0, 0, 0, 0 }, 102 },
	{ "Zan อเมริกา คอนกรีต",    { 1, 0, 0, 0, 0, 0, 0 }, 103 },
	{ "Zan ไทย กระเบื้อง",      { 1, 0, 0, 0, 0, 0, 0 }, 104 },
	{ "Zan อังกฤษ แผ่นหิน",     { 1, 0, 0, 0, 0, 0, 0 }, 105 },
	{ "Zan เกาหลี บล็อก",       { 1, 0, 0, 0, 0, 0, 0 }, 106 },
	{ "Zan รัสเซีย ทางเก่า",     { 1, 0, 0, 0, 0, 0, 0 }, 107 },
	{ "Zan หิมะ",              { 1, 0, 0, 0, 0, 0, 0 }, 401 }, // 4.20.68
	{ "Zan ใบไม้ร่วงบนพื้น",     { 1, 0, 0, 0, 0, 0, 0 }, 402 },
	{ "Zan ทางเดินสะอาด",        { 1, .60f, .59f, .56f, 0, 0, 0 }, 501 }, // 4.21.03 ย้อมผิวเดิม (keep_tint) เทาอ่อนสะอาด รอยต่อ/ขอบเดิมยังอยู่
	{ "แผ่นคอนกรีต",           { 1, 0, 0, 0, 0, 0, 0 }, 511 }, // 4.21.04 ปูลายใหม่ทั้งทางเดิน (zan_pave.hpp)
	{ "อิฐหกเหลี่ยม",          { 1, 0, 0, 0, 0, 0, 0 }, 512 },
	{ "หินธรรมชาติ",           { 1, 0, 0, 0, 0, 0, 0 }, 513 },
	{ "กระเบื้องแกรนิต",        { 1, 0, 0, 0, 0, 0, 0 }, 514 },
	{ "อิฐแดง",                { 1, 0, 0, 0, 0, 0, 0 }, 515 },
	{ "อิฐสานตะกร้า",          { 1, 0, 0, 0, 0, 0, 0 }, 516 },
	{ "อิฐคลื่น",               { 1, 0, 0, 0, 0, 0, 0 }, 517 },
	{ "อิฐบล็อกเทา",           { 1, 0, 0, 0, 0, 0, 0 }, 518 },
	{ "กรวดล้าง",              { 1, 0, 0, 0, 0, 0, 0 }, 519 },
};
const style_set LEAF[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "เขียวสด",               { 1.15f, .32f, .58f, .16f, .55f, 0, 0 } },
	{ "เขียวเข้ม",              { 1.05f, .12f, .36f, .12f, .60f, 0, .12f } },
	{ "ส้ม ใบไม้ร่วง",           { 1.10f, .88f, .42f, .12f, .78f, 0, 0 } },
	{ "เหลืองทอง",             { 1.05f, .86f, .70f, .20f, .72f, 0, -.04f } },
	{ "ชมพู ซากุระ",            { 1.00f, .96f, .58f, .74f, .78f, 0, -.06f } },
	{ "แดง เมเปิล",             { 1.10f, .78f, .16f, .10f, .78f, 0, .04f } },
	{ "ขาว หน้าหนาว",          { .40f, .90f, .93f, .96f, .70f, 0, -.18f } },
	{ "สีที่เลือกเอง (วงล้อสี)", { 1.05f, .5f, .5f, .5f, .80f, 0, 0 }, 0, true }, // 4.20.43 สีมาจาก g_color
	{ "Zan หิมะเกาะ",           { 1, 0, 0, 0, 0, 0, 0 }, 401 }, // 4.20.68 หญ้า/ใบไม้มีหิมะเกาะเป็นหย่อม
	{ "Zan ใบไม้ร่วงบนพื้น",     { 1, 0, 0, 0, 0, 0, 0 }, 402 },
	{ "เขียวสด ธรรมชาติ",       { 1.30f, .30f, .62f, .18f, .30f, 0, -.04f } }, // 4.21.10 หญ้า/ใบไม้สดแต่ยังเป็นสีเดิมของเกม (ย้อมน้อย)
	{ "ซากุระ หลายเฉด",          { 1.00f, .96f, .58f, .74f, .78f, 0, -.06f }, 701 }, // 4.21.16 ต้นไม้แต่ละชนิดได้ชมพูคนละเฉด (leaf_multi)
	{ "ใบไม้ร่วง หลายสี",         { 1.10f, .88f, .42f, .12f, .78f, 0, 0 }, 702 }, // แดง ส้ม เหลือง ปนกันทั้งเมือง
};
constexpr int LEAF_CUSTOM = 8;
const style_set PLAIN[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "เข้มขึ้น",               { .85f, 0, 0, 0, 0, 0, .28f } },
	{ "สว่างขึ้น",              { .85f, 0, 0, 0, 0, 0, -.20f } },
	{ "อุ่นขึ้น",                { 1, .70f, .52f, .36f, .30f, 0, 0 } },
	{ "เย็นขึ้น",               { .80f, 0, 0, 0, 0, .12f, 0 } },
	{ "สีที่เลือกเอง (วงล้อสี)", { 1, .5f, .5f, .5f, .70f, 0, 0 }, 0, true },
};
// 4.21.07 ผนังตึก / บ้าน (wall_tint)
const style_set WALLS[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "ขาวมินิมอล",            { 1, .82f, .81f, .78f, 0, 0, 0 }, 611 },
	{ "ปูนเปลือย",             { 1, .50f, .50f, .49f, 0, 0, 0 }, 611 },
	{ "ครีมยุโรป",             { 1, .80f, .70f, .53f, 0, 0, 0 }, 611 },
	{ "อิฐแดง",               { 1, .54f, .27f, .20f, 0, 0, 0 }, 611 },
	{ "ดำโมเดิร์น",            { 1, .14f, .14f, .155f, 0, 0, 0 }, 611 },
	{ "ดินเผา",               { 1, .70f, .42f, .28f, 0, 0, 0 }, 611 },
	{ "เขียวเซจ",             { 1, .50f, .58f, .46f, 0, 0, 0 }, 611 },
	{ "ฟ้าทะเล",              { 1, .42f, .60f, .70f, 0, 0, 0 }, 611 },
	{ "เมืองพาสเทล หลายสี",     { 1, .80f, .62f, .64f, 0, 0, 0 }, 612 },
	{ "เมดิเตอร์เรเนียน หลายสี", { 1, .84f, .72f, .48f, 0, 0, 0 }, 613 },
	{ "เมืองนีออน โทนมืด",      { 1, .24f, .16f, .34f, 0, 0, 0 }, 614 },
	{ "สีที่เลือกเอง (วงล้อสี)", { 1, .5f, .5f, .5f, 0, 0, 0 }, 611, true },
};
// 4.20.46 สีเส้นเลน/ลูกศร: mix 2 = ทาสีใหม่ทั้งเส้น (สีที่เลือก x ความสว่างเดิม) ไม่เหลือขาว/ดำ
const style_set LINE[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "เหลืองทอง",             { 1, 1.f, .78f, .10f, 2, 0, 0 } },
	{ "ฟ้านีออน",              { 1, .10f, .75f, 1.f, 2, 0, 0 } },
	{ "ชมพูนีออน",             { 1, 1.f, .28f, .78f, 2, 0, 0 } },
	{ "เขียวมะนาว",            { 1, .55f, 1.f, .12f, 2, 0, 0 } },
	{ "ส้ม",                   { 1, 1.f, .50f, .06f, 2, 0, 0 } },
	{ "แดง",                   { 1, 1.f, .14f, .12f, 2, 0, 0 } },
	{ "ม่วง",                  { 1, .65f, .28f, 1.f, 2, 0, 0 } },
	{ "สีที่เลือกเอง (วงล้อสี)", { 1, .5f, .5f, .5f, 2, 0, 0 }, 0, true },
	{ "ขาวจั๊ว",                { 0, 1.f, 1.f, 1.f, 2, 0, -.25f } }, // 4.20.96 เจ้าของ: เส้น/ทางม้าลาย/ลูกศร ขาวสว่างสุด
};
constexpr int LINE_CUSTOM = 8;
// 4.20.63 ท้องฟ้า: ลายของ Zan สร้างจากสูตร (zan_sky.hpp) ทำในเธรดเบื้องหลังเหมือนลายถนน
const style_set CLOUD[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "Zan คมชัด",             { 1, 0, 0, 0, 0, 0, 0 }, 201 },
	{ "Zan นุ่มฟู",             { 1, 0, 0, 0, 0, 0, 0 }, 202 },
	{ "Zan พายุเข้ม",           { 1, 0, 0, 0, 0, 0, 0 }, 203 },
	{ "Zan ทองยามเย็น",        { 1, 0, 0, 0, 0, 0, 0 }, 204 },
	{ "Zan ชมพูส้มยามเย็น",     { 1, 0, 0, 0, 0, 0, 0 }, 205 }, // 4.20.68
	{ "Zan ขาวฟู",              { 1, 0, 0, 0, 0, 0, 0 }, 206 },
	{ "Zan เงินแสงจันทร์",       { 1, 0, 0, 0, 0, 0, 0 }, 207 },
	{ "สีที่เลือกเอง (วงล้อสี)", { 1, .5f, .5f, .5f, 2, 0, 0 }, 0, true }, // 4.21.15 สีเมฆตามวงล้อ (แบบในคลิป) · ทาสีใหม่ x ความสว่างเดิม
};
const style_set STAR[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "Zan ทางช้างเผือก",       { 1, 0, 0, 0, 0, 0, 0 }, 301 },
	{ "Zan กาแล็กซี่",          { 1, 0, 0, 0, 0, 0, 0 }, 302 },
	{ "Zan ดาวแน่น",           { 1, 0, 0, 0, 0, 0, 0 }, 303 },
	{ "Zan ออโรร่า",            { 1, 0, 0, 0, 0, 0, 0 }, 304 }, // 4.20.64 แสงเหนือในรูปท้องฟ้าของเกม
	{ "Zan ทางช้างเผือก + ออโรร่า", { 1, 0, 0, 0, 0, 0, 0 }, 305 },
};
// 4.20.64 สายฟ้าของเกม (มีเฉพาะตอนเซิร์ฟตั้งอากาศพายุฟ้าร้อง) · mix 2 = ทาสีใหม่ทั้งเส้น x ความสว่างเดิม
const style_set BOLT[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "สว่างจ้า",               { .80f, 0, 0, 0, 0, 0, -.35f } },
	{ "ฟ้าไฟฟ้า",               { 1, .55f, .80f, 1.f, 2, 0, -.10f } },
	{ "ม่วงพายุ",               { 1, .75f, .55f, 1.f, 2, 0, -.10f } },
	{ "ทองอุ่น",                { 1, 1.f, .85f, .55f, 2, 0, -.10f } },
	{ "สีที่เลือกเอง (วงล้อสี)", { 1, .5f, .5f, .5f, 2, 0, -.10f }, 0, true },
};
const style_set MOON[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "สว่างขึ้น",              { .90f, 0, 0, 0, 0, 0, -.25f } },
	{ "ทองอุ่น",               { 1, .95f, .80f, .55f, .45f, 0, -.08f } },
	{ "ฟ้าน้ำแข็ง",             { .80f, .72f, .85f, 1.f, .45f, 0, -.10f } },
	{ "หรี่ลง",                { .90f, 0, 0, 0, 0, 0, .30f } },
	{ "สีที่เลือกเอง (วงล้อสี)", { 1, .5f, .5f, .5f, .60f, 0, 0 }, 0, true },
};
const style_set CAR[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "สีสด",                  { 1.30f, 0, 0, 0, 0, 0, 0 } },
	{ "สีเข้มลึก",              { 1.15f, 0, 0, 0, 0, 0, .15f } },
	{ "สีด้าน",                { .75f, 0, 0, 0, 0, 0, .06f } },
	{ "สะอาด สว่าง",           { 1.05f, 0, 0, 0, 0, 0, -.10f } },
	{ "สีที่เลือกเอง (วงล้อสี)", { 1.10f, .5f, .5f, .5f, .75f, 0, 0 }, 0, true },
};
// 4.20.65 ของที่เคยอยู่ใน ZanGrade (ซ้อนบนจอ) ย้ายมาเปลี่ยนรูปของเกมแทน: น้ำ / ไฟถนน / แสงดวงอาทิตย์+แสงเลนส์ของเกม
const style_set WATER[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "ฟ้าทะเลใส",             { 1.15f, .22f, .70f, .92f, .45f, 0, 0 } },
	{ "เขียวมรกต",             { 1.15f, .12f, .78f, .64f, .45f, 0, 0 } },
	{ "น้ำเงินลึก",             { 1.10f, .10f, .30f, .72f, .45f, 0, .10f } },
	{ "สีสดขึ้น",               { 1.35f, 0, 0, 0, 0, 0, 0 } },
	{ "ใสสว่าง",               { .90f, 0, 0, 0, 0, .06f, -.15f } },
	{ "สีที่เลือกเอง (วงล้อสี)", { 1.10f, .5f, .5f, .5f, .55f, 0, 0 }, 0, true },
};
const style_set LAMP[] = { // mix 2 = ทาสีใหม่ทั้งดวง x ความสว่างเดิม
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "ส้มโซเดียม",            { 1, 1.f, .62f, .25f, 2, 0, 0 } },
	{ "ขาว LED",               { 1, .85f, .92f, 1.f, 2, 0, 0 } },
	{ "ฟ้าน้ำแข็ง",             { 1, .55f, .80f, 1.f, 2, 0, 0 } },
	{ "ทองอุ่น",                { 1, 1.f, .82f, .48f, 2, 0, 0 } },
	{ "ชมพูนีออน",             { 1, 1.f, .38f, .80f, 2, 0, 0 } },
	{ "สว่างขึ้น",              { .95f, 0, 0, 0, 0, 0, -.30f } },
	{ "หรี่ลง",                { .95f, 0, 0, 0, 0, 0, .30f } },
	{ "สีที่เลือกเอง (วงล้อสี)", { 1, .5f, .5f, .5f, 2, 0, 0 }, 0, true },
};
const style_set SUNFX[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "ทองอุ่น",                { 1, 1.f, .82f, .50f, .60f, 0, 0 } },
	{ "ส้มยามเย็น",             { 1, 1.f, .60f, .32f, .60f, 0, 0 } },
	{ "ขาวใส",                 { .70f, 0, 0, 0, 0, 0, -.10f } },
	{ "สว่างขึ้น",              { 1, 0, 0, 0, 0, 0, -.30f } },
	{ "หรี่ลง (แสงไม่แยงตา)",    { 1, 0, 0, 0, 0, 0, .45f } },
	{ "สีที่เลือกเอง (วงล้อสี)", { 1, .5f, .5f, .5f, .60f, 0, 0 }, 0, true },
};
// 4.20.67 หมวดใหม่ (จดรูปก่อนใช้): ควันล้อ/ฝุ่น ไฟรถ เลือด · ป้ายถนนใช้ PLAIN
const style_set SMOKE[] = { // mix 2 = ทาสีใหม่ x ความสว่างเดิม (ควันยังฟุ้งเหมือนเดิม แค่เปลี่ยนสี)
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "ขาวสะอาด",              { .30f, 0, 0, 0, 0, 0, -.15f } },
	{ "ดำ",                    { .40f, 0, 0, 0, 0, 0, .50f } },
	{ "ชมพู",                  { 1, 1.f, .45f, .80f, 2, 0, 0 } },
	{ "ฟ้า",                   { 1, .40f, .75f, 1.f, 2, 0, 0 } },
	{ "ม่วง",                  { 1, .70f, .40f, 1.f, 2, 0, 0 } },
	{ "ทอง",                   { 1, 1.f, .82f, .40f, 2, 0, 0 } },
	{ "เขียวนีออน",            { 1, .45f, 1.f, .40f, 2, 0, 0 } },
	{ "สีที่เลือกเอง (วงล้อสี)", { 1, .5f, .5f, .5f, 2, 0, 0 }, 0, true },
};
const style_set CLIGHT[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "ขาว ซีนอน",             { 1, .85f, .92f, 1.f, 2, 0, 0 } },
	{ "ฟ้า",                   { 1, .50f, .75f, 1.f, 2, 0, 0 } },
	{ "เหลือง",                { 1, 1.f, .85f, .40f, 2, 0, 0 } },
	{ "สว่างขึ้น",              { 1, 0, 0, 0, 0, 0, -.30f } },
	{ "สีที่เลือกเอง (วงล้อสี)", { 1, .5f, .5f, .5f, 2, 0, 0 }, 0, true },
};
const style_set BLOOD[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "แดงเข้ม",               { 1.10f, .45f, .02f, .02f, .85f, 0, .10f } },
	{ "แดงสด",                 { 1.20f, .85f, .05f, .05f, .85f, 0, 0 } },
	{ "ดำ",                    { .40f, 0, 0, 0, 0, 0, .55f } },
	{ "เขียวเอเลี่ยน",          { 1.10f, .20f, .85f, .15f, .85f, 0, 0 } },
	{ "สีที่เลือกเอง (วงล้อสี)", { 1.10f, .5f, .5f, .5f, .85f, 0, 0 }, 0, true },
};
// 4.20.68 ไฟหน้าต่างตึกตอนกลางคืน (จดรูปก่อนใช้) · mix 2 = ทาสีใหม่ x ความสว่างเดิม
const style_set WINDOW[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "ส้มอบอุ่น",              { 1, 1.f, .72f, .38f, 2, 0, 0 } },
	{ "ขาวนวล",                { 1, 1.f, .94f, .82f, 2, 0, 0 } },
	{ "ฟ้าออฟฟิศ",              { 1, .70f, .86f, 1.f, 2, 0, 0 } },
	{ "สว่างขึ้น",              { 1, 0, 0, 0, 0, 0, -.30f } },
	{ "ไซเบอร์ ชมพู/ฟ้า",        { 1, .85f, .45f, 1.f, 2, 0, 0 } },
	{ "สีที่เลือกเอง (วงล้อสี)", { 1, .5f, .5f, .5f, 2, 0, 0 }, 0, true },
};
// 4.21.10 เสาไฟ / เสาเหล็ก (จดรูปก่อน) · mix 2 = ทาสีใหม่ x ความสว่างเดิม (รอยสนิม ร่อง ยังอยู่)
const style_set POLE[] = {
	{ "ต้นฉบับเกม",            { 1, 0, 0, 0, 0, 0, 0 } },
	{ "ดำด้าน",                { .20f, 0, 0, 0, 0, 0, .50f } },
	{ "ขาวสะอาด",              { .15f, 0, 0, 0, 0, 0, -.30f } },
	{ "เทาเงิน",               { .10f, 0, 0, 0, 0, .05f, -.08f } },
	{ "ทอง",                   { 1, 1.f, .78f, .36f, 2, 0, -.05f } },
	{ "เขียวเข้มคลาสสิก",        { 1, .16f, .30f, .20f, 2, 0, 0 } },
	{ "สีที่เลือกเอง (วงล้อสี)", { 1, .5f, .5f, .5f, 2, 0, 0 }, 0, true },
};
struct kind_styles { const style_set *s; int n; };
template <int N> constexpr kind_styles ks(const style_set (&a)[N]) { return { a, N }; }
// ตามลำดับ KINDS: -, Road, Sidewalk, Leaves, Grass, Tree bark, Wall, Other, Line, Arrow, Clouds, Stars, Moon, Car, Lightning, Water, Lights, Sun flare, Smoke, Car lights, Blood, Sign, Road gloss, Windows, Pole
const kind_styles KSTY[] = { ks(PLAIN), ks(ROAD), ks(WALK), ks(LEAF), ks(LEAF), ks(PLAIN), ks(WALLS), ks(PLAIN), ks(LINE), ks(LINE), ks(CLOUD), ks(STAR), ks(MOON), ks(CAR), ks(BOLT), ks(WATER), ks(LAMP), ks(SUNFX), ks(SMOKE), ks(CLIGHT), ks(BLOOD), ks(PLAIN), ks(PLAIN), ks(WINDOW), ks(POLE) };
static_assert(sizeof(KSTY) / sizeof(KSTY[0]) == KIND_N, "KSTY ต้องเท่ากับ KINDS");
inline bool is_custom(int k, int style) { return style > 0 && style < KSTY[k].n && KSTY[k].s[style].cust; }
// ลำดับของแบบ "สีที่เลือกเอง" ของหมวดนี้ (0 = ไม่มี)
inline int cust_idx(int k) { for (int i = 1; i < KSTY[k].n; ++i) if (KSTY[k].s[i].cust) return i; return 0; }

// ชุดประเทศ: ถนน + ทางเดิน + ใบไม้ + หญ้า + 4.20.46 สีเส้นเลน/ลูกศร ในทีเดียว · ต้นฉบับ = ทุกอย่างกลับเป็นของเกม
// 4.20.67 + น้ำ ไฟถนน (ของที่ยังไม่ได้จดรูป เลือกไว้ก่อนไม่เป็นไร จดเมื่อไหร่เปลี่ยนเลย)
const struct { const char *n; int road, walk, leaf, grass, line, arrow, water, lamp; } PACKS[] = {
	{ "ต้นฉบับเกม", 0, 0, 0, 0, 0, 0, 0, 0 }, { "ญี่ปุ่น", 7, 6, 1, 1, 5, 3, 1, 2 }, { "ยุโรป", 6, 5, 2, 2, 1, 2, 3, 1 }, { "อเมริกา", 8, 7, 1, 1, 1, 5, 1, 1 }, { "ไทย", 9, 8, 1, 1, 1, 2, 2, 2 },
	{ "อังกฤษ", 10, 9, 2, 2, 1, 6, 3, 1 }, { "เกาหลี", 11, 10, 1, 1, 2, 1, 1, 2 }, { "รัสเซีย", 12, 11, 3, 3, 5, 1, 3, 1 } };
// 4.20.67 ชุดบรรยากาศ: เปลี่ยนหลายหมวดในทีเดียว · {หมวด, แบบ} · all0 = ทุกหมวดกลับเป็นของเกม
struct mood_set { const char *n; bool all0; int kv[12][2]; };
const mood_set MOODS[] = {
	{ "ต้นฉบับเกม", true, {} },
	{ "หน้าหนาว", false, { {1, 13}, {2, 12}, {3, 9}, {4, 9}, {10, 6}, {11, 3}, {12, 3}, {15, 5}, {16, 3}, {17, 3}, {23, 2} } },
	{ "ใบไม้ร่วง", false, { {1, 5}, {2, 13}, {3, 3}, {4, 10}, {10, 5}, {12, 2}, {15, 3}, {16, 4}, {17, 2}, {23, 1} } },
	{ "ซากุระ", false, { {1, 1}, {2, 1}, {3, 5}, {4, 1}, {10, 2}, {11, 1}, {15, 1}, {16, 2}, {17, 1} } },
	{ "ไซเบอร์นีออน", false, { {1, 3}, {2, 4}, {3, 2}, {4, 2}, {10, 3}, {11, 2}, {12, 3}, {15, 3}, {16, 5}, {17, 5}, {23, 5} } },
	{ "เขตร้อน", false, { {1, 1}, {2, 2}, {3, 1}, {4, 1}, {10, 1}, {11, 1}, {15, 2}, {16, 2}, {17, 1} } },
	{ "คืนออโรร่า", false, { {10, 7}, {11, 5}, {12, 3}, {15, 3}, {16, 3}, {23, 3} } },
};
constexpr int MOOD_N = int(sizeof(MOODS) / sizeof(MOODS[0]));
constexpr int PACK_N = int(sizeof(PACKS) / sizeof(PACKS[0]));

float g_lampAmt = 1.f;  // 4.21.27 [ZAN] LampLight 0-1 แสงไฟถนนตามสีหลอด
int g_lampFound = -1;   // ZanLight.fx ใน ReShade: -1 ยังไม่หา 0 ไม่เจอ 1 เจอ
bool g_world = false;
int g_style[KIND_N] = {};
float g_amount[KIND_N] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };
static_assert(KIND_N == 25, "g_amount / g_color ต้องครบทุกหมวด");
float g_wet = 0; // 4.20.68 ถนนเปียกเงาทั้งเมือง 0-1 (ถนน k1 + รูปความเงา k22)
float g_hd = 0; // 4.20.67 ภาพคมแบบ HD (ถนน ทางเดิน กำแพง เปลือกไม้) 0-1
float g_roadDark = 0;
float g_walkDark = 0; // 4.20.60 ความเข้มทางเดิน (เหมือน g_roadDark)
// 4.20.97 เจ้าของ: ถนนเหลือแบบเดียว (ดำสนิท) + หลอดสีถนน · เส้นถนน/ลูกศรล็อกขาวจั๊ว + หลอดสีเส้น
constexpr int ROAD_CLEAN = 14, ROAD_LAST = 20, LINE_WHITE = 9; // 14-20 = ผิวถนนของ Zan (4.21.04)
float g_roadHue = 0, g_lineHue = 0; // 0 = ดำ (ถนน) / ขาว (เส้น) · ขึ้นไป = สีรุ้ง
// หลอดสี: 0-.12 จากสีพื้นไปแดง แล้วไล่สีรุ้งจนถึง 1 (ม่วงชมพู)
inline void hue_rgb(float t, float o[3])
{
	const float h = std::max(0.f, (t - .12f) / .88f) * .9f * 6.f;
	const int i = int(h) % 6; const float f = h - std::floor(h);
	const float c[6][3] = { { 1, f, 0 }, { 1 - f, 1, 0 }, { 0, 1, f }, { 0, 1 - f, 1 }, { f, 0, 1 }, { 1, 0, 1 - f } };
	for (int j = 0; j < 3; ++j) o[j] = c[i][j];
}
inline float hue_amt(float t) { return std::min(1.f, t / .12f); } // 0 = สีพื้นล้วน 1 = สีเต็ม
inline void road_rgb(float o[3]) { const float *b = zpave::base_of(g_style[1] > 0 && g_style[1] < KSTY[1].n ? KSTY[1].s[g_style[1]].surf : 8); float c[3]; hue_rgb(g_roadHue, c); const float a = hue_amt(g_roadHue), h = std::max(.32f, b[1] * 1.2f); for (int j = 0; j < 3; ++j) o[j] = b[j] + (c[j] * h - b[j]) * a; }
inline void line_rgb(float o[3]) { float c[3]; hue_rgb(g_lineHue, c); const float a = hue_amt(g_lineHue); for (int j = 0; j < 3; ++j) o[j] = 1 + (c[j] - 1) * a; }
inline void lock_styles()
{
	if (g_style[1] != 0 && (g_style[1] < ROAD_CLEAN || g_style[1] > ROAD_LAST)) g_style[1] = ROAD_CLEAN;
	g_style[8] = g_style[9] = LINE_WHITE;
	for (int k = 1; k < KIND_N; ++k) if (car_kind(k)) g_style[k] = 0; // 4.21.04 หมวดที่เอาออก = ของเกม
}
std::vector<uint16_t> g_lut[KIND_N]; // สี 565 เดิม -> สีใหม่ (ว่าง = ไม่แต่งชนิดนี้)
float g_color[KIND_N][3] = { {}, {}, {}, { .30f, .62f, .16f }, { .36f, .60f, .20f }, { .45f, .32f, .20f }, { .80f, .75f, .70f }, { .80f, .80f, .80f }, { .10f, .75f, 1.f }, { 1.f, .28f, .78f },
	{ 1.f, .72f, .82f }, {}, { .95f, .85f, .60f }, { .80f, .10f, .10f }, { .60f, .80f, 1.f }, { .20f, .70f, .90f }, { 1.f, .62f, .25f }, { 1.f, .80f, .50f }, { 1.f, .45f, .80f }, { .60f, .80f, 1.f }, { .45f, .02f, .02f }, { .20f, .50f, .90f }, { .80f, .80f, .80f }, { 1.f, .78f, .45f }, { .14f, .14f, .15f } }; // สีที่หมุนวงล้อเลือก (ทุกหมวดที่มี "สีที่เลือกเอง")
uint64_t g_colorDirty = 0; // เวลาที่หมุนวงล้อสีล่าสุด (0 = ไม่ได้หมุน)
uint64_t g_changeAt = 0;   // 4.20.45 เวลาที่กดเปลี่ยนล่าสุด (โชว์หลอดโหลด)

inline float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

// แบบของชนิดนี้ตอนนี้ (ใบไม้/หญ้า "สีที่เลือกเอง" = ใช้สีจากวงล้อ)
look look_of(int k)
{
	look l = KSTY[k].s[g_style[k]].l;
	if (k == 22) { l = look{ 1, 0, 0, 0, g_style[1] > 0 ? 1.f : 0.f, 0, g_wet > 0 || g_style[1] <= 0 ? 0.f : std::max(0.f, g_roadDark) / .6f * .75f }; l.gloss = g_wet; return l; } // 4.21.07 mix = มีผิวถนนใหม่ dark = ด้านลง (road_maps)
	if (k == 1) l.wet = g_wet; // 4.20.68 ถนนเปียก ใช้ได้กับทุกแบบ (รวมต้นฉบับเกม)
	if (k == 1 && g_style[k] >= ROAD_CLEAN) { float c[3]; road_rgb(c); l.tr = c[0]; l.tg = c[1]; l.tb = c[2]; return l; } // 4.20.97 สีพื้นของลายดำสนิท (ใช้ตอนทำลาย)
	if ((k == 8 || k == 9) && g_style[k] == LINE_WHITE) { float c[3]; line_rgb(c); l.tr = c[0]; l.tg = c[1]; l.tb = c[2]; l.sat = 1; l.dark = -.25f + .20f * hue_amt(g_lineHue); return l; } // 4.20.97 ขาวจั๊ว / สีจากหลอด · 4.21.01 สว่างน้อยลง (-.55 → -.25) รอยสึก/ขอบเดิมของเส้นยังเห็น ไม่แบนเหมือนสติกเกอร์
	if (!is_custom(k, g_style[k])) return l;
	if (k != 3 && k != 4) { // 4.20.67 ทุกหมวด: สีจากวงล้อ (สีดำสนิทกันหารศูนย์)
		const float *c = g_color[k];
		if (.299f * c[0] + .587f * c[1] + .114f * c[2] < .02f) { l.tr = l.tg = l.tb = .02f; } else { l.tr = c[0]; l.tg = c[1]; l.tb = c[2]; }
	} else {
		const float *c = g_color[k];
		const float lc = .299f * c[0] + .587f * c[1] + .114f * c[2];
		if (lc < .02f) { l.tr = l.tg = l.tb = .02f; } else { l.tr = c[0]; l.tg = c[1]; l.tb = c[2]; }
		l.dark = std::max(-.5f, std::min((.40f - lc) * 1.2f, .7f)); // เลือกสีเข้ม = ใบเข้ม · สีอ่อน = ใบสว่าง
	}
	return l;
}

void look_apply(const look &l, float amt, float extraDark, float &r, float &g, float &b)
{
	const float L = .299f * r + .587f * g + .114f * b;
	const float s = 1 + (l.sat - 1) * amt;
	r = L + (r - L) * s; g = L + (g - L) * s; b = L + (b - L) * s;
	if (l.mix >= 2) { // ทาสีใหม่: สีที่เลือก x ความสว่างเดิม (เส้นขาว = สีเต็ม · คราบมืด = สีเข้ม)
		const float k = l.mix >= 3 ? std::min(1.6f, L / .28f) : std::min(1.f, L * 1.25f); // 3 = ภาพตัวอย่างถนน: สีพื้นของประเทศ x ลายเดิม
		r += (l.tr * k - r) * amt; g += (l.tg * k - g) * amt; b += (l.tb * k - b) * amt;
	} else if (l.mix > 0) {
		const float tl = std::max(.0001f, .299f * l.tr + .587f * l.tg + .114f * l.tb), k = L / tl, m = l.mix * amt;
		r += (l.tr * k - r) * m; g += (l.tg * k - g) * m; b += (l.tb * k - b) * m;
	}
	if (l.cool != 0) { const float c = l.cool * amt * L; b += c; r -= c * .5f; }
	const float d = l.dark * amt + extraDark;
	if (d > 0) { r *= 1 - d; g *= 1 - d; b *= 1 - d; }
	else if (d < 0) { r += (1 - r) * -d; g += (1 - g) * -d; b += (1 - b) * -d; }
	r = clamp01(r); g = clamp01(g); b = clamp01(b);
	zfx::wet(l.wet, r, g, b); zfx::gloss(l.gloss, r, g, b);
}

inline bool wet_on(int k) { return ((k == 1 || k == 22) && g_wet > 0) || (k == 22 && g_style[1] > 0) || (k == 1 && g_roadDark != 0) || (k == 2 && g_walkDark != 0); } // 4.21.32 หลอดความเข้มใช้กับ "ต้นฉบับเกม" ได้ด้วย · // 4.21.07 ผิวถนนใหม่ = ปรับความเงาให้เท่ากันด้วย

// 4.20.76 สี -> 565 · สีเทา (แดง เขียว น้ำเงิน ใกล้กัน) ปัดช่องเขียวให้ตรงกับแดง/น้ำเงิน ไม่งั้นถนนเทาที่ทำให้เข้มออกม่วง/เขียว
inline uint16_t pack565(float r, float g, float b)
{
	uint32_t R = uint32_t(r * 31 + .5f), G = uint32_t(g * 63 + .5f), B = uint32_t(b * 31 + .5f);
	if (std::max({ r, g, b }) - std::min({ r, g, b }) < .03f) { const uint32_t v = uint32_t((r + g + b) / 3 * 31 + .5f); R = B = v; G = std::min(63u, uint32_t(v * 63.f / 31.f + .5f)); }
	return uint16_t((R << 11) | (G << 5) | B);
}
void lut_build() // เรียกตอนถือ g_mtx
{
	for (int k = 1; k < KIND_N; ++k) {
		g_lut[k].clear();
		if (!g_world || g_style[k] < 0 || g_style[k] >= KSTY[k].n || (g_style[k] == 0 && !wet_on(k))) continue;
		const look l = look_of(k);
		const float extra = k == 1 ? g_roadDark : k == 2 ? g_walkDark : 0;
		g_lut[k].resize(65536);
		for (uint32_t c = 0; c < 65536; ++c) {
			float r = ((c >> 11) & 31) / 31.f, g = ((c >> 5) & 63) / 63.f, b = (c & 31) / 31.f;
			look_apply(l, g_amount[k], extra, r, g, b);
			g_lut[k][c] = pack565(r, g, b);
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

// ===== ข้อมูลรูปทั้งก้อน (ทุกชั้นย่อ ทุกแผ่น) และการแต่ง =====

uint32_t tex_levels(const resource_desc &d)
{
	uint32_t levels = d.texture.levels;
	if (levels == 0) { levels = 1; for (uint32_t m = std::max(d.texture.width, d.texture.height); m > 1; m >>= 1) ++levels; }
	return levels;
}
uint32_t tex_layers(const resource_desc &d) { return std::max<uint32_t>(1, d.texture.depth_or_layers); }
size_t sub_size(const resource_desc &d, uint32_t row_pitch, uint32_t mip) { return format_slice_pitch(d.texture.format, row_pitch, std::max(1u, d.texture.height >> mip)); }

struct src_set { // ชี้ไปที่ข้อมูลรูปเดิม (ของเกมตอนโหลด หรือสำเนาที่เก็บไว้)
	const resource_desc *d = nullptr;
	uint32_t levels = 1, layers = 1;
	std::vector<const uint8_t *> p;
	std::vector<uint32_t> rp;
};

struct style_req { int k = 0; look l{}; float amt = 1, extra = 0; int surf = 0; float hd = 0; std::vector<uint16_t> lut; float t = 0; bool force = false; bool even = false; float line[3] = { 1, 1, 1 }, road[3] = { .06f, .06f, .065f }; }; // 4.21.07 even = ภาพตัวอย่างถนน ดำเท่ากันทุกรูป // 4.21.00 t = จังหวะออโรร่า

// 4.20.67 ภาพคมแบบ HD: เพิ่มรายละเอียดลายเดิม (unsharp mask 3x3 วนขอบ ลายต่อกันไม่มีรอย) · ไม่ใช่รูปใหม่ ไม่ได้ใช้ไฟล์ม็อดคนอื่น
inline bool hd_kind(int k) { return k == 1 || k == 2 || k == 3 || k == 4 || k == 5 || k == 6; } // 4.20.68 + ใบไม้ หญ้า
void hd_sharpen(uint32_t W, uint32_t H, std::vector<float> &px, float a)
{
	if (W < 8 || H < 8 || a <= 0) return;
	const std::vector<float> src(px);
	const float s = a * 1.4f;
	for (uint32_t y = 0; y < H; ++y) {
		const uint32_t ym = (y + H - 1) % H, yp = (y + 1) % H;
		for (uint32_t x = 0; x < W; ++x) {
			const uint32_t xm = (x + W - 1) % W, xp = (x + 1) % W;
			const size_t i = (size_t(y) * W + x) * 4;
			for (int c = 0; c < 3; ++c) {
				auto at = [&](uint32_t yy, uint32_t xx) { return src[(size_t(yy) * W + xx) * 4 + c]; };
				const float blur = (at(ym, xm) + at(ym, xp) + at(yp, xm) + at(yp, xp) + 2 * (at(ym, x) + at(yp, x) + at(y, xm) + at(y, xp)) + 4 * src[i + c]) / 16.f;
				const float v = src[i + c] + (src[i + c] - blur) * s;
				px[i + c] = v < 0 ? 0 : v > 1 ? 1 : v;
			}
		}
	}
}

// 4.20.41 ทาทั้งรูปเป็นสีชมพู (ชี้รูปในหน้าหารูป → เห็นในเกมว่ารูปนั้นคือส่วนไหน)
void fill_pink(uint8_t *data, uint32_t row_pitch, uint32_t w, uint32_t h, tkind t)
{
	if (t == tkind::bc1 || t == tkind::bc23) {
		const uint32_t bx = (w + 3) / 4, by = (h + 3) / 4, bs = t == tkind::bc1 ? 8 : 16, off = t == tkind::bc1 ? 0 : 8;
		for (uint32_t y = 0; y < by; ++y)
			for (uint32_t x = 0; x < bx; ++x) {
				uint8_t *cb = data + size_t(y) * row_pitch + size_t(x) * bs + off;
				cb[0] = 0x1F; cb[1] = 0xF8; cb[2] = 0x1F; cb[3] = 0xF8; cb[4] = cb[5] = cb[6] = cb[7] = 0; // สี 565 ชมพู ทั้งบล็อก
			}
	} else {
		for (uint32_t y = 0; y < h; ++y) {
			uint8_t *p = data + size_t(y) * row_pitch;
			for (uint32_t x = 0; x < w; ++x, p += 4) { p[0] = 255; p[1] = 0; p[2] = 255; }
		}
	}
}

// 4.21.01 ถนนดำสนิทแบบสมจริง: ย้อมรูปเดิมของเกม ไม่วาดแผ่นใหม่ทับ → รอยแตก รอยปะ รอยล้อ เม็ดหิน ยังอยู่ครบ แค่สีเข้มขึ้น
// ความสว่างแต่ละจุดเทียบกับค่าเฉลี่ยของรูป (ทุกรูปถนนออกมาโทนเดียวกันทั้งเมือง) · คราบเข้ม/ด่างลดลงนิดให้ดูสะอาด
// จุดที่สว่างกว่าพื้นมาก (สีตีเส้นที่อยู่ในรูปถนนเอง) คงเป็นสีขาวไว้
void keep_tint(uint32_t W, uint32_t H, std::vector<float> &px, const float base[3], float amt, const float *line = nullptr)
{
	double sum = 0;
	const size_t n = size_t(W) * H;
	for (size_t i = 0; i < n; ++i) sum += .299f * px[i * 4] + .587f * px[i * 4 + 1] + .114f * px[i * 4 + 2];
	const float mL = std::max(.02f, float(sum / std::max<size_t>(1, n)));
	// 4.21.18 สมจริงขึ้น: แยกความสว่างเป็น "ด่างกว้าง" (เฉลี่ย 5x5) กับ "เม็ดละเอียด" · ด่าง/คราบกว้างลดลง (ถนนสะอาดดำเท่ากัน) แต่เม็ดหินเล็ก ๆ ของรูปเดิมชัดขึ้น ไม่แบนเหมือนทาสี
	std::vector<float> Lm(n), tmp(n);
	for (size_t i = 0; i < n; ++i) Lm[i] = .299f * px[i * 4] + .587f * px[i * 4 + 1] + .114f * px[i * 4 + 2];
	for (uint32_t y = 0; y < H; ++y) for (uint32_t x = 0; x < W; ++x) { float a = 0; for (int d = -2; d <= 2; ++d) a += Lm[size_t(y) * W + (x + W + d) % W]; tmp[size_t(y) * W + x] = a / 5; }
	std::vector<float> B(n);
	for (uint32_t y = 0; y < H; ++y) for (uint32_t x = 0; x < W; ++x) { float a = 0; for (int d = -2; d <= 2; ++d) a += tmp[size_t((y + H + d) % H) * W + x]; B[size_t(y) * W + x] = a / 5; }
	std::vector<float> pm; // 4.21.26 เจ้าของอยากได้ถนนเรียบสะอาด: เศษ/จุดขาวหาย ด่างแทบไม่เหลือ เส้นเป็นสีเดียวกับหลอดสีเส้น
	if (line) { pm.resize(n); for (size_t i = 0; i < n; ++i) pm[i] = std::min(1.f, std::max(0.f, (Lm[i] / mL - 1.7f) / .8f)); zpave::tidy(W, H, pm); }
	for (size_t i = 0; i < n; ++i) {
		float *p = &px[i * 4];
		const float L = Lm[i];
		float rel = L / mL;
		const float paint = line ? pm[i] : std::min(1.f, std::max(0.f, (rel - 2.f) / 1.2f)); // สีตีเส้นในรูปถนน
		if (line) rel = std::min(1.35f, std::max(.7f, 1 + (B[i] / mL - 1) * .12f + (L - B[i]) / mL * .30f));
		else rel = std::min(2.5f, std::max(.15f, 1 + (B[i] / mL - 1) * .55f + (L - B[i]) / mL * 1.15f));
		for (int c = 0; c < 3; ++c) {
			const float road = base[c] * rel, white = line ? line[c] * zpave::PAINT : std::min(1.f, L * 1.15f);
			const float o = road + (white - road) * paint;
			p[c] += (o - p[c]) * amt;
		}
	}
}

// 4.21.07 ภาพตัวอย่างถนน (ระหว่างรอผิวจริง): เดิมสี x ความสว่างของรูปนั้น → ถนนแต่ละช่วงดำไม่เท่ากัน
// ตอนนี้เทียบกับค่าเฉลี่ยของรูปนั้นเอง ทุกรูปออกมาดำเท่ากัน · สีตีเส้นในรูปคงไว้ · รูปความนูน/รูปข้อมูลไม่แตะ
void even_road(const src_set &s, const style_req &q, tkind t, std::vector<std::vector<uint8_t>> &out)
{
	const resource_desc &d = *s.d;
	const zroad::fmt zf = t == tkind::bc1 ? zroad::fmt::bc1 : t == tkind::bc23 ? zroad::fmt::bc23 : t == tkind::rgba ? zroad::fmt::rgba : zroad::fmt::bgra;
	uint32_t mm = 0; while (mm + 1 < s.levels && std::max(d.texture.width >> mm, d.texture.height >> mm) > 64) ++mm;
	std::vector<uint16_t> lut(65536); std::vector<float> px;
	for (uint32_t a = 0; a < s.layers; ++a) {
		const size_t base = size_t(a) * s.levels;
		if (s.p[base + mm] == nullptr) continue;
		const uint32_t mw = std::max(1u, d.texture.width >> mm), mh = std::max(1u, d.texture.height >> mm);
		zroad::decode(s.p[base + mm], s.rp[base + mm], mw, mh, zf, px);
		const zpave::stat st = zpave::look_at(mw, mh, px);
		if (st.normal || st.data) continue;
		const float m = std::max(.02f, st.m), t0 = std::max(.40f, m * 1.7f);
		auto tone = [&](float &r, float &g, float &b) {
			const float L = .299f * r + .587f * g + .114f * b, k = std::max(.6f, std::min(1.4f, 1 + (L / m - 1) * .15f)), w = zroad::sstep(t0, t0 + .14f, L);
			float c[3] = { r, g, b }; const float bc[3] = { q.l.tr, q.l.tg, q.l.tb };
			for (int i = 0; i < 3; ++i) { float v = bc[i] * k; v += (std::min(1.f, c[i] * 1.05f) - v) * w; v = c[i] + (v - c[i]) * q.amt; if (q.extra > 0) v *= 1 - q.extra; else v += (1 - v) * -q.extra; c[i] = clamp01(v); }
			zfx::wet(q.l.wet, c[0], c[1], c[2]);
			r = c[0]; g = c[1]; b = c[2];
		};
		const bool bc = t == tkind::bc1 || t == tkind::bc23, bg = t == tkind::bgra;
		if (bc) for (uint32_t c = 0; c < 65536; ++c) { float r = ((c >> 11) & 31) / 31.f, g = ((c >> 5) & 63) / 63.f, b = (c & 31) / 31.f; tone(r, g, b); lut[c] = pack565(r, g, b); }
		for (uint32_t l = 0; l < s.levels; ++l) {
			std::vector<uint8_t> &o = out[base + l];
			if (o.empty()) continue;
			const uint32_t w = std::max(1u, d.texture.width >> l), h = std::max(1u, d.texture.height >> l);
			if (bc) { restyle(o.data(), s.rp[base + l], w, h, t, lut.data(), q.l, 1, 0); continue; }
			for (uint32_t y = 0; y < h; ++y) {
				uint8_t *p = o.data() + size_t(y) * s.rp[base + l];
				for (uint32_t x = 0; x < w; ++x, p += 4) {
					float r = p[bg ? 2 : 0] / 255.f, g = p[1] / 255.f, b = p[bg ? 0 : 2] / 255.f; tone(r, g, b);
					p[bg ? 2 : 0] = uint8_t(r * 255 + .5f); p[1] = uint8_t(g * 255 + .5f); p[bg ? 0 : 2] = uint8_t(b * 255 + .5f);
				}
			}
		}
	}
}

// ===== 4.21.16 ใบไม้หลายเฉด: แต่ละรูป (ต้นไม้แต่ละชนิด) ได้สีต่างกันจากชุดเดียวกัน ไม่เหมือนกันทุกต้นแบบสีเดียว =====
const look &leaf_tone(int surf, int i)
{
	static const look P[2][5] = {
		{ { 1.00f, .96f, .58f, .74f, .78f, 0, -.06f }, { 1.00f, .98f, .72f, .82f, .74f, 0, -.12f }, { 1.05f, .92f, .46f, .64f, .80f, 0, -.02f },
		  { .90f, .97f, .86f, .90f, .66f, 0, -.14f }, { 1.00f, .90f, .52f, .70f, .76f, 0, 0 } },
		{ { 1.10f, .88f, .42f, .12f, .78f, 0, 0 }, { 1.10f, .78f, .16f, .10f, .78f, 0, .04f }, { 1.05f, .86f, .70f, .20f, .72f, 0, -.04f },
		  { 1.10f, .66f, .20f, .10f, .78f, 0, .08f }, { 1.05f, .90f, .56f, .14f, .76f, 0, 0 } } };
	return P[surf == 702][i % 5];
}
inline int leaf_idx(uint64_t hash) { return int((hash ^ (hash >> 29)) % 5); }
// 4.21.17 สมจริงขึ้น: ในต้นเดียวกันสีไม่เท่ากันทั้งต้น (เหมือนใบไม้จริงที่เปลี่ยนสีไม่พร้อมกัน) = ไล่ระหว่างสองเฉดด้วยลายนุ่ม ๆ
// ใบในเงา (มืดมาก) คงสีเดิมไว้บ้าง ไม่ทาสีทับจนแบน
void leaf_paint(uint32_t W, uint32_t H, std::vector<float> &px, int surf, float amt, uint64_t hash)
{
	const int ia = leaf_idx(hash);
	const look &A = leaf_tone(surf, ia), &B = leaf_tone(surf, ia + 1 + int((hash >> 40) % 4)); // อีกเฉดที่ไม่ซ้ำ
	const uint32_t seed = uint32_t(hash ^ (hash >> 32));
	auto h = [seed](int x, int y) { uint32_t v = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + seed; v = (v ^ (v >> 13)) * 1274126177u; return float((v ^ (v >> 16)) & 0xFFFF) / 65535.f; };
	auto noise = [&h](float x, float y) { const int ix = int(std::floor(x)), iy = int(std::floor(y)); float fx = x - ix, fy = y - iy; fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
		const float a = h(ix, iy) + (h(ix + 1, iy) - h(ix, iy)) * fx, b = h(ix, iy + 1) + (h(ix + 1, iy + 1) - h(ix, iy + 1)) * fx; return a + (b - a) * fy; };
	for (uint32_t y = 0; y < H; ++y) for (uint32_t x = 0; x < W; ++x) {
		float *p = &px[(size_t(y) * W + x) * 4];
		const float u = float(x) / W, v = float(y) / H;
		const float n = zroad::sstep(.30f, .70f, noise(u * 5, v * 5) * .7f + noise(u * 13 + 7, v * 13 + 3) * .3f);
		float r1 = p[0], g1 = p[1], b1 = p[2], r2 = p[0], g2 = p[1], b2 = p[2];
		look_apply(A, amt, 0, r1, g1, b1); look_apply(B, amt, 0, r2, g2, b2);
		const float L = zroad::lum(p), w = .55f + .45f * zroad::sstep(.03f, .14f, L);
		p[0] += (r1 + (r2 - r1) * n - p[0]) * w; p[1] += (g1 + (g2 - g1) * n - p[1]) * w; p[2] += (b1 + (b2 - b1) * n - p[2]) * w;
	}
}

// ===== 4.21.07 ผนังตึก / บ้าน: ทาสีผนังใหม่ ลายเดิม (ร่องอิฐ รอยต่อ เงา) ยังอยู่ · หน้าต่าง ประตู ป้ายที่สีต่างจากผนังไม่โดน =====
// surf 611 สีเดียวทั้งเมือง · 612 พาสเทลหลายสี · 613 เมดิเตอร์เรเนียน · 614 นีออน (สีต่างกันตามรูป เหมือนแต่ละตึกทาคนละสี)
void wall_tint(uint32_t W, uint32_t H, std::vector<float> &px, const zpave::stat &st, int surf, const look &l, float amt, uint64_t hash)
{
	static const float P[3][6][3] = {
		{ { .80f, .62f, .64f }, { .60f, .72f, .80f }, { .82f, .76f, .58f }, { .62f, .76f, .64f }, { .74f, .66f, .80f }, { .84f, .70f, .58f } },
		{ { .84f, .81f, .75f }, { .78f, .58f, .40f }, { .84f, .72f, .48f }, { .70f, .42f, .30f }, { .86f, .84f, .80f }, { .62f, .70f, .74f } },
		{ { .15f, .16f, .22f }, { .24f, .16f, .34f }, { .12f, .22f, .32f }, { .32f, .14f, .28f }, { .13f, .14f, .17f }, { .16f, .26f, .30f } } };
	const float one[3] = { l.tr, l.tg, l.tb };
	const float *b = surf >= 612 && surf <= 614 ? P[surf - 612][(hash ^ (hash >> 23)) % 6] : one;
	const float m = std::max(.05f, st.m), mc[3] = { st.r / m, st.g / m, st.b / m };
	for (size_t i = 0, n = size_t(W) * H * 4; i < n; i += 4) {
		float *p = &px[i]; const float L = zroad::lum(p), rel = L / m;
		const float dc = std::max({ std::fabs(p[0] - mc[0] * L), std::fabs(p[1] - mc[1] * L), std::fabs(p[2] - mc[2] * L) });
		const float w = (1 - zroad::sstep(.09f, .20f, dc)) * zroad::sstep(.12f, .38f, rel) * amt;
		const float k = std::min(1.7f, 1 + (rel - 1) * .9f);
		for (int c = 0; c < 3; ++c) p[c] += (std::min(1.f, std::max(0.f, b[c] * k)) - p[c]) * w;
	}
}
// รูปความเงา/ความนูนของถนน: เปียก = สะท้อนแสงเต็มที่ + ผิวเรียบ · แห้ง = เงาเท่ากันทั้งเส้น และยิ่งเพิ่มความเข้มยิ่งด้าน (ถนนดำดูดำจริง ไม่ขึ้นเทาตอนโดนแสง)
void road_maps(std::vector<float> &px, const zpave::stat &st, const look &l, float amt)
{
	if (st.normal) { zpave::flatten(px, std::max(l.mix > 0 ? .85f : 0.f, .90f * l.gloss) * amt); return; }
	const float mc[3] = { st.r, st.g, st.b }, keep = l.mix > 0 ? .35f : 1.f;
	for (size_t i = 0; i < px.size(); i += 4) {
		for (int c = 0; c < 3; ++c) px[i + c] = (mc[c] + (px[i + c] - mc[c]) * keep) * (1 - l.dark);
		zfx::gloss(l.gloss, px[i], px[i + 1], px[i + 2]);
	}
}
// 4.21.26 รูปโปร่งใสเป็นช่อง ๆ สีออกเขียว = น่าจะเป็นใบไม้ (ต้องมีป้ายต้นไม้ของเกมตอนวาดด้วยถึงจะเปลี่ยน)
bool leaf_like(const src_set &s, tkind t)
{
	const resource_desc &d = *s.d;
	if ((t != tkind::bc1 && t != tkind::bc23) || s.layers != 1) return false;
	uint32_t m = 0; while (m + 1 < s.levels && std::max(d.texture.width >> m, d.texture.height >> m) > 64) ++m;
	const uint32_t w = std::max(1u, d.texture.width >> m), h = std::max(1u, d.texture.height >> m);
	if (s.p[m] == nullptr || w < 8 || h < 8) return false;
	std::vector<float> px, al; zroad::decode(s.p[m], s.rp[m], w, h, t == tkind::bc1 ? zroad::fmt::bc1 : zroad::fmt::bc23, px);
	if (t == tkind::bc23) zclean::alpha_get(s.p[m], s.rp[m], w, h, d.texture.format <= format::bc2_unorm_srgb, al);
	double r = 0, g = 0, b = 0, sa = 0; const size_t n = size_t(w) * h;
	for (size_t i = 0; i < n; ++i) { const float a = t == tkind::bc1 ? px[i * 4 + 3] : al[i * 4]; r += px[i * 4] * a; g += px[i * 4 + 1] * a; b += px[i * 4 + 2] * a; sa += a; }
	return sa > n * .05 && sa < n * .85 && g > b * 1.15 && g > r * .95;
}
// รูปนี้หน้าตาเป็นผนังไหม (ยังต้องผ่านการดูตอนวาดอีกชั้น): ทึบ สีสม่ำเสมอทั้งรูป ไม่เขียวไม่น้ำเงิน ขอบต่อกันได้
bool wall_guess(const src_set &s, tkind t)
{
	const resource_desc &d = *s.d;
	if ((t != tkind::bc1 && t != tkind::bc23) || s.layers != 1 || d.texture.width < 128 || d.texture.height < 128) return false; // 4.21.26 กว้างขึ้น: ผนังรูปเล็ก/รูปแบบ BC3 ทึบ (ป้ายของเกมตอนวาดยืนยันอีกชั้น)
	uint32_t m = 0; while (m + 1 < s.levels && std::max(d.texture.width >> m, d.texture.height >> m) > 64) ++m;
	const uint32_t w = std::max(1u, d.texture.width >> m), h = std::max(1u, d.texture.height >> m);
	if (s.p[m] == nullptr || w < 16 || h < 16) return false;
	std::vector<float> px; zroad::decode(s.p[m], s.rp[m], w, h, t == tkind::bc1 ? zroad::fmt::bc1 : zroad::fmt::bc23, px);
	if (t == tkind::bc23) { std::vector<float> al; zclean::alpha_get(s.p[m], s.rp[m], w, h, d.texture.format <= format::bc2_unorm_srgb, al); if (zclean::alpha_mean(al) < .97f) return false; }
	const zpave::stat st = zpave::look_at(w, h, px);
	const float L = st.m, ch = (std::max({ st.r, st.g, st.b }) - std::min({ st.r, st.g, st.b })) / L;
	if (st.normal || st.data || L < .20f || L > .90f || ch > .52f || st.b > st.r + .03f || st.g > st.r + .02f || st.rs > .09f * L || st.full > .30f * L) return false;
	auto at = [&](uint32_t x, uint32_t y) { return zroad::lum(&px[(size_t(y) * w + x) * 4]); };
	float a = 0, b = 0, c = 0, e = 0;
	for (uint32_t y = 0; y < h; ++y) { a += std::fabs(at(0, y) - at(w - 1, y)); b += std::fabs(at(0, y) - at(1, y)); }
	for (uint32_t x = 0; x < w; ++x) { c += std::fabs(at(x, 0) - at(x, h - 1)); e += std::fabs(at(x, 0) - at(x, 1)); }
	return a / h < b / h * 2.5f + .05f && c / w < e / w * 2.5f + .05f;
}

// 4.21.26 ถนนสะอาด: ลบเศษ/ฝาท่อ/คราบที่เกมวางทับ (โปร่งใสทั้งแผ่น) · เส้น/ลูกศรสีเดียวขอบคม
// g_clean เขียนครั้งเดียวตอนเริ่ม (ก่อนมีเธรดทำลาย) อ่านได้โดยไม่ต้องล็อก
inline int clean_road(uint64_t hash) { return clean_of(hash) == zclean::ROAD ? 1 : 0; }
void clean_subs(const src_set &s, const style_req &q, tkind t, uint64_t hash, std::vector<std::vector<uint8_t>> &out)
{
	const resource_desc &d = *s.d; const uint32_t W = d.texture.width, H = d.texture.height;
	const zroad::fmt zf = t == tkind::bc1 ? zroad::fmt::bc1 : t == tkind::bc23 ? zroad::fmt::bc23 : t == tkind::rgba ? zroad::fmt::rgba : zroad::fmt::bgra;
	const bool bc2 = d.texture.format >= format::bc2_typeless && d.texture.format <= format::bc2_unorm_srgb, bc3 = t == tkind::bc23, raw = t == tkind::rgba || t == tkind::bgra;
	float rb[3]; for (int c = 0; c < 3; ++c) rb[c] = 0;
	{ const float b[3] = { q.l.tr, q.l.tg, q.l.tb }; for (int c = 0; c < 3; ++c) rb[c] = q.extra > 0 ? b[c] * (1 - q.extra) : b[c] + (1 - b[c]) * -q.extra; }
	std::vector<float> px, al, cur, nxt, ac, an;
	for (uint32_t a = 0; a < s.layers; ++a) {
		const size_t base = size_t(a) * s.levels;
		if (s.p[base] == nullptr) continue;
		if (bc3 && q.surf != zclean::SURF_LINE) { // ทางลัด (ทำตอนเกมโหลดรูป ต้องเร็ว): โปร่งใสทั้งแผ่น สีพื้นถนน
			if (q.surf == zclean::SURF_SPECK) {
				uint32_t m = 0; while (m + 1 < s.levels && std::max(W >> m, H >> m) > 128) ++m;
				if (s.p[base + m] == nullptr) continue;
				zclean::alpha_get(s.p[base + m], s.rp[base + m], std::max(1u, W >> m), std::max(1u, H >> m), bc2, al);
				if (zclean::alpha_mean(al) > .6f) continue;
			}
			const uint16_t c = pack565(clamp01(rb[0]), clamp01(rb[1]), clamp01(rb[2])); uint8_t blk[16] = {}; blk[8] = blk[10] = uint8_t(c); blk[9] = blk[11] = uint8_t(c >> 8);
			for (uint32_t m = 0; m < s.levels; ++m) { std::vector<uint8_t> &o = out[base + m]; const size_t bw = (std::max(1u, W >> m) + 3) / 4, rp = s.rp[base + m]; for (size_t r = 0; r + bw * 16 <= o.size(); r += rp) for (size_t x = 0; x < bw; ++x) memcpy(o.data() + r + x * 16, blk, 16); }
			continue;
		}
		zroad::decode(s.p[base], s.rp[base], W, H, zf, px);
		bool hasA = bc3 || raw;
		if (bc3) zclean::alpha_get(s.p[base], s.rp[base], W, H, bc2, al);
		else if (raw) { al.assign(size_t(W) * H * 4, 1.f); for (uint32_t y = 0; y < H; ++y) for (uint32_t x = 0; x < W; ++x) al[(size_t(y) * W + x) * 4] = s.p[base][size_t(y) * s.rp[base] + size_t(x) * 4 + 3] / 255.f; }
		if (q.surf == zclean::SURF_LINE) {
			if (!q.force && (!hasA || zclean::alpha_mean(al) > .93f)) { for (size_t i = 0; i < px.size(); i += 4) look_apply(q.l, q.amt, q.extra, px[i], px[i + 1], px[i + 2]); hasA = false; } // หาเจอเองแบบทึบ: ไม่แน่ใจ แต่งสีอย่างเดียว
			else hasA = zclean::lines(W, H, px, hasA ? &al : nullptr, q.line, q.road, q.amt, uint32_t(hash) ^ (a * 977)) && hasA;
		} else {
			if (q.surf == zclean::SURF_SPECK && (!hasA || zclean::alpha_mean(al) > .6f)) continue; // กระเบื้องทึบ ไม่ใช่จุดกระจาย
			if (hasA) std::fill(al.begin(), al.end(), 0.f);
			for (size_t i = 0; i < px.size(); i += 4) for (int c = 0; c < 3; ++c) px[i + c] = rb[c]; // แผ่นที่เกมไม่อ่านความโปร่งใส = เป็นพื้นถนนเรียบ
			if (!hasA) zpave::lay(8, W, H, px, rb, 1, uint32_t(hash), q.line);
		}
		uint32_t mw = W, mh = H;
		for (uint32_t m = 0; m < s.levels; ++m) {
			const std::vector<float> &lv = m == 0 ? px : cur, &av = m == 0 ? al : ac;
			if (std::vector<uint8_t> &o = out[base + m]; !o.empty()) {
				zroad::encode_mip(lv, mw, mh, o.data(), s.rp[base + m], zf);
				if (hasA && bc3) zclean::alpha_put(av, mw, mh, o.data(), s.rp[base + m], bc2);
				else if (hasA) for (uint32_t y = 0; y < mh; ++y) for (uint32_t x = 0; x < mw; ++x) o[size_t(y) * s.rp[base + m] + size_t(x) * 4 + 3] = uint8_t(clamp01(av[(size_t(y) * mw + x) * 4]) * 255 + .5f);
			}
			if (m + 1 < s.levels) { zroad::half(lv, mw, mh, nxt); cur.swap(nxt); if (hasA) { zroad::half(av, mw, mh, an); ac.swap(an); } mw = std::max(1u, mw / 2); mh = std::max(1u, mh / 2); }
		}
	}
}

// ทำข้อมูลรูปใหม่ทุกชั้น: k = 0 → สำเนารูปเดิม · k < 0 → ชมพูทั้งรูป · อื่น ๆ → รูปที่แต่งแล้ว
void style_subs(const src_set &s, const style_req &q, uint64_t hash, std::vector<std::vector<uint8_t>> &out)
{
	const resource_desc &d = *s.d;
	const size_t n = size_t(s.levels) * s.layers;
	out.assign(n, {});
	for (size_t i = 0; i < n; ++i)
		if (s.p[i] != nullptr) out[i].assign(s.p[i], s.p[i] + sub_size(d, s.rp[i], uint32_t(i % s.levels)));
	const tkind t = tex_kind(d.texture.format);
	if (q.k == 0 || t == tkind::none) return;
	if (q.k < 0) {
		for (size_t i = 0; i < n; ++i) {
			if (out[i].empty()) continue;
			const uint32_t m = uint32_t(i % s.levels);
			fill_pink(out[i].data(), s.rp[i], std::max(1u, d.texture.width >> m), std::max(1u, d.texture.height >> m), t);
		}
		return;
	}
	const int surf = q.surf;
	const zroad::surf *zs = surf > 0 && surf <= zroad::SURF_N ? &zroad::SURFS[surf - 1] : surf > 100 && surf - 100 <= zroad::WALK_N ? &zroad::WALKS[surf - 101] : nullptr;
	zroad::surf clean;
	const bool pave = zpave::is_walk(surf) || zpave::is_road(surf); // 4.21.04 ปูผิวใหม่ทั้งรูป (เรียบเนียน/ลายอิฐ)
	const bool keep = surf == 501; // 4.21.03 + ทางเดินสะอาด · 4.21.01 ดำสนิท = ย้อมรูปเดิม (keep_tint) ไม่ใช้ลายของ Zan · สีจากหลอดสีถนน (q.l.tr/tg/tb)
	if (keep) zs = nullptr;
	(void)clean;
	const uint32_t W = d.texture.width, H = d.texture.height;
	if (pave) zs = nullptr;
	if (surf == zclean::SURF_JUNK || surf == zclean::SURF_SPECK || surf == zclean::SURF_LINE) { clean_subs(s, q, t, hash, out); return; } // 4.21.26
	if (keep || pave || zs != nullptr || surf > 200 || q.hd > 0) { // พื้นผิวของ Zan / 4.20.63 เมฆ ดาว / 4.20.67 ภาพคม HD: ทำจากชั้นเต็ม แล้วบีบลงทุกชั้น
		const zroad::fmt zf = t == tkind::bc1 ? zroad::fmt::bc1 : t == tkind::bc23 ? zroad::fmt::bc23 : t == tkind::rgba ? zroad::fmt::rgba : zroad::fmt::bgra;
		std::vector<float> px;
		for (uint32_t a = 0; a < s.layers; ++a) {
			const size_t base = size_t(a) * s.levels;
			if (s.p[base] == nullptr) continue;
			zroad::decode(s.p[base], s.rp[base], W, H, zf, px);
			bool flat = false; // รูปความนูน: ไม่ลงสี/ไม่เพิ่มความคม
			if (pave || keep) {
				const zpave::stat st = zpave::look_at(W, H, px);
				float rb[3] = { q.l.tr, q.l.tg, q.l.tb };
				if (q.k == 1) for (float &c : rb) c = q.extra > 0 ? c * (1 - q.extra) : c + (1 - c) * -q.extra; // 4.21.26 ความเข้มลงที่พื้นอย่างเดียว เส้นยังขาว
				if (st.normal) { flat = true; if (pave) zpave::flatten(px, .85f * q.amt); else continue; }
				else if ((st.data && clean_road(hash) == 0) || (q.k == 2 && !q.force && !zpave::walk_ok(st))) continue; // ไม่ใช่พื้นทางเดินจริง (หน้าผา ผนัง เสื้อผ้า) = ของเกมเหมือนเดิม
				else if (keep || (q.k == 1 && !q.force && !zpave::road_ok(st))) keep_tint(W, H, px, rb, q.amt, q.k == 1 ? q.line : nullptr); // ไม่แน่ใจว่าเป็นถนน = ย้อมสีอย่างเดียว ไม่ปูทับ
				else zpave::lay(surf, W, H, px, q.k == 1 ? rb : zpave::base_of(surf), q.amt, uint32_t(hash) ^ (a * 977), q.k == 1 ? q.line : nullptr);
			}
			else if (surf == 601) { road_maps(px, zpave::look_at(W, H, px), q.l, q.amt); flat = true; }
			else if (surf >= 611 && surf <= 614) { const zpave::stat st = zpave::look_at(W, H, px); if (st.normal || (st.data && !q.force)) continue; wall_tint(W, H, px, st, surf, q.l, q.amt, hash); }
			else if (zs != nullptr) zroad::make_surface(*zs, W, H, px, q.amt, uint32_t(hash) ^ (a * 977));
			else if (surf > 200 && surf < 300) zsky::clouds(W, H, px, surf - 200, q.amt, uint32_t(hash) ^ (a * 977));
			else if (surf == 304) zsky::aurora(W, H, px, q.amt, uint32_t(hash) ^ (a * 977), q.t);
			else if (surf == 401) zfx::snow(W, H, px, q.amt, uint32_t(hash) ^ (a * 977));
			else if (surf == 402) zfx::leaves(W, H, px, q.amt, uint32_t(hash) ^ (a * 977));
			else if (surf > 300 && surf < 400) { zsky::stars(W, H, px, surf == 305 ? 1 : surf - 300, q.amt, uint32_t(hash) ^ (a * 977)); if (surf == 305) zsky::aurora(W, H, px, q.amt, uint32_t(hash) ^ (a * 977), q.t); }
			else { // แบบสี + HD: ทำสีทีละจุด (ค่าเดียวกับ LUT) แล้วค่อยเพิ่มความคม
				if (surf == 701 || surf == 702) leaf_paint(W, H, px, surf, q.amt, hash);
				else for (size_t i = 0; i < px.size(); i += 4) look_apply(q.l, q.amt, q.extra, px[i], px[i + 1], px[i + 2]);
			}
			if (!flat) { // 4.21.04
			if (surf != 0 && q.extra != 0 && !(q.k == 1 && (pave || keep))) for (size_t i = 0; i < px.size(); i += 4) for (int c = 0; c < 3; ++c) px[i + c] = q.extra > 0 ? px[i + c] * (1 - q.extra) : px[i + c] + (1 - px[i + c]) * -q.extra;
			if (surf != 0 && surf != 401 && (q.l.wet > 0 || q.l.gloss > 0)) for (size_t i = 0; i < px.size(); i += 4) { zfx::wet(q.l.wet, px[i], px[i + 1], px[i + 2]); zfx::gloss(q.l.gloss, px[i], px[i + 1], px[i + 2]); }
			if (q.hd > 0) hd_sharpen(W, H, px, q.hd);
			}
			std::vector<float> cur, nxt;
			uint32_t mw = W, mh = H;
			for (uint32_t m = 0; m < s.levels; ++m) {
				const std::vector<float> &lv = m == 0 ? px : cur;
				if (!out[base + m].empty()) zroad::encode_mip(lv, mw, mh, out[base + m].data(), s.rp[base + m], zf);
				if (m + 1 < s.levels) { zroad::half(lv, mw, mh, nxt); cur.swap(nxt); mw = std::max(1u, mw / 2); mh = std::max(1u, mh / 2); }
			}
		}
		return;
	}
	if (q.even) { even_road(s, q, t, out); return; }
	if (q.lut.size() != 65536) return;
	for (size_t i = 0; i < n; ++i) {
		if (out[i].empty()) continue;
		const uint32_t m = uint32_t(i % s.levels);
		restyle(out[i].data(), s.rp[i], std::max(1u, W >> m), std::max(1u, H >> m), t, q.lut.data(), q.l, q.amt, q.extra);
	}
}

// 4.21.00 ออโรร่าไหลช้า ๆ: แบ่งรอบเป็น AUR_N จังหวะ สลับทุก AUR_MS (ภาพแต่ละจังหวะเก็บใน g_cache ครบรอบแล้วไม่ต้องทำใหม่)
constexpr uint32_t AUR_N = 240, AUR_MS = 400; // 4.21.25 รอบละ 96 วินาที ขยับทีละไม่ถึงพิกเซล (เดิม 14 วินาที 32 จังหวะ = แถบวิ่ง กระตุก)
uint32_t g_auroraPh = 0;
inline bool aurora_style(int k, int st) { return k == 11 && st > 0 && st < KSTY[k].n && (KSTY[k].s[st].surf == 304 || KSTY[k].s[st].surf == 305); }
uint64_t g_flash = 0; // 4.20.41 รหัสรูปที่ชี้อยู่ในหน้าหารูป → โชว์เป็นสีชมพูในเกม (0 = ไม่มี)
constexpr uint64_t FLASH_SIG = 0xF1A5F1A5F1A50001ull;

// แบบที่ต้องการของรูปนี้ตอนนี้ (เรียกตอนถือ g_mtx) · คืน 0 = รูปเดิมของเกม · อื่น ๆ = ลายเซ็นของแบบ (เทียบว่าต้องทำใหม่ไหม)
// live = ตอนเล่น (สลับรูป) · ตอนเกมโหลดรูปห้ามใช้สีชมพู ไม่งั้นติดถาวร
uint64_t want_sig(uint64_t hash, style_req *q, bool live = false)
{
	if (q) q->k = 0;
	if (live && g_flash != 0 && hash == g_flash) { if (q) q->k = -1; return FLASH_SIG; }
	if (!g_world) return 0;
	const int k = kind_of(hash);
	if (k <= 0 || k >= KIND_N || g_style[k] < 0 || g_style[k] >= KSTY[k].n) return 0;
	const bool styled = (g_style[k] > 0 || wet_on(k)) && !g_lut[k].empty();
	const float hd = hd_kind(k) && (k != 6 || g_style[6] > 0) ? g_hd : 0; // 4.21.07 ผนังเดิมของเกม = ไม่แตะ
	if (!styled && hd <= 0) return 0;
	const float extra = !styled ? 0 : k == 1 ? g_roadDark : k == 2 ? g_walkDark : 0;
	auto mi = g_marks.count(hash) ? g_markInfo.find(hash) : g_markInfo.end(); // 4.21.04 จดเอง (ไม่ใช่จดอัตโนมัติ) หรืออยู่ในรายชื่อถนน = ปูได้เลย ไม่ต้องตรวจหน้าตารูป
	const bool force = g_marks.count(hash) ? (mi == g_markInfo.end() || mi->second.rfind("auto", 0) != 0) : ((k == 1 || k == 8 || k == 9) && (g_builtin.count(hash) != 0 || clean_of(hash) != 0));
	const int cl = styled && ((k == 1 && g_style[1] > 0) || k == 8) ? clean_of(hash) : 0; // 4.21.26
	if (q) {
		q->k = k; q->l = styled ? look_of(k) : KSTY[k].s[0].l; q->amt = g_amount[k]; q->extra = extra; q->surf = styled ? KSTY[k].s[g_style[k]].surf : 0; q->hd = hd;
		q->force = force;
		if (k == 22) q->surf = 601; // 4.21.07 road_maps
		if (q->surf == 0 && styled) q->lut = g_lut[k];
		if (k == 1 || k == 8 || k == 9) { line_rgb(q->line); road_rgb(q->road); for (float &c : q->road) c = g_roadDark > 0 ? c * (1 - g_roadDark) : c + (1 - c) * -g_roadDark; }
		if (k == 1 && cl == zclean::JUNK) { q->surf = zclean::SURF_JUNK; q->hd = 0; }
		else if (k == 1 && cl == zclean::SPECK) { q->surf = zclean::SURF_SPECK; q->hd = 0; }
		else if ((k == 8 || k == 9) && styled && g_style[k] == LINE_WHITE) { q->surf = zclean::SURF_LINE; q->hd = 0; }
	}
	uint64_t col = 0; // สีจากวงล้อ (5 บิตต่อช่อง) อยู่ในลายเซ็นด้วย → หมุนสีแล้วทำใหม่
	if (is_custom(k, g_style[k]))
		col = uint64_t(lroundf(g_color[k][0] * 31)) << 10 | uint64_t(lroundf(g_color[k][1] * 31)) << 5 | uint64_t(lroundf(g_color[k][2] * 31));
	else if (k == 22) col = uint64_t(lroundf(g_wet * 100)) | uint64_t(g_wet > 0 || g_style[1] <= 0 ? 0 : lroundf(std::max(0.f, g_roadDark) * 100)) << 7 | uint64_t(g_style[1] > 0 ? 1 : 0) << 14;
	else if (k == 1) col = uint64_t(lroundf(g_wet * 100)) | (k == 1 ? uint64_t(lroundf(g_roadHue * 100)) << 7 : 0); // 4.20.68 ถนนเปียก (ถนน/ความเงาไม่มีสีวงล้อ ใช้ช่องนี้แทน) · 4.20.97 + สีถนน
	else if (k == 8 || k == 9) col = uint64_t(lroundf(g_lineHue * 250)) | uint64_t(lroundf(g_roadHue * 60)) << 8; // 4.20.97 สีเส้น
	else if (styled && aurora_style(k, g_style[k])) { col = g_auroraPh + 1; if (q) q->t = float(g_auroraPh) / AUR_N; } // 4.21.00 จังหวะออโรร่า
	const uint64_t lh = k == 1 && styled && cl != zclean::JUNK ? uint64_t(lroundf(g_lineHue * 250)) : 0; // 4.21.26 เส้นในรูปถนนตามหลอดสีเส้น
	return 1 | col << 1 | lh << 40 | uint64_t(force) << 62 | uint64_t(k) << 56 | uint64_t(styled ? g_style[k] : 0) << 48 | uint64_t(lroundf(g_amount[k] * 100)) << 32 | uint64_t(lroundf(hd * 100)) << 24 | uint64_t(lroundf((k == 8 || k == 9 ? g_roadDark : extra) * 100) + 100) << 16;
}

// 4.20.47 ภาพตัวอย่างของลาย Zan: เปลี่ยนสีพื้นเป็นสีของประเทศทันที (ทำเร็ว) ระหว่างเธรดเบื้องหลังทำลายจริง · เรียกตอนถือ g_mtx
std::map<int64_t, std::vector<uint16_t>> g_pvLut;
bool preview_req(const style_req &q, style_req &pv)
{
	const zroad::surf *zs = q.surf > 0 && q.surf <= zroad::SURF_N ? &zroad::SURFS[q.surf - 1] : q.surf > 100 && q.surf - 100 <= zroad::WALK_N ? &zroad::WALKS[q.surf - 101] : nullptr;
	zroad::surf clean;
	if (zpave::is_road(q.surf)) { clean = zroad::SURFS[7]; clean.base[0] = q.l.tr; clean.base[1] = q.l.tg; clean.base[2] = q.l.tb; zs = &clean; } // 4.20.97
	if (q.surf == 701 || q.surf == 702) { // 4.21.16 ภาพตัวอย่างใบไม้หลายเฉด = สีกลางของชุด (LUT เดียวกับแบบสีเดียว) แล้วสลับเป็นของจริง
		pv = q; pv.surf = 0; pv.l = q.l;
		const int64_t key = (int64_t(q.surf) * 1000000 + lroundf(q.amt * 100) * 1000 + lroundf(q.extra * 100) + 500) * 128;
		std::vector<uint16_t> &lut = g_pvLut[key];
		if (lut.empty()) { lut.resize(65536); for (uint32_t c = 0; c < 65536; ++c) { float r = ((c >> 11) & 31) / 31.f, g = ((c >> 5) & 63) / 63.f, b = (c & 31) / 31.f; look_apply(q.l, q.amt, q.extra, r, g, b); lut[c] = pack565(r, g, b); } }
		pv.lut = lut; return true;
	}
	if (q.surf == zclean::SURF_LINE && !g_lut[q.k].empty()) { pv = q; pv.surf = 0; pv.lut = g_lut[q.k]; return true; }
	if (zs == nullptr) return false;
	pv = q; pv.surf = 0;
	pv.l = { .35f, zs->base[0], zs->base[1], zs->base[2], 3, 0, 0 };
	pv.l.wet = q.l.wet;
	if (zpave::is_road(q.surf)) { pv.even = true; pv.lut.clear(); pv.hd = 0; return true; } // 4.21.07
	const int64_t key = ((int64_t(q.surf) * 1000000 + lroundf(q.amt * 100) * 1000 + lroundf(q.extra * 100) + 500) * 128 + lroundf(q.l.wet * 100)) ^ (zpave::is_road(q.surf) ? (int64_t(lroundf(q.l.tr * 255)) << 44 ^ int64_t(lroundf(q.l.tg * 255)) << 52 ^ int64_t(lroundf(q.l.tb * 255)) << 36) : 0); // 4.20.97 + สีถนน
	std::vector<uint16_t> &lut = g_pvLut[key];
	if (lut.empty()) {
		lut.resize(65536);
		for (uint32_t c = 0; c < 65536; ++c) {
			float r = ((c >> 11) & 31) / 31.f, g = ((c >> 5) & 63) / 63.f, b = (c & 31) / 31.f;
			look_apply(pv.l, q.amt, q.extra, r, g, b);
			lut[c] = pack565(r, g, b);
		}
	}
	pv.lut = lut;
	return true;
}

// ===== รูปที่เก็บต้นฉบับไว้ (รูปที่จดแล้ว + รูปพื้นเทา/เขียวตอนเปิดหารูป) → เปลี่ยนแบบระหว่างเล่นได้ทันที =====
struct orig_tex {
	resource_desc desc;
	uint32_t levels = 1, layers = 1;
	uint64_t hash = 0;
	std::vector<std::vector<uint8_t>> data; // ข้อมูลรูปเดิมของเกม ทุกชั้น
	std::vector<uint32_t> rp;
	size_t bytes = 0;
	uint64_t baked = 0;  // แบบที่อยู่ในรูปของเกมเอง (แต่งตอนโหลด) · 0 = รูปเดิม
	uint64_t shown = 0;  // แบบที่เห็นอยู่ตอนนี้ (baked หรือรูปที่สลับให้)
	int8_t k = -1;       // 4.21.30 ชนิดตอนตรวจล่าสุด (ออโรร่าขยับ = ตรวจเฉพาะรูปดาว ไม่ไล่ทั้งเมือง)
	uint64_t gen = 0;    // ตรวจกับ g_gen ล่าสุดแล้วหรือยัง
	bool gate = false;   // 4.20.53 ทางเดิน/คอนกรีตที่หาเจอเอง: สลับเฉพาะตอนวาดด้วยตัววาดที่เคยวาดยางมะตอย (เมฆไม่โดน)
	bool road = false;   // 4.20.53 ยางมะตอยที่หาเจอเอง: ใช้สอนว่าตัววาดไหนคือตัววาดพื้น (ยังเปลี่ยนทันทีเหมือนเดิม)
	resource rep = { 0 }; // รูปที่สลับให้ (ของตัวเสริมเอง)
	std::vector<std::pair<resource_view, resource_view_desc>> views; // มุมมองรูปที่เกมสร้าง
	std::vector<std::pair<uint64_t, resource_view>> repViews;         // มุมมองของเกม -> มุมมองรูปที่สลับให้
	src_set src() const
	{
		src_set s; s.d = &desc; s.levels = levels; s.layers = layers;
		for (size_t i = 0; i < data.size(); ++i) { s.p.push_back(data[i].empty() ? nullptr : data[i].data()); s.rp.push_back(rp[i]); }
		return s;
	}
};
size_t g_origCap = size_t(640) << 20; // เก็บต้นฉบับ: 4.20.43 ตามแรมเครื่อง (1/8 ของแรม, 640 MB - 1.5 GB) ถนนทั้งเมืองเก็บได้ครบ
std::unordered_map<uint64_t, std::shared_ptr<orig_tex>> g_orig; // รูปของเกม -> ต้นฉบับ
std::unordered_map<uint64_t, uint64_t> g_viewOwner;              // มุมมองของเกม -> รูปของเกม (เฉพาะรูปที่เก็บต้นฉบับ)
size_t g_origBytes = 0;
uint64_t g_gen = 1, g_doneGen = 0; // g_gen เพิ่มทุกครั้งที่แบบ/การจดเปลี่ยน
bool g_scan = false;
int g_live = 0, g_liveRep = 0; // จำนวนรูปที่จดไว้และอยู่ในเกมตอนนี้ / ที่สลับให้อยู่

hshared g_repMtx; // ล็อกแยก: ตอนเกมผูกรูป (บ่อยมาก หลายเธรด) อ่านพร้อมกันได้ ไม่ต้องรอกัน
struct rep_ent { resource_view v = { 0 }; uint64_t hash = 0; bool gate = false; };
// 4.21.30 ไม่หน่วง: เกมผูกรูปเป็นพันครั้งต่อเฟรมจากหลายเธรด ส่วนใหญ่ไม่ใช่รูปที่สลับ → ดูตัวกรองก่อน (ไม่ต้องรอล็อก) โดนจริงค่อยล็อกแล้วค้น
struct rep_map {
	std::unordered_map<uint64_t, rep_ent> m;
	std::atomic<uint16_t> f[16384] = {};
	static uint32_t at(uint64_t v) { return uint32_t((v * 0x9E3779B97F4A7C15ull) >> 50); }
	bool may(uint64_t v) const { return f[at(v)].load(std::memory_order_acquire) != 0; }
	rep_ent &operator[](uint64_t v) { auto r = m.try_emplace(v); if (r.second) f[at(v)].fetch_add(1, std::memory_order_release); return r.first->second; }
	auto find(uint64_t v) { return m.find(v); }
	auto end() { return m.end(); }
	size_t size() const { return m.size(); }
	void erase(std::unordered_map<uint64_t, rep_ent>::iterator i) { f[at(i->first)].fetch_sub(1, std::memory_order_release); m.erase(i); }
	void erase(uint64_t v) { auto i = m.find(v); if (i != m.end()) erase(i); }
};
rep_map g_viewRep;
// สถิติการวาด (จับคู่รูปถนน ตัววาดพื้น จดเอง) ไม่ต้องนับทุกเฟรม: ช่วงแรกนับหมดให้รู้เร็ว หลังจากนั้น 1 ใน 8 เฟรม
std::atomic<bool> g_stat{ true };
std::atomic<uint32_t> g_statEp{ 1 };
uint32_t g_frameNo = 0;
void stat_tick() { ++g_frameNo; const bool on = g_frameNo < 5000 || g_frameNo % 8 == 0; if (g_stat.load(std::memory_order_relaxed) != on) { ++g_statEp; g_stat = on; } }

// ===== 4.20.42 ทำลายถนน Zan เบื้องหลัง + จำไว้ใช้ซ้ำ (เดิมทำตอนเกมโหลด/วาด → กระตุกนาน) =====
// ลายถนน/ทางเดินของ Zan (surf) ใช้เวลานานต่อรูป → ให้เธรดเบื้องหลัง (ความสำคัญต่ำ) ทำ แล้วเก็บผลไว้ใน g_cache
// เกมโหลดรูปเดิมซ้ำ (ขับวนกลับมา) = หยิบจาก g_cache แต่งตอนโหลดได้ทันที ไม่ต้องสลับตอนวาด
// แบบสี (LUT) / สีชมพู / รูปเดิม เร็วอยู่แล้ว ทำทันทีเหมือนเดิม
using sub_bufs = std::vector<std::vector<uint8_t>>;
struct cache_ent { std::shared_ptr<const sub_bufs> d; size_t bytes = 0; };
struct job { uint64_t key = 0, styleGen = 0; std::shared_ptr<orig_tex> o; style_req q; bool save = false; }; // save = ช้า (ลาย Zan / HD) เก็บลงเครื่อง
constexpr uint64_t PV_TAG = 0x5EED5EED00000000ull; // 4.20.47 ลายเซ็น ^ PV_TAG = ภาพตัวอย่าง (สีของประเทศ ทำเร็ว) ระหว่างรอลายจริง
size_t g_cacheCap = size_t(384) << 20; // 4.20.47 ตามแรม (แรม/12, 384 MB - 1 GB) สลับประเทศกลับไปมาได้ทันที
std::mutex g_cacheMtx;
std::condition_variable g_cv;
std::unordered_map<uint64_t, cache_ent> g_cache;
std::deque<uint64_t> g_cacheOrder;
size_t g_cacheBytes = 0;
std::deque<job> g_jobs;
std::unordered_set<uint64_t> g_jobKeys;
bool g_stop = false;
std::vector<std::thread> g_workers; // 4.20.43 หลายเธรด (ความสำคัญต่ำ) ถนนขึ้นเร็วขึ้น
std::atomic<uint64_t> g_styleGen{ 1 }; // เปลี่ยนแบบ = งานเก่าที่ยังไม่ได้ทำ ทิ้งได้
std::atomic<int> g_jobsLeft{ 0 };
std::atomic<int> g_jobsDone{ 0 }; // 4.20.50 งานที่ทำเสร็จรอบนี้ (หลอดโหลด)
std::atomic<int> g_jobsTotal{ 0 }, g_jobsBusy{ 0 }; // 4.20.45 หลอดโหลด: งานทั้งหมดรอบนี้ / ที่กำลังทำ

// 4.21.07 + ขนาดรูป: เกมโหลดรูปเดียวกันสองขนาด (ไกล/ใกล้) รหัสรูปเท่ากัน เดิมใช้ผลร่วมกัน → ขนาดไม่ตรง ใส่ไม่ได้ ถนนเด้งกลับเป็นของเดิม
uint64_t cache_key(uint64_t hash, uint64_t sig, const resource_desc &d)
{
	const uint64_t dim = uint64_t(d.texture.width) << 40 ^ uint64_t(d.texture.height) << 20 ^ uint64_t(tex_levels(d)) << 8 ^ uint64_t(tex_layers(d)) ^ uint64_t(d.texture.format) << 12;
	return hash ^ (sig * 0x9E3779B97F4A7C15ull) ^ (sig >> 29) ^ ((dim + 1) * 0xD6E8FEB86659FD93ull);
}

// ===== 4.21.14 เก็บลายที่ทำเสร็จลงเครื่อง (plugins\Zan_Cache) =====
// เดิมลายอยู่แค่ในแรม เข้าเกมใหม่ทุกครั้งต้องรอทำใหม่หมด → เก็บลงไฟล์ ครั้งต่อไปเกมโหลดรูปเป็นลายใหม่ทันที
// ชื่อไฟล์ขึ้นต้นด้วยรหัสรุ่นของตัวเสริม (ZC_TAG) รุ่นใหม่วิธีทำลายอาจเปลี่ยน → ไฟล์ของรุ่นเก่าลบทิ้ง · เต็ม 2 GB ลบไฟล์เก่าสุด
uint32_t zc_tag()
{
	uint32_t h = 2166136261u;
	for (const char *c = __DATE__ " " __TIME__; *c; ++c) { h ^= uint8_t(*c); h *= 16777619u; }
	return h;
}
const uint32_t ZC_TAG = zc_tag();
constexpr uint64_t ZC_CAP = uint64_t(2048) << 20;
std::once_flag g_zcOnce;
std::wstring g_zcDir;
std::unordered_set<uint64_t> g_zcKeys; // มีไฟล์ในเครื่อง (ใต้ g_cacheMtx)
uint64_t g_zcBytes = 0;
std::atomic<int> g_zcHit{ 0 }, g_zcSaved{ 0 };

std::wstring zc_path(uint64_t key)
{
	wchar_t n[48];
	swprintf_s(n, L"%08X_%016llX.zc", ZC_TAG, (unsigned long long)key);
	return g_zcDir + n;
}

void zc_init()
{
	std::call_once(g_zcOnce, [] {
		if (g_file.empty()) return;
		const std::wstring dir = g_file.substr(0, g_file.size() - 11) + L"Zan_Cache\\";
		CreateDirectoryW(dir.c_str(), nullptr);
		wchar_t pre[16];
		swprintf_s(pre, L"%08X_", ZC_TAG);
		struct fe { std::wstring n; uint64_t sz; uint64_t t; };
		std::vector<fe> mine;
		WIN32_FIND_DATAW fd;
		HANDLE h = FindFirstFileW((dir + L"*.zc").c_str(), &fd);
		if (h != INVALID_HANDLE_VALUE) {
			do {
				const std::wstring n = fd.cFileName;
				const uint64_t sz = uint64_t(fd.nFileSizeHigh) << 32 | fd.nFileSizeLow;
				if (n.size() != 28 || n.compare(0, 9, pre) != 0) { DeleteFileW((dir + n).c_str()); continue; } // ไฟล์ของรุ่นเก่า
				mine.push_back({ n, sz, uint64_t(fd.ftLastWriteTime.dwHighDateTime) << 32 | fd.ftLastWriteTime.dwLowDateTime });
			} while (FindNextFileW(h, &fd));
			FindClose(h);
		}
		uint64_t total = 0;
		for (auto &f : mine) total += f.sz;
		if (total > ZC_CAP) { // เก่าสุดก่อน
			std::sort(mine.begin(), mine.end(), [](const fe &a, const fe &b) { return a.t < b.t; });
			size_t i = 0;
			while (total > ZC_CAP * 3 / 4 && i < mine.size()) { DeleteFileW((dir + mine[i].n).c_str()); total -= mine[i].sz; mine[i].n.clear(); ++i; }
		}
		std::lock_guard<std::mutex> lock(g_cacheMtx);
		g_zcDir = dir;
		g_zcBytes = total;
		for (auto &f : mine) if (!f.n.empty()) g_zcKeys.insert(std::wcstoull(f.n.c_str() + 9, nullptr, 16));
	});
}

// ไฟล์: "ZC1\0" u32 tag, u32 จำนวนชิ้น, ต่อชิ้น u32 ขนาด + ข้อมูล
std::shared_ptr<sub_bufs> zc_read(uint64_t key)
{
	FILE *f = nullptr;
	if (_wfopen_s(&f, zc_path(key).c_str(), L"rb") != 0 || f == nullptr) return nullptr;
	auto out = std::make_shared<sub_bufs>();
	char mg[4]; uint32_t tag = 0, n = 0;
	bool ok = fread(mg, 1, 4, f) == 4 && memcmp(mg, "ZC1", 4) == 0 && fread(&tag, 4, 1, f) == 1 && tag == ZC_TAG && fread(&n, 4, 1, f) == 1 && n > 0 && n <= 4096;
	if (ok) {
		out->resize(n);
		for (uint32_t i = 0; ok && i < n; ++i) {
			uint32_t sz = 0;
			ok = fread(&sz, 4, 1, f) == 1 && sz <= (256u << 20);
			if (ok && sz) { (*out)[i].resize(sz); ok = fread((*out)[i].data(), 1, sz, f) == sz; }
		}
	}
	fclose(f);
	return ok ? out : nullptr;
}

void zc_write(uint64_t key, const sub_bufs &d) // เธรดเบื้องหลังเท่านั้น
{
	if (g_zcDir.empty()) return;
	uint64_t b = 12;
	for (auto &v : d) b += 4 + v.size();
	{
		std::lock_guard<std::mutex> lock(g_cacheMtx);
		if (g_zcKeys.count(key) || g_zcBytes + b > ZC_CAP) return; // เต็ม = ไม่เก็บเพิ่ม (รอบหน้าเข้าเกม zc_init ลบของเก่าให้)
	}
	const std::wstring p = zc_path(key), tmp = p + L".tmp";
	FILE *f = nullptr;
	if (_wfopen_s(&f, tmp.c_str(), L"wb") != 0 || f == nullptr) return;
	const uint32_t n = uint32_t(d.size());
	bool ok = fwrite("ZC1", 1, 4, f) == 4 && fwrite(&ZC_TAG, 4, 1, f) == 1 && fwrite(&n, 4, 1, f) == 1;
	for (auto &v : d) { const uint32_t sz = uint32_t(v.size()); ok = ok && fwrite(&sz, 4, 1, f) == 1 && (sz == 0 || fwrite(v.data(), 1, sz, f) == sz); }
	ok = fclose(f) == 0 && ok;
	if (!ok || !MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(tmp.c_str()); return; }
	std::lock_guard<std::mutex> lock(g_cacheMtx);
	if (g_zcKeys.insert(key).second) g_zcBytes += b;
	++g_zcSaved;
}

void cache_put_locked(uint64_t key, const std::shared_ptr<const sub_bufs> &d)
{
	if (g_cache.count(key)) return;
	size_t b = 0;
	for (auto &v : *d) b += v.size();
	g_cache[key] = { d, b };
	g_cacheOrder.push_back(key);
	g_cacheBytes += b;
	while (g_cacheBytes > g_cacheCap && !g_cacheOrder.empty()) { // ลืมของเก่าสุด
		auto it = g_cache.find(g_cacheOrder.front());
		g_cacheOrder.pop_front();
		if (it == g_cache.end()) continue;
		g_cacheBytes -= std::min(g_cacheBytes, it->second.bytes);
		g_cache.erase(it);
	}
}

// disk = อ่านไฟล์ในเครื่องได้ (ตอนเกมโหลดรูป ไม่ใช่ตอนวาดเฟรม)
std::shared_ptr<const sub_bufs> cache_get(uint64_t key, bool disk = false)
{
	{
		std::lock_guard<std::mutex> lock(g_cacheMtx);
		auto it = g_cache.find(key);
		if (it != g_cache.end()) return it->second.d;
		if (!disk || !g_zcKeys.count(key)) return nullptr;
	}
	std::shared_ptr<const sub_bufs> d = zc_read(key);
	std::lock_guard<std::mutex> lock(g_cacheMtx);
	if (!d) { g_zcKeys.erase(key); return nullptr; }
	++g_zcHit;
	cache_put_locked(key, d);
	return d;
}

void worker_main()
{
	try { zc_init(); } catch (const std::exception &e) { err_note(e.what()); }
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST); // ไม่แย่ง CPU เกม (4.20.46 ต่ำสุด เห็น CPU 100% ตอนเปลี่ยน)
	for (;;) {
		job j;
		{
			std::unique_lock<std::mutex> lock(g_cacheMtx);
			g_cv.wait(lock, [] { return g_stop || !g_jobs.empty(); });
			if (g_stop) return;
			j = std::move(g_jobs.front());
			g_jobs.pop_front();
			++g_jobsBusy;
		}
		std::shared_ptr<sub_bufs> out;
		try { if (j.styleGen == g_styleGen.load()) { // แบบยังเป็นแบบนี้อยู่ไหม (กดสลับประเทศเร็ว ๆ ไม่ต้องทำของเก่า)
			bool onDisk;
			{ std::lock_guard<std::mutex> lock(g_cacheMtx); onDisk = g_zcKeys.count(j.key) != 0; }
			if (onDisk && (out = zc_read(j.key)) != nullptr) ++g_zcHit; // 4.21.14 เคยทำไว้แล้ว อ่านจากเครื่อง ไม่ต้องทำใหม่
			else {
				out = std::make_shared<sub_bufs>();
				style_subs(j.o->src(), j.q, j.o->hash, *out);
				if (j.save && !out->empty()) zc_write(j.key, *out);
			}
		} } catch (const std::exception &e) { out.reset(); err_note(e.what()); Sleep(200); } // 4.21.19 แรมไม่พอ ฯลฯ = ข้ามรูปนี้ เกมไม่ล้ม
		std::lock_guard<std::mutex> lock(g_cacheMtx);
		g_jobKeys.erase(j.key);
		--g_jobsBusy; ++g_jobsDone;
		g_jobsLeft = int(g_jobs.size());
		if (!out) continue;
		try { cache_put_locked(j.key, out); } catch (const std::exception &e) { err_note(e.what()); }
	}
}

void job_add(uint64_t key, const std::shared_ptr<orig_tex> &o, const style_req &q, bool front = false)
{
	std::lock_guard<std::mutex> lock(g_cacheMtx);
	if (g_stop || g_jobKeys.count(key) || g_cache.count(key)) return;
	if (g_workers.empty()) { const unsigned hc = std::thread::hardware_concurrency(); const unsigned n = std::max(2u, std::min(4u, hc / 3)); /* 4.20.47 ความสำคัญต่ำสุด เกมแย่งได้เสมอ → ใช้หลายตัวได้ ถนนขึ้นไว */ for (unsigned i = 0; i < n; ++i) g_workers.emplace_back(worker_main); }
	g_jobKeys.insert(key);
	const bool save = !front && ((q.surf != 0 && q.surf != zclean::SURF_JUNK && q.surf != zclean::SURF_SPECK) || q.hd > 0); // ภาพตัวอย่าง/แบบสีทำเร็วอยู่แล้ว ไม่ต้องเก็บ
	if (front) g_jobs.push_front({ key, g_styleGen.load(), o, q, save }); else g_jobs.push_back({ key, g_styleGen.load(), o, q, save }); // ภาพตัวอย่างทำก่อน
	++g_jobsTotal;
	g_jobsLeft = int(g_jobs.size());
	g_cv.notify_one();
}

void worker_stop() // ตอนปิดเกม (นอก loader lock)
{
	{
		std::lock_guard<std::mutex> lock(g_cacheMtx);
		g_stop = true;
		g_jobs.clear(); g_jobKeys.clear();
	}
	g_cv.notify_all();
	for (auto &w : g_workers) if (w.joinable()) w.join();
	g_workers.clear();
	std::lock_guard<std::mutex> lock(g_cacheMtx);
	g_stop = false; // เกมสร้างการ์ดจอใหม่ได้ (เปลี่ยนโหมดจอ) → เริ่มเธรดใหม่ได้
}

std::atomic<uint32_t> g_pushN{ 0 }, g_swapN{ 0 }; // 4.20.75 ตรวจอาการ
std::atomic<int> g_repN{ 0 }; // 0 = ไม่มีรูปที่สลับ → ตอนเกมผูกรูปออกทันที (แทบไม่กินเครื่อง)

thread_local std::vector<std::vector<uint8_t>> t_keep; // ข้อมูลรูปที่แต่งแล้ว ต้องอยู่จนเกมสร้างรูปเสร็จ (ปล่อยใน init_resource)
thread_local std::shared_ptr<const std::vector<std::vector<uint8_t>>> t_keepRef; // 4.20.43 ข้อมูลจากที่จำไว้ (ใช้ตรง ๆ)
// รหัส/ชนิดรูปจากข้อมูล "ก่อนแต่ง" (คิดใน create_resource) ส่งต่อให้ init_resource
// (เดิมคิดจากรูปที่แต่งไปแล้ว → ถนนที่จดไว้ขึ้นว่ายังไม่จด และถ้ากดจดซ้ำจะได้รหัสที่ไม่มีวันตรง)
struct pre_info { bool ok = false; uint64_t hash = 0; int cat = 0; bool sky = false; uint32_t w = 0, h = 0; format fmt = format::unknown; uint8_t cls = 4; bool painted = false; bool leafy = false; };
thread_local pre_info t_pre;
thread_local std::shared_ptr<orig_tex> t_orig;
int tex_guess(const resource_desc &d, const subresource_data &s);
bool sky_guess(const resource_desc &d, const subresource_data &s);

void rep_drop(device *dev, orig_tex &o) // เรียกตอนถือ g_mtx
{
	if (o.repViews.empty() && o.rep.handle == 0) return;
	{
		std::unique_lock<hshared> lock(g_repMtx);
		for (auto &rv : o.repViews) g_viewRep.erase(rv.first);
		g_repN = int(g_viewRep.size());
	}
	self_scope self;
	for (auto &rv : o.repViews) dev->destroy_resource_view(rv.second);
	o.repViews.clear();
	if (o.rep.handle != 0) dev->destroy_resource(o.rep);
	o.rep = { 0 };
}

void on_push_descriptors(command_list *cmd, shader_stage stages, pipeline_layout layout, uint32_t param, const descriptor_table_update &u);

bool rep_make(device *dev, orig_tex &o, const sub_bufs &out)
{
	if (out.size() != o.rp.size()) return false;
	std::vector<subresource_data> sd(out.size());
	for (size_t i = 0; i < out.size(); ++i) {
		if (out[i].empty()) return false;
		sd[i].data = const_cast<uint8_t *>(out[i].data()); sd[i].row_pitch = o.rp[i];
		sd[i].slice_pitch = uint32_t(out[i].size());
	}
	resource_desc rd = o.desc;
	rd.texture.levels = uint16_t(o.levels);
	rd.usage = resource_usage::shader_resource;
	rd.flags = resource_flags::none;
	rd.heap = memory_heap::gpu_only;
	self_scope self;
	if (!dev->create_resource(rd, sd.data(), resource_usage::shader_resource, &o.rep)) { o.rep = { 0 }; return false; }
	for (auto &v : o.views) {
		resource_view rv = { 0 };
		if (dev->create_resource_view(o.rep, resource_usage::shader_resource, v.second, &rv)) o.repViews.emplace_back(v.first.handle, rv);
	}
	std::unique_lock<hshared> lock(g_repMtx);
	for (auto &rv : o.repViews) g_viewRep[rv.first] = rep_ent{ rv.second, o.hash, o.gate };
	g_repN = int(g_viewRep.size());
	return true;
}

// 4.21.07 เปลี่ยนเป็นรูปใหม่โดยสร้างให้เสร็จก่อนแล้วค่อยทิ้งรูปเก่า · สร้างไม่ได้ = รูปที่เห็นอยู่ยังอยู่ ไม่เด้งกลับเป็นของเดิมของเกม
int g_repFail = 0;
bool rep_swap(device *dev, orig_tex &o, const sub_bufs &out)
{
	const resource oldRep = o.rep; auto oldViews = std::move(o.repViews);
	o.rep = { 0 }; o.repViews.clear();
	if (!rep_make(dev, o, out)) { ++g_repFail; o.rep = oldRep; o.repViews = std::move(oldViews); return false; }
	{
		std::unique_lock<hshared> lock(g_repMtx);
		for (auto &v : oldViews) { auto it = g_viewRep.find(v.first); if (it != g_viewRep.end() && it->second.v.handle == v.second.handle) g_viewRep.erase(it); }
		g_repN = int(g_viewRep.size());
	}
	self_scope self;
	for (auto &v : oldViews) dev->destroy_resource_view(v.second);
	if (oldRep.handle != 0) dev->destroy_resource(oldRep);
	return true;
}

// 4.20.51 ตัววาด (pixel shader) ที่เกมใช้อยู่ ต่อเธรด · ถนนที่หาเจอเอง สลับเฉพาะตอนตัววาดนั้นเคยวาดถนน/ทางเดินหลายรูป
// (ตัววาดพื้นของเมืองวาดถนนหลายสิบรูป · ตัววาดเมฆวาดรูปเมฆไม่กี่รูป → เมฆไม่โดนเปลี่ยน ไม่เห็นเป็นแผ่นเหลี่ยม)
thread_local command_list *t_psCmd = nullptr;
thread_local uint64_t t_ps = 0;
hshared g_psMtx;
std::unordered_map<uint64_t, std::vector<uint64_t>> g_psSeen; // ตัววาด -> รูปถนนที่เคยวาด (ไม่ซ้ำ)
std::unordered_set<uint64_t> g_psOk;                          // ตัววาดที่วาดถนนมาแล้วหลายรูป = ตัววาดพื้น
constexpr size_t PS_NEED = 2; // 4.20.53 เคยวาดยางมะตอยต่างกัน 2 รูป = ตัววาดพื้น
std::unordered_set<uint64_t> g_psStrong; // 4.20.72 ตัววาดที่วาดยางมะตอยต่างกัน ≥ 6 รูป = ตัววาดพื้นแน่ ๆ (ใช้จดอัตโนมัติ ถือ g_psMtx)
std::unordered_map<uint64_t, std::vector<uint64_t>> g_psWide;
std::unordered_map<uint64_t, uint64_t> g_roadView; // มุมมองของเกมที่เป็นยางมะตอย -> รหัสรูป (ถือ g_repMtx)
std::atomic<int> g_roadN{ 0 };

// 4.20.62 จำนวนจอวาด (render target) ที่เกมผูกอยู่ ต่อเธรด · พื้น/ถนนของ GTA วาดลง G-buffer ทีละ 4 จอ
// เมฆ/ท้องฟ้า/ควันวาดทีหลังลงจอเดียว → ถนน/ทางเดินที่หาเอง สลับเฉพาะตอนวาด 2 จอขึ้นไป เมฆเลยไม่เป็นกรอบ
thread_local command_list *t_rtCmd = nullptr;
thread_local uint32_t t_rtN = 0;
std::atomic<bool> g_rtSeen{ false };
std::atomic<uint32_t> g_gatePass{ 0 }, g_gateBlock{ 0 }; // 4.20.72 นับว่าตัวกั้นปล่อยผ่าน/กันไว้กี่ครั้ง
std::atomic<bool> g_gateOff{ false };
// 4.20.72 จดอัตโนมัติ: รูปที่เดาว่าเป็นถนน/ทางเดิน/ความเงา เก็บหลักฐานว่าเกมวาดมันยังไง
//   ground = ตอนวาดพื้น (G-buffer หลายจอ) ด้วยตัววาดที่เคยวาดยางมะตอยหลายรูป · single = ตอนวาดจอเดียว (ท้องฟ้า เมฆ ควัน)
//   พอหลักฐานพอ → จดเป็นถนนเอง / จดว่า "ไม่ใช่" เอง (เก็บใน Zan_Tex.ini เหมือนจดด้วยมือ) → แม่นขึ้นเรื่อย ๆ ทุกครั้งที่เล่น
struct ev_t { uint64_t hash = 0; int kind = 0; std::atomic<uint32_t> ground{ 0 }, other{ 0 }, single{ 0 }; };
std::unordered_map<uint64_t, std::shared_ptr<ev_t>> g_evView; // มุมมองของเกม -> หลักฐาน (ถือ g_repMtx)
std::unordered_map<uint64_t, std::shared_ptr<ev_t>> g_evHash; // รหัสรูป -> หลักฐาน (ถือ g_mtx)
std::atomic<int> g_evN{ 0 };

// ===== 4.20.79 เก็บรูปให้ทีมงาน (Collect=1 · โปรแกรมเปิดให้เฉพาะเครื่องเจ้าของ) =====
// เจ้าของเล่นเกมตามปกติ ตัวเสริมจดทุกรูปที่เกมโหลด: รหัส (tex_qhash) ขนาด ชนิด สิ่งที่เดาได้ รูปย่อ 16x16 และเกมวาดรูปนี้ตอนไหน
// (วาดพื้น/G-buffer · วาดจอเดียว · ตัววาดพื้น) → plugins\Zan_Collect.bin · โปรแกรมทำ zip ไว้บน Desktop ให้ส่งมา → ทำรายชื่อในตัว (zan_roads.hpp)
struct col_rec {
	uint64_t hash = 0; uint32_t w = 0, h = 0, fmt = 0, levels = 0; int8_t cat = 0, sky = 0;
	std::atomic<uint32_t> gbuf{ 0 }, single{ 0 }, ground{ 0 };
	uint8_t thumb[16 * 16 * 4] = {};
	uint16_t bs = 0; std::vector<uint8_t> big; // 4.20.87 รูปย่อใหญ่ (64x64 ถนน/ทางเดิน/ใบไม้/รูปเทาใหญ่/ที่จดแล้ว · 32x32 ท้องฟ้า) ให้ทีมงานแยกชนิดได้แม่น
	std::vector<uint64_t> views;
};
bool g_collect = false;
std::mutex g_colMtx;
std::unordered_map<uint64_t, std::unique_ptr<col_rec>> g_col; // รหัสรูป → ข้อมูล
std::unordered_map<uint64_t, col_rec *> g_colRes;               // รูปของเกม → ข้อมูล
std::shared_mutex g_colViewMtx;
std::unordered_map<uint64_t, col_rec *> g_colView;              // มุมมองของรูป → ข้อมูล (นับตอนเกมวาด)
std::atomic<int> g_colViewN{ 0 };
std::wstring g_colFile;

// รูปย่อ S x S (RGBA8) จากชั้นย่อที่ด้านยาว ≤ max(64, 2S) · ไม่มีชั้นย่อเล็กพอ = ไม่ทำ (แกะรูปใหญ่ตอนโหลด = เกมกระตุก)
bool collect_thumb_n(const resource_desc &d, const subresource_data *init, uint32_t S, uint8_t *out)
{
	const tkind t = tex_kind(d.texture.format);
	if (t == tkind::none) return false;
	const uint32_t levels = tex_levels(d), lim = std::max(64u, S * 2);
	uint32_t m = 0;
	while (m + 1 < levels && std::max(d.texture.width >> m, d.texture.height >> m) > lim) ++m;
	const uint32_t mw = std::max(1u, d.texture.width >> m), mh = std::max(1u, d.texture.height >> m);
	if (std::max(mw, mh) > 256 || init[m].data == nullptr) return false;
	const zroad::fmt zf = t == tkind::bc1 ? zroad::fmt::bc1 : t == tkind::bc23 ? zroad::fmt::bc23 : t == tkind::rgba ? zroad::fmt::rgba : zroad::fmt::bgra;
	std::vector<float> px;
	zroad::decode(static_cast<const uint8_t *>(init[m].data), init[m].row_pitch, mw, mh, zf, px);
	for (uint32_t y = 0; y < S; ++y)
		for (uint32_t x = 0; x < S; ++x) {
			const uint32_t x0 = x * mw / S, x1 = std::max(x0 + 1, (x + 1) * mw / S), y0 = y * mh / S, y1 = std::max(y0 + 1, (y + 1) * mh / S);
			float a[4] = {}; uint32_t n = 0;
			for (uint32_t yy = y0; yy < y1 && yy < mh; ++yy)
				for (uint32_t xx = x0; xx < x1 && xx < mw; ++xx, ++n)
					for (int c = 0; c < 4; ++c) a[c] += px[(size_t(yy) * mw + xx) * 4 + c];
			for (int c = 0; c < 4; ++c) out[(y * S + x) * 4 + c] = uint8_t(std::min(1.f, a[c] / std::max(1u, n)) * 255 + .5f);
		}
	return true;
}
void collect_thumb(const resource_desc &d, const subresource_data *init, col_rec &r)
{
	collect_thumb_n(d, init, 16, r.thumb);
	const uint32_t mx = std::max(d.texture.width, d.texture.height);
	bool marked = false;
	{ std::lock_guard<hmutex> l(g_mtx); marked = g_marks.count(r.hash) != 0 || g_builtin.count(r.hash) != 0; }
	const uint32_t S = (r.cat == 4 || r.cat == 5 || r.cat == 6 || r.cat == 8 || marked || ((r.cat == 0 || r.cat == 1) && mx >= 512)) ? 64 : (r.sky && mx >= 256) ? 32 : 0;
	if (S == 0) return;
	r.big.resize(size_t(S) * S * 4);
	if (collect_thumb_n(d, init, S, r.big.data())) r.bs = uint16_t(S); else r.big.clear();
}

void collect_add(const resource_desc &d, const subresource_data *init, uint64_t hash, int cat)
{
	{
		std::lock_guard<std::mutex> l(g_colMtx);
		if (g_col.count(hash) || g_col.size() >= 40000) return;
	}
	auto r = std::make_unique<col_rec>();
	r->hash = hash; r->w = d.texture.width; r->h = d.texture.height; r->fmt = uint32_t(d.texture.format); r->levels = tex_levels(d);
	r->cat = int8_t(cat); r->sky = int8_t(sky_guess(d, init[0]) ? 1 : 0);
	collect_thumb(d, init, *r);
	std::lock_guard<std::mutex> l(g_colMtx);
	if (!g_col.count(hash)) g_col[hash] = std::move(r);
}

void collect_res(uint64_t res, uint64_t hash)
{
	std::lock_guard<std::mutex> l(g_colMtx);
	auto it = g_col.find(hash);
	if (it != g_col.end()) g_colRes[res] = it->second.get();
}

void collect_view(uint64_t res, uint64_t view)
{
	std::lock_guard<std::mutex> l(g_colMtx);
	auto it = g_colRes.find(res);
	if (it == g_colRes.end()) return;
	it->second->views.push_back(view);
	std::unique_lock<std::shared_mutex> l2(g_colViewMtx);
	g_colView[view] = it->second; g_colViewN = int(g_colView.size());
}

void collect_forget(uint64_t res)
{
	std::lock_guard<std::mutex> l(g_colMtx);
	auto it = g_colRes.find(res);
	if (it == g_colRes.end()) return;
	{
		std::unique_lock<std::shared_mutex> l2(g_colViewMtx);
		for (uint64_t v : it->second->views) g_colView.erase(v);
		g_colViewN = int(g_colView.size());
	}
	it->second->views.clear();
	g_colRes.erase(it);
}

// เรียกตอนถือ g_mtx (อ่านรูปที่จด) · ทุก 60 วิ
void collect_save()
{
	static uint64_t last = 0;
	const uint64_t now = GetTickCount64();
	if (!g_collect || g_colFile.empty() || now - last < 60000) return;
	last = now;
	std::lock_guard<std::mutex> l(g_colMtx);
	if (g_col.empty()) return;
	FILE *f = nullptr;
	const std::wstring tmp = g_colFile + L".tmp";
	if (_wfopen_s(&f, tmp.c_str(), L"wb") != 0 || f == nullptr) return;
	const char magic[8] = { 'Z', 'A', 'N', 'C', 'O', 'L', '2', 0 }; // 4.20.87 ต่อท้ายแต่ละรายการ: u16 ขนาดรูปย่อใหญ่ + ข้อมูล
	fwrite(magic, 1, 8, f);
	const uint32_t n = uint32_t(g_col.size());
	fwrite(&n, 4, 1, f);
	for (auto &e : g_col) {
		const col_rec &r = *e.second;
		auto mk = g_marks.find(r.hash); auto au = g_auto.find(r.hash);
		const int8_t mark = mk != g_marks.end() ? int8_t(mk->second) : int8_t(-1), autoK = au != g_auto.end() ? int8_t(au->second) : int8_t(0);
		const uint32_t cnt[3] = { r.gbuf.load(), r.single.load(), r.ground.load() };
		const uint32_t hdr[4] = { r.w, r.h, r.fmt, r.levels };
		const int8_t k[4] = { r.cat, r.sky, mark, autoK };
		fwrite(&r.hash, 8, 1, f); fwrite(hdr, 4, 4, f); fwrite(k, 1, 4, f); fwrite(cnt, 4, 3, f); fwrite(r.thumb, 1, sizeof(r.thumb), f);
		fwrite(&r.bs, 2, 1, f); if (r.bs) fwrite(r.big.data(), 1, r.big.size(), f);
	}
	fclose(f);
	MoveFileExW(tmp.c_str(), g_colFile.c_str(), MOVEFILE_REPLACE_EXISTING);
}
bool g_autoMark = true; // ini AutoMark
int g_autoRoadN = 0, g_autoNoN = 0; // จดเองไปแล้วในรอบนี้
void sky_bind(command_list *cmd, uint32_t count, const resource_view *rtvs);
void on_bind_rts(command_list *cmd, uint32_t count, const resource_view *rtvs, resource_view)
{
	sky_bind(cmd, count, rtvs);
	uint32_t n = 0;
	for (uint32_t i = 0; i < count; ++i) if (rtvs != nullptr && rtvs[i].handle != 0) ++n;
	t_rtCmd = cmd; t_rtN = n;
	if (!g_rtSeen.load(std::memory_order_relaxed)) g_rtSeen = true;
}

void on_bind_pipeline(command_list *cmd, pipeline_stage st, pipeline p)
{
	if ((static_cast<uint32_t>(st) & static_cast<uint32_t>(pipeline_stage::pixel_shader)) == 0) return;
	t_psCmd = cmd; t_ps = p.handle;
}

// ===== 4.20.89 กรอบจดรูป =====
// ลากกรอบคลุมของในเกม → ตัวเสริมทำรูปที่เกมกำลังวาดให้เป็นสีชมพูทีละครึ่ง (กลุ่มละ 2 เฟรม) แล้วดูภาพจอว่าในกรอบเปลี่ยนไหม → เหลือรูปที่อยู่ในกรอบ
// → ทำรูปนั้นอย่างเดียวเป็นชมพูอีกครั้ง ดูทั้งจอว่ามีตรงไหนบ้าง → วาดเส้นล้อมให้เห็น แล้วถามว่าคืออะไร
// ภาพจออ่านจาก back buffer ตอน present (ก่อน ReShade วาดเอฟเฟกต์และเมนู) · เฉพาะ D3D11 (FiveM)
hshared g_pkMtx;                        // g_resHash g_pkView g_pkFlash
std::unordered_map<uint64_t, uint64_t> g_resHash; // รูปของเกม -> รหัสรูป (ทุกรูปที่ keep)
struct pk_view { uint64_t res; int slot; resource_view_desc desc; };       // slot = ชนิดมุมมอง (ใช้รูปชมพูชนิดเดียวกัน) · -1 = ไม่รองรับ
std::unordered_map<uint64_t, pk_view> g_pkView;   // มุมมองของเกม -> รูป
std::unordered_set<uint64_t> g_pkFlash;           // รูปที่ตอนนี้เป็นชมพู
std::atomic<int> g_pkOn{ 0 };
std::atomic<uint32_t> g_pkBinds{ 0 }; // นับครั้งที่ผูกรูปชมพู (ทดสอบ)                     // 0 ปิด · 1 สลับชมพู · 2 สลับ + จำว่าเกมวาดรูปไหน
hmutex g_pkSeenMtx;
std::unordered_set<uint64_t> g_pkSeen;            // รูปที่เกมวาดช่วงนี้
resource g_pinkRes[2][3] = {};                    // [สี] 2D, cube, 3D · สี 0 ชมพู 1 เขียว (4.20.90 สลับสองสีแล้วเทียบกัน เห็นชัดแม้กลางคืน)
resource_view g_pinkView[2][5] = {};              // ตาม slot: 0 2D · 1 2D array · 2 cube · 3 cube array · 4 3D
std::atomic<int> g_pkColor{ 0 };
// 4.20.96 ภาพเจ้าของ: หาเสร็จแล้วรูปยังค้างเป็นสีเขียว = เกมจำว่าผูกรูปไว้แล้ว ไม่ผูกซ้ำ (ข้ามการผูกที่ไม่เปลี่ยน)
// → จำช่องที่สลับเป็นชมพู/เขียว (รายการคำสั่ง ช่อง รูปเดิม) แล้วผูกรูปเดิมคืนเองตอนเกมวาดครั้งถัดไปในรายการคำสั่งนั้น
// 4.21.30 เกมเจ้าของค้าง: เดิมเก็บทุกรายการคำสั่งรวมในแถวเดียว (ถึง 4096 ช่อง) แล้วไล่ทั้งแถวทุกครั้งที่เกมผูกรูปและทุกครั้งที่วาด → เฟรมช้าจนเกมไม่ตอบสนอง
// ตอนนี้แยกตามรายการคำสั่ง หาช่องตรง ๆ และคืนรูปครั้งเดียวต่อการเปลี่ยนชุด (g_pkGen)
struct pk_rec { shader_stage st; uint64_t layout; uint32_t param, binding, aoff; resource_view orig; };
struct pk_cmd { std::mutex m; std::unordered_map<uint64_t, pk_rec> r; uint32_t gen = 0; };
hshared g_pkCmdMtx; // g_pkCmd
std::unordered_map<command_list *, std::shared_ptr<pk_cmd>> g_pkCmd;
std::atomic<uint32_t> g_pkGen{ 1 }, g_pkEpoch{ 1 };
std::atomic<bool> g_pkRecOn{ false }, g_pkRestore{ false };
uint64_t g_pkRestoreAt = 0;
inline uint64_t pk_key(shader_stage st, uint32_t param, uint32_t b) { return (uint64_t(static_cast<uint32_t>(st)) << 40) ^ (uint64_t(param) << 20) ^ b; }
std::shared_ptr<pk_cmd> pk_cmd_of(command_list *cmd, bool make)
{
	thread_local command_list *last = nullptr; thread_local uint32_t ep = 0; thread_local std::shared_ptr<pk_cmd> c;
	const uint32_t e = g_pkEpoch.load();
	if (c && last == cmd && ep == e) return c;
	{
		std::shared_lock<hshared> l(g_pkCmdMtx);
		auto it = g_pkCmd.find(cmd);
		if (it != g_pkCmd.end()) { c = it->second; last = cmd; ep = e; return c; }
	}
	if (!make) return nullptr;
	std::unique_lock<hshared> l(g_pkCmdMtx);
	auto &p = g_pkCmd[cmd];
	if (!p) { p = std::make_shared<pk_cmd>(); p->gen = g_pkGen.load(); }
	c = p; last = cmd; ep = e;
	return c;
}
void pk_rec_clear()
{
	std::unique_lock<hshared> l(g_pkCmdMtx);
	g_pkCmd.clear(); ++g_pkEpoch;
}
void on_reset_cmd(command_list *cmd) // เกมเริ่มรายการคำสั่งใหม่ = ช่องว่างหมดแล้ว ไม่ต้องคืน
{
	if (!g_pkRecOn.load(std::memory_order_relaxed)) return;
	if (auto c = pk_cmd_of(cmd, false)) { std::lock_guard<std::mutex> l(c->m); c->r.clear(); }
}

int pk_slot(resource_view_type t)
{
	switch (t) {
	case resource_view_type::texture_2d: return 0;
	case resource_view_type::texture_2d_array: return 1;
	case resource_view_type::texture_cube: return 2;
	case resource_view_type::texture_cube_array: return 3;
	case resource_view_type::texture_3d: return 4;
	default: return -1;
	}
}
// เกมสร้างมุมมองแบบไม่ระบุ (desc ว่าง) → ดูจากตัวรูป
int pk_slot(device *dev, resource res, const resource_view_desc &desc)
{
	if (desc.type != resource_view_type::unknown) return pk_slot(desc.type);
	const resource_desc d = dev->get_resource_desc(res);
	if (d.type == resource_type::texture_3d) return 4;
	if (d.type != resource_type::texture_2d || d.texture.samples > 1) return -1;
	const bool cube = (static_cast<uint32_t>(d.flags) & static_cast<uint32_t>(resource_flags::cube_compatible)) != 0;
	if (cube) return d.texture.depth_or_layers > 6 ? 3 : 2;
	return d.texture.depth_or_layers > 1 ? 1 : 0;
}

// ===== 4.21.07 จับคู่รูปจากการวาดจริง =====
// เดิมรูปความเงา/ความนูนของถนนเดาจากลำดับที่เกมโหลด → ผิดบ่อย (ไปโดนผนัง ป้าย) ถนนเปียกเลยไม่เห็นผล
// ตอนนี้ดูว่าเกมผูกรูปไหนพร้อมกับรูปถนนในการวาดครั้งเดียวกัน = รูปของถนนจริง · ผนังตึกก็ดูจากการวาด (พื้นดิน/ภูเขาใช้รูปความนูนหลายรูปพร้อมกัน ผนังใช้รูปเดียว)
struct pr_t { uint64_t hash = 0; std::atomic<uint8_t> cls{ 4 }; std::atomic<uint32_t> on{ 0 }, off{ 0 }, pair{ 0 }, non{ 0 }, one{ 0 }, terr{ 0 }, ref[8]{}; std::atomic<uint64_t> ps{ 0 }; std::atomic<bool> leafy{ false }; }; // cls 1 ถนน 2 ความนูน 3 ใบไม้ 4 อื่น ๆ 5 อาจเป็นผนัง
hshared g_prMtx; // สามรายการข้างล่าง
std::unordered_map<uint64_t, std::unique_ptr<pr_t>> g_prHash;
std::unordered_map<uint64_t, pr_t *> g_prRes, g_prView;
std::atomic<bool> g_prOn{ false };
std::atomic<int> g_prSlot{ 0 };     // ช่องที่เกมผูกรูปสี
std::atomic<bool> g_prSure{ false }; // รู้ช่องรูปสีแน่แล้ว (ดูจากใบไม้ + ถนน)
std::atomic<uint32_t> g_prLeaf[16] = {}, g_prRoad[16] = {};
// 4.21.20 ป้ายที่เกมติดไว้ตอนวาด (stencil: ต้นไม้ พื้นดิน คน รถ ฯลฯ) + ตัววาด · เก็บสถิติก่อน ใช้แยกว่ารูปไหนเป็นของอะไรโดยไม่ต้องเดาจากหน้าตา
thread_local command_list *t_refCmd = nullptr; thread_local uint32_t t_ref = 0;
void on_bind_states(command_list *cmd, uint32_t count, const dynamic_state *st, const uint32_t *v)
{
	for (uint32_t i = 0; i < count; ++i) if (st[i] == dynamic_state::front_stencil_reference_value) { t_refCmd = cmd; t_ref = v[i]; }
}
struct pr_group { command_list *cmd = nullptr; uint32_t ep = 0; int n = 0; pr_t *e[8] = {}; uint8_t slot[8] = {}; };
thread_local pr_group t_pr;

void pr_bind(command_list *cmd, uint32_t slot, uint64_t view) // เรียกตอนถือ g_prMtx
{
	if (slot >= 16) { t_pr.n = 99; return; }
	auto it = g_prView.find(view);
	if (it == g_prView.end()) return;
	pr_t *const p = it->second;
	const uint8_t c = p->cls.load(std::memory_order_relaxed);
	if (c == 3) g_prLeaf[slot].fetch_add(1, std::memory_order_relaxed); else if (c == 1) g_prRoad[slot].fetch_add(1, std::memory_order_relaxed);
	for (int i = 0; i < t_pr.n && i < 8; ++i) if (t_pr.slot[i] == slot) { t_pr.e[i] = p; return; }
	if (t_pr.n >= 8) { t_pr.n = 99; return; }
	t_pr.e[t_pr.n] = p; t_pr.slot[t_pr.n++] = uint8_t(slot);
}
void pr_draw(command_list *cmd)
{
	if (t_pr.cmd != cmd || t_pr.n == 0) return;
	if (t_pr.ep != g_statEp.load(std::memory_order_relaxed)) { t_pr.n = 0; return; }
	const int n = t_pr.n; t_pr.n = 0;
	if (n > 6) return;
	const int D = g_prSlot.load(std::memory_order_relaxed);
	pr_t *d = nullptr; int norms = 0;
	for (int i = 0; i < n; ++i) {
		pr_t &p = *t_pr.e[i];
		if (t_pr.slot[i] == D) { d = &p; p.on.fetch_add(1, std::memory_order_relaxed); } else p.off.fetch_add(1, std::memory_order_relaxed);
		if (p.cls.load(std::memory_order_relaxed) == 2) ++norms;
	}
	if (d == nullptr) return;
	if (t_rtCmd == cmd && t_rtN >= 2) { if (t_refCmd == cmd) d->ref[t_ref & 7].fetch_add(1, std::memory_order_relaxed); if (t_psCmd == cmd) d->ps.store(t_ps, std::memory_order_relaxed); }
	const uint8_t dc = d->cls.load(std::memory_order_relaxed);
	if (dc == 5) (norms <= 1 && n <= 4 ? d->one : d->terr).fetch_add(1, std::memory_order_relaxed);
	const bool road = dc == 1 && norms <= 1 && n <= 5;
	for (int i = 0; i < n; ++i) if (t_pr.e[i] != d) (road ? t_pr.e[i]->pair : t_pr.e[i]->non).fetch_add(1, std::memory_order_relaxed);
}
// ทุก 1 วิ (เรียกตอนถือ g_mtx): สรุปว่ารูปไหนเป็นของถนน / ผนัง
std::wstring g_refFile;
void pr_dump() // เก็บให้ทีมงานดู (เฉพาะ Collect=1): รหัสรูป หน้าตา ช่องสี ป้าย 0-7 ตัววาด
{
	static uint64_t last = 0; const uint64_t now = GetTickCount64();
	if (!g_collect || g_refFile.empty() || now - last < 60000) return;
	last = now;
	std::string out; char b[256];
	{
		std::shared_lock<hshared> l(g_prMtx);
		for (auto &e : g_prHash) {
			const pr_t &p = *e.second; uint32_t s = 0; for (auto &r : p.ref) s += r.load();
			if (s < 4) continue;
			snprintf(b, sizeof(b), "%016llX %d %u %u %u,%u,%u,%u,%u,%u,%u,%u %llX\n", (unsigned long long)p.hash, int(p.cls.load()), p.on.load(), p.off.load(), p.ref[0].load(), p.ref[1].load(), p.ref[2].load(), p.ref[3].load(), p.ref[4].load(), p.ref[5].load(), p.ref[6].load(), p.ref[7].load(), (unsigned long long)p.ps.load());
			out += b;
		}
	}
	if (FILE *f = _wfopen(g_refFile.c_str(), L"wb")) { fwrite(out.data(), 1, out.size(), f); fclose(f); }
}
void pr_tick()
{
	pr_dump();
	g_prOn = g_world && (g_wet > 0 || g_roadDark != 0 || g_style[1] > 0 || g_style[3] > 0 || g_style[6] > 0);
	static uint64_t last = 0; const uint64_t now = GetTickCount64();
	static size_t bk = 0, bn = 0; // 4.21.30 ไล่ทีละส่วนทุกเฟรม (เดิมทั้งหมดในเฟรมเดียวทุก 1 วิ = กระตุก)
	if (!g_prOn || (bk == 0 && now - last < 1000)) return;
	if (bk == 0) last = now;
	uint32_t lt = 0, rt = 0; int best = 0;
	for (int i = 0; i < 16; ++i) { lt += g_prLeaf[i]; rt += g_prRoad[i]; if (g_prLeaf[i] > g_prLeaf[best]) best = i; }
	const bool sure = lt >= 500 && g_prLeaf[best] >= lt / 10 * 9 && rt >= 100 && g_prRoad[best] >= rt / 2;
	g_prSlot = sure ? best : 0; g_prSure = sure;
	const bool main = rt >= 100 && g_prRoad[g_prSlot] >= rt / 2; // รูปหน้าตาถนนส่วนใหญ่อยู่ช่องนี้ = ช่องรูปสีถูกแล้ว
	std::unordered_set<uint64_t> ch;
	std::shared_lock<hshared> l(g_prMtx);
	if (bn != g_prHash.bucket_count()) { bn = g_prHash.bucket_count(); bk = 0; }
	const size_t be = std::min(bn, bk + std::max<size_t>(256, bn / 40));
	for (size_t b = bk; b < be; ++b) for (auto e = g_prHash.begin(b); e != g_prHash.end(b); ++e) {
		const pr_t &p = *e->second; const uint8_t c = p.cls; const uint32_t on = p.on, off = p.off, pair = p.pair, non = p.non;
		auto cur = g_pair.find(p.hash);
		int want = cur == g_pair.end() ? -1 : cur->second;
		if (want == 22) { if (non * 2 > pair) want = -1; }
		else if (c != 3 && off >= 12 && on == 0 && pair >= 12 && non * 4 <= pair && (c != 1 || main)) want = 22;
		else if (c == 1 && sure && on == 0 && off >= 24) want = 0; // หน้าตาเหมือนถนนแต่ไม่เคยเป็นรูปสี
		else if (c == 5 && want == -1 && p.one >= 12 && p.terr * 4 <= p.one && on >= off) want = 6;
		// 4.21.26 ป้ายที่เกมติดไว้ตอนวาด (0 เมือง 1 คน 2 รถ 3 ต้นไม้): เสื้อผ้า/รถที่หน้าตาเหมือนถนนไม่โดนแล้ว · ใบไม้ที่หาเองไม่เจอก็เปลี่ยนด้วย
		uint32_t rs = 0; for (auto &r : p.ref) rs += r.load();
		if (rs >= 48 && want != 22 && !g_marks.count(p.hash) && !g_builtin.count(p.hash)) {
			const uint32_t r0 = p.ref[0], live = p.ref[1] + p.ref[2], tree = p.ref[3], lim = rs / 10 * 9;
			auto ga = g_auto.find(p.hash); const int ak = ga == g_auto.end() ? 0 : ga->second;
			if (live >= lim) { if (ak > 0 || want > 0) want = 0; }
			else if (tree >= lim) { if (p.leafy && ak != 3 && ak != 4) want = 3; else if (!p.leafy && (ak == 1 || ak == 2)) want = 5; else if (want == 6) want = 0; }
			else if (want == 6 && r0 < lim) want = 0;
		}
		if (cur == g_pair.end() ? want == -1 : want == cur->second) continue;
		if (want == -1) g_pair.erase(cur); else g_pair[p.hash] = want;
		ch.insert(p.hash);
	}
	bk = be >= bn ? 0 : be;
	if (ch.empty()) return;
	for (auto &e : g_orig) if (ch.count(e.second->hash)) { e.second->gen = 0; if (listed(e.second->hash)) e.second->gate = false; }
	g_scan = true;
}

// ===== 4.21.07 รูปที่ไม่ได้เก็บต้นฉบับไว้ (โหลดก่อนจด/ก่อนรู้ว่าเป็นถนน) =====
// เดิมต้องเข้าเกมใหม่ถึงจะเปลี่ยน · ตอนนี้คัดลอกรูปจากการ์ดจอมาเก็บเอง เฟรมละไม่เกิน 2 รูป (อ่านอย่างเดียว ไม่แก้ของเกม)
struct fetch_t { uint64_t res = 0, hash = 0; resource stage = { 0 }; resource_desc d; int age = 0; };
std::vector<fetch_t> g_fetch; std::unordered_set<uint64_t> g_noFetch; // g_noFetch = รูปที่แต่งไปแล้วตอนโหลด / คัดลอกไม่ได้
int g_fetchN = 0;
std::mutex g_fwMtx; // ล็อกสั้น: สามรายการนี้ ห้ามสั่งการ์ดจอตอนถือ
std::unordered_map<uint64_t, uint64_t> g_fwant; std::vector<fetch_t> g_fwNew; std::vector<uint64_t> g_fwBad;
std::atomic<int> g_fwN{ 0 }, g_fwLeft{ 0 };
std::atomic<uint64_t> g_fwBloom[16] = {}; // มุมมองของรูปที่อยากได้ (กรองเร็ว ๆ ไม่ต้องรอล็อกทุกการผูก)
inline uint32_t fw_bit(uint64_t v) { return uint32_t((v * 0x9E3779B97F4A7C15ull) >> 54); }
// เกมกำลังผูกรูปนี้ = เกมถืออยู่ ยังไม่ถูกลบ → คัดลอกได้ปลอดภัย (เรียกตอนไม่ถือล็อก)
void fetch_bind(command_list *cmd, uint32_t count, const resource_view *v)
{
	for (uint32_t i = 0; i < count; ++i) {
		if (v[i].handle == 0) continue;
		const uint32_t bit = fw_bit(v[i].handle);
		if ((g_fwBloom[bit >> 6].load(std::memory_order_relaxed) >> (bit & 63) & 1) == 0) continue;
		uint64_t res = 0;
		{ std::shared_lock<hshared> lp(g_pkMtx); auto it = g_pkView.find(v[i].handle); if (it != g_pkView.end()) res = it->second.res; }
		if (res == 0) continue;
		fetch_t f;
		{
			std::lock_guard<std::mutex> l(g_fwMtx);
			auto it = g_fwant.find(res);
			if (it == g_fwant.end()) continue;
			if (g_fwLeft.fetch_sub(1) <= 0) return;
			f.res = res; f.hash = it->second; g_fwant.erase(it); g_fwN = int(g_fwant.size());
		}
		device *const dev = cmd->get_device();
		self_scope self;
		f.d = dev->get_resource_desc(resource{ res });
		const bool ok = f.d.type == resource_type::texture_2d && f.d.texture.samples == 1 && tex_kind(f.d.texture.format) != tkind::none &&
			dev->create_resource(resource_desc(f.d.texture.width, f.d.texture.height, tex_layers(f.d), tex_levels(f.d), f.d.texture.format, 1, memory_heap::gpu_to_cpu, resource_usage::copy_dest), nullptr, resource_usage::copy_dest, &f.stage);
		if (ok) cmd->copy_resource(resource{ res }, f.stage);
		std::lock_guard<std::mutex> l(g_fwMtx);
		if (ok) g_fwNew.push_back(f); else g_fwBad.push_back(res);
	}
}
void fetch_tick(device *dev, command_queue *queue) // เรียกตอนถือ g_mtx
{
	if (dev->get_api() != device_api::d3d11) return;
	{ std::lock_guard<std::mutex> l(g_fwMtx); for (auto &f : g_fwNew) g_fetch.push_back(f); for (uint64_t r : g_fwBad) g_noFetch.insert(r); g_fwNew.clear(); g_fwBad.clear(); }
	for (size_t i = 0, done = 0; i < g_fetch.size();) {
		fetch_t &f = g_fetch[i];
		if (++f.age < 8 || done >= 2) { ++i; continue; }
		++done;
		const resource_desc &d = f.d; const uint32_t levels = tex_levels(d), layers = tex_layers(d);
		auto o = std::make_shared<orig_tex>();
		o->desc = d; o->levels = levels; o->layers = layers; o->hash = f.hash; o->data.resize(size_t(levels) * layers); o->rp.resize(size_t(levels) * layers);
		bool ok = true;
		for (uint32_t s = 0; s < levels * layers && ok; ++s) {
			subresource_data m = {};
			if (!dev->map_texture_region(f.stage, s, nullptr, map_access::read_only, &m) || m.data == nullptr) { ok = false; break; }
			const uint32_t mip = s % levels, w = std::max(1u, d.texture.width >> mip), rp = format_row_pitch(d.texture.format, w);
			const size_t sz = sub_size(d, rp, mip), rows = rp ? sz / rp : 0;
			o->rp[s] = rp; o->data[s].resize(sz); o->bytes += sz;
			for (size_t r = 0; r < rows; ++r) memcpy(o->data[s].data() + r * rp, static_cast<const uint8_t *>(m.data) + r * m.row_pitch, rp);
			dev->unmap_texture_region(f.stage, s);
		}
		if (ok) { bool any = false; for (uint8_t b : o->data[0]) if (b != 0) { any = true; break; } ok = any; } // คัดลอกยังไม่เกิดจริง = ว่าง ไม่เอา
		{ self_scope self; dev->destroy_resource(f.stage); }
		{
			std::shared_lock<hshared> lp(g_pkMtx);
			auto rh = g_resHash.find(f.res);
			if (rh == g_resHash.end() || rh->second != f.hash || g_orig.count(f.res) || is_gone(f.res, false)) ok = false; // เกมลบรูปไปแล้ว
			else if (!ok) g_noFetch.insert(f.res);
			if (ok) for (auto &v : g_pkView) if (v.second.res == f.res && !is_gone(v.first, true)) { const resource_view gv = { v.first }; o->views.emplace_back(gv, v.second.desc); g_viewOwner[v.first] = f.res; }
		}
		if (ok) {
			auto a = g_auto.find(f.hash);
			o->gate = !listed(f.hash) && a != g_auto.end() && a->second == 2 && !g_exact;
			g_origBytes += o->bytes; g_orig[f.res] = std::move(o); g_scan = true; ++g_fetchN;
		}
		g_fetch[i] = g_fetch.back(); g_fetch.pop_back();
	}
	static std::vector<std::pair<uint64_t, uint64_t>> todo, next; static uint64_t last = 0; static size_t bk = 0, bn = 0;
	const uint64_t now = GetTickCount64();
	if (g_world && (bk != 0 || now - last > 1500)) { // 4.21.30 ไล่ทีละส่วนทุกเฟรม (เดิมทุกรูปของเมืองในเฟรมเดียว = กระตุกทุก 1.5 วิ)
		if (bk == 0) { last = now; next.clear(); }
		std::shared_lock<hshared> lp(g_pkMtx);
		if (bn != g_resHash.bucket_count()) { bn = g_resHash.bucket_count(); bk = 0; next.clear(); }
		const size_t be = std::min(bn, bk + std::max<size_t>(512, bn / 40));
		for (size_t b = bk; b < be; ++b) for (auto it = g_resHash.begin(b); it != g_resHash.end(b); ++it) if (const auto &r = *it; next.size() < 128 && kind_of(r.second) > 0 && !g_orig.count(r.first) && !g_noFetch.count(r.first) && want_sig(r.second, nullptr) != 0) next.emplace_back(r.first, r.second);
		bk = be >= bn ? 0 : be;
		if (bk == 0) {
		todo = next;
		uint64_t bl[16] = {};
		if (!todo.empty()) { std::unordered_set<uint64_t> ws; for (auto &t : todo) ws.insert(t.first); for (auto &v : g_pkView) if (ws.count(v.second.res)) { const uint32_t b = fw_bit(v.first); bl[b >> 6] |= 1ull << (b & 63); } }
		for (int i = 0; i < 16; ++i) g_fwBloom[i] = bl[i];
		}
	}
	{ // 4.21.19 ห้ามแตะรูปของเกมจากตรงนี้: เกมอาจปล่อยไปแล้วแต่การ์ดจอยังไม่ลบ (แตะ = หน่วยความจำพัง เกมล้ม) → ฝากไว้ให้คัดลอกตอนเกมผูกรูปนั้น (ยังมีชีวิตแน่นอน)
		std::lock_guard<std::mutex> l(g_fwMtx);
		g_fwant.clear();
		if (g_fetch.size() < 12 && g_origBytes < g_origCap + g_origCap / 2) for (auto &t : todo) if (!g_orig.count(t.first) && !g_noFetch.count(t.first)) g_fwant[t.first] = t.second;
		for (auto &f : g_fetch) g_fwant.erase(f.res);
		g_fwN = int(g_fwant.size()); g_fwLeft = 2;
	}

}

// เกมผูกรูปเข้ากับการวาด → ถ้าเป็นรูปที่มีแบบใหม่ ผูกรูปของตัวเสริมแทน (เฉพาะตอนมีรูปที่สลับอยู่)
void on_push_descriptors(command_list *cmd, shader_stage stages, pipeline_layout layout, uint32_t param, const descriptor_table_update &u)
{
	if ((g_repN.load(std::memory_order_relaxed) == 0 && g_roadN.load(std::memory_order_relaxed) == 0 && g_evN.load(std::memory_order_relaxed) == 0 && g_colViewN.load(std::memory_order_relaxed) == 0 && g_pkOn.load(std::memory_order_relaxed) == 0 && !g_pkRecOn.load(std::memory_order_relaxed) && !g_prOn.load(std::memory_order_relaxed) && g_fwN.load(std::memory_order_relaxed) == 0) || t_self || u.type != descriptor_type::texture_shader_resource_view || u.count == 0 || u.descriptors == nullptr) return;
	const bool stat = g_stat.load(std::memory_order_relaxed);
	if (stat) g_pushN.fetch_add(1, std::memory_order_relaxed);
	const resource_view *v = static_cast<const resource_view *>(u.descriptors);
	if (stat && g_prOn.load(std::memory_order_relaxed) && (static_cast<uint32_t>(stages) & static_cast<uint32_t>(shader_stage::pixel)) != 0) { // 4.21.07
		const uint32_t ep = g_statEp.load(std::memory_order_relaxed);
		if (t_pr.cmd != cmd || t_pr.ep != ep) { t_pr.cmd = cmd; t_pr.ep = ep; t_pr.n = 0; }
		std::shared_lock<hshared> l(g_prMtx);
		for (uint32_t i = 0; i < u.count; ++i) if (v[i].handle != 0) pr_bind(cmd, u.binding + i, v[i].handle);
	}
	if (g_fwN.load(std::memory_order_relaxed) > 0 && g_fwLeft.load(std::memory_order_relaxed) > 0 && t_hold == 0) fetch_bind(cmd, u.count, v); // 4.21.19
	thread_local std::vector<resource_view> tmp;
	thread_local std::vector<uint64_t> learn; // ยางมะตอยที่ตัววาดนี้วาด
	const uint64_t ps = t_psCmd == cmd ? t_ps : 0;
	learn.clear();
	bool any = false;
	if (stat && g_colViewN.load(std::memory_order_relaxed) != 0) { // 4.20.79 เก็บรูป: นับว่าเกมวาดรูปนี้ตอนไหน
		const bool rtKnown = t_rtCmd == cmd;
		bool groundPs = false;
		if (ps != 0) { std::shared_lock<hshared> l2(g_psMtx); groundPs = g_psStrong.count(ps) != 0; }
		std::shared_lock<std::shared_mutex> l3(g_colViewMtx);
		for (uint32_t i = 0; i < u.count; ++i) {
			if (v[i].handle == 0) continue;
			auto c = g_colView.find(v[i].handle);
			if (c == g_colView.end()) continue;
			if (rtKnown && t_rtN >= 2) c->second->gbuf.fetch_add(1, std::memory_order_relaxed); else c->second->single.fetch_add(1, std::memory_order_relaxed);
			if (groundPs) c->second->ground.fetch_add(1, std::memory_order_relaxed);
		}
	}
	bool look = stat && (g_roadN.load(std::memory_order_relaxed) != 0 || g_evN.load(std::memory_order_relaxed) != 0);
	if (g_repN.load(std::memory_order_relaxed) != 0) for (uint32_t i = 0; i < u.count && !look; ++i) look = v[i].handle != 0 && g_viewRep.may(v[i].handle);
	if (look) {
		std::shared_lock<hshared> lock(g_repMtx);
		for (uint32_t i = 0; i < u.count; ++i) {
			if (v[i].handle == 0) continue;
			if (stat && ps != 0) { auto rv = g_roadView.find(v[i].handle); if (rv != g_roadView.end()) learn.push_back(rv->second); }
			if (stat && !g_evView.empty() && t_rtCmd == cmd) {
				auto ev = g_evView.find(v[i].handle);
				if (ev != g_evView.end()) {
					ev_t &e = *ev->second;
					if (t_rtN <= 1) e.single.fetch_add(1, std::memory_order_relaxed);
					else {
						bool roadPs = false, anyStrong = false;
						if (ps != 0) { std::shared_lock<hshared> l2(g_psMtx); roadPs = g_psStrong.count(ps) != 0; anyStrong = !g_psStrong.empty(); }
						if (roadPs) e.ground.fetch_add(1, std::memory_order_relaxed);
						else if (anyStrong) e.other.fetch_add(1, std::memory_order_relaxed); // ยังไม่รู้จักตัววาดพื้นเลย = ยังไม่นับ (ไม่งั้นถนนจริงช่วงแรกโดนนับเป็นอื่น)
					}
				}
			}
			auto it = g_viewRep.find(v[i].handle);
			if (it == g_viewRep.end()) continue;
			if (it->second.gate && g_rtSeen.load(std::memory_order_relaxed) && !g_gateOff.load(std::memory_order_relaxed)) {
				if (!(t_rtCmd == cmd && t_rtN >= 2)) { // ไม่ใช่ตอนวาดพื้น (G-buffer) = ไม่สลับ
					if (g_gateBlock.fetch_add(1, std::memory_order_relaxed) > 4000 && g_gatePass.load(std::memory_order_relaxed) == 0) g_gateOff = true; // ไม่เคยผ่านเลย = เดาผิด เลิกกั้น
					continue;
				}
				g_gatePass.fetch_add(1, std::memory_order_relaxed);
			}
			if (!any) { tmp.assign(v, v + u.count); any = true; }
			tmp[i] = it->second.v;
		}
	}
	thread_local std::vector<char> pkSw; // 4.20.96 ช่องที่สลับเป็นชมพู/เขียวในการผูกครั้งนี้
	if (g_pkOn.load(std::memory_order_relaxed) != 0 || g_pkRecOn.load(std::memory_order_relaxed)) pkSw.assign(u.count, 0); else pkSw.clear();
	bool pkAny = false;
	if (const int pk = !pkSw.empty() && (static_cast<uint32_t>(stages) & static_cast<uint32_t>(shader_stage::pixel)) != 0 ? g_pkOn.load(std::memory_order_relaxed) : 0) { // 4.20.89 กรอบจดรูป · 4.21.30 เฉพาะรูปที่ใช้ลงสี
		std::shared_lock<hshared> lp(g_pkMtx);
		for (uint32_t i = 0; i < u.count; ++i) {
			if (v[i].handle == 0) continue;
			auto it = g_pkView.find(v[i].handle);
			if (it == g_pkView.end()) continue;
			if (pk == 2) { std::lock_guard<hmutex> ls(g_pkSeenMtx); g_pkSeen.insert(it->second.res); }
			if (it->second.slot < 0 || g_pkFlash.empty() || !g_pkFlash.count(it->second.res)) continue;
			const resource_view pv = g_pinkView[g_pkColor.load(std::memory_order_relaxed) & 1][it->second.slot];
			if (pv.handle == 0) continue;
			if (!any) { tmp.assign(v, v + u.count); any = true; }
			tmp[i] = pv;
			pkSw[i] = 1; pkAny = true;
			g_pkRecOn = true;
			g_pkBinds.fetch_add(1, std::memory_order_relaxed);
		}
	}
	if (!pkSw.empty() && g_pkRecOn.load(std::memory_order_relaxed)) { // 4.20.96 จำช่องที่สลับ / ลืมช่องที่เกมผูกรูปอื่นแล้ว
		if (auto c = pk_cmd_of(cmd, pkAny)) {
			std::lock_guard<std::mutex> lr(c->m);
			if (pkAny || !c->r.empty()) for (uint32_t i = 0; i < u.count; ++i) {
				const uint32_t b = u.binding + i;
				const uint64_t key = pk_key(stages, param, b);
				if (pkSw[i]) c->r[key] = pk_rec{ stages, layout.handle, param, b, u.array_offset, v[i] };
				else c->r.erase(key);
			}
		}
	}
	bool known = true, strong = true;
	if (!learn.empty()) { std::shared_lock<hshared> l2(g_psMtx); known = g_psOk.count(ps) != 0; strong = g_psStrong.count(ps) != 0; }
	if (!strong) {
		std::unique_lock<hshared> l2(g_psMtx);
		auto &seen = g_psWide[ps];
		for (uint64_t h : learn) if (seen.size() < 6 && std::find(seen.begin(), seen.end(), h) == seen.end()) seen.push_back(h);
		if (seen.size() >= 6) { g_psStrong.insert(ps); g_psWide.erase(ps); }
	}
	if (!known) {
		std::unique_lock<hshared> l2(g_psMtx);
		if (g_psOk.count(ps) == 0) {
			auto &seen = g_psSeen[ps];
			for (uint64_t h : learn) if (seen.size() < PS_NEED && std::find(seen.begin(), seen.end(), h) == seen.end()) seen.push_back(h);
			if (seen.size() >= PS_NEED) { g_psOk.insert(ps); g_psSeen.erase(ps); }
		}
	}
	if (!any) return;
	descriptor_table_update n = u;
	n.descriptors = tmp.data();
	self_scope self;
	if (stat) g_swapN.fetch_add(1, std::memory_order_relaxed);
	cmd->push_descriptors(stages, layout, param, n);
}

// ทุกเฟรม: ถ้าแบบเปลี่ยน ไล่ทำรูปใหม่ทีละนิด (ไม่เกิน ~6 ms ต่อเฟรม เกมไม่กระตุก)
uint64_t g_overlayTick = 0, g_seenTick = 0; // ปิดเมนู ReShade แล้ว เลิกโชว์สีชมพูเอง

void marks_save();
// 4.20.72 จดอัตโนมัติ (เรียกตอนถือ g_mtx ทุกเฟรม ทำงานจริงทุก ~3 วิ)
//   ถนน: วาดตอนวาดพื้นด้วยตัววาดพื้น ≥ 24 ครั้ง วาดจอเดียวไม่เกิน 1/8 และวาดด้วยตัววาดอื่นไม่เกิน 1/4 (ตัววาดคน/รถไม่ใช่ตัววาดพื้น)
//   ไม่ใช่: วาดจอเดียว ≥ 24 ครั้ง ไม่เคยวาดตอนวาดพื้น (เมฆ ท้องฟ้า ควัน ที่หน้าตาคล้ายถนน)
void auto_mark_tick()
{
	static uint64_t last = 0;
	const uint64_t now = GetTickCount64();
	if (!g_autoMark || g_evHash.empty() || now - last < 3000) return;
	last = now;
	bool any = false;
	for (auto it = g_evHash.begin(); it != g_evHash.end();) {
		ev_t &e = *it->second;
		const uint32_t gr = e.ground.load(), ot = e.other.load(), si = e.single.load();
		int mark = -1;
		if (gr >= 24 && si * 8 <= gr && ot * 4 <= gr) mark = e.kind; // วาดจอเดียวบ้างเล็กน้อยได้ (เงาสะท้อน)
		if (mark < 0 || listed(e.hash)) { ++it; continue; }
		g_marks[e.hash] = mark;
		g_markInfo[e.hash] = mark > 0 ? "auto" : "auto-no";
		if (mark > 0) ++g_autoRoadN; else ++g_autoNoN;
		if (mark > 0) for (auto &oe : g_orig) if (oe.second->hash == e.hash && oe.second->gate) { // จดแล้ว = ไม่ต้องกั้นอีก สลับทุกครั้งที่เกมวาด
			oe.second->gate = false;
			std::unique_lock<hshared> l2(g_repMtx);
			for (auto &rv : oe.second->repViews) { auto r = g_viewRep.find(rv.first); if (r != g_viewRep.end()) r->second.gate = false; }
		}
		any = true;
		{ std::unique_lock<hshared> l2(g_repMtx); for (auto v = g_evView.begin(); v != g_evView.end();) { if (v->second.get() == &e) v = g_evView.erase(v); else ++v; } g_evN = int(g_evView.size()); }
		it = g_evHash.erase(it);
	}
	if (any) { marks_save(); ++g_gen; }
}

std::wstring g_logFile;
// 4.21.15 ของร่วงบนจอ / Upscale / ถ่ายรูปติดรีเชด (ฟังก์ชันอยู่ก่อน draw_world)
int g_petal = 0; // 0 ปิด · 1 ซากุระ · 2 ใบไม้แดง · 3 หิมะ ([ZAN] Petal)
int g_petalFound = -1; // -1 ยังไม่ได้ลอง · 0 ไม่เจอเอฟเฟกต์ · 1 เจอ
effect_runtime *g_rt = nullptr;
std::string g_upCur, g_upReq; // [ZAN] UpCur (โปรแกรมเขียน) / UpReq (ตัวเสริมเขียน โปรแกรมตั้งให้ตอนปิดเกม)
bool g_shotClip = true; // [ZAN] ShotClip · ถ่ายรูปแล้วคัดลอกไว้ด้วย
std::atomic<int> g_shotState{ 0 }; // 0 ยังไม่ถ่าย · 1 กำลังคัดลอก · 2 คัดลอกแล้ว · 3 คัดลอกไม่ได้
std::atomic<bool> g_shotBusy{ false };
bool g_shotLink = false; // [ZAN] ShotLink · 4.21.31 วางเป็นลิงก์ได้ด้วย (โปรแกรม Zan Booster ส่งรูปขึ้นเน็ตให้ ค่าเริ่ม = ปิด)
std::atomic<int> g_linkState{ 0 }; // 0 ไม่มี · 1 กำลังทำลิงก์ · 2 ได้ลิงก์แล้ว · 3 ทำไม่ได้
std::atomic<uint32_t> g_linkNo{ 0 }; // รอบล่าสุด (ถ่ายใหม่ = เลิกรอรูปเก่า)
uint32_t g_shotKey = 0; // [ZAN] ShotKey · 0 = ปุ่มถ่ายรูปของ ReShade (PrintScreen) · อื่น = ปุ่มที่ลูกค้าตั้งเอง ตัวเสริมถ่ายเอง
bool g_shotBind = false; // กำลังรอให้กดปุ่มใหม่
bool g_overlayOpen = false;
// 4.21.24 รูปไม่ติด HUD ของเกม: กดปุ่ม → เฟรมถัดไป ตอนเกมวาดฉากลงจอเสร็จ (ก่อน HUD = การวาดลง back buffer ครั้งที่ 2)
// ให้ ReShade วาดเอฟเฟกต์ตรงนั้น (ReShade เก็บ/คืนสถานะเกมเอง) แล้วคัดลอกภาพไว้ · ไม่เจอจังหวะใน 4 เฟรม = ถ่ายแบบเดิม (ติด HUD)
std::atomic<int> g_shotArm{ 0 }; // 0 ไม่ถ่าย · 1 รอจังหวะ · 2 คัดลอกแล้ว รออ่าน · 3 ถ่ายแบบเดิม
int g_shotWait = 0;
resource g_shotStage = { 0 };
format g_shotF = format::unknown;
std::wstring g_shotPath; // PrintScreen ของ ReShade: เขียนทับไฟล์ที่ ReShade เพิ่งบันทึก (รูปนั้นติด HUD)
bool g_shotHud = false;  // [ZAN] ShotHud=1 = เอา HUD ด้วย (แบบเดิม)
int g_shotLast = 0;      // 1 ไม่ติด HUD · 2 ถ่ายแบบเดิม (Zan_Log)

void sky_diag(FILE *f);
void pk_diag(FILE *f);
void diag_tick()
{
	static uint64_t last = 0;
	const uint64_t now = GetTickCount64();
	if (now - last < 10000 || g_logFile.empty()) return;
	last = now;
	int ak[KIND_N] = {}, live[KIND_N] = {}, rep[KIND_N] = {};
	for (auto &a : g_auto) if (a.second > 0 && a.second < KIND_N) ++ak[a.second];
	for (auto &e : g_orig) { const int k = kind_of(e.second->hash); if (k > 0 && k < KIND_N) { ++live[k]; if (e.second->rep.handle != 0 || e.second->baked != 0) ++rep[k]; } }
	FILE *f = nullptr;
	if (_wfopen_s(&f, g_logFile.c_str(), L"w") != 0 || f == nullptr) return;
	fprintf(f, "Zan 4.21.34 diag collect=%d/%zu ", int(g_collect), g_col.size()); fprintf(f, " t=%llu\nWorld=%d AutoRoad=%d AutoTree=%d Exact=%d Record=%d\n", (unsigned long long)now / 1000, g_world, g_autoRoad, g_autoTree, g_exact, g_record);
	fprintf(f, "orig=%zu origMB=%zu cap=%zu marks=%zu builtin=%zu shared=%zu\n", g_orig.size(), g_origBytes >> 20, g_origCap >> 20, g_marks.size(), g_builtin.size(), g_sharedN);
	{ size_t zn; uint64_t zb; { std::lock_guard<std::mutex> lock(g_cacheMtx); zn = g_zcKeys.size(); zb = g_zcBytes; } fprintf(f, "late=%u err=%u %s\n", g_lateN.load(), g_errN.load(), g_errWhat); fprintf(f, "disk hit=%d saved=%d files=%zu MB=%llu\n", g_zcHit.load(), g_zcSaved.load(), zn, (unsigned long long)(zb >> 20)); } // 4.21.14 ลายที่เก็บในเครื่อง
	sky_diag(f);
	fprintf(f, "petal=%d found=%d up=%s/%s shotclip=%d shot=%d nohud=%d link=%d/%d\n", g_petal, g_petalFound, g_upCur.c_str(), g_upReq.c_str(), int(g_shotClip), g_shotState.load(), g_shotLast, int(g_shotLink), g_linkState.load()); // 4.21.15
	fprintf(f, "push=%u swap=%u repViews=%d roadViews=%d rtSeen=%d gatePass=%u gateBlock=%u gateOff=%d psOk=%zu\n", g_pushN.load(), g_swapN.load(), g_repN.load(), g_roadN.load(), int(g_rtSeen.load()), g_gatePass.load(), g_gateBlock.load(), int(g_gateOff.load()), g_psOk.size());
	pk_diag(f);
	fprintf(f, "jobs done=%d repFail=%d scan=%d gen=%llu doneGen=%llu\n", g_jobsDone.load(), g_repFail, int(g_scan), (unsigned long long)g_gen, (unsigned long long)g_doneGen);
	{ int p22 = 0, p6 = 0, p0 = 0; for (auto &e : g_pair) (e.second == 22 ? p22 : e.second == 6 ? p6 : p0)++; fprintf(f, "pair on=%d slot=%d sure=%d roadmaps=%d walls=%d not=%d fetched=%d\n", int(g_prOn.load()), g_prSlot.load(), int(g_prSure.load()), p22, p6, p0, g_fetchN);
	  fprintf(f, "slots leaf"); for (auto &q : g_prLeaf) fprintf(f, " %u", q.load()); fprintf(f, " road"); for (auto &q : g_prRoad) fprintf(f, " %u", q.load()); fprintf(f, "\n"); }
	for (int k = 1; k < KIND_N; ++k) if (ak[k] || live[k] || g_style[k]) fprintf(f, "k%d %s style=%d found=%d loaded=%d changed=%d\n", k, KINDS[k], g_style[k], ak[k], live[k], rep[k]);
	fclose(f);
}

// ===== 4.20.89 กรอบจดรูป: อ่านภาพจอ + ขั้นตอนหา (เรียกตอนถือ g_mtx) =====
struct pk_img { std::vector<int16_t> p; std::vector<uint8_t> l; uint32_t w = 0, h = 0; }; // ครึ่งความละเอียด · p = ความชมพู (r+b)/2 - g · l = ความสว่าง (4.20.91)
struct pk_hit { uint64_t res, hash; float in, out; };
struct pk_state {
	uint64_t t0 = 0, last = 0; int slowN = 0; // 4.21.30 เริ่มหาเมื่อไหร่ / เฟรมก่อน / เฟรมที่ช้าผิดปกติ
	int phase = 0; // 0 ปิด · 1 รอจำรูปที่เกมวาด · 2 กำลังหา · 3 ทำเส้นล้อม · 4 เจอแล้ว รอเลือก · 5 กรอบเปิดอยู่
	int wait = 0, tests = 0, sel = 0;
	float box[4] = { .36f, .32f, .64f, .68f }; // ซ้าย บน ขวา ล่าง (0-1 ของจอ)
	pk_img base;
	std::vector<std::pair<float, std::vector<uint64_t>>> queue;
	std::vector<uint64_t> cur;
	std::vector<pk_hit> hits;
	std::vector<uint8_t> mask; uint32_t mw = 0, mh = 0, fw = 0, fh = 0; // ช่องละ 16 px ของจอ
	const char *msg = nullptr;
	bool msgOk = false;
	int cand = 0, maxd = 0, fmt = 0, nohash = 0, wide = 0; // ทดสอบ / ข้อมูลให้ทีมงานตอนหาไม่เจอ (4.20.95 nohash = เจอแต่ไม่มีรหัส, wide = เปลี่ยนเกือบทั้งจอ)
	int sub = 0; pk_img a, b; // 4.20.90 ทุกครั้งอ่านจอ 2 รอบ: ชมพู (a) แล้วเขียว → เทียบกัน · 4.20.94 อ่าน 3 รอบ ชมพู (a) เขียว (b) ชมพู → ต้องเปลี่ยนทั้งสองครั้ง
} g_pk;
int g_pkTest = -1; // ทดสอบบน CI: env ZAN_PICKTEST="x0,y0,x1,y1" → กดหาเองที่เฟรม 300 แล้วเขียนผลลง Zan_Pick.txt
resource g_pkStage = { 0 };
uint32_t g_pkStageW = 0, g_pkStageH = 0;
format g_pkStageF = format::unknown;

void pk_flash(std::unordered_set<uint64_t> s)
{
	{
		std::unique_lock<hshared> lp(g_pkMtx);
		g_pkFlash = std::move(s);
	}
	++g_pkGen;
	if (g_pkRecOn.load()) { g_pkRestoreAt = GetTickCount64(); g_pkRestore = true; }
}

// ตอนเกมวาด: ช่องที่ยังเป็นรูปชมพู/เขียว แต่รูปนั้นไม่ต้องสลับแล้ว → ผูกรูปเดิมคืน
void pk_restore(command_list *cmd)
{
	if (!g_pkRestore.load(std::memory_order_relaxed) || t_self) return;
	const auto c = pk_cmd_of(cmd, false);
	if (!c) return;
	const uint32_t gen = g_pkGen.load();
	if (c->gen == gen) return; // รายการคำสั่งหนึ่งใช้ทีละเธรด
	thread_local std::vector<pk_rec> back;
	back.clear();
	std::shared_lock<hshared> lp(g_pkMtx); // ถือไว้จนผูกเสร็จ เกมลบรูประหว่างนี้ไม่ได้
	{
		std::lock_guard<std::mutex> lr(c->m);
		c->gen = gen;
		for (auto i = c->r.begin(); i != c->r.end();) {
			auto it = g_pkView.find(i->second.orig.handle);
			if (it != g_pkView.end() && g_pkFlash.count(it->second.res)) { ++i; continue; } // ยังต้องสลับอยู่
			if (it != g_pkView.end() && !is_gone(i->second.orig.handle, true)) back.push_back(i->second); // 4.21.19 เกมลบไปแล้ว ห้ามผูกกลับ
			i = c->r.erase(i);
		}
	}
	for (const pk_rec &r : back) {
		descriptor_table_update n = {};
		n.binding = r.binding; n.array_offset = r.aoff; n.count = 1; n.type = descriptor_type::texture_shader_resource_view; n.descriptors = &r.orig;
		self_scope self; cmd->push_descriptors(r.st, pipeline_layout{ r.layout }, r.param, n);
	}
}
void sky_draw(command_list *cmd, uint32_t n);
bool on_draw(command_list *cmd, uint32_t vn, uint32_t, uint32_t, uint32_t) { sky_draw(cmd, vn); if (!t_self && t_pr.n != 0) pr_draw(cmd); pk_restore(cmd); return false; }
bool on_draw_indexed(command_list *cmd, uint32_t in, uint32_t, uint32_t, int32_t, uint32_t) { sky_draw(cmd, in); if (!t_self && t_pr.n != 0) pr_draw(cmd); pk_restore(cmd); return false; }
void pk_fail(const char *m)
{
	pk_flash({});
	g_pkOn = 0;
	g_pk.phase = 5; g_pk.msg = m; g_pk.msgOk = false;
	g_pk.hits.clear(); g_pk.mask.clear(); g_pk.queue.clear();
}

void pk_diag(FILE *f) { size_t n; { std::shared_lock<hshared> l(g_pkCmdMtx); n = g_pkCmd.size(); } fprintf(f, "pick phase=%d tests=%d cand=%d slow=%d cmds=%zu box=%.2f,%.2f,%.2f,%.2f\n", g_pk.phase, g_pk.tests, g_pk.cand, g_pk.slowN, n, g_pk.box[0], g_pk.box[1], g_pk.box[2], g_pk.box[3]); }

bool pink_make(device *dev)
{
	if (g_pinkView[0][0].handle != 0 && g_pinkView[1][0].handle != 0) return true;
	static uint32_t px[2][4 * 4 * 6];
	for (auto &c : px[0]) c = 0xFFFF00FFu; // ชมพู R 255 G 0 B 255
	for (auto &c : px[1]) c = 0x0000FF00u; // เขียว R 0 G 255 B 0 · 4.20.91 โปร่งใส (A 0): รูปที่ใช้ช่องโปร่งใสเป็นความหนา (เมฆ ควัน) ต่างจากตอนชมพูชัด
	const format f = format::r8g8b8a8_unorm;
	self_scope self;
	for (int k = 0; k < 2; ++k) {
		if (g_pinkView[k][0].handle != 0) continue;
		subresource_data sd[6];
		for (auto &x : sd) { x.data = px[k]; x.row_pitch = 16; x.slice_pitch = 64; }
		resource *r = g_pinkRes[k];
		resource_view *v = g_pinkView[k];
		if (!dev->create_resource(resource_desc(4, 4, 1, 1, f, 1, memory_heap::gpu_only, resource_usage::shader_resource), sd, resource_usage::shader_resource, &r[0])) { r[0] = { 0 }; return false; }
		if (!dev->create_resource_view(r[0], resource_usage::shader_resource, resource_view_desc(f), &v[0])) { v[0] = { 0 }; return false; }
		if (!dev->create_resource_view(r[0], resource_usage::shader_resource, resource_view_desc(resource_view_type::texture_2d_array, f, 0, 1, 0, 1), &v[1])) v[1] = { 0 };
		if (dev->create_resource(resource_desc(resource_type::texture_2d, 4, 4, 6, 1, f, 1, memory_heap::gpu_only, resource_usage::shader_resource, resource_flags::cube_compatible), sd, resource_usage::shader_resource, &r[1])) {
			if (!dev->create_resource_view(r[1], resource_usage::shader_resource, resource_view_desc(resource_view_type::texture_cube, f, 0, 1, 0, 6), &v[2])) v[2] = { 0 };
			if (!dev->create_resource_view(r[1], resource_usage::shader_resource, resource_view_desc(resource_view_type::texture_cube_array, f, 0, 1, 0, 6), &v[3])) v[3] = { 0 };
		}
		if (dev->create_resource(resource_desc(resource_type::texture_3d, 4, 4, 4, 1, f, 1, memory_heap::gpu_only, resource_usage::shader_resource), sd, resource_usage::shader_resource, &r[2]))
			if (!dev->create_resource_view(r[2], resource_usage::shader_resource, resource_view_desc(resource_view_type::texture_3d, f, 0, 1, 0, 1), &v[4])) v[4] = { 0 };
	}
	return true;
}

// ภาพจอตอนนี้ (ก่อนเอฟเฟกต์/เมนู) → ความชมพูครึ่งความละเอียด
bool pk_grab(command_queue *q, swapchain *sc, pk_img &out)
{
	device *const dev = sc->get_device();
	if (dev->get_api() != device_api::d3d11) return false;
	const resource bb = sc->get_current_back_buffer();
	if (bb.handle == 0) return false;
	const resource_desc d = dev->get_resource_desc(bb);
	if (d.type != resource_type::texture_2d || d.texture.samples > 1 || d.texture.width < 64 || d.texture.height < 64) return false;
	const format f = format_to_default_typed(d.texture.format, 0);
	const int kind = (f == format::r8g8b8a8_unorm) ? 0 : (f == format::b8g8r8a8_unorm || f == format::b8g8r8x8_unorm) ? 1 : f == format::r10g10b10a2_unorm ? 2 : -1;
	g_pk.fmt = int(d.texture.format);
	if (kind < 0) return false;
	if (g_pkStage.handle == 0 || g_pkStageW != d.texture.width || g_pkStageH != d.texture.height || g_pkStageF != d.texture.format) {
		self_scope self;
		if (g_pkStage.handle != 0) dev->destroy_resource(g_pkStage);
		g_pkStage = { 0 };
		if (!dev->create_resource(resource_desc(d.texture.width, d.texture.height, 1, 1, d.texture.format, 1, memory_heap::gpu_to_cpu, resource_usage::copy_dest), nullptr, resource_usage::copy_dest, &g_pkStage)) { g_pkStage = { 0 }; return false; }
		g_pkStageW = d.texture.width; g_pkStageH = d.texture.height; g_pkStageF = d.texture.format;
	}
	{
		self_scope self;
		q->get_immediate_command_list()->copy_resource(bb, g_pkStage);
		q->flush_immediate_command_list();
	}
	subresource_data m = {};
	if (!dev->map_texture_region(g_pkStage, 0, nullptr, map_access::read_only, &m) || m.data == nullptr) return false;
	out.w = d.texture.width / 2; out.h = d.texture.height / 2;
	out.p.assign(size_t(out.w) * out.h, 0);
	out.l.assign(size_t(out.w) * out.h, 0);
	for (uint32_t y = 0; y < out.h; ++y) {
		const uint32_t *row = reinterpret_cast<const uint32_t *>(static_cast<const uint8_t *>(m.data) + size_t(y * 2) * m.row_pitch);
		int16_t *o = &out.p[size_t(y) * out.w];
		for (uint32_t x = 0; x < out.w; ++x) {
			const uint32_t c = row[x * 2];
			int r, g, b;
			if (kind == 2) { r = int(c & 1023) >> 2; g = int((c >> 10) & 1023) >> 2; b = int((c >> 20) & 1023) >> 2; }
			else { r = int(c & 255); g = int((c >> 8) & 255); b = int((c >> 16) & 255); if (kind == 1) std::swap(r, b); }
			o[x] = int16_t((r + b) / 2 - g);
			out.l[size_t(y) * out.w + x] = uint8_t((r + g + b) / 3);
		}
	}
	dev->unmap_texture_region(g_pkStage, 0);
	return true;
}

// 4.20.90 จุดนี้เป็นของรูปที่สลับ: ตอนชมพู "ชมพูกว่า" ตอนเขียวชัด (เทียบสองเฟรมติดกัน ไม่ใช้ภาพก่อนหน้า → กลางคืน/ที่มืดก็เห็น)
// 4.20.91 + ความสว่างต่างกันชัด: รูปเมฆของ GTA เป็นแค่ความหนาเมฆ สลับแล้วเมฆหนาขึ้น/หายไป (ขาว/เทา ไม่เป็นชมพู) → เดิมหาเมฆไม่เจอ
inline bool pk_px(const pk_img &a, const pk_img &b, size_t i)
{
	if (a.p[i] - b.p[i] > 18) return true;
	return i < a.l.size() && i < b.l.size() && std::abs(int(a.l[i]) - int(b.l[i])) > 36;
}
// 4.20.94 เจ้าของ: กรอบเล็กแต่เส้นฟ้าไปล้อมของนอกกรอบ (ใบไม้ ป้าย HUD) = จุดที่ขยับเองระหว่างเฟรม (ลม คน แสงกระพริบ)
// → นับเฉพาะจุดที่ ชมพู→เขียว และ เขียว→ชมพู เปลี่ยนทั้งคู่ (ของที่ขยับเองแทบไม่ตรงจังหวะสองครั้ง)
inline bool pk_px3(const pk_img &a, const pk_img &b, const pk_img &c, size_t i)
{
	return pk_px(a, b, i) && pk_px(c, b, i);
}
// นับจุดที่เปลี่ยนในกรอบ / นอกกรอบ (สุ่มทุก 2 จุด) → สัดส่วน 0-1
bool pk_count(const pk_img &pa, const pk_img &pb, const pk_img &pc, float &in, float &out)
{
	in = out = 0;
	if (pa.w != pb.w || pa.h != pb.h || pa.w == 0 || pc.w != pb.w || pc.h != pb.h) return false;
	const int x0 = int(g_pk.box[0] * pa.w), x1 = int(g_pk.box[2] * pa.w), y0 = int(g_pk.box[1] * pa.h), y1 = int(g_pk.box[3] * pa.h);
	int ni = 0, no = 0, hi = 0, ho = 0;
	for (uint32_t y = 0; y < pa.h; y += 2)
		for (uint32_t x = 0; x < pa.w; x += 2) {
			const size_t i = size_t(y) * pa.w + x;
			const bool inside = int(x) >= x0 && int(x) < x1 && int(y) >= y0 && int(y) < y1;
			const bool h = pk_px3(pa, pb, pc, i);
			if (inside) { g_pk.maxd = std::max(g_pk.maxd, pa.p[i] - pb.p[i]); ++ni; hi += h; } else { ++no; ho += h; }
		}
	in = ni > 0 ? float(hi) / ni : 0; out = no > 0 ? float(ho) / no : 0;
	return true;
}

void pk_mask_start()
{
	g_pk.last = 0;
	pk_flash({ g_pk.hits[g_pk.sel].res });
	g_pkColor = 0; g_pk.sub = 0;
	g_pkOn = 1; g_pk.wait = 1; g_pk.phase = 3; g_pk.mask.clear();
}
void pk_next()
{
	if (g_pk.queue.empty() || g_pk.tests >= 200 || GetTickCount64() - g_pk.t0 > 25000 || g_pk.hits.size() >= 6) { // 4.20.98 120 → 200
		pk_flash({});
		auto &h = g_pk.hits;
		// ทั้งจอเปลี่ยน = รูปของเอฟเฟกต์ภาพ ไม่ใช่ของในเกม · 4.20.93 เดิมตัดที่ครึ่งจอ → ท้องฟ้า/เมฆ (กินพื้นที่ครึ่งจอขึ้นไป) โดนตัดทิ้งหมด หาไม่เจอ
		// 4.20.95 ภาพเจ้าของ: กรอบครึ่งจอบนท้องฟ้า หาไม่เจอ (ฟ้าเต็มจอ นอกกรอบก็เปลี่ยน >90% โดนตัด) → ไม่ตัดแล้ว ให้ไปอยู่ท้ายรายการ เจ้าของดูเส้นล้อมแล้วเลือกเอง
		auto wide = [](const pk_hit &x) { return x.out > .9f; };
		g_pk.wide = int(std::count_if(h.begin(), h.end(), wide));
		std::sort(h.begin(), h.end(), [&wide](const pk_hit &a, const pk_hit &b) { if (wide(a) != wide(b)) return !wide(a); return a.in - a.out > b.in - b.out; });
		// 4.20.94 ตัดของที่ติดกรอบมานิดเดียว (ในกรอบเปลี่ยนน้อยกว่านอกกรอบ และน้อยกว่าอันแรกมาก) = ของข้างนอกที่เผลอเข้ามา
		if (!h.empty()) { const float best = h[0].in; h.erase(std::remove_if(h.begin() + 1, h.end(), [best](const pk_hit &x) { return x.in < x.out && x.in < best * .2f; }), h.end()); }
		if (h.empty()) { pk_fail("ในกรอบนี้ไม่มีอะไรที่ตัวเสริมเปลี่ยนได้ ลองย่อกรอบให้คลุมแค่ของชิ้นนั้น หรือหันกล้องให้เห็นชัดขึ้น"); return; }
		g_pk.sel = 0;
		pk_mask_start();
		return;
	}
	size_t bi = 0;
	for (size_t i = 1; i < g_pk.queue.size(); ++i) if (g_pk.queue[i].first > g_pk.queue[bi].first) bi = i;
	g_pk.cur = std::move(g_pk.queue[bi].second);
	g_pk.queue.erase(g_pk.queue.begin() + bi);
	pk_flash(std::unordered_set<uint64_t>(g_pk.cur.begin(), g_pk.cur.end()));
	g_pkColor = 0; g_pk.sub = 0;
	g_pk.wait = 1; // เฟรมหน้าเกมวาดเป็นชมพู · อ่านจอเฟรมถัดไป (เผื่อภาพเบลอข้ามเฟรม)
}

void pk_start()
{
	pk_flash({});
	{ std::lock_guard<hmutex> ls(g_pkSeenMtx); g_pkSeen.clear(); }
	g_pk.hits.clear(); g_pk.mask.clear(); g_pk.queue.clear(); g_pk.msg = nullptr; g_pk.tests = 0; g_pk.maxd = 0; g_pk.cand = 0; g_pk.nohash = 0; g_pk.wide = 0; g_pkBinds = 0;
	g_pk.phase = 1; g_pk.wait = 2;
	g_pk.t0 = GetTickCount64(); g_pk.last = 0; g_pk.slowN = 0;
	g_pkOn = 2;
}

void pk_tick(command_queue *q, swapchain *sc)
{
	if (g_pk.phase < 1 || g_pk.phase > 3) return;
	{ // 4.21.30 ห้ามทำให้เกมค้าง: เฟรมช้าเกินครึ่งวินาทีหลายครั้ง = เลิกหาเอง
		const uint64_t now = GetTickCount64();
		if (g_pk.last != 0 && now - g_pk.last > 500 && ++g_pk.slowN >= 4) { pk_fail("หยุดหาให้แล้วเพราะเกมช้าลงมาก ลองใหม่ตอนอยู่ที่โล่ง ๆ คนน้อย ๆ"); return; }
		g_pk.last = now;
	}
	if (g_pk.wait > 0) { --g_pk.wait; return; }
	if (!pink_make(sc->get_device())) { pk_fail("เครื่องนี้ใช้กรอบจดรูปไม่ได้"); return; }
	pk_img img;
	if (!pk_grab(q, sc, img)) { pk_fail("เครื่องนี้ใช้กรอบจดรูปไม่ได้ (อ่านภาพจอไม่ได้)"); return; }
	if (g_pk.phase == 1) {
		g_pk.base = std::move(img);
		std::vector<uint64_t> cand;
		{ std::lock_guard<hmutex> ls(g_pkSeenMtx); cand.assign(g_pkSeen.begin(), g_pkSeen.end()); g_pkSeen.clear(); }
		// 4.20.98 ภาพเจ้าของ (กลางคืน): ลองครบ 120 ครั้งแต่ "ไม่มีรหัส 22" = เสียเวลาไปกับรูปเงา/แสง/จอที่เกมวาดเอง (ไม่ใช่รูปพื้นผิว จดไม่ได้) → เหลือแค่รูปที่มีรหัส
		{ std::shared_lock<hshared> lp(g_pkMtx); cand.erase(std::remove_if(cand.begin(), cand.end(), [](uint64_t r) { return g_resHash.count(r) == 0; }), cand.end()); }
		g_pkOn = 1;
		if (cand.empty()) { pk_fail("ยังไม่เห็นเกมวาดรูปไหนเลย ลองกดหาอีกครั้ง"); return; }
		std::sort(cand.begin(), cand.end());
		g_pk.cand = int(cand.size());
		g_pk.queue.emplace_back(1e9f, std::move(cand));
		g_pk.phase = 2;
		pk_next();
		return;
	}
	if (g_pk.sub == 0) { // ได้ภาพตอนชมพูแล้ว → สลับเป็นเขียว อ่านอีกรอบ
		g_pk.a = std::move(img); g_pk.sub = 1; g_pkColor = 1; g_pk.wait = 1;
		return;
	}
	if (g_pk.sub == 1) { // ได้ภาพตอนเขียว → กลับเป็นชมพู อ่านรอบที่ 3
		g_pk.b = std::move(img); g_pk.sub = 2; g_pkColor = 0; g_pk.wait = 1;
		return;
	}
	g_pk.sub = 0; g_pkColor = 0;
	float in = 0, out = 0;
	if (!pk_count(g_pk.a, g_pk.b, img, in, out)) { pk_fail("ขนาดจอเปลี่ยนระหว่างหา ลองใหม่"); return; }
	if (g_pk.phase == 2) {
		++g_pk.tests;
		if (in >= .004f) {
			if (g_pk.cur.size() == 1) {
				uint64_t hash = 0;
				{ std::shared_lock<hshared> lp(g_pkMtx); auto it = g_resHash.find(g_pk.cur[0]); if (it != g_resHash.end()) hash = it->second; }
				if (hash != 0) g_pk.hits.push_back(pk_hit{ g_pk.cur[0], hash, in, out }); else ++g_pk.nohash;
			} else {
				const size_t half = g_pk.cur.size() / 2;
				g_pk.queue.emplace_back(in, std::vector<uint64_t>(g_pk.cur.begin(), g_pk.cur.begin() + half));
				g_pk.queue.emplace_back(in, std::vector<uint64_t>(g_pk.cur.begin() + half, g_pk.cur.end()));
			}
		}
		pk_next();
		return;
	}
	// phase 3: ทำเส้นล้อมของรูปที่เลือก (ทั้งจอ ช่องละ 8x8 จุดครึ่งความละเอียด = 16 px)
	const pk_img &pa = g_pk.a, &pb = g_pk.b;
	g_pk.mw = (img.w + 7) / 8; g_pk.mh = (img.h + 7) / 8; g_pk.fw = img.w * 2; g_pk.fh = img.h * 2;
	g_pk.mask.assign(size_t(g_pk.mw) * g_pk.mh, 0);
	std::vector<uint16_t> cnt(g_pk.mask.size(), 0);
	for (uint32_t y = 0; y < img.h; ++y)
		for (uint32_t x = 0; x < img.w; ++x) {
			const size_t i = size_t(y) * img.w + x;
			if (pk_px3(pa, pb, img, i)) ++cnt[size_t(y / 8) * g_pk.mw + x / 8];
		}
	for (size_t i = 0; i < cnt.size(); ++i) g_pk.mask[i] = cnt[i] >= 6;
	g_pk.hits[g_pk.sel].in = in; g_pk.hits[g_pk.sel].out = out;
	pk_flash({});
	g_pk.phase = 4;
}

void changed();
void on_present(command_queue *queue, swapchain *sc, const rect *, const rect *, uint32_t, const rect *)
{
	if (t_hold != 0) return;
	zc_init();
	stat_tick();
	gone_drain();
	std::lock_guard<hmutex> lock(g_mtx);
	if (g_overlayTick == g_seenTick) {
		if (g_flash != 0) { g_flash = 0; ++g_gen; }
		if (g_pk.phase >= 1 && g_pk.phase <= 4 && g_pkTest != 1) { // 4.20.89 ปิดเมนู = เลิกหา (กล้องขยับแล้ว ผลเดิมใช้ไม่ได้)
			const bool busy = g_pk.phase <= 3;
			pk_fail(busy ? "ปิดเมนูระหว่างหา ลองกดหาใหม่" : nullptr);
		}
	}
	g_seenTick = g_overlayTick;
	if (g_pkTest < 0) {
		char e[96] = {};
		g_pkTest = GetEnvironmentVariableA("ZAN_PICKTEST", e, sizeof(e)) > 0 && sscanf_s(e, "%f,%f,%f,%f", &g_pk.box[0], &g_pk.box[1], &g_pk.box[2], &g_pk.box[3]) == 4 ? 1 : 0;
	}
	{ // ทดสอบบน CI: ZAN_PICKOPEN=1 เปิดกรอบเองที่เฟรม 200 (ลากด้วยเมาส์จริง) แล้วจดตำแหน่งกรอบ
		static int po = -1, fr = 0;
		if (po < 0) { char e[8]; po = GetEnvironmentVariableA("ZAN_PICKOPEN", e, sizeof(e)) > 0 && GetEnvironmentVariableA("ZAN_SLIDETEST", nullptr, 0) == 0; }
		if (po == 1 && ++fr == 200) g_pk.phase = 5;
		if (po == 1 && fr > 200 && fr % 50 == 0) { FILE *f = nullptr; if (fopen_s(&f, "Zan_Box.txt", "a") == 0 && f != nullptr) { fprintf(f, "box %d %d %.3f %.3f %.3f %.3f overlay=%llu\n", fr, g_pk.phase, g_pk.box[0], g_pk.box[1], g_pk.box[2], g_pk.box[3], (unsigned long long)g_overlayTick); fclose(f); } }
	}
	if (g_pkTest == 1) {
		static uint64_t fr = 0;
		if (++fr == 300) pk_start();
		else if (fr > 300 && (g_pk.phase == 4 || g_pk.phase == 5)) {
			int cells = 0, x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1;
			for (uint32_t y = 0; y < g_pk.mh; ++y) for (uint32_t x = 0; x < g_pk.mw; ++x) if (g_pk.mask.size() == size_t(g_pk.mw) * g_pk.mh && g_pk.mask[size_t(y) * g_pk.mw + x]) { ++cells; x0 = std::min(x0, int(x * 16)); y0 = std::min(y0, int(y * 16)); x1 = std::max(x1, int(x * 16 + 16)); y1 = std::max(y1, int(y * 16 + 16)); }
			FILE *f = nullptr;
			if (fopen_s(&f, "Zan_Pick.txt", "w") == 0 && f != nullptr) {
				const pk_hit h = g_pk.hits.empty() ? pk_hit{ 0, 0, 0, 0 } : g_pk.hits[0];
				fprintf(f, "pick phase=%d hits=%d hash=%016llX in=%.3f out=%.3f cells=%d box=%d,%d,%d,%d tests=%d frames=%llu cand=%d binds=%u maxd=%d fmt=%d pink=%d,%d,%d msg=%s\n", g_pk.phase, int(g_pk.hits.size()), (unsigned long long)h.hash, h.in, h.out, cells, x0, y0, x1, y1, g_pk.tests, (unsigned long long)(fr - 300), g_pk.cand, g_pkBinds.load(), g_pk.maxd, g_pk.fmt, int(g_pinkView[0][0].handle != 0), int(g_pinkView[1][0].handle != 0), int(g_pinkView[0][2].handle != 0), g_pk.msg ? "fail" : "-");
				fclose(f);
			}
			g_pkTest = 2;
		}
	}
	{ static int dt = -1, fr = 0; if (dt < 0) { char e[8]; dt = GetEnvironmentVariableA("ZAN_DARKTEST", e, sizeof(e)) > 0; } if (dt == 1 && ++fr == 500) { g_roadDark = .6f; changed(); } } // 4.21.07 ทดสอบบน CI: เลื่อนความเข้มระหว่างเล่น
	pk_tick(queue, sc);
	if (g_pkRestore.load() && g_pkOn.load() == 0 && GetTickCount64() - g_pkRestoreAt > 5000) { g_pkRestore = false; g_pkRecOn = false; pk_rec_clear(); } // รายการคำสั่งที่ไม่วาดอีกแล้ว ไม่ต้องรอ
	auto_mark_tick();
	pr_tick();
	fetch_tick(sc->get_device(), queue);
	diag_tick();
	collect_save();
	{ static uint64_t lastSave = 0; const uint64_t nowS = GetTickCount64(); if (g_marksDirty && nowS - lastSave > 5000) { lastSave = nowS; g_marksDirty = false; marks_save(); } }
	{ static uint64_t aurAt = 0; const uint64_t nw = GetTickCount64(); if (g_world && aurora_style(11, g_style[11]) && nw - aurAt >= AUR_MS) { aurAt = nw; g_auroraPh = (g_auroraPh + 1) % AUR_N; for (auto &e : g_orig) if (e.second->k == 11) { e.second->gen = 0; g_scan = true; } } } // 4.21.00 ออโรร่าไหลช้า ๆ
	if (!g_scan && g_doneGen == g_gen) return;
	device *const dev = sc->get_device();
	const auto t0 = std::chrono::steady_clock::now();
	bool more = false;
	for (auto &e : g_orig) {
		orig_tex &o = *e.second;
		if (o.gen == g_gen) continue;
		// ต่อเฟรมทำแค่ ~2 ms (สร้างรูปจากข้อมูลที่ทำเสร็จแล้ว) ที่เหลือเฟรมถัดไป → เกมไม่กระตุก
		if (std::chrono::steady_clock::now() - t0 > std::chrono::microseconds(1200)) { more = true; break; }
		style_req q;
		const uint64_t want = want_sig(o.hash, &q, true);
		o.k = int8_t(kind_of(o.hash));
		if (want == o.shown) { o.gen = g_gen; continue; }
		if (want == o.baked) { rep_drop(dev, o); o.shown = o.baked; o.gen = g_gen; continue; }
		std::shared_ptr<const sub_bufs> ready;
		if (q.k >= 0) { // 4.20.43 ทุกแบบ (ลาย Zan / สี / รูปเดิม) ทำในเธรดเบื้องหลัง ระหว่างนี้เห็นแบบเดิม → เกมไม่แลคตอนกดเปลี่ยน
			const uint64_t key = cache_key(o.hash, want, o.desc);
			ready = cache_get(key);
			if (!ready) {
				job_add(key, e.second, q);
				more = true;
				// 4.20.47 ลาย Zan ยังไม่เสร็จ → โชว์ภาพตัวอย่าง (สีของประเทศ) ก่อน เห็นผลแทบทันที แล้วค่อยสลับเป็นลายจริง
				const uint64_t pvSig = want ^ PV_TAG;
				style_req pv;
				if (q.surf == 0 || o.shown == pvSig || !preview_req(q, pv)) continue;
				const uint64_t pk = cache_key(o.hash, pvSig, o.desc);
				ready = cache_get(pk);
				if (!ready) { job_add(pk, e.second, pv, true); continue; }
				if (pvSig == o.baked) { rep_drop(dev, o); o.shown = o.baked; continue; }
				if (rep_swap(dev, o, *ready)) o.shown = pvSig;
				continue; // ยังไม่ตั้ง o.gen → เฟรมหลัง ๆ กลับมาดูว่าลายจริงเสร็จหรือยัง
			}
		} else { // สีชมพู (ชี้รูปในหน้าหารูป): รูปเดียว ทำเลย
			auto out = std::make_shared<sub_bufs>();
			style_subs(o.src(), q, o.hash, *out);
			ready = out;
		}
		o.gen = g_gen;
		if (rep_swap(dev, o, *ready)) o.shown = want;
	}
	g_scan = more;
	if (!more) g_doneGen = g_gen;
	if (more && g_frameNo % 30 != 0) return;
	g_live = 0; g_liveRep = 0;
	for (auto &e : g_orig) if (kind_of(e.second->hash) > 0) { ++g_live; if (e.second->rep.handle != 0) ++g_liveRep; }
}

void orig_forget(device *dev, uint64_t handle) // เรียกตอนถือ g_mtx
{
	auto it = g_orig.find(handle);
	if (it == g_orig.end()) return;
	orig_tex &o = *it->second;
	rep_drop(dev, o);
	for (auto &v : o.views) g_viewOwner.erase(v.first.handle);
	if (o.road && !o.views.empty()) {
		std::unique_lock<hshared> l2(g_repMtx);
		for (auto &v : o.views) g_roadView.erase(v.first.handle);
		g_roadN = int(g_roadView.size());
	}
	if (!g_evView.empty()) { std::unique_lock<hshared> l2(g_repMtx); for (auto &v : o.views) g_evView.erase(v.first.handle); g_evN = int(g_evView.size()); }
	g_origBytes -= std::min(g_origBytes, o.bytes);
	g_orig.erase(it);
}

thread_local struct { uint32_t w = 0, h = 0; int left = 0; } t_road; // 4.20.68 รูปยางมะตอยล่าสุดของเธรดนี้ (หารูปความเงาที่ตามมา)

bool on_create_resource(device *dev, resource_desc &d, subresource_data *init, resource_usage)
{
	t_pre.ok = false; t_orig.reset();
	// 4.20.61 ปิดอยู่ก็เก็บต้นฉบับถนน/ต้นไม้ที่หาเจอ (ไม่แต่ง) ไม่งั้นเปิดทีหลังระหว่างเล่น รูปที่โหลดไปแล้วเปลี่ยนไม่ได้ = ถนนไม่ติด
	if (t_self || t_hold != 0 || init == nullptr || init->data == nullptr || !keep(dev, d)) return false;
	zc_init(); // 4.21.14 รู้ก่อนว่าลายไหนมีในเครื่อง
	const uint64_t hash = tex_qhash(d, init), oldHash = tex_hash(d, init[0]);
	const int cat = tex_guess(d, init[0]); // 4.20.41 เดาทุกรูป (อ่าน 256 จุด เร็ว) เพื่อหาถนนทั้งเมือง
	if (g_collect) collect_add(d, init, hash, cat); // 4.20.79 เก็บรูปให้ทีมงาน
	t_pre.painted = false; t_pre.leafy = false; t_pre.cls = cat == 3 || (d.texture.format >= format::bc5_typeless && d.texture.format <= format::bc5_snorm) ? 2 : cat == 5 ? 3 : 4;
	t_pre.ok = true; t_pre.hash = hash; t_pre.cat = cat; t_pre.sky = g_record && sky_guess(d, init[0]); t_pre.w = d.texture.width; t_pre.h = d.texture.height; t_pre.fmt = d.texture.format;
	const tkind t = tex_kind(d.texture.format);
	if (t == tkind::none) return false;
	const uint32_t levels = tex_levels(d), layers = tex_layers(d), n = levels * layers;
	src_set s; s.d = &d; s.levels = levels; s.layers = layers;
	size_t bytes = 0; bool full = true;
	for (uint32_t i = 0; i < n; ++i) {
		s.p.push_back(static_cast<const uint8_t *>(init[i].data)); s.rp.push_back(init[i].row_pitch);
		if (init[i].data == nullptr) full = false; else bytes += sub_size(d, init[i].row_pitch, i % levels);
	}
	style_req q; uint64_t sig; bool hold, gate, road, roadSet = false;
	if (t_pre.cls == 4 && full) t_pre.leafy = leaf_like(s, t); // 4.21.26
	const bool wallish = (cat == 0 || cat == 1) && full && wall_guess(s, t); // 4.21.07
	{
		std::lock_guard<hmutex> lock(g_mtx);
		if (!g_marks.empty() && !g_marks.count(hash)) { // 4.20.78 รูปที่จดด้วยรหัสเดิม → ย้ายเป็นรหัสใหม่ (บันทึกตอน present)
			auto om = g_marks.find(oldHash);
			if (om != g_marks.end()) { g_marks[hash] = om->second; g_markInfo[hash] = g_markInfo[oldHash]; g_marks.erase(om); g_markInfo.erase(oldHash); g_marksDirty = true; }
		}
		int autoKind = cat == 4 ? 1 : cat == 5 ? 3 : cat == 7 ? 8 : cat == 9 ? 9 : cat == 8 ? 2 : 0; // 4.20.46 + เส้นเลน ลูกศร ทางเดิน/คอนกรีต/อิฐ
		// 4.20.68 รูปความเงาของถนน (spec): เกมโหลดรูปชุดเดียวกันต่อกัน (ลาย / normal / ความเงา) → รูปไม่มีสีที่ตามหลังรูปยางมะตอยไม่เกิน 3 รูป ขนาดเท่ากันหรือครึ่ง/สองเท่า
		// เป็นการเดา ถ้าจับผิดรูป จดเป็น "ไม่ใช่" ได้ · ถนนเปียกส่วนสี (k1) ทำงานแม้หารูปความเงาไม่เจอ
		if (cat == 4) { t_road.left = 3; t_road.w = d.texture.width; t_road.h = d.texture.height; }
		else if (t_road.left > 0) {
			--t_road.left;
			const uint32_t w = d.texture.width, h = d.texture.height;
			const bool sizeOk = (w == t_road.w && h == t_road.h) || (w * 2 == t_road.w && h * 2 == t_road.h) || (w == t_road.w * 2 && h == t_road.h * 2);
			if (sizeOk && w >= 256) roadSet = true; // 4.21.07 ไม่เดาว่าเป็นความเงาแล้ว (pr_tick ดูจากการวาด) แค่เก็บต้นฉบับไว้ก่อน
		}
		// 4.21.07 รูปเดียวกันอีกขนาด (เล็กกว่าเกณฑ์ของตัวหา) ใช้ชนิดเดียวกัน → เก็บต้นฉบับด้วย ปรับความเข้มแล้วเปลี่ยนพร้อมกัน ไม่ค้างเป็นสีเก่า
		if (autoKind == 0) { auto ga = g_auto.find(hash); if (ga != g_auto.end()) autoKind = ga->second; }
		else if (g_auto.find(hash) == g_auto.end()) for (auto &e : g_orig) if (e.second->hash == hash) { e.second->gen = 0; g_scan = true; } // ขนาดเล็กโหลดมาก่อน
		if (autoKind != 0) g_auto[hash] = autoKind;
		const bool smallGrey = cat == 1 && (t == tkind::bc1 || t == tkind::bc23) && d.texture.width >= 128 && d.texture.height >= 128 && d.texture.width < 512 && d.texture.height < 512 && g_origBytes + bytes < g_origCap / 2;
		{ const int kn = kind_of(hash); if (kn == 1) t_pre.cls = 1; else if (wallish && autoKind == 0 && kn == 0 && g_marks.count(hash) == 0) t_pre.cls = 5; }
		sig = want_sig(hash, &q);
		const bool big = d.texture.width >= 512 && d.texture.height >= 512;
		// เก็บต้นฉบับ: รูปที่จด/ที่หาเจอเอง (เปลี่ยนแบบระหว่างเล่นได้) + รูปใหญ่ทุกรูปตอนเปิดหารูป (ชี้ดูสีชมพู/จดแล้วเปลี่ยนทันที)
		// รูปที่ต้องเปลี่ยนอยู่แล้ว (sig) ได้เกินอีกครึ่ง ไม่งั้นลาย Zan ที่ยังไม่ได้ทำจะค้างเป็นรูปเดิม
		const size_t cap = sig != 0 || autoKind != 0 ? g_origCap + g_origCap / 2 : g_origCap; // 4.20.45 ที่หาเจอเอง (ใบไม้ด้วย) ได้ที่ก่อน → เปลี่ยนสีครบทุกต้น
		// 4.20.66 ตอนจด เก็บรูปเล็กด้วย (ชี้แล้วขึ้นชมพูได้) แต่ใช้ได้แค่ 3/4 ของที่เก็บ เหลือที่ให้รูปใหญ่
		hold = full && ((listed(hash) && (kind_of(hash) > 0 || g_record)) || autoKind != 0 || smallGrey || ((roadSet || (wallish && g_style[6] > 0)) && g_origBytes + bytes < g_origCap / 4 * 3) || (g_record && cat != 3 && (big || g_origBytes + bytes < cap / 4 * 3))) && g_origBytes + bytes < cap;
		// 4.20.53 เดิม (4.20.51) กั้นยางมะตอยด้วย → ในเกมจริงถนนไม่เปลี่ยนเลย · ตอนนี้กั้นแค่ทางเดิน/คอนกรีต (กลุ่มที่หน้าตาคล้ายรูปเมฆ)
		road = !listed(hash) && autoKind == 1;
		// 4.20.62 ยางมะตอยก็กั้นด้วย: ไม่แต่งตอนโหลด สลับเฉพาะตอนเกมวาดพื้น (G-buffer) รูปเมฆที่หน้าตาคล้ายถนนเลยไม่โดน
		gate = !listed(hash) && autoKind == 2 && !g_exact; // 4.20.75 ยางมะตอยไม่กั้นแล้ว (กั้นแล้วถนนไม่เปลี่ยนเลยในเกมจริง)
		if (gate) sig = 0;
		{ static const bool noHold = GetEnvironmentVariableA("ZAN_NOHOLD", nullptr, 0) > 0; if (noHold) { hold = false; sig = 0; } } // ทดสอบบน CI: ไม่เก็บต้นฉบับ ต้องดึงจากการ์ดจอ
	}
	if (!hold && sig == 0) return false;
	std::shared_ptr<orig_tex> o;
	if (hold) {
		o = std::make_shared<orig_tex>();
		o->desc = d; o->levels = levels; o->layers = layers; o->hash = hash; o->bytes = bytes; o->gate = gate; o->road = road;
		o->data.resize(n); o->rp = s.rp;
		for (uint32_t i = 0; i < n; ++i) o->data[i].assign(s.p[i], s.p[i] + sub_size(d, s.rp[i], i % levels));
	}
	bool baked = false;
	if (sig != 0) {
		// 4.20.42 ลายของ Zan: ใช้เฉพาะที่ทำเสร็จแล้ว (จำไว้จากรอบก่อน) ไม่ทำตอนนี้ ไม่งั้นเกมรอโหลดนาน
		// ยังไม่มี = เกมใช้รูปเดิมไปก่อน แล้วเธรดเบื้องหลังทำให้ สลับให้ทีหลัง (ไม่กี่วินาที)
		std::shared_ptr<const sub_bufs> ready;
		sub_bufs out;
		zc_init();
		ready = cache_get(cache_key(hash, sig, d), true); // 4.21.14 เคยทำไว้ = มีในเครื่อง ใส่ลายจริงตอนโหลดเลย
		if (!ready && ((q.surf == 0 && q.hd <= 0) || q.surf == zclean::SURF_JUNK || q.surf == zclean::SURF_SPECK)) { style_subs(s, q, hash, out); } // แบบสี: เร็ว ทำตอนโหลดได้ (HD ช้า ทำเบื้องหลัง)
		else if (!ready) { // 4.20.47 ลาย Zan ยังไม่มี → ใส่ภาพตัวอย่าง (สีของประเทศ) ตอนโหลดเลย ไม่เห็นถนนเดิมโผล่ แล้วค่อยสลับเป็นลายจริง
			style_req pv; bool okp;
			{ std::lock_guard<hmutex> lock(g_mtx); okp = preview_req(q, pv); }
			if (okp) { style_subs(s, pv, hash, out); sig ^= PV_TAG; }
		}
		if (ready) t_keepRef = ready; // ใช้ของที่จำไว้ตรง ๆ ไม่ต้องคัดลอก
		else { for (auto &v : out) t_keep.push_back(std::move(v)); }
		const size_t got = ready ? ready->size() : out.size();
		if (got == n) {
			for (uint32_t i = 0; i < n; ++i) {
				const std::vector<uint8_t> &v = ready ? (*ready)[i] : t_keep[t_keep.size() - n + i];
				if (v.empty()) continue;
				init[i].data = const_cast<uint8_t *>(v.data());
			}
			baked = true;
			if (o) o->baked = o->shown = sig;
		}
	}
	t_orig = o; t_pre.painted = baked;
	return baked;
}

void add_tex(resource res, const resource_desc &d, uint64_t hash, int cat, bool sky)
{
	std::lock_guard<hmutex> lock(g_mtx);
	tex_info &t = g_tex[res.handle];
	t.cat = cat; t.sky = sky;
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
	t_keep.clear(); t_keepRef.reset(); // เกมสร้างรูปเสร็จแล้ว ปล่อยข้อมูลที่แต่งไว้
	const pre_info pre = t_pre;
	std::shared_ptr<orig_tex> o = std::move(t_orig);
	t_pre.ok = false; t_orig.reset();
	if (t_self || t_hold != 0) return;
	gone_drain(); // 4.21.19 ที่อยู่เดิมอาจเป็นรูปที่เพิ่งลบ
	const bool same = pre.ok && pre.w == d.texture.width && pre.h == d.texture.height && pre.fmt == d.texture.format;
	if (g_collect && same) collect_res(res.handle, pre.hash);
	if (same) { std::unique_lock<hshared> lp(g_pkMtx); g_resHash[res.handle] = pre.hash; } // 4.20.89 กรอบจดรูป
	if (same) { // 4.21.07
		std::unique_lock<hshared> l(g_prMtx);
		auto &p = g_prHash[pre.hash]; if (!p) { p = std::make_unique<pr_t>(); p->hash = pre.hash; }
		if (p->cls.load() != 1) p->cls = pre.cls;
		if (pre.leafy) p->leafy = true;
		g_prRes[res.handle] = p.get();
	}
	if (same && pre.painted && !o) { std::lock_guard<hmutex> lock(g_mtx); g_noFetch.insert(res.handle); }
	if (o && same) {
		std::lock_guard<hmutex> lock(g_mtx);
		orig_forget(dev, res.handle);
		o->gen = 0; g_scan = true;
		g_origBytes += o->bytes;
		g_orig[res.handle] = std::move(o);
	}
	if (!g_record || init == nullptr || init->data == nullptr || !keep(dev, d)) return;
	if (same) add_tex(res, d, pre.hash, pre.cat, pre.sky); // รหัสของรูปเดิม (ก่อนแต่ง)
	else add_tex(res, d, tex_qhash(d, init), tex_guess(d, init[0]), sky_guess(d, init[0]));
}

void on_init_resource_view(device *dev, resource res, resource_usage usage, const resource_view_desc &desc, resource_view view)
{
	if (t_self || t_hold != 0 || usage != resource_usage::shader_resource || res.handle == 0 || view.handle == 0) return;
	gone_drain();
	if (g_collect) collect_view(res.handle, view.handle);
	{ std::unique_lock<hshared> lp(g_pkMtx); g_pkView[view.handle] = pk_view{ res.handle, pk_slot(dev, res, desc), desc }; } // 4.20.93 ทุกรูป (รูปที่เกมใส่ข้อมูลทีหลังได้รหัสตอน update_texture)
	{ std::unique_lock<hshared> l(g_prMtx); auto p = g_prRes.find(res.handle); if (p != g_prRes.end()) g_prView[view.handle] = p->second; else g_prView.erase(view.handle); } // 4.21.07
	std::lock_guard<hmutex> lock(g_mtx);
	auto it = g_orig.find(res.handle);
	if (it == g_orig.end()) return;
	orig_tex &o = *it->second;
	o.views.emplace_back(view, desc);
	if (o.road) { std::unique_lock<hshared> l2(g_repMtx); g_roadView[view.handle] = o.hash; g_roadN = int(g_roadView.size()); }
	if (o.gate && g_autoMark && !listed(o.hash)) {
		auto &e = g_evHash[o.hash];
		if (!e) { e = std::make_shared<ev_t>(); e->hash = o.hash; auto a = g_auto.find(o.hash); e->kind = a != g_auto.end() ? a->second : 1; }
		std::unique_lock<hshared> l2(g_repMtx); g_evView[view.handle] = e; g_evN = int(g_evView.size());
	}
	g_viewOwner[view.handle] = res.handle;
	if (o.rep.handle != 0) { // มีรูปที่สลับให้อยู่แล้ว → มุมมองใหม่ก็สลับด้วย
		resource_view rv = { 0 };
		bool ok;
		{ self_scope self; ok = dev->create_resource_view(o.rep, resource_usage::shader_resource, desc, &rv); }
		if (ok) {
			o.repViews.emplace_back(view.handle, rv);
			std::unique_lock<hshared> l2(g_repMtx);
			g_viewRep[view.handle] = rep_ent{ rv, o.hash, o.gate };
			g_repN = int(g_viewRep.size());
		}
	}
}

void view_forget(device *dev, resource_view view)
{
	{ std::unique_lock<hshared> lp(g_pkMtx); g_pkView.erase(view.handle); }
	{ std::unique_lock<hshared> l(g_prMtx); g_prView.erase(view.handle); }
	std::lock_guard<hmutex> lock(g_mtx);
	auto it = g_viewOwner.find(view.handle);
	if (it == g_viewOwner.end()) return;
	auto oi = g_orig.find(it->second);
	g_viewOwner.erase(it);
	if (oi == g_orig.end()) return;
	orig_tex &o = *oi->second;
	o.views.erase(std::remove_if(o.views.begin(), o.views.end(), [&](const auto &v) { return v.first.handle == view.handle; }), o.views.end());
	if (o.road) { std::unique_lock<hshared> l2(g_repMtx); g_roadView.erase(view.handle); g_roadN = int(g_roadView.size()); }
	{ std::unique_lock<hshared> l2(g_repMtx); if (g_evView.erase(view.handle)) g_evN = int(g_evView.size()); }
	for (auto r = o.repViews.begin(); r != o.repViews.end();) {
		if (r->first != view.handle) { ++r; continue; }
		{
			std::unique_lock<hshared> l2(g_repMtx);
			g_viewRep.erase(r->first);
			g_repN = int(g_viewRep.size());
		}
		{ self_scope self; dev->destroy_resource_view(r->second); }
		r = o.repViews.erase(r);
	}
}

bool on_update_texture(device *dev, const subresource_data &data, resource dst, uint32_t sub, const subresource_box *box)
{
	if (t_self || t_hold != 0 || sub != 0 || data.data == nullptr) return false;
	gone_drain();
	bool known;
	{ std::shared_lock<hshared> lp(g_pkMtx); known = g_resHash.count(dst.handle) != 0; }
	if (known && !g_record) return false;
	const resource_desc d = dev->get_resource_desc(dst);
	if (!keep(dev, d)) return false;
	if (box != nullptr && (uint32_t(box->right - box->left) != d.texture.width || uint32_t(box->bottom - box->top) != d.texture.height)) return false;
	const uint64_t h = hash_mip(d) == 0 ? tex_hash(d, data) ^ 0x5A51ull : tex_hash(d, data); // อัปโหลดทีละชั้น: รูปเล็กได้รหัสใหม่ รูปใหญ่ใช้รหัสชั้นเต็ม
	if (!known) { std::unique_lock<hshared> lp(g_pkMtx); g_resHash.emplace(dst.handle, h); } // 4.20.93 กรอบจดรูปหารูปที่เกมใส่ข้อมูลทีหลังเจอ (เดิมไม่มีรหัส = ตัดทิ้ง)
	if (g_record) add_tex(dst, d, h, tex_guess(d, data), sky_guess(d, data));
	return false; // ไม่แก้อะไร
}

void res_forget(device *dev, resource res)
{
	if (g_collect) collect_forget(res.handle);
	{ std::unique_lock<hshared> lp(g_pkMtx); g_resHash.erase(res.handle); g_pkFlash.erase(res.handle); }
	{ std::unique_lock<hshared> l(g_prMtx); g_prRes.erase(res.handle); }
	std::lock_guard<hmutex> lock(g_mtx);
	g_noFetch.erase(res.handle);
	orig_forget(dev, res.handle);
	auto it = g_tex.find(res.handle);
	if (it == g_tex.end()) return;
	if (it->second.view.handle != 0) g_dead.push_back(it->second.view);
	g_tex.erase(it);
}

void gone_drain() // ลืมรูปที่จดไว้ (ต้องไม่ถือล็อกอะไรอยู่) · รูปที่กำลังลืมยังอยู่ในรายการจนเสร็จ is_gone เลยยังเห็น
{
	if (t_hold != 0 || g_goneN.load() == 0) return;
	std::lock_guard<hmutex> d(g_drainMtx);
	for (;;) {
		gone_t g;
		{ std::lock_guard<std::mutex> l(g_goneMtx); if (g_gone.empty()) return; g = g_gone.front(); }
		if (g.view) view_forget(g.dev, resource_view{ g.h }); else res_forget(g.dev, resource{ g.h });
		{ std::lock_guard<std::mutex> l(g_goneMtx); g_gone.pop_front(); --g_goneN; }
	}
}
// ไม่ดู t_self: รูปของเกมก็ถูกลบระหว่างคำสั่งของตัวเสริมได้ (เดิมข้ามไป = จำรูปที่ตายแล้วไว้) · รูปของตัวเสริมเองไม่อยู่ในรายการ ลืมแล้วไม่มีผล
void on_destroy_resource_view(device *dev, resource_view view)
{
	if (t_hold != 0) { gone_push(dev, view.handle, true); return; }
	view_forget(dev, view);
}
void on_destroy_resource(device *dev, resource res)
{
	if (t_hold != 0) { gone_push(dev, res.handle, false); return; }
	res_forget(dev, res);
}
void on_destroy_device(device *dev)
{
	worker_stop();
	if (t_hold != 0) return;
	std::lock_guard<hmutex> d(g_drainMtx);
	std::lock_guard<std::mutex> l(g_goneMtx);
	g_gone.erase(std::remove_if(g_gone.begin(), g_gone.end(), [dev](const gone_t &g) { return g.dev == dev; }), g_gone.end());
	g_goneN = int(g_gone.size());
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
	snprintf(v, sizeof(v), "%.3f", g_roadHue); reshade::set_config_value(nullptr, "ZAN", "RoadHue", v);
	snprintf(v, sizeof(v), "%.3f", g_lineHue); reshade::set_config_value(nullptr, "ZAN", "LineHue", v);
	snprintf(v, sizeof(v), "%.2f", g_walkDark); reshade::set_config_value(nullptr, "ZAN", "WalkDark", v);
	for (int i = 1; i < KIND_N; ++i) { if (cust_idx(i) == 0) continue; char c[48]; snprintf(k, sizeof(k), "Color%d", i); snprintf(c, sizeof(c), "%.3f %.3f %.3f", g_color[i][0], g_color[i][1], g_color[i][2]); reshade::set_config_value(nullptr, "ZAN", k, c); }
	snprintf(v, sizeof(v), "%.2f", g_hd); reshade::set_config_value(nullptr, "ZAN", "HD", v);
	snprintf(v, sizeof(v), "%.2f", g_wet); reshade::set_config_value(nullptr, "ZAN", "Wet", v);
}

// 4.20.67 ชุดของฉัน 3 ช่อง: เก็บทุกหมวดเป็นข้อความเดียว (คั่นช่องว่าง ReShade แยกจุลภาค) ใน ReShade.ini [ZAN] Set1-3
// "z1 <จำนวนหมวด> แบบ... roadDark walkDark hd สีR สีG สีB ... wet"
std::string set_text()
{
	std::string t = "z1 " + std::to_string(KIND_N);
	char b[64];
	for (int i = 1; i < KIND_N; ++i) t += " " + std::to_string(g_style[i]);
	snprintf(b, sizeof(b), " %.2f %.2f %.2f", g_roadDark, g_walkDark, g_hd); t += b;
	for (int i = 1; i < KIND_N; ++i) { snprintf(b, sizeof(b), " %.3f %.3f %.3f", g_color[i][0], g_color[i][1], g_color[i][2]); t += b; }
	snprintf(b, sizeof(b), " %.2f", g_wet); t += b; // 4.20.68 ต่อท้าย (ชุดเก่าไม่มี = คงค่าเดิม)
	return t;
}
int g_setHas[4] = { -1, -1, -1, -1 }; // อ่าน ini ครั้งเดียว (เมนูวาดทุกเฟรม)
bool set_has(int slot)
{
	if (g_setHas[slot] < 0) {
		char k[8], v[16]; size_t n = sizeof(v);
		snprintf(k, sizeof(k), "Set%d", slot);
		g_setHas[slot] = reshade::get_config_value(nullptr, "ZAN", k, v, &n) && n > 2 ? 1 : 0;
	}
	return g_setHas[slot] == 1;
}
void set_save(int slot) { char k[8]; snprintf(k, sizeof(k), "Set%d", slot); reshade::set_config_value(nullptr, "ZAN", k, set_text().c_str()); g_setHas[slot] = 1; }
bool set_load(int slot) // เรียกตอนถือ g_mtx · ช่องที่บันทึกจากรุ่นที่มีหมวดน้อยกว่า = หมวดที่ไม่มีคงค่าเดิม
{
	char k[8], v[2048]; size_t n = sizeof(v) - 1;
	snprintf(k, sizeof(k), "Set%d", slot);
	if (!reshade::get_config_value(nullptr, "ZAN", k, v, &n)) return false;
	n = std::min(n, sizeof(v) - 1);
	for (size_t j = 0; j < n; ++j) if (v[j] == 0 || v[j] == ',') v[j] = ' ';
	v[n] = 0;
	char *ctx = nullptr, *tok = strtok_s(v, " ", &ctx);
	if (tok == nullptr || strcmp(tok, "z1") != 0) return false;
	auto next = [&]() -> const char * { return strtok_s(nullptr, " ", &ctx); };
	const char *t = next(); if (!t) return false;
	const int kn = atoi(t);
	if (kn < 2 || kn > 64) return false;
	for (int i = 1; i < kn; ++i) { if (!(t = next())) return false; if (i < KIND_N) g_style[i] = std::max(0, std::min(atoi(t), KSTY[i].n - 1)); }
	float f3[3];
	for (float &f : f3) { if (!(t = next())) return false; f = float(atof(t)); }
	g_roadDark = std::max(-.5f, std::min(f3[0], .8f)); g_walkDark = std::max(-.5f, std::min(f3[1], .8f)); g_hd = clamp01(f3[2]);
	for (int i = 1; i < KIND_N; ++i) g_amount[i] = 1;
	for (int i = 1; i < kn; ++i) for (int c = 0; c < 3; ++c) { if (!(t = next())) return true; if (i < KIND_N) g_color[i][c] = clamp01(float(atof(t))); }
	if ((t = next())) g_wet = clamp01(float(atof(t)));
	return true;
}

// 4.20.61 สีเก่าเก็บเป็น "a,b,c" แล้ว ReShade แยกเป็นช่อง (อ่านกลับมาคั่นด้วย \0) → แปลงทั้ง , และ \0 เป็นช่องว่างก่อนอ่าน
bool parse3(char *v, size_t n, float c[3])
{
	n = std::min(n, size_t(31));
	for (size_t j = 0; j < n; ++j) if (v[j] == 0 || v[j] == ',') v[j] = ' ';
	v[n] = 0;
	return sscanf_s(v, "%f %f %f", &c[0], &c[1], &c[2]) == 3;
}

// 4.21.32 ก่อน 4.21.30 แตะหลอดไหนก็ตกไปซ้ายสุด (ReShade 6.9 ให้ตำแหน่งเมาส์ 0) แล้วค่านั้นถูกบันทึกค้างไว้
// → ครั้งแรกของรุ่นนี้: ค่าที่อยู่ซ้ายสุดพอดีกลับเป็นค่าปกติ ค่าอื่นไม่แตะ
bool slider_repair()
{
	static int r = -1;
	if (r < 0) { char v[8] = {}; size_t n = sizeof(v); r = reshade::get_config_value(nullptr, "ZAN", "SliderFix", v, &n) && v[0] == '1' ? 0 : 1; if (r == 1) reshade::set_config_value(nullptr, "ZAN", "SliderFix", "1"); }
	return r == 1;
}

void world_load()
{
	char k[24], v[32]; size_t n;
	n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "World", v, &n)) g_world = v[0] == '1';
	for (int i = 1; i < KIND_N; ++i) {
		snprintf(k, sizeof(k), "Style%d", i); n = sizeof(v);
		if (reshade::get_config_value(nullptr, "ZAN", k, v, &n)) g_style[i] = std::max(0, std::min(atoi(v), KSTY[i].n - 1));
		else if (i == 8 || i == 9) g_style[i] = 9; // 4.20.96 ครั้งแรก: ขาวจั๊ว (เดิม 4.20.46 เหลืองทอง/ฟ้า)
		snprintf(k, sizeof(k), "Amount%d", i); n = sizeof(v);
		if (reshade::get_config_value(nullptr, "ZAN", k, v, &n)) g_amount[i] = clamp01(float(atof(v)));
	}
	n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "RoadDark", v, &n)) g_roadDark = std::max(-.5f, std::min(float(atof(v)), .8f));
	n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "RoadHue", v, &n)) g_roadHue = clamp01(float(atof(v)));
	n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "LineHue", v, &n)) g_lineHue = clamp01(float(atof(v)));
	lock_styles();
	n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "WalkDark", v, &n)) g_walkDark = std::max(-.5f, std::min(float(atof(v)), .8f));
	for (int i = 1; i < KIND_N; ++i) { if (cust_idx(i) == 0) continue; float c[3]; snprintf(k, sizeof(k), "Color%d", i); n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", k, v, &n) && parse3(v, n, c)) for (int j = 0; j < 3; ++j) g_color[i][j] = clamp01(c[j]); }
	n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "HD", v, &n)) g_hd = clamp01(float(atof(v)));
	n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "Wet", v, &n)) g_wet = clamp01(float(atof(v)));
	if (slider_repair()) {
		if (g_roadDark <= -.495f) { g_roadDark = 0; reshade::set_config_value(nullptr, "ZAN", "RoadDark", "0.00"); }
		if (g_walkDark <= -.495f) { g_walkDark = 0; reshade::set_config_value(nullptr, "ZAN", "WalkDark", "0.00"); }
	}
	lut_build();
}

void changed() // เรียกตอนถือ g_mtx · เฟรมถัดไปเปลี่ยนรูปในเกมให้เอง
{
	lock_styles(); // 4.20.97 ชุดสำเร็จ/บรรยากาศเลือกถนนประเทศ = ใช้ดำสนิทแทน · เส้นขาวจั๊วเสมอ
	lut_build(); world_save(); ++g_gen; g_changeAt = GetTickCount64();
	// 4.20.43 ทิ้งงานของแบบเก่าที่ยังไม่ได้ทำ (กดสลับหลายประเทศติด ๆ กัน → ทำแค่แบบล่าสุด ถนนขึ้นเร็ว)
	std::lock_guard<std::mutex> lock(g_cacheMtx);
	++g_styleGen;
	g_jobs.clear(); g_jobKeys.clear();
	g_jobsLeft = 0; g_jobsTotal = 0; g_jobsDone = 0;
}

// ปุ่มเลือกแบบ: เลือกอยู่ = สีทอง
// ===== 4.20.69 หน้าตัวเสริมแบบใหม่: แท็บตามหมวด · การ์ดต่อหมวด (ชื่อ + สถานะ + แบบ + สี) · สวิตช์เปิด/ปิด · หลอดโหลดแบบไฮเทค =====
// ReShade ไม่มีคำสั่งแบ่งชั้นวาด (ChannelsSplit) → พื้นการ์ดวาดก่อนด้วยความสูงที่จำไว้จากเฟรมก่อน
namespace zui {
// 4.21.30 ReShade 6.9: ImGui::GetIO() ให้ตำแหน่งเมาส์/ล้อเป็น 0 เสมอ (กรอบจดรูปลากไม่ได้) → ถามด้วยฟังก์ชัน ห้ามอ่าน io.Mouse* ตรง ๆ
inline ImVec2 mpos() { return ImGui::GetMousePos(); }
inline float mwheel() { int16_t d = 0; if (g_rt != nullptr) g_rt->get_mouse_cursor_position(nullptr, nullptr, &d); return float(d); }
// 4.20.86 ธีมพระอาทิตย์ตก (เจ้าของเลือกแบบ 8): ม่วงเข้มไล่ส้มชมพู · เมนูอยู่ด้านซ้าย
ImU32 SUN1 = IM_COL32(255, 94, 138, 255), SUN2 = IM_COL32(255, 179, 90, 255); // สีหลักสองสี (ตามธีมของโปรแกรม: [ZAN] UiA / UiB)
constexpr ImU32 CREAM = IM_COL32(255, 241, 232, 255), SUB = IM_COL32(201, 162, 184, 255), INK = IM_COL32(42, 10, 24, 255);
constexpr ImU32 GOLD = IM_COL32(255, 179, 90, 255), CYAN = IM_COL32(110, 200, 255, 255), GREEN = IM_COL32(110, 230, 150, 255), SKY = IM_COL32(150, 180, 255, 255),
	RED = IM_COL32(255, 96, 110, 255), PURPLE = IM_COL32(200, 140, 255, 255), AMBER = IM_COL32(255, 160, 80, 255), GREY = IM_COL32(190, 160, 180, 255);
inline ImU32 alpha(ImU32 c, int a) { return (c & ~IM_COL32_A_MASK) | (ImU32(a) << IM_COL32_A_SHIFT); }
inline ImVec4 v4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }
inline ImU32 mixc(ImU32 a, ImU32 b, float t)
{
	t = std::max(0.f, std::min(1.f, t));
	auto ch = [&](int s) { const int x = int((a >> s) & 255), y = int((b >> s) & 255); return ImU32(x + (y - x) * t + .5f) << s; };
	return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | ch(IM_COL32_A_SHIFT);
}
// สี่เหลี่ยมมุมมนไล่สีซ้าย→ขวา · 4.20.88: ห้ามแก้สีจุดยอดใน VtxBuffer (ใน ReShade จริงไม่มีผล ออกมาเป็นสีขาวล้วน)
// ใช้ ปลายซ้ายมุมมนสี c0 + กลางไล่สี (AddRectFilledMultiColor) + ปลายขวามุมมนสี c1 แทน
void grad_round(ImDrawList *dl, ImVec2 p, ImVec2 q, ImU32 c0, ImU32 c1, float r, ImDrawFlags f = 0)
{
	if ((f & ImDrawFlags_RoundCornersMask_) == 0) f |= ImDrawFlags_RoundCornersAll;
	const float w = q.x - p.x, h = q.y - p.y;
	if (w <= 0 || h <= 0) return;
	r = std::max(0.f, std::min(r, std::min(w * .5f, h * .5f) - 1.f));
	if (r < 1.f) { dl->AddRectFilledMultiColor(p, q, c0, c1, c1, c0); return; }
	const ImDrawFlags fl = f & (ImDrawFlags_RoundCornersTopLeft | ImDrawFlags_RoundCornersBottomLeft);
	const ImDrawFlags fr = f & (ImDrawFlags_RoundCornersTopRight | ImDrawFlags_RoundCornersBottomRight);
	dl->AddRectFilled(p, ImVec2(p.x + r, q.y), c0, fl ? r : 0.f, fl ? fl : ImDrawFlags_RoundCornersNone);
	dl->AddRectFilled(ImVec2(q.x - r, p.y), q, c1, fr ? r : 0.f, fr ? fr : ImDrawFlags_RoundCornersNone);
	// กลางวาดทับขอบปลายทั้งสองข้าง 1 px กันเส้นรอยต่อ
	dl->AddRectFilledMultiColor(ImVec2(p.x + r - 1.f, p.y), ImVec2(q.x - r + 1.f, q.y), c0, c1, c1, c0);
}
std::unordered_map<ImGuiID, float> g_cardH; // ความสูงการ์ดเฟรมก่อน
struct card_state { ImVec2 p; float w; ImU32 accent; ImGuiID id; } g_card;
constexpr float PAD = 12.f;

// เริ่มการ์ด: พื้นใสมุมมน + แสงสีจาง ๆ ด้านบน + จุดสี + ชื่อ + ป้ายสถานะชิดขวา
void card_begin(const char *title, ImU32 accent, const char *pill = nullptr, ImU32 pillCol = GREY)
{
	ImDrawList *dl = ImGui::GetWindowDrawList();
	g_card.p = ImGui::GetCursorScreenPos(); g_card.w = ImGui::GetContentRegionAvail().x; g_card.accent = accent; g_card.id = ImGui::GetID(title);
	const auto it = g_cardH.find(g_card.id);
	if (it != g_cardH.end()) {
		const ImVec2 p = g_card.p, q(p.x + g_card.w, p.y + it->second);
		dl->AddRectFilled(p, q, IM_COL32(255, 255, 255, 13), 14.f);
		grad_round(dl, ImVec2(p.x + 1, p.y + 1), ImVec2(q.x - 1, p.y + 30), alpha(accent, 34), alpha(accent, 0), 13.f, ImDrawFlags_RoundCornersTop);
		dl->AddRect(p, q, IM_COL32(255, 255, 255, 30), 14.f, 0, 1.f);
	}
	ImGui::Dummy(ImVec2(0, 4));
	ImGui::Indent(PAD + 2);
	const ImVec2 tp = ImGui::GetCursorScreenPos();
	const ImVec2 dc(tp.x + 5, tp.y + ImGui::GetFontSize() * .5f + 1);
	dl->AddCircleFilled(dc, 7.f, alpha(accent, 50), 16);
	dl->AddCircleFilled(dc, 4.f, accent, 16);
	ImGui::SetCursorScreenPos(ImVec2(tp.x + 17, tp.y));
	ImGui::PushStyleColor(ImGuiCol_Text, v4(CREAM));
	ImGui::TextUnformatted(title);
	ImGui::PopStyleColor();
	if (pill != nullptr && pill[0] != 0) {
		const ImVec2 ts = ImGui::CalcTextSize(pill);
		const float x = g_card.p.x + g_card.w - ts.x - PAD - 8, y = ImGui::GetItemRectMin().y;
		dl->AddRectFilled(ImVec2(x - 9, y - 2), ImVec2(x + ts.x + 9, y + ts.y + 2), alpha(pillCol, 32), 11.f);
		dl->AddRect(ImVec2(x - 9, y - 2), ImVec2(x + ts.x + 9, y + ts.y + 2), alpha(pillCol, 150), 11.f, 0, 1.f);
		dl->AddText(ImVec2(x, y), pillCol, pill);
	}
	ImGui::Dummy(ImVec2(0, 2));
}
void card_end()
{
	ImGui::Dummy(ImVec2(0, 5));
	ImGui::Unindent(PAD + 2);
	g_cardH[g_card.id] = ImGui::GetCursorScreenPos().y - g_card.p.y - ImGui::GetStyle().ItemSpacing.y;
	ImGui::Dummy(ImVec2(0, 4));
}
inline float row_w(float minus = 0) { return std::max(100.f, ImGui::GetContentRegionAvail().x - PAD - minus); }

// สวิตช์เปิด/ปิดแบบมือถือ (เลื่อนนุ่ม ๆ) · เปิด = ไล่สีชมพู→ส้ม
bool toggle(const char *id, bool *v)
{
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const ImVec2 p = ImGui::GetCursorScreenPos();
	const float h = 24.f, w = 48.f, r = h * .5f;
	const bool click = ImGui::InvisibleButton(id, ImVec2(w, h));
	if (click) *v = !*v;
	static std::unordered_map<ImGuiID, float> anim;
	float &a = anim[ImGui::GetID(id)];
	a += ((*v ? 1.f : 0.f) - a) * std::min(1.f, ImGui::GetIO().DeltaTime * 14.f);
	const ImU32 off = IM_COL32(80, 56, 86, 255);
	if (a > .05f) dl->AddRectFilled(ImVec2(p.x - 3, p.y - 3), ImVec2(p.x + w + 3, p.y + h + 3), alpha(SUN1, int(55 * a)), r + 3);
	grad_round(dl, p, ImVec2(p.x + w, p.y + h), mixc(off, SUN1, a), mixc(off, SUN2, a), r);
	const float kx = p.x + r + (w - h) * a;
	dl->AddCircleFilled(ImVec2(kx, p.y + r), r - 3, IM_COL32(255, 255, 255, 255), 20);
	if (ImGui::IsItemHovered()) ImGui::SetTooltip(*v ? "กดเพื่อปิด (ทุกอย่างกลับเป็นของเกม)" : "กดเพื่อเปิด");
	return click;
}

// ปุ่มแผ่น (ชุดประเทศ / บรรยากาศ): เลือกอยู่ = พื้นไล่สี
bool tile(const char *label, bool on, float w, ImU32 accent, float h = 32.f)
{
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + w, p.y + h);
	const bool click = ImGui::InvisibleButton(label, ImVec2(w, h));
	const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
	if (on) {
		dl->AddRectFilled(ImVec2(p.x - 2, p.y - 2), ImVec2(q.x + 2, q.y + 2), alpha(SUN1, 50), 12.f);
		grad_round(dl, p, q, SUN1, SUN2, 10.f);
	} else {
		dl->AddRectFilled(p, q, act ? IM_COL32(255, 255, 255, 40) : hov ? IM_COL32(255, 255, 255, 26) : IM_COL32(255, 255, 255, 12), 10.f);
		dl->AddRect(p, q, hov ? alpha(accent, 170) : IM_COL32(255, 255, 255, 30), 10.f, 0, 1.f);
	}
	const ImVec2 ts = ImGui::CalcTextSize(label);
	dl->AddText(ImVec2(p.x + (w - ts.x) * .5f, p.y + (h - ts.y) * .5f), on ? INK : CREAM, label);
	return click;
}

// ทดสอบบน CI (ZAN_SLIDETEST=1): เลื่อนหลอดทีละตัวมาให้เห็น จดตำแหน่งไว้ให้เมาส์จริงลาก แล้วจดค่าที่ได้ลง Zan_Slide.txt
struct slide_test { int on = -1, tab = 0, want = 0, n = 0, skip = 0, rest = 0, tick = 0; bool held = false; } g_sl;
inline bool sl_on() { if (g_sl.on < 0) g_sl.on = GetEnvironmentVariableA("ZAN_SLIDETEST", nullptr, 0) > 0; return g_sl.on == 1; }
void sl_log(const char *what, float a, float b, float c, float d) { FILE *f = nullptr; if (fopen_s(&f, "Zan_Slide.txt", "a") == 0 && f != nullptr) { const ImVec2 m = mpos(); fprintf(f, "%s %d %d %.1f %.1f %.1f %.4f\n", what, g_sl.tab, g_sl.want, a, b, c, d); if (g_sl.tick % 50 == 0 || what[0] == 'h') fprintf(f, "mouse %.0f %.0f down %d win %.0f %.0f %.0f %.0f scroll %.0f\n", m.x, m.y, int(ImGui::IsMouseDown(0)), ImGui::GetWindowPos().x, ImGui::GetWindowPos().y, ImGui::GetWindowSize().x, ImGui::GetWindowSize().y, ImGui::GetScrollY()); fclose(f); } }
void sl_mark(float x0, float x1, float cy, bool act, float v)
{
	if (!sl_on() || g_sl.n++ != g_sl.want || g_sl.skip > 0) return;
	ImGui::SetScrollHereY(.5f);
	if (act) { g_sl.held = true; g_sl.rest = 0; }
	else if (g_sl.held && ++g_sl.rest > 12) { sl_log("done", x0, x1, cy, v); g_sl.held = false; g_sl.rest = 0; ++g_sl.want; return; }
	if (++g_sl.tick % 10 == 0) sl_log(act ? "hold" : "sl", x0, x1, cy, v);
}
void sl_frame(int &tab)
{
	static const int T[] = { 1, 3, 7 };
	if (!sl_on() || g_sl.tab < 0) return;
	if (g_sl.tab == 0) { g_sl.tab = T[0]; g_sl.skip = 5; }
	else if (g_sl.skip > 0) --g_sl.skip;
	else if (g_sl.want >= g_sl.n) {
		int i = 0; while (i < 3 && T[i] != g_sl.tab) ++i;
		if (++i >= 3) { sl_log("end", 0, 0, 0, 0); g_sl.tab = -1; return; }
		g_sl.tab = T[i]; g_sl.want = 0; g_sl.skip = 5;
	}
	g_sl.n = 0; tab = g_sl.tab;
}

// แถบเลื่อน: รางมน เติมไล่สีถึงปุ่ม ปุ่มกลมขาวเรืองแสง ตัวเลขชิดขวา · คืน true ตอนค่าเปลี่ยน
bool slider(const char *id, int &v, int lo, int hi, const char *text)
{
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float tw = 46.f, w = std::max(60.f, row_w(tw + 6)), h = 22.f;
	const ImVec2 p = ImGui::GetCursorScreenPos();
	ImGui::InvisibleButton(id, ImVec2(w, h));
	const bool act = ImGui::IsItemActive(), hov = ImGui::IsItemHovered();
	const int old = v;
	const float x0 = p.x + 8, x1 = p.x + w - 8;
	if (act) {
		const float t = (mpos().x - x0) / std::max(1.f, x1 - x0);
		v = lo + int(lroundf(std::max(0.f, std::min(1.f, t)) * (hi - lo)));
	}
	const float t = hi > lo ? float(v - lo) / float(hi - lo) : 0.f, cy = p.y + h * .5f, kx = x0 + (x1 - x0) * t;
	sl_mark(x0, x1, cy, act, t);
	dl->AddRectFilled(ImVec2(x0, cy - 3), ImVec2(x1, cy + 3), IM_COL32(255, 255, 255, 22), 3.f);
	if (kx > x0 + 1) grad_round(dl, ImVec2(x0, cy - 3), ImVec2(kx, cy + 3), SUN1, SUN2, 3.f);
	dl->AddCircleFilled(ImVec2(kx, cy), act || hov ? 12.f : 10.f, alpha(SUN1, act ? 80 : 45), 20);
	dl->AddCircleFilled(ImVec2(kx, cy), 7.f, IM_COL32(255, 255, 255, 255), 20);
	const ImVec2 ts = ImGui::CalcTextSize(text);
	dl->AddText(ImVec2(p.x + w + 6 + tw - ts.x, cy - ts.y * .5f), CREAM, text);
	ImGui::SameLine(0, 0); ImGui::Dummy(ImVec2(tw + 6, h));
	return v != old;
}
} // namespace zui

// หลอดโหลด: รางใส เติมไล่สีชมพู→ส้ม แสงวิ่ง หัวหลอดเรืองแสง · เสร็จ = เขียว
void fancy_bar(float frac, bool done)
{
	using namespace zui;
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const ImVec2 p0 = ImGui::GetCursorScreenPos();
	const float w = ImGui::GetContentRegionAvail().x, h = 10.f, r = 5.f, t = float(ImGui::GetTime());
	ImGui::Dummy(ImVec2(w, h + 22));
	char pct[16]; snprintf(pct, sizeof(pct), "%d%%", int(frac * 100 + .5f));
	dl->AddText(p0, done ? GREEN : SUB, done ? "เปลี่ยนในเกมเสร็จแล้ว" : "กำลังเปลี่ยนในเกม");
	const ImVec2 ps = ImGui::CalcTextSize(pct);
	dl->AddText(ImVec2(p0.x + w - ps.x, p0.y), done ? GREEN : SUN2, pct);
	const ImVec2 p(p0.x, p0.y + 20), q(p0.x + w, p0.y + 20 + h);
	dl->AddRectFilled(p, q, IM_COL32(255, 255, 255, 20), r);
	const float fw = std::max(h, w * frac);
	const ImVec2 f(p.x + fw, q.y);
	dl->AddRectFilled(ImVec2(p.x - 1, p.y - 3), ImVec2(f.x + 1, q.y + 3), alpha(done ? GREEN : SUN1, 40), r + 3);
	grad_round(dl, p, f, done ? IM_COL32(40, 170, 100, 255) : SUN1, done ? GREEN : SUN2, r);
	dl->PushClipRect(p, f, true);
	const float sx = p.x + std::fmod(t * 220.f, fw + 160.f) - 80.f; // แสงวิ่ง
	dl->AddRectFilledMultiColor(ImVec2(sx - 40, p.y), ImVec2(sx, q.y), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 100), IM_COL32(255, 255, 255, 100), IM_COL32(255, 255, 255, 0));
	dl->AddRectFilledMultiColor(ImVec2(sx, p.y), ImVec2(sx + 40, q.y), IM_COL32(255, 255, 255, 100), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 100));
	dl->PopClipRect();
	if (!done) { const float pulse = .5f + .5f * std::sin(t * 7.f); dl->AddCircleFilled(ImVec2(f.x - 2, (p.y + q.y) * .5f), 7.f + 3.f * pulse, alpha(SUN2, int(60 + 60 * pulse)), 20); }
}

// สีตัวอย่างของแบบ (ช่องเลือกแบบ): ลาย Zan = สีพื้นของลาย · แบบสี = สีพื้นของหมวดผ่านสูตรของแบบ
void style_swatch(int k, int i, float &r, float &g, float &b)
{
	const style_set &s = KSTY[k].s[i];
	switch (k) {
	case 1: case 22: r = .33f; g = .33f; b = .34f; break;
	case 2: r = .56f; g = .54f; b = .50f; break;
	case 3: case 4: r = .24f; g = .44f; b = .15f; break;
	case 5: r = .36f; g = .26f; b = .18f; break;
	case 10: r = .80f; g = .82f; b = .88f; break;
	case 11: r = .07f; g = .07f; b = .15f; break;
	case 15: r = .16f; g = .32f; b = .42f; break;
	case 16: case 19: case 23: r = .95f; g = .78f; b = .45f; break;
	default: r = g = b = .55f; break;
	}
	if (s.surf >= 611 && s.surf <= 614) { const float *c = s.cust ? g_color[k] : &s.l.tr; r = c[0]; g = c[1]; b = c[2]; return; }
	if (zpave::is_walk(s.surf) || zpave::is_road(s.surf)) { const float *c = zpave::base_of(s.surf); r = c[0]; g = c[1]; b = c[2]; return; }
	if (s.surf > 0 && s.surf <= zroad::SURF_N) { const float *c = zroad::SURFS[s.surf - 1].base; r = c[0]; g = c[1]; b = c[2]; return; }
	if (s.surf > 100 && s.surf - 100 <= zroad::WALK_N) { const float *c = zroad::WALKS[s.surf - 101].base; r = c[0]; g = c[1]; b = c[2]; return; }
	if (s.surf == 401) { r = .90f; g = .92f; b = .96f; return; }
	if (s.surf == 402) { r = .78f; g = .44f; b = .16f; return; }
	if (s.surf >= 201 && s.surf <= 207) { // 4.20.87 เมฆแต่ละแบบมีสีของตัวเอง
		static const float C[7][3] = { { .86f, .90f, .97f }, { .90f, .90f, .93f }, { .45f, .48f, .56f }, { .96f, .78f, .48f }, { .98f, .66f, .62f }, { .97f, .97f, .99f }, { .70f, .75f, .86f } };
		r = C[s.surf - 201][0]; g = C[s.surf - 201][1]; b = C[s.surf - 201][2]; return;
	}
	if (s.surf >= 301 && s.surf <= 303) { static const float C[3][3] = { { .17f, .15f, .32f }, { .28f, .12f, .36f }, { .10f, .11f, .24f } }; r = C[s.surf - 301][0]; g = C[s.surf - 301][1]; b = C[s.surf - 301][2]; return; }
	if (s.surf == 304 || s.surf == 305) { r = .10f; g = .45f; b = .38f; return; }
	if (s.surf == 701) { r = .90f; g = .60f; b = .72f; return; }
	if (s.surf == 702) { r = .82f; g = .38f; b = .14f; return; }
	if (s.cust) { r = g_color[k][0]; g = g_color[k][1]; b = g_color[k][2]; return; }
	look_apply(s.l, 1.f, 0.f, r, g, b);
	r = std::max(0.f, std::min(1.f, r)); g = std::max(0.f, std::min(1.f, g)); b = std::max(0.f, std::min(1.f, b));
}

// 4.21.04 ลายย่อในช่องเลือกแบบ (วาดเส้นร่องให้เห็นว่าเป็นอิฐแบบไหน)
void pave_lines(ImDrawList *dl, int s, const ImVec2 &a, const ImVec2 &b)
{
	const ImU32 c = s == 515 ? IM_COL32(225, 215, 205, 120) : IM_COL32(0, 0, 0, 95);
	auto bond = [&](float w, float h, float off, float wave) {
		int r = 0;
		for (float y = a.y; y < b.y; y += h, ++r) {
			for (float x = a.x; x < b.x; x += 6) dl->AddLine(ImVec2(x, y + wave * std::sin((x - a.x) * .35f)), ImVec2(x + 6, y + wave * std::sin((x + 6 - a.x) * .35f)), c);
			for (float x = a.x + (r % 2 ? off * w : 0); x < b.x; x += w) dl->AddLine(ImVec2(x, y + wave * std::sin((x - a.x) * .35f)), ImVec2(x, y + h + wave * std::sin((x - a.x) * .35f)), c);
		}
	};
	if (s == 511 || s == 525) bond(34, 17, 0, 0);
	else if (s == 514) bond(26, 11.5f, .5f, 0);
	else if (s == 515) bond(15, 7, .5f, 0);
	else if (s == 517) bond(18, 9, .5f, 2.f);
	else if (s == 518 || s == 526) bond(s == 526 ? 11.f : 17.f, 8.5f, .5f, 0);
	else if (s == 516) {
		int r = 0;
		for (float y = a.y; y < b.y; y += 12, ++r) { int i = r; for (float x = a.x; x < b.x; x += 12, ++i) { dl->AddRect(ImVec2(x, y), ImVec2(x + 12, y + 12), c); if (i % 2) dl->AddLine(ImVec2(x + 6, y), ImVec2(x + 6, y + 12), c); else dl->AddLine(ImVec2(x, y + 6), ImVec2(x + 12, y + 6), c); } }
	} else { // หกเหลี่ยม / หิน / กรวด
		const float R = s == 519 ? 3.2f : 7.f, w = R * 1.732f; uint32_t m = 7u; int r = 0;
		for (float y = a.y; y < b.y + R; y += R * 1.5f, ++r) for (float x = a.x + (r % 2 ? w * .5f : 0); x < b.x + w; x += w) {
			ImVec2 p[6]; for (int i = 0; i < 6; ++i) { float j = 0; if (s != 512) { m = m * 1664525u + 1013904223u; j = (float((m >> 9) % 100) / 100.f - .5f) * R * .5f; } p[i] = ImVec2(x + std::cos(.5236f + i * 1.0472f) * R + j, y + std::sin(.5236f + i * 1.0472f) * R - j); }
			for (int i = 0; i < 3; ++i) dl->AddLine(p[i], p[i + 1], c);
		}
	}
}

// ช่องเลือกแบบเป็นตาราง: รูปสีตัวอย่าง + ชื่อ · เลือกอยู่ = ขอบไล่สีเรืองแสง (แทนรายการเลื่อนแบบเดิม)
bool style_tiles(int k)
{
	using namespace zui;
	bool ch = false;
	ImGui::PushID(k);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	// 4.21.04 ถนน: ต้นฉบับ + ผิวของ Zan (14-20) · ทางเดิน: ลายปูใหม่ขึ้นก่อน
	int ord[40], n = 0; ord[n++] = 0;
	if (k == 1) for (int i = ROAD_CLEAN; i <= ROAD_LAST; ++i) ord[n++] = i;
	else { if (k == 2) for (int i = 15; i < KSTY[k].n; ++i) ord[n++] = i; for (int i = 1; i < (k == 2 ? 15 : KSTY[k].n); ++i) ord[n++] = i; }
	const float avail = row_w(), gap = 8.f;
	const int per = std::max(2, std::min(5, int((avail + gap) / (96.f + gap))));
	const float tw = (avail - gap * (per - 1)) / per, sh = 34.f, lh = ImGui::GetFontSize() + 8.f;
	for (int oi = 0; oi < n; ++oi) {
		const int i = ord[oi];
		if (oi % per != 0) ImGui::SameLine(0, gap);
		ImGui::PushID(i);
		const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + tw, p.y + sh + lh);
		if (ImGui::InvisibleButton("##t", ImVec2(tw, sh + lh)) && g_style[k] != i) { g_style[k] = i; ch = true; }
		const bool on = g_style[k] == i, hov = ImGui::IsItemHovered();
		if (hov) ImGui::SetTooltip("%s", KSTY[k].s[i].name);
		if (on) dl->AddRectFilled(ImVec2(p.x - 3, p.y - 3), ImVec2(q.x + 3, q.y + 3), alpha(SUN1, 45), 12.f);
		dl->AddRectFilled(p, q, on ? IM_COL32(255, 255, 255, 26) : hov ? IM_COL32(255, 255, 255, 20) : IM_COL32(255, 255, 255, 10), 10.f);
		float r, g, b; style_swatch(k, i, r, g, b);
		const ImU32 c = ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, 1));
		const ImVec2 sa(p.x + 1, p.y + 1), sz(q.x - 1, p.y + sh);
		dl->AddRectFilled(sa, sz, c, 9.f, ImDrawFlags_RoundCornersTop);
		dl->PushClipRect(sa, sz, true);
		if (zpave::is_walk(KSTY[k].s[i].surf) || KSTY[k].s[i].surf >= 525) pave_lines(dl, KSTY[k].s[i].surf, sa, sz);
		else if (k == 2) { // ทางเดิน: ลายแผ่นกระเบื้อง
			for (float x = sa.x + 12; x < sz.x; x += 12) dl->AddLine(ImVec2(x, sa.y), ImVec2(x, sz.y), IM_COL32(0, 0, 0, 40));
			for (float y = sa.y + 9; y < sz.y; y += 9) dl->AddLine(ImVec2(sa.x, y), ImVec2(sz.x, y), IM_COL32(0, 0, 0, 40));
		} else { // อื่น ๆ: เม็ดลายสุ่มแบบคงที่
			uint32_t s = 2166136261u ^ uint32_t(k * 131 + i * 7);
			for (int d = 0; d < 26; ++d) {
				s = s * 1664525u + 1013904223u; const float x = sa.x + (s >> 8) % 1000 / 1000.f * (sz.x - sa.x);
				s = s * 1664525u + 1013904223u; const float y = sa.y + (s >> 8) % 1000 / 1000.f * (sz.y - sa.y);
				dl->AddCircleFilled(ImVec2(x, y), 1.3f, (s & 1) ? IM_COL32(255, 255, 255, 46) : IM_COL32(0, 0, 0, 56), 6);
			}
		}
		dl->PopClipRect();
		if (on) dl->AddRect(p, q, SUN2, 10.f, 0, 2.f);
		else dl->AddRect(p, q, hov ? IM_COL32(255, 255, 255, 70) : IM_COL32(255, 255, 255, 26), 10.f, 0, 1.f);
		const char *nm = KSTY[k].s[i].name;
		const ImVec2 ts = ImGui::CalcTextSize(nm);
		dl->PushClipRect(ImVec2(p.x + 4, p.y + sh), ImVec2(q.x - 4, q.y), true);
		dl->AddText(ImVec2(ts.x < tw - 8 ? p.x + (tw - ts.x) * .5f : p.x + 5, p.y + sh + 4), on ? CREAM : SUB, nm);
		dl->PopClipRect();
		ImGui::PopID();
	}
	if (ch) {
		g_amount[k] = 1;
		if (cust_idx(k) != 0 && g_style[k] > 0 && !is_custom(k, g_style[k])) { const look &l = KSTY[k].s[g_style[k]].l; if (l.mix > 0) { g_color[k][0] = l.tr; g_color[k][1] = l.tg; g_color[k][2] = l.tb; } }
	}
	ImGui::PopID();
	return ch;
}

// แถวที่มีชื่อด้านซ้าย
constexpr float ROW_X = 84.f;
inline void row_label(const char *s) { ImGui::AlignTextToFramePadding(); ImGui::PushStyleColor(ImGuiCol_Text, zui::v4(zui::SUB)); ImGui::TextUnformatted(s); ImGui::PopStyleColor(); ImGui::SameLine(ROW_X); }

// แถบเลื่อนเปอร์เซ็นต์ (ลากแล้วรอหยุดแป๊บนึงค่อยทำ ไม่ทำทุกเฟรม)
void pct_row(const char *label, const char *id, float &v, float lo, float hi, const char *zero, const char *tip)
{
	row_label(label);
	int pct = int(v * 100 + (v >= 0 ? .5f : -.5f));
	char t[16]; if (zero != nullptr && pct == 0) snprintf(t, sizeof(t), "%s", zero); else snprintf(t, sizeof(t), "%d%%", pct);
	if (zui::slider(id, pct, int(lo * 100), int(hi * 100), t)) { v = pct / 100.f; g_colorDirty = GetTickCount64(); }
	if (tip != nullptr && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
}

// ความเข้ม 0-200%: 0% = จางสุด · 100% = ตามแบบ · 200% = เข้มสุด
void dark_row(float &v)
{
	ImGui::PushID(&v);
	int pct = int(100 + v / (v >= 0 ? .6f : .5f) * 100 + .5f);
	row_label("ความเข้ม");
	char t[16]; snprintf(t, sizeof(t), "%d%%", pct);
	if (zui::slider("##d", pct, 0, 200, t)) {
		v = pct >= 100 ? (pct - 100) / 100.f * .6f : (pct - 100) / 100.f * .5f;
		g_colorDirty = GetTickCount64();
	}
	if (ImGui::IsItemHovered()) ImGui::SetTooltip("0%% = จางสุด · 100%% = ตามแบบ · 200%% = เข้มสุด · เปลี่ยนทันที");
	ImGui::PopID();
}

// 4.20.97 หลอดเลื่อนสี: ซ้ายสุด = สีพื้น (ถนนดำ / เส้นขาว) แล้วไล่สีรุ้ง · ปล่อยมือ 250 ms แล้วเปลี่ยนในเกม
void hue_row(const char *label, float &v, bool road)
{
	using namespace zui;
	ImGui::PushID(&v);
	row_label(label);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	const float w = std::max(80.f, row_w(52)), h = 22.f;
	const ImVec2 p = ImGui::GetCursorScreenPos();
	ImGui::InvisibleButton("##hue", ImVec2(w, h));
	const bool act = ImGui::IsItemActive(), hov = ImGui::IsItemHovered();
	const float x0 = p.x + 8, x1 = p.x + w - 8, cy = p.y + h * .5f;
	const float old = v;
	if (act) v = clamp01((mpos().x - x0) / std::max(1.f, x1 - x0));
	zui::sl_mark(x0, x1, cy, act, v);
	auto col = [&](float t) {
		float c[3], s = g_roadHue, l = g_lineHue;
		if (road) { g_roadHue = t; road_rgb(c); g_roadHue = s; for (float &x : c) x = std::min(1.f, x * 2.2f); } // สีถนนเข้มมาก ทำให้สว่างขึ้นในหลอดให้มองเห็น
		else { g_lineHue = t; line_rgb(c); g_lineHue = l; }
		return IM_COL32(int(c[0] * 255), int(c[1] * 255), int(c[2] * 255), 255);
	};
	const int N = 24;
	for (int i = 0; i < N; ++i) {
		const float a = float(i) / N, b = float(i + 1) / N;
		dl->AddRectFilledMultiColor(ImVec2(x0 + (x1 - x0) * a, cy - 5), ImVec2(x0 + (x1 - x0) * b + .5f, cy + 5), col(a), col(b), col(b), col(a));
	}
	dl->AddRect(ImVec2(x0, cy - 5), ImVec2(x1, cy + 5), IM_COL32(255, 255, 255, 60), 3.f);
	const float kx = x0 + (x1 - x0) * v;
	dl->AddCircleFilled(ImVec2(kx, cy), act || hov ? 12.f : 10.f, IM_COL32(255, 255, 255, act ? 90 : 50), 20);
	dl->AddCircleFilled(ImVec2(kx, cy), 7.f, col(v), 20);
	dl->AddCircle(ImVec2(kx, cy), 7.f, IM_COL32(255, 255, 255, 230), 20, 2.f);
	ImGui::SameLine(0, 6);
	if (ImGui::SmallButton(road ? "ดำ" : "ขาว")) v = 0;
	if (ImGui::IsItemHovered()) ImGui::SetTooltip(road ? "กลับเป็นดำสนิท" : "กลับเป็นขาวจั๊ว");
	if (v != old) g_colorDirty = GetTickCount64();
	ImGui::PopID();
}

// แถวสี: [เดิม] + สีสำเร็จรูปของหมวด (ชี้ = ชื่อสี) + [+] สีที่เลือกเอง (กดแล้วมีวงล้อสี) · เรียกตอนถือ g_mtx
bool color_row(const char *label, int k)
{
	bool ch = false;
	ImGui::PushID(300 + k);
	row_label(label);
	ImDrawList *dl = ImGui::GetWindowDrawList();
	if (zui::tile("เดิม", g_style[k] == 0, 46, zui::GREY, 24)) { g_style[k] = 0; ch = true; }
	if (ImGui::IsItemHovered()) ImGui::SetTooltip("สีเดิมของเกม");
	for (int i = 1; i < KSTY[k].n; ++i) {
		const bool cust = KSTY[k].s[i].cust;
		const look &l = KSTY[k].s[i].l;
		if (!cust && l.mix <= 0) continue; // แบบที่ไม่ใช่สี (สว่างขึ้น/หรี่ลง) อยู่ในรายการแบบด้านบน
		ImGui::SameLine(0, 6);
		ImGui::PushID(i);
		const ImVec4 c = cust ? ImVec4(g_color[k][0], g_color[k][1], g_color[k][2], 1) : ImVec4(l.tr, l.tg, l.tb, 1);
		ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 12.f);
		if (ImGui::ColorButton(KSTY[k].s[i].name, c, ImGuiColorEditFlags_NoAlpha | ImGuiColorEditFlags_NoBorder, ImVec2(24, 24))) {
			if (g_style[k] != i) { g_style[k] = i; g_amount[k] = 1; ch = true; }
			if (cust) ImGui::OpenPopup("wheel");
		}
		ImGui::PopStyleVar();
		const ImVec2 a = ImGui::GetItemRectMin(), z = ImGui::GetItemRectMax(), m((a.x + z.x) * .5f, (a.y + z.y) * .5f);
		if (cust) { // สีที่เลือกเอง: วงรุ้งรอบ ๆ + เครื่องหมายบวก
			for (int s = 0; s < 12; ++s) { float rr, gg, bb; ImGui::ColorConvertHSVtoRGB(s / 12.f, .8f, 1.f, rr, gg, bb); const float a0 = s / 12.f * 6.2831853f; dl->AddLine(ImVec2(m.x + std::cos(a0) * 13, m.y + std::sin(a0) * 13), ImVec2(m.x + std::cos(a0 + .53f) * 13, m.y + std::sin(a0 + .53f) * 13), ImGui::ColorConvertFloat4ToU32(ImVec4(rr, gg, bb, 1)), 2.f); }
			dl->AddLine(ImVec2(m.x - 4, m.y), ImVec2(m.x + 4, m.y), IM_COL32(255, 255, 255, 230), 2.f); dl->AddLine(ImVec2(m.x, m.y - 4), ImVec2(m.x, m.y + 4), IM_COL32(255, 255, 255, 230), 2.f);
		}
		if (g_style[k] == i) { dl->AddCircle(m, 15.5f, zui::SUN2, 24, 2.f); dl->AddCircle(m, 18.f, zui::alpha(zui::SUN1, 90), 24, 2.f); }
		if (cust && ImGui::BeginPopup("wheel")) {
			ImGui::TextUnformatted("หมุนวงล้อเลือกสี");
			ImGui::SetNextItemWidth(210);
			if (ImGui::ColorPicker3("##w", g_color[k], ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoAlpha | ImGuiColorEditFlags_DisplayRGB)) {
				g_style[k] = i; g_amount[k] = 1; g_colorDirty = GetTickCount64();
			}
			ImGui::EndPopup();
		}
		ImGui::PopID();
	}
	ImGui::PopID();
	return ch;
}

// หมวดที่ต้องจดรูปก่อน (ตัวเสริมหาเองไม่ได้) · 22 ความเงาถนนหาเองได้
inline bool need_mark(int k) { return k >= 5 && k != 6 && !car_kind(k) && k != 7 && k != 8 && k != 9 && k != 22; }
int g_kindCnt[KIND_N] = {}; // จำนวนรูปที่จด/อยู่ในรายชื่อ ต่อหมวด (นับใหม่ทุกเฟรมตอนวาดเมนู)

// การ์ดของหมวด: ชื่อ + ป้ายสถานะ (ต้นฉบับ / แบบที่ใช้ / ต้องจดรูปก่อน) + แถวแบบ + แถวสี
void lamp_row();
bool kind_card(const char *title, int k, ImU32 accent, bool colour)
{
	const bool needs = need_mark(k) && g_kindCnt[k] == 0;
	const char *pill = g_style[k] > 0 ? KSTY[k].s[g_style[k]].name : "ต้นฉบับเกม";
	zui::card_begin(title, accent, needs ? "ต้องจดรูปก่อน" : pill, needs ? zui::AMBER : g_style[k] > 0 ? zui::SUN2 : zui::GREY);
	bool ch = style_tiles(k);
	if (colour && cust_idx(k) != 0) ch |= color_row("สี", k);
	if (k == 16) lamp_row();
	zui::card_end();
	return ch;
}

// 4.21.27 แสงที่ออกจากไฟถนน (รัศมี เสา พื้น) เปลี่ยนสีตามหลอด
void lamp_row()
{
	if (g_style[16] <= 0) return;
	const float was = g_lampAmt;
	pct_row("แสงไฟ", "##lampl", g_lampAmt, 0, 1, "ปิด", "แสงรอบหลอดและบนพื้นเปลี่ยนสีตามหลอด · เห็นผลตอนกลางคืน");
	if (g_lampAmt != was) { char v[16]; snprintf(v, sizeof(v), "%.2f", g_lampAmt); reshade::set_config_value(nullptr, "ZAN", "LampLight", v); }
	if (g_lampFound == 0) ImGui::TextColored(zui::v4(zui::AMBER), "ยังไม่เจอเอฟเฟกต์ ZanLight · ออกเกมแล้วเข้าใหม่");
}

// คำอธิบายสั้นใต้หัวแท็บ
void tab_hint(const char *s) { ImGui::Spacing(); ImGui::PushStyleColor(ImGuiCol_Text, zui::v4(zui::SUB)); ImGui::TextWrapped("%s", s); ImGui::PopStyleColor(); ImGui::Spacing(); }

// เมนูแท็บ Zan (เรียกตอนถือ g_mtx) · คืน true = อยู่แท็บ "จดรูป / ขั้นสูง" (ส่วนจดรูปวาดต่อด้านล่าง)
// ===== 4.20.89 กรอบจดรูป: กรอบบนจอ (ลากย้าย / ลากมุมหรือขอบเพื่อย่อขยาย) + เส้นล้อมส่วนที่เจอ =====
void pk_box_ui()
{
	using namespace zui;
	ImGuiIO &io = ImGui::GetIO();
	const float W = io.DisplaySize.x, H = io.DisplaySize.y;
	if (W < 64 || H < 64) return;
	ImDrawList *fg = ImGui::GetForegroundDrawList();
	float *b = g_pk.box;
	const ImVec2 a(b[0] * W, b[1] * H), c(b[2] * W, b[3] * H), m = mpos();
	const bool busy = g_pk.phase >= 1 && g_pk.phase <= 3;
	static int drag = 0; // 1 ย้าย · 2 มุมซ้ายบน 3 ขวาบน 4 ซ้ายล่าง 5 ขวาล่าง · 6 ขอบซ้าย 7 ขวา 8 บน 9 ล่าง
	static ImVec2 from; static float b0[4]; // จุดที่เริ่มจับ + กรอบตอนนั้น (คิดจากระยะรวม เฟรมตกก็ไม่หลุดมือ)
	int hov = 0;
	// 4.21.30 จับได้ทุกที่ยกเว้นบนหน้าต่าง Zan เอง (เดิมหน้าต่างอื่นของ ReShade หรือช่องที่ค้างอยู่ ทำให้จับไม่ได้) และจับได้แม้กำลังหา = หยุดหาแล้วลากต่อ
	const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
	const bool onWin = m.x > wp.x - 8 && m.x < wp.x + ws.x + 8 && m.y > wp.y - 36 && m.y < wp.y + ws.y + 8;
	if (!onWin || drag != 0) {
		const float R = 18.f;
		auto at = [&](float x, float y) { return std::fabs(m.x - x) <= R && std::fabs(m.y - y) <= R; };
		const bool inY = m.y > a.y && m.y < c.y, inX = m.x > a.x && m.x < c.x;
		if (at(a.x, a.y)) hov = 2; else if (at(c.x, a.y)) hov = 3; else if (at(a.x, c.y)) hov = 4; else if (at(c.x, c.y)) hov = 5;
		else if (inY && std::fabs(m.x - a.x) <= 10) hov = 6; else if (inY && std::fabs(m.x - c.x) <= 10) hov = 7;
		else if (inX && std::fabs(m.y - a.y) <= 10) hov = 8; else if (inX && std::fabs(m.y - c.y) <= 10) hov = 9;
		else if (inX && inY) hov = 1;
		if (hov != 0 && drag == 0 && ImGui::IsMouseClicked(0)) { drag = hov; from = m; for (int i = 0; i < 4; ++i) b0[i] = b[i]; }
	}
	if (drag != 0 && !ImGui::IsMouseDown(0)) drag = 0;
	if (drag != 0) {
		const float dx = (m.x - from.x) / W, dy = (m.y - from.y) / H, mw = 32.f / W, mh = 32.f / H;
		static ImVec2 last; const bool moved = m.x != last.x || m.y != last.y; last = m;
		if (moved && (dx != 0 || dy != 0)) {
			if (busy) pk_fail(nullptr);
			if (drag == 1) {
				const float ddx = std::max(-b0[0], std::min(1.f - b0[2], dx)), ddy = std::max(-b0[1], std::min(1.f - b0[3], dy));
				b[0] = b0[0] + ddx; b[2] = b0[2] + ddx; b[1] = b0[1] + ddy; b[3] = b0[3] + ddy;
			} else {
				if (drag == 2 || drag == 4 || drag == 6) b[0] = std::max(0.f, std::min(b[2] - mw, b0[0] + dx));
				if (drag == 3 || drag == 5 || drag == 7) b[2] = std::min(1.f, std::max(b[0] + mw, b0[2] + dx));
				if (drag == 2 || drag == 3 || drag == 8) b[1] = std::max(0.f, std::min(b[3] - mh, b0[1] + dy));
				if (drag == 4 || drag == 5 || drag == 9) b[3] = std::min(1.f, std::max(b[1] + mh, b0[3] + dy));
			}
			if (g_pk.phase == 4) { g_pk.phase = 5; g_pk.hits.clear(); g_pk.mask.clear(); g_pk.msg = nullptr; } // ขยับกรอบ = ผลเดิมใช้ไม่ได้
		}
	}
	const int cur = drag != 0 ? drag : hov;
	if (cur == 1) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
	else if (cur == 2 || cur == 5) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
	else if (cur == 3 || cur == 4) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNESW);
	else if (cur == 6 || cur == 7) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
	else if (cur == 8 || cur == 9) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);

	const ImVec2 A(b[0] * W, b[1] * H), C(b[2] * W, b[3] * H);
	// นอกกรอบมืดลงนิด ให้เห็นกรอบชัด
	const ImU32 dim = IM_COL32(0, 0, 0, 70);
	fg->AddRectFilled(ImVec2(0, 0), ImVec2(W, A.y), dim);
	fg->AddRectFilled(ImVec2(0, C.y), ImVec2(W, H), dim);
	fg->AddRectFilled(ImVec2(0, A.y), ImVec2(A.x, C.y), dim);
	fg->AddRectFilled(ImVec2(C.x, A.y), ImVec2(W, C.y), dim);
	// เส้นล้อมส่วนที่เจอ (ทั้งจอ: ทุกที่ที่รูปนี้อยู่ จะเปลี่ยนพร้อมกัน)
	if (g_pk.phase == 4 && !g_pk.mask.empty() && g_pk.fw > 0) {
		const float sx = W / float(g_pk.fw) * 16.f, sy = H / float(g_pk.fh) * 16.f;
		const uint32_t mw = g_pk.mw, mh = g_pk.mh;
		auto on = [&](int x, int y) { return x >= 0 && y >= 0 && x < int(mw) && y < int(mh) && g_pk.mask[size_t(y) * mw + x] != 0; };
		const float t = float(ImGui::GetTime());
		const ImU32 fill = IM_COL32(90, 220, 255, int(46 + 20 * std::sin(t * 4.f))), line = IM_COL32(90, 230, 255, 255);
		for (int y = 0; y < int(mh); ++y)
			for (int x = 0; x < int(mw); ++x) {
				if (!on(x, y)) continue;
				const float x0 = x * sx, y0 = y * sy, x1 = x0 + sx, y1 = y0 + sy;
				fg->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), fill);
				if (!on(x - 1, y)) fg->AddLine(ImVec2(x0, y0), ImVec2(x0, y1), line, 2.f);
				if (!on(x + 1, y)) fg->AddLine(ImVec2(x1, y0), ImVec2(x1, y1), line, 2.f);
				if (!on(x, y - 1)) fg->AddLine(ImVec2(x0, y0), ImVec2(x1, y0), line, 2.f);
				if (!on(x, y + 1)) fg->AddLine(ImVec2(x0, y1), ImVec2(x1, y1), line, 2.f);
			}
	}
	// กรอบ + จุดจับมุม/ขอบ
	fg->AddRect(ImVec2(A.x - 1, A.y - 1), ImVec2(C.x + 1, C.y + 1), IM_COL32(0, 0, 0, 160), 6.f, 0, 4.f);
	fg->AddRect(A, C, cur != 0 ? SUN1 : SUN2, 6.f, 0, 2.5f);
	const ImVec2 hs[8] = { A, ImVec2(C.x, A.y), ImVec2(A.x, C.y), C, ImVec2(A.x, (A.y + C.y) * .5f), ImVec2(C.x, (A.y + C.y) * .5f), ImVec2((A.x + C.x) * .5f, A.y), ImVec2((A.x + C.x) * .5f, C.y) };
	for (int i = 0; i < 8; ++i) {
		const float r = i < 4 ? 6.f : 4.5f;
		fg->AddRectFilled(ImVec2(hs[i].x - r - 1, hs[i].y - r - 1), ImVec2(hs[i].x + r + 1, hs[i].y + r + 1), IM_COL32(0, 0, 0, 170), 3.f);
		fg->AddRectFilled(ImVec2(hs[i].x - r, hs[i].y - r), ImVec2(hs[i].x + r, hs[i].y + r), cur == i + 2 ? SUN1 : CREAM, 2.f);
	}
	if (busy) { // เส้นสแกนวิ่งในกรอบ
		const float t = float(ImGui::GetTime()), y = A.y + std::fmod(t * 260.f, std::max(1.f, C.y - A.y));
		fg->AddRectFilledMultiColor(ImVec2(A.x, std::max(A.y, y - 26)), ImVec2(C.x, y), alpha(SUN2, 0), alpha(SUN2, 0), alpha(SUN2, 90), alpha(SUN2, 90));
		fg->AddLine(ImVec2(A.x, y), ImVec2(C.x, y), SUN2, 2.f);
	}
	const char *lbl = busy ? "กำลังหา..." : g_pk.phase == 4 ? "เจอแล้ว · เส้นสีฟ้า = ส่วนที่จะเปลี่ยน" : "จดในกรอบนี้";
	const ImVec2 ts = ImGui::CalcTextSize(lbl);
	const ImVec2 lp(A.x, std::max(2.f, A.y - ts.y - 12));
	fg->AddRectFilled(lp, ImVec2(lp.x + ts.x + 16, lp.y + ts.y + 8), IM_COL32(20, 10, 30, 220), 6.f);
	fg->AddText(ImVec2(lp.x + 8, lp.y + 4), CREAM, lbl);
}

// หน้าต่าง Zan ตอนเปิดกรอบ: ย่อเล็กชิดขวา เหลือแค่ส่วนกรอบจดรูป
bool pick_panel()
{
	using namespace zui;
	bool ch = false;
	ImGuiIO &io = ImGui::GetIO();
	static bool compact = false; static ImVec2 oldPos, oldSize;
	if (!compact) {
		oldPos = ImGui::GetWindowPos(); oldSize = ImGui::GetWindowSize(); compact = true;
		ImGui::SetWindowSize(ImVec2(430, 600), ImGuiCond_Always);
		ImGui::SetWindowPos(ImVec2(std::max(0.f, io.DisplaySize.x - 450), 40), ImGuiCond_Always);
	}
	pk_box_ui();
	const bool busy = g_pk.phase >= 1 && g_pk.phase <= 3;
	card_begin("กรอบจดรูป", SUN2, busy ? "กำลังหา" : g_pk.phase == 4 ? "เจอแล้ว" : nullptr, busy ? AMBER : GREEN);
	ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + std::max(200.f, ImGui::GetContentRegionAvail().x - PAD * 2));
	if (g_pk.phase == 5) {
		ImGui::TextUnformatted("1. ลากกรอบไปคลุมของที่จะจด");
		ImGui::TextUnformatted("2. ลากมุมหรือขอบกรอบ เพื่อย่อ / ขยาย ให้พอดีของชิ้นนั้น");
		ImGui::TextUnformatted("3. กด \"หาในกรอบ\"");
		ImGui::TextDisabled("จะขยับกล้อง: ปิดเมนู ReShade หันกล้อง แล้วเปิดเมนูอีกครั้ง กรอบยังอยู่ที่เดิม");
		if (g_pk.msg != nullptr) {
			ImGui::Spacing(); ImGui::TextColored(v4(g_pk.msgOk ? GREEN : AMBER), "%s", g_pk.msg);
			if (!g_pk.msgOk) ImGui::TextDisabled("ข้อมูลให้ทีมงาน: รูป %d · สลับ %u · ต่างสุด %d · จอ %d · ลอง %d · ไม่มีรหัส %d · ทั้งจอ %d", g_pk.cand, g_pkBinds.load(), g_pk.maxd, g_pk.fmt, g_pk.tests, g_pk.nohash, g_pk.wide);
		}
		ImGui::Spacing();
		{ // 4.21.30 ปรับด้วยปุ่มได้ด้วย เผื่อลากไม่ถนัด
			float *b = g_pk.box;
			auto scale = [&](float k) {
				const float cx = (b[0] + b[2]) * .5f, cy = (b[1] + b[3]) * .5f, hw = std::max(.012f, std::min(.5f, (b[2] - b[0]) * .5f * k)), hh = std::max(.02f, std::min(.5f, (b[3] - b[1]) * .5f * k));
				const float x = std::max(hw, std::min(1.f - hw, cx)), y = std::max(hh, std::min(1.f - hh, cy));
				b[0] = x - hw; b[2] = x + hw; b[1] = y - hh; b[3] = y + hh;
			};
			if (tile("เล็กลง", false, 86, CYAN, 30)) scale(.8f);
			ImGui::SameLine(0, 6); if (tile("ใหญ่ขึ้น", false, 86, CYAN, 30)) scale(1.25f);
			ImGui::SameLine(0, 6); if (tile("ไว้กลางจอ", false, 106, CYAN, 30)) { const float w = (b[2] - b[0]) * .5f, h = (b[3] - b[1]) * .5f; b[0] = .5f - w; b[2] = .5f + w; b[1] = .5f - h; b[3] = .5f + h; }
			ImGui::Spacing();
		}
		if (tile("หาในกรอบ", true, 160, SUN2, 36)) pk_start();
	} else if (busy) {
		ImGui::TextUnformatted("กำลังหาว่าในกรอบเป็นรูปไหน อย่าเพิ่งขยับ");
		ImGui::TextDisabled("จอจะกะพริบสีชมพูสลับเขียว ไม่เกินครึ่งนาที");
		ImGui::Spacing();
		if (tile("หยุดหา", false, 120, GREY, 30)) pk_fail(nullptr);
	} else if (g_pk.phase == 4 && !g_pk.hits.empty()) {
		const pk_hit &h = g_pk.hits[g_pk.sel];
		ImGui::Text("ส่วนที่มีเส้นสีฟ้าล้อมจะเปลี่ยน (ทุกที่ในเกมที่ใช้รูปนี้)");
		if (g_pk.hits.size() > 1) ImGui::TextDisabled("ในกรอบเจอ %d อย่าง · ตอนนี้อันที่ %d", int(g_pk.hits.size()), g_pk.sel + 1);
		auto mk = g_marks.find(h.hash);
		if (mk != g_marks.end()) ImGui::TextColored(v4(GREEN), "จดไว้แล้ว: %s", mk->second > 0 && mk->second < KIND_N ? KINDS_TH[mk->second] : "ไม่ต้องเปลี่ยน");
		ImGui::Spacing();
		ImGui::TextColored(v4(CREAM), "นี่คืออะไร?");
		static const int KP[] = { 1, 2, 3, 4, 6, 8, 9, 24, 10, 11, 15, 16 }; // 4.21.15 + เมฆ ดาว น้ำ ไฟถนน
		const float bw = 122.f;
		int col = 0;
		for (int k : KP) {
			if (col % 3 != 0) ImGui::SameLine(0, 6);
			ImGui::PushID(k);
			if (tile(KINDS_TH[k], mk != g_marks.end() && mk->second == k, bw, SUN2, 30)) {
				g_marks[h.hash] = k; g_markInfo[h.hash] = "box"; marks_save(); ++g_gen; ch = true;
				bool held = false;
				for (auto &e : g_orig) if (e.second->hash == h.hash) { held = true; break; }
				g_pk.msg = held ? "จดแล้ว เลือกแบบของหมวดนี้ได้เลย เปลี่ยนในเกมทันที" : "จดแล้ว เดี๋ยวเปลี่ยนให้ในไม่กี่วินาที";
				g_pk.msgOk = true;
				if (g_pk.sel + 1 < int(g_pk.hits.size())) { ++g_pk.sel; pk_mask_start(); } else { g_pk.phase = 5; g_pk.mask.clear(); g_pk.hits.clear(); }
			}
			ImGui::PopID();
			++col;
		}
		ImGui::Spacing();
		if (tile("ไม่ใช่ / ไม่ต้องเปลี่ยน", false, 186, GREY, 30)) {
			g_marks[h.hash] = 0; g_markInfo[h.hash] = "box"; marks_save(); ++g_gen; ch = true;
			g_pk.msg = "จดว่าไม่ต้องเปลี่ยนแล้ว"; g_pk.msgOk = true;
			if (g_pk.sel + 1 < int(g_pk.hits.size())) { ++g_pk.sel; pk_mask_start(); } else { g_pk.phase = 5; g_pk.mask.clear(); g_pk.hits.clear(); }
		}
		if (g_pk.hits.size() > 1) {
			ImGui::SameLine(0, 6);
			if (tile("อันถัดไป", false, 120, CYAN, 30)) { g_pk.sel = (g_pk.sel + 1) % int(g_pk.hits.size()); pk_mask_start(); }
		}
		if (tile("หาใหม่", false, 120, SUN2, 30)) pk_start();
	}
	ImGui::PopTextWrapPos();
	ImGui::Spacing();
	if (!busy && tile("ปิดกรอบ", false, 120, GREY, 30)) {
		pk_flash({}); g_pkOn = 0; g_pk.phase = 0; g_pk.hits.clear(); g_pk.mask.clear(); g_pk.msg = nullptr;
		if (compact) { ImGui::SetWindowSize(oldSize, ImGuiCond_Always); ImGui::SetWindowPos(oldPos, ImGuiCond_Always); compact = false; }
	}
	card_end();
	return ch;
}

// ===== 4.21.15 ของร่วงบนจอ / Upscale / ถ่ายรูปติดรีเชด =====

// เขียน ZanPetals.fx ไว้ข้าง ZanGrade (plugins\reshade-shaders\Shaders\Zan) ตอนตัวเสริมโหลด ก่อน ReShade โหลดเอฟเฟกต์
void fx_write(const std::wstring &plugins, const wchar_t *name, const std::string &src)
{
	std::wstring d = plugins + L"reshade-shaders";
	CreateDirectoryW(d.c_str(), nullptr); d += L"\\Shaders"; CreateDirectoryW(d.c_str(), nullptr); d += L"\\Zan"; CreateDirectoryW(d.c_str(), nullptr);
	const std::wstring f = d + L"\\" + name;
	if (FILE *r = _wfopen(f.c_str(), L"rb")) {
		std::string cur(src.size() + 1, '\0');
		const size_t n = fread(&cur[0], 1, cur.size(), r);
		fclose(r);
		if (n == src.size() && cur.compare(0, n, src) == 0) return;
	}
	if (FILE *w = _wfopen(f.c_str(), L"wb")) { fwrite(src.data(), 1, src.size(), w); fclose(w); }
}

void petal_write(const std::wstring &plugins) { fx_write(plugins, L"ZanPetals.fx", zpetal::SRC); fx_write(plugins, L"ZanSky.fx", zfsky::SRC); fx_write(plugins, L"ZanLight.fx", zlight::SRC); }

// ===== 4.21.20 เปลี่ยนทั้งท้องฟ้า (zan_fullsky.hpp) =====
std::atomic<int> g_fsky{ 0 }; // [ZAN] FullSky · 0 ของเกม
std::atomic<int> g_skyAuto{ 1 }, g_skyDay{ 0 }, g_skyNight{ 0 }; // 4.21.34 [ZAN] SkyAuto ตามเวลาในเมือง · SkyDay SkyNight แบบ (เลขเดียวกับ FullSky)
inline int sky_on() { return g_skyAuto > 0 ? (g_skyDay > 0 ? g_skyDay.load() : g_skyNight.load()) : g_fsky.load(); }
float g_fskyAmt = 1.f;        // [ZAN] FullSkyAmt
int g_fskyFound = -1;
std::atomic<bool> g_lampOn{ false }; // 4.21.27 แสงไฟถนนตามสีหลอด (ไฟถนนเลือกแบบที่มีสี)
inline bool fx_live() { return g_petal > 0 || sky_on() > 0 || g_lampOn.load(std::memory_order_relaxed); }
std::atomic<uint64_t> g_bbRes{ 0 };          // back buffer ที่ ReShade วาดลง (รู้จากเฟรมก่อน)
std::atomic<uint32_t> g_bbDraw{ 0 }, g_bbVerts[6] = {}; // ลำดับการวาดลง back buffer ในเฟรมนี้
std::atomic<bool> g_preOk{ false };          // คัดลอกภาพก่อน HUD แล้วในเฟรมนี้
resource g_skyTex[2] = {}; resource_view g_skyView[2] = {}; // 0 ก่อน HUD · 1 จบเฟรม
uint32_t g_skyW = 0, g_skyH = 0; format g_skyF = format::unknown; device *g_skyDev = nullptr;
thread_local command_list *t_bbCmd = nullptr;
// ทิศกล้อง: ชุดค่า 4 เมทริกซ์ (256 ไบต์) ที่เกมส่งให้การ์ดจอทุกการวาด · อ่านอย่างเดียว ตอนวาดฉาก (G-buffer) เฟรมละครั้งเดียวพอ
struct cam_t { float r[4], u[4], f[4], p[4], z[2]; }; // p ตำแหน่ง (เมตร) w 1 = ใช้ได้ · z ระยะลึก = z[0] + z[1] / เมตร
std::mutex g_camMtx; cam_t g_cam = {}; // ล็อกสั้น
std::atomic<bool> g_camGot{ false };
std::atomic<int> g_camTry{ 0 };
int g_camAge = 1000; uint32_t g_camN = 0;
thread_local struct { uint64_t res = 0; const void *p = nullptr; } t_cmap;

bool cam_parse(const float *s, float aspect, cam_t &o)
{
	float m[64];
	const float *v = s + 48;
	bool tr = false;
	if (!(v[3] == 0.f && v[7] == 0.f && v[11] == 0.f && std::fabs(v[15] - 1.f) < 1e-4f)) {
		if (!(v[12] == 0.f && v[13] == 0.f && v[14] == 0.f && std::fabs(v[15] - 1.f) < 1e-4f)) return false;
		tr = true;
	}
	for (int k = 0; k < 4; ++k) for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) m[k * 16 + i * 4 + j] = tr ? s[k * 16 + j * 4 + i] : s[k * 16 + i * 4 + j];
	const float *wv = m + 16, *wvp = m + 32, *vi = m + 48;
	auto dot3 = [](const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
	for (int i = 0; i < 3; ++i) { const float l = dot3(vi + i * 4, vi + i * 4); if (!(std::fabs(l - 1.f) < .01f)) return false; }
	if (!(std::fabs(dot3(vi, vi + 4)) < .01f && std::fabs(dot3(vi, vi + 8)) < .01f && std::fabs(dot3(vi + 4, vi + 8)) < .01f)) return false;
	if (std::fabs(vi[0] - 1.f) < 1e-4f && std::fabs(vi[5] - 1.f) < 1e-4f) return false; // ไม่ได้หมุน = ของ 2D
	auto ratio = [&](int cp, int cv, float &k) { // คอลัมน์ของ WVP = k * คอลัมน์ของ WV
		const float a[3] = { wvp[cp], wvp[4 + cp], wvp[8 + cp] }, b[3] = { wv[cv], wv[4 + cv], wv[8 + cv] };
		const float bb = dot3(b, b), aa = dot3(a, a); if (!(bb > 1e-8f) || !(aa > 1e-8f)) return false;
		k = dot3(a, b) / bb;
		return std::fabs(k) > 1e-4f && std::fabs(aa - k * k * bb) < .02f * aa; // ไปทางเดียวกันจริง
	};
	float kx, ky, kw;
	if (!ratio(0, 0, kx) || !ratio(1, 1, ky) || !ratio(3, 2, kw)) return false;
	if (std::fabs(std::fabs(kw) - 1.f) > .02f || std::fabs(kx) < .2f || std::fabs(kx) > 12.f) return false;
	if (std::fabs(std::fabs(ky / kx) / aspect - 1.f) > .03f) return false; // สัดส่วนไม่เท่าจอ = เงา / กระจก
	for (int i = 0; i < 3; ++i) { o.r[i] = vi[i]; o.u[i] = vi[4 + i]; o.f[i] = kw < 0 ? -vi[8 + i] : vi[8 + i]; }
	o.r[3] = 1.f / kx; o.u[3] = 1.f / ky; o.f[3] = 1.f;
	{ // 4.21.30 ตำแหน่งกล้อง + ระยะลึกเป็นเมตร (ของร่วงตกถึงพื้น)
		const float a[3] = { wvp[2], wvp[6], wvp[10] }, b[3] = { wv[2], wv[6], wv[10] }, k = dot3(a, b) / dot3(b, b), B = wvp[14] - k * wv[14];
		for (int i = 0; i < 3; ++i) o.p[i] = vi[12 + i];
		o.z[0] = k / kw; o.z[1] = B; // clip.z = k*vz + B, w = kw*vz = เมตร
		o.p[3] = std::isfinite(B) && std::isfinite(k) && std::fabs(B) > .005f && std::fabs(B) < 5.f && std::fabs(o.p[0]) < 1e5f && std::fabs(o.p[1]) < 1e5f && std::fabs(o.p[2]) < 1e5f ? 1.f : 0.f;
	}
	return true;
}
inline bool cam_want() { return fx_live() && t_rtN >= 2 && !t_self && !g_camGot.load(std::memory_order_relaxed) && g_camTry.load(std::memory_order_relaxed) < 600 && g_skyH != 0; }
void cam_take(const void *p)
{
	float s[64]; memcpy(s, p, sizeof(s));
	cam_t c;
	if (!cam_parse(s, float(g_skyW) / float(g_skyH), c)) return;
	std::lock_guard<std::mutex> l(g_camMtx);
	g_cam = c; g_camGot = true; ++g_camN;
}
void on_map_buffer(device *dev, resource res, uint64_t off, uint64_t, map_access, void **data)
{
	t_cmap.p = nullptr;
	if (!cam_want() || data == nullptr || *data == nullptr || off != 0) return;
	const resource_desc d = dev->get_resource_desc(res);
	if (d.type != resource_type::buffer || d.buffer.size != 256) return;
	++g_camTry; t_cmap.res = res.handle; t_cmap.p = *data;
}
void on_unmap_buffer(device *, resource res)
{
	if (t_cmap.p == nullptr) return;
	const void *p = t_cmap.p; t_cmap.p = nullptr;
	if (t_cmap.res == res.handle) cam_take(p);
}
bool on_update_buffer(device *dev, const void *data, resource res, uint64_t off, uint64_t)
{
	if (!cam_want() || data == nullptr || off != 0) return false;
	const resource_desc d = dev->get_resource_desc(res);
	if (d.type == resource_type::buffer && d.buffer.size == 256) { ++g_camTry; cam_take(data); }
	return false;
}
void sky_bind(command_list *cmd, uint32_t count, const resource_view *rtvs)
{
	if ((!fx_live() && g_shotArm.load(std::memory_order_relaxed) != 1) || t_self) return;
	const uint64_t bb = g_bbRes.load(std::memory_order_relaxed);
	t_bbCmd = bb != 0 && count == 1 && rtvs != nullptr && rtvs[0].handle != 0 && cmd->get_device()->get_resource_from_view(rtvs[0]).handle == bb ? cmd : nullptr;
}
// เกมวาดภาพฉากลงจอก่อน (ครั้งแรก) แล้วค่อยวาด HUD → คัดลอกไว้ก่อนการวาดครั้งที่สอง
void shot_mid(command_list *cmd);
void sky_draw(command_list *cmd, uint32_t n)
{
	if (t_bbCmd != cmd || t_self) return;
	const bool sky = fx_live(), shot = g_shotArm.load(std::memory_order_relaxed) == 1;
	if (!sky && !shot) return;
	const uint32_t i = g_bbDraw.fetch_add(1, std::memory_order_relaxed);
	if (i < 6) g_bbVerts[i] = n;
	if (i != 1) return;
	if (sky && g_skyTex[0].handle != 0) {
		self_scope self;
		cmd->copy_resource(resource{ g_bbRes.load() }, g_skyTex[0]);
		g_preOk = true;
	}
	if (shot) shot_mid(cmd);
}
// ก่อนเกมวาด HUD: วาดเอฟเฟกต์ลงจอตรงนี้ แล้วคัดลอกภาพเก็บ (เฟรมนี้ HUD วาดทับบนเอฟเฟกต์ ReShade ไม่วาดซ้ำตอน Present)
void shot_mid(command_list *cmd)
{
	effect_runtime *const rt = g_rt;
	device *const dev = cmd->get_device();
	const resource bb{ g_bbRes.load() };
	if (rt == nullptr || dev->get_api() != device_api::d3d11 || bb.handle == 0 || cmd != rt->get_command_queue()->get_immediate_command_list()) { g_shotArm = 3; return; }
	const resource_desc d = dev->get_resource_desc(bb);
	if (d.type != resource_type::texture_2d || d.texture.samples > 1) { g_shotArm = 3; return; }
	self_scope self;
	const format f0 = format_to_default_typed(d.texture.format, 0), f1 = format_to_default_typed(d.texture.format, 1);
	resource_view v[2] = {};
	if (!dev->create_resource_view(bb, resource_usage::render_target, resource_view_desc(f0), &v[0])) { g_shotArm = 3; return; }
	if (f1 == f0 || !dev->create_resource_view(bb, resource_usage::render_target, resource_view_desc(f1), &v[1])) v[1] = v[0];
	if (!dev->create_resource(resource_desc(d.texture.width, d.texture.height, 1, 1, d.texture.format, 1, memory_heap::gpu_to_cpu, resource_usage::copy_dest), nullptr, resource_usage::copy_dest, &g_shotStage)) {
		g_shotStage = { 0 };
		if (v[1].handle != v[0].handle) dev->destroy_resource_view(v[1]);
		dev->destroy_resource_view(v[0]);
		g_shotArm = 3; return;
	}
	const uint32_t keep = g_bbDraw.load();
	rt->render_effects(cmd, v[0], v[1]); // ปิดเอฟเฟกต์/กำลังโหลด = ได้ภาพไม่มีเอฟเฟกต์
	g_bbDraw = keep;
	cmd->copy_resource(bb, g_shotStage);
	if (v[1].handle != v[0].handle) dev->destroy_resource_view(v[1]);
	dev->destroy_resource_view(v[0]);
	g_shotF = d.texture.format;
	g_shotArm = 2;
}
void sky_free()
{
	if (g_skyDev != nullptr) { self_scope self; for (int i = 0; i < 2; ++i) { if (g_skyView[i].handle) g_skyDev->destroy_resource_view(g_skyView[i]); if (g_skyTex[i].handle) g_skyDev->destroy_resource(g_skyTex[i]); } }
	for (int i = 0; i < 2; ++i) { g_skyView[i] = { 0 }; g_skyTex[i] = { 0 }; }
	g_skyDev = nullptr; g_skyW = g_skyH = 0; g_bbRes = 0;
}
// สีแสงไฟถนน: แบบที่ทาสีใหม่ (mix 2) หรือวงล้อ · แบบอื่น (เดิม สว่างขึ้น หรี่ลง) ไม่ย้อมแสง
bool lamp_rgb(float *c)
{
	const int s = g_style[16];
	if (!g_world || s <= 0 || g_lampAmt < .01f) return false;
	if (is_custom(16, s)) { for (int i = 0; i < 3; ++i) c[i] = g_color[16][i]; return true; }
	const look &l = KSTY[16].s[s].l;
	if (l.mix < 1.5f) return false;
	c[0] = l.tr; c[1] = l.tg; c[2] = l.tb;
	return true;
}
// เปิดปิดตามแบบที่เลือก (หาไม่เจอ = ReShade ยังโหลดไม่เสร็จ ลองใหม่ทุก ~1 วิ)
void lamp_tick(effect_runtime *rt)
{
	static int was = -1; static uint32_t n = 0;
	float c[3];
	const bool want = lamp_rgb(c);
	if (g_lampFound == 1 && was == int(want)) return;
	if (g_lampFound != 1 && n++ % 60 != 0) return;
	const effect_technique t = rt->find_technique(zlight::FILE_NAME, zlight::TECH);
	g_lampFound = t.handle != 0 ? 1 : 0;
	g_lampOn = want && g_lampFound == 1;
	if (t.handle == 0) return;
	was = want;
	if (rt->get_technique_state(t) != want) rt->set_technique_state(t, want);
	if (!want) return;
	std::vector<effect_technique> all; // หลังท้องฟ้า ก่อนปรับสีภาพ
	rt->enumerate_techniques(nullptr, [&all](effect_runtime *, effect_technique x) { all.push_back(x); });
	const effect_technique sky = rt->find_technique(zfsky::FILE_NAME, zfsky::TECH);
	all.erase(std::remove_if(all.begin(), all.end(), [t](const effect_technique &x) { return x.handle == t.handle; }), all.end());
	all.insert(all.begin() + (!all.empty() && sky.handle != 0 && all[0].handle == sky.handle ? 1 : 0), t);
	rt->reorder_techniques(all.size(), all.data());
}
// ก่อน ReShade วาดเอฟเฟกต์ทุกเฟรม: เตรียมภาพ + ส่งทิศกล้องให้ ZanSky.fx
void on_begin_effects(effect_runtime *rt, command_list *cmd, resource_view rtv, resource_view)
{
	const int st = sky_on();
	if (!fx_live()) { if (g_skyDev != nullptr) { rt->update_texture_bindings("ZANSKYPRE", { 0 }, { 0 }); rt->update_texture_bindings("ZANSKYFIN", { 0 }, { 0 }); sky_free(); } return; }
	device *const dev = rt->get_device();
	const resource bb = dev->get_resource_from_view(rtv);
	if (bb.handle == 0) return;
	const resource_desc d = dev->get_resource_desc(bb);
	if (d.type != resource_type::texture_2d) return;
	if (g_skyDev != dev || g_skyW != d.texture.width || g_skyH != d.texture.height || g_skyF != d.texture.format) {
		if (g_skyDev != nullptr) { rt->update_texture_bindings("ZANSKYPRE", { 0 }, { 0 }); rt->update_texture_bindings("ZANSKYFIN", { 0 }, { 0 }); }
		sky_free();
		g_skyDev = dev; g_skyW = d.texture.width; g_skyH = d.texture.height; g_skyF = d.texture.format;
		self_scope self;
		for (int i = 0; i < 2 && d.texture.samples <= 1; ++i)
			if (!dev->create_resource(resource_desc(g_skyW, g_skyH, 1, 1, format_to_typeless(g_skyF), 1, memory_heap::gpu_only, resource_usage::shader_resource | resource_usage::copy_dest), nullptr, resource_usage::shader_resource, &g_skyTex[i]) ||
			    !dev->create_resource_view(g_skyTex[i], resource_usage::shader_resource, resource_view_desc(format_to_default_typed(g_skyF, 0)), &g_skyView[i])) g_skyView[i] = { 0 };
		if (g_skyView[0].handle != 0 && g_skyView[1].handle != 0) { rt->update_texture_bindings("ZANSKYPRE", g_skyView[0], g_skyView[0]); rt->update_texture_bindings("ZANSKYFIN", g_skyView[1], g_skyView[1]); }
	}
	g_bbRes = bb.handle;
	const bool pre = g_preOk.exchange(false) && g_skyView[0].handle != 0 && g_skyView[1].handle != 0;
	if (pre) { self_scope self; cmd->copy_resource(bb, g_skyTex[1]); }
	g_bbDraw = 0;
	if (g_camGot.exchange(false)) g_camAge = 0; else if (g_camAge < 1000) ++g_camAge;
	g_camTry = 0;
	cam_t c; { std::lock_guard<std::mutex> l(g_camMtx); c = g_cam; }
	if (g_camAge > 120) c.f[3] = 0.f;
	auto set = [rt](const char *n, const float *v) { const effect_uniform_variable u = rt->find_uniform_variable(zfsky::FILE_NAME, n); if (u.handle != 0) rt->set_uniform_value_float(u, v, 4); };
	set("ZsRight", c.r); set("ZsUp", c.u); set("ZsFwd", c.f);
	const float o[4] = { float(st), g_fskyAmt, pre ? 1.f : 0.f, c.p[3] > .5f && c.z[1] > 0.f ? 1.f / c.z[1] : 0.f };
	set("ZsOpt", o);
	const float sd[4] = { g_skyAuto > 0 ? 1.f : 0.f, float(g_skyDay.load()), float(g_skyNight.load()), 0.f };
	set("ZsDay", sd);
	if (g_petal > 0) {
		auto setp = [rt](const char *n, const float *v) { const effect_uniform_variable u = rt->find_uniform_variable(zpetal::FILE_NAME, n); if (u.handle != 0) rt->set_uniform_value_float(u, v, 4); };
		const float pj[4] = { c.z[0], c.z[1], pre ? 1.f : 0.f, 0.f };
		setp("ZpRight", c.r); setp("ZpUp", c.u); setp("ZpFwd", c.f); setp("ZpPos", c.p); setp("ZpProj", pj);
	}
	if (!g_lampOn) return;
	auto setl = [rt](const char *n, const float *v) { const effect_uniform_variable u = rt->find_uniform_variable(zlight::FILE_NAME, n); if (u.handle != 0) rt->set_uniform_value_float(u, v, 4); };
	float lc[4] = {}; lamp_rgb(lc); lc[3] = g_lampAmt;
	setl("ZlRight", c.r); setl("ZlUp", c.u); setl("ZlFwd", c.f); setl("ZlLamp", lc); setl("ZlOpt", o);
}
void sky_apply(effect_runtime *rt)
{
	if (rt == nullptr) return;
	const effect_technique t = rt->find_technique(zfsky::FILE_NAME, zfsky::TECH);
	g_fskyFound = t.handle != 0 ? 1 : 0;
	if (t.handle == 0) return;
	const bool want = sky_on() > 0;
	if (rt->get_technique_state(t) != want) rt->set_technique_state(t, want);
	if (!want) return;
	std::vector<effect_technique> all; // ฟ้าต้องวาดก่อนอย่างอื่น (สีภาพ/ของร่วงจะได้อยู่บนฟ้า)
	rt->enumerate_techniques(nullptr, [&all](effect_runtime *, effect_technique x) { all.push_back(x); });
	if (all.empty() || all[0].handle == t.handle) return;
	all.erase(std::remove_if(all.begin(), all.end(), [t](const effect_technique &x) { return x.handle == t.handle; }), all.end());
	all.insert(all.begin(), t);
	rt->reorder_techniques(all.size(), all.data());
}
void sky_diag(FILE *f)
{
	float r[3]; { std::lock_guard<std::mutex> l(g_camMtx); for (int i = 0; i < 3; ++i) r[i] = g_cam.f[i]; }
	{ std::lock_guard<std::mutex> l(g_camMtx); fprintf(f, "campos=%.1f,%.1f,%.1f ok=%d depth=%g,%g\n", g_cam.p[0], g_cam.p[1], g_cam.p[2], int(g_cam.p[3]), g_cam.z[0], g_cam.z[1]); }
	fprintf(f, "lamplight=%d found=%d amt=%.2f\n", int(g_lampOn), g_lampFound, g_lampAmt);
	fprintf(f, "fullsky=%d found=%d cam=%u age=%d fwd=%.2f,%.2f,%.2f pre=%d bbdraw=%u,%u,%u,%u,%u,%u\n", sky_on(), g_fskyFound, g_camN, g_camAge, r[0], r[1], r[2], int(g_skyTex[0].handle != 0), g_bbVerts[0].load(), g_bbVerts[1].load(), g_bbVerts[2].load(), g_bbVerts[3].load(), g_bbVerts[4].load(), g_bbVerts[5].load());
}
void on_destroy_runtime(effect_runtime *rt) { sky_free(); if (g_rt == rt) g_rt = nullptr; }

// เปิดเฉพาะแบบที่เลือก ปิดที่เหลือ (ReShade โหลดเอฟเฟกต์ใหม่ / เปลี่ยนในเมนู)
void petal_apply(effect_runtime *rt)
{
	if (rt == nullptr) return;
	int found = 0;
	for (int i = 0; i < 3; ++i) {
		const effect_technique t = rt->find_technique(zpetal::FILE_NAME, zpetal::TECH[i]);
		if (t.handle == 0) continue;
		++found;
		const bool want = g_petal == i + 1;
		if (rt->get_technique_state(t) != want) rt->set_technique_state(t, want);
	}
	g_petalFound = found > 0 ? 1 : 0;
}
void on_reloaded_effects(effect_runtime *rt) { g_rt = rt; g_petalFound = -1; g_fskyFound = -1; g_lampFound = -1; petal_apply(rt); sky_apply(rt); } // หลังโหลดใหม่ ตัวจับ technique เดิมใช้ไม่ได้แล้ว
void shot_save(std::vector<uint8_t> bgrx, UINT w, UINT h, std::wstring path);
void shot_to_clip(std::wstring path);
bool to_bgrx(const uint8_t *src, size_t pitch, uint32_t w, uint32_t h, format f, std::vector<uint8_t> &out);
// ReShade บางรุ่นส่งเหตุการณ์โหลดเสร็จก่อนสร้าง technique → ลองหาซ้ำทุก ~1 วิ จนกว่าจะเจอ
void on_reshade_present(effect_runtime *rt)
{
	static uint32_t n = 0;
	g_rt = rt;
	if ((g_petalFound != 1 || g_fskyFound != 1) && ++n % 60 == 0) { petal_apply(rt); sky_apply(rt); }
	lamp_tick(rt);
	{ static int po = -1, fr = 0; if (po < 0) po = GetEnvironmentVariableA("ZAN_PICKOPEN", nullptr, 0) > 0; if (po == 1 && ++fr >= 150 && fr % 50 == 0) { const bool was = g_overlayOpen; const int res = was ? 2 : int(rt->open_overlay(true, input_source::mouse)); if (res == 1) g_overlayOpen = true; FILE *f = nullptr; if (fopen_s(&f, "Zan_Box.txt", "a") == 0 && f != nullptr) { fprintf(f, "dbg present=%d was=%d res=%d now=%d\n", fr, int(was), res, int(g_overlayOpen)); fclose(f); } } }
	device *const dev = rt->get_device();
	{ const resource bb = rt->get_current_back_buffer(); if (bb.handle != 0) g_bbRes = bb.handle; }
	g_bbDraw = 0;
	// ภาพที่คัดลอกไว้ก่อน HUD (เฟรมนี้) → อ่าน แปลงสีตามชนิดภาพของจอ → บันทึก
	if (g_shotArm == 2) {
		bool ok = false;
		if (g_shotStage.handle != 0) {
			const resource_desc d = dev->get_resource_desc(g_shotStage);
			rt->get_command_queue()->flush_immediate_command_list();
			subresource_data m = {};
			std::vector<uint8_t> px;
			if (dev->map_texture_region(g_shotStage, 0, nullptr, map_access::read_only, &m) && m.data != nullptr) {
				ok = to_bgrx(static_cast<const uint8_t *>(m.data), m.row_pitch, d.texture.width, d.texture.height, g_shotF, px);
				dev->unmap_texture_region(g_shotStage, 0);
			}
			{ self_scope self; dev->destroy_resource(g_shotStage); }
			g_shotStage = { 0 };
			if (ok) { g_shotLast = 1; std::thread(shot_save, std::move(px), UINT(d.texture.width), UINT(d.texture.height), g_shotPath).detach(); }
		}
		g_shotArm = ok ? 0 : 3;
	}
	if (g_shotArm == 1 && ++g_shotWait > 4) g_shotArm = 3; // เกมนี้หาจังหวะก่อน HUD ไม่เจอ
	if (g_shotArm == 3) { // ถ่ายแบบเดิม (ติด HUD)
		g_shotArm = 0; g_shotLast = 2;
		if (!g_shotPath.empty()) { if (g_shotClip) std::thread(shot_to_clip, g_shotPath).detach(); else g_shotBusy = false; } // ไฟล์ของ ReShade สีถูกอยู่แล้ว
		else {
			uint32_t w = 0, h = 0; rt->get_screenshot_width_and_height(&w, &h);
			const resource bb = rt->get_current_back_buffer();
			const format f = bb.handle != 0 ? dev->get_resource_desc(bb).texture.format : format::unknown;
			const uint32_t pitch = format_row_pitch(format_to_default_typed(f, 0), w);
			std::vector<uint8_t> raw(size_t(pitch) * h), px;
			if (w > 0 && h > 0 && w <= 16384 && h <= 16384 && pitch != 0 && rt->capture_screenshot(raw.data()) && to_bgrx(raw.data(), pitch, w, h, f, px))
				std::thread(shot_save, std::move(px), UINT(w), UINT(h), std::wstring()).detach();
			else g_shotBusy = false;
		}
	}
	// ปุ่มถ่ายรูปที่ลูกค้าตั้งเอง · เปิดเมนูอยู่ / กำลังตั้งปุ่ม = ไม่ถ่าย
	if (g_shotKey != 0 && !g_shotBind && !g_overlayOpen && rt->is_key_pressed(g_shotKey) && !g_shotBusy.exchange(true)) {
		g_shotPath.clear(); g_shotWait = 0;
		g_shotArm = g_shotHud ? 3 : 1;
	}
}
bool on_open_overlay(effect_runtime *, bool open, input_source) { g_overlayOpen = open; if (!open) g_shotBind = false; return false; }

// ReShade บันทึกรูปแล้ว → อ่านไฟล์ (WIC) ใส่คลิปบอร์ด ให้วางใน X / Discord ได้เลย (ทำในเธรดแยก ไม่หน่วงเกม)
// ใส่รูป (BGRX 32 บิต เรียงบนลงล่าง) ลงคลิปบอร์ด
bool clip_set(const uint8_t *bgrx, UINT w, UINT h, const std::string &link = std::string())
{
	const size_t stride = size_t(w) * 4, bytes = stride * h;
	HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + bytes);
	if (g == nullptr) return false;
	uint8_t *m = static_cast<uint8_t *>(GlobalLock(g));
	BITMAPINFOHEADER bi = {}; bi.biSize = sizeof(bi); bi.biWidth = LONG(w); bi.biHeight = LONG(h); bi.biPlanes = 1; bi.biBitCount = 32; bi.biCompression = BI_RGB; bi.biSizeImage = DWORD(bytes);
	memcpy(m, &bi, sizeof(bi));
	for (UINT y = 0; y < h; ++y) memcpy(m + sizeof(bi) + size_t(h - 1 - y) * stride, bgrx + size_t(y) * stride, stride); // DIB เก็บจากล่างขึ้นบน
	GlobalUnlock(g);
	bool set = false;
	for (int i = 0; i < 10 && !set; ++i) {
		if (OpenClipboard(nullptr)) { 
			EmptyClipboard();
			if (!link.empty()) { // ช่องข้อความ = ได้ลิงก์ · ที่รับรูป = ยังได้รูป
				if (HGLOBAL t = GlobalAlloc(GMEM_MOVEABLE, (link.size() + 1) * sizeof(wchar_t))) {
					wchar_t *p = static_cast<wchar_t *>(GlobalLock(t));
					for (size_t k = 0; k <= link.size(); ++k) p[k] = k < link.size() ? wchar_t(uint8_t(link[k])) : 0; // ลิงก์มีแต่อักษรอังกฤษ
					GlobalUnlock(t);
					if (SetClipboardData(CF_UNICODETEXT, t) == nullptr) GlobalFree(t);
				}
			}
			set = SetClipboardData(CF_DIB, g) != nullptr;
			CloseClipboard();
		}
		if (!set) Sleep(100);
	}
	if (!set) GlobalFree(g);
	return set;
}

// ขอลิงก์จากโปรแกรม Zan Booster (app/zanlink.go) แล้วใส่คลิปบอร์ดซ้ำพร้อมลิงก์ · เธรดแยก ปุ่มถ่ายรูปใช้ต่อได้ระหว่างรอ
void shot_link(const std::vector<uint8_t> &bgrx, UINT w, UINT h, const std::wstring &path, DWORD seq)
{
	const uint32_t no = ++g_linkNo;
	g_linkState = 1;
	const std::string id = std::to_string(GetCurrentProcessId()) + "-" + std::to_string(no);
	const std::wstring base = g_logFile.substr(0, g_logFile.find_last_of(L"\\/") + 1), req = base + L"Zan_Shot.req", tmp = base + L"Zan_Shot.rq", res = base + L"Zan_Shot.res";
	const int n = WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, nullptr, 0, nullptr, nullptr);
	std::string p(n > 0 ? n - 1 : 0, 0);
	if (n > 1) WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, &p[0], n, nullptr, nullptr);
	std::string link;
	FILE *f = _wfopen(tmp.c_str(), L"wb");
	if (f != nullptr) {
		fprintf(f, "%s\n%s\n", id.c_str(), p.c_str()); fclose(f);
		if (MoveFileExW(tmp.c_str(), req.c_str(), MOVEFILE_REPLACE_EXISTING)) {
			for (int i = 0; i < 125 && link.empty() && g_linkNo == no; ++i) { // ไม่เกิน 25 วิ
				Sleep(200);
				FILE *r = _wfopen(res.c_str(), L"rb");
				if (r == nullptr) continue;
				char b[512] = {}; fread(b, 1, sizeof(b) - 1, r); fclose(r);
				const std::string t = b; const size_t e = t.find('\n');
				if (e == std::string::npos || t.compare(0, e, id) != 0) continue;
				link = t.substr(e + 1, t.find('\n', e + 1) - e - 1);
				DeleteFileW(res.c_str());
			}
			if (g_linkNo == no && link.empty()) DeleteFileW(req.c_str());
		}
	}
	if (g_linkNo != no) return; // ถ่ายรูปใหม่แล้ว
	bool ok = link.compare(0, 8, "https://") == 0;
	for (char c : link) if (c <= 32 || c > 126) ok = false;
	if (ok && GetClipboardSequenceNumber() == seq) ok = clip_set(bgrx.data(), w, h, link); // ลูกค้าคัดลอกอย่างอื่นไปแล้ว = ไม่ทับ
	else ok = false;
	if (g_linkNo == no) g_linkState = ok ? 2 : 3;
}

// ชื่อปุ่มสำหรับโชว์ในเมนู
std::string key_name(uint32_t vk)
{
	if (vk == VK_SNAPSHOT) return "PrintScreen";
	if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
	UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
	switch (vk) { case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT: case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_DIVIDE: case VK_NUMLOCK: sc |= 0x100; }
	char b[64] = {};
	if (sc != 0 && GetKeyNameTextA(LONG(sc << 16), b, sizeof(b)) > 0) return b;
	char t[16]; snprintf(t, sizeof(t), "ปุ่ม %u", vk); return t;
}

// ที่เก็บรูป: ตามที่ตั้งใน ReShade ([SCREENSHOT] SavePath) ไม่มี = รูปภาพ\Zan Booster\FiveM
std::wstring shot_dir()
{
	char v[1024] = {}; size_t n = sizeof(v);
	std::wstring d;
	if (reshade::get_config_value(nullptr, "SCREENSHOT", "SavePath", v, &n) && v[0] != 0) {
		const int k = MultiByteToWideChar(CP_UTF8, 0, v, -1, nullptr, 0);
		d.resize(k > 0 ? k - 1 : 0);
		if (k > 1) MultiByteToWideChar(CP_UTF8, 0, v, -1, &d[0], k);
	}
	if (d.empty()) {
		PWSTR pic = nullptr;
		if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Pictures, 0, nullptr, &pic))) { d = pic; CoTaskMemFree(pic); }
		d += L"\\Zan Booster";
		CreateDirectoryW(d.c_str(), nullptr);
		d += L"\\FiveM";
	}
	CreateDirectoryW(d.c_str(), nullptr);
	return d;
}

// ภาพจอ (ชนิดตามการ์ดจอ/เกม) → BGRX 8 บิต · FiveM ใช้ B8G8R8A8 (4.21.16-4.21.23 สลับแดง/น้ำเงินผิด = คนตัวฟ้า)
inline float half_f(uint16_t h)
{
	const uint32_t e = (h >> 10) & 31, m = h & 1023;
	const float v = e == 0 ? m / 16777216.f : e == 31 ? 65504.f : std::ldexp(float(m | 1024), int(e) - 25);
	return (h & 0x8000) ? -v : v;
}
bool to_bgrx(const uint8_t *src, size_t pitch, uint32_t w, uint32_t h, format f, std::vector<uint8_t> &out)
{
	f = format_to_default_typed(f, 0);
	const bool rgba = f == format::r8g8b8a8_unorm || f == format::r8g8b8x8_unorm, bgra = f == format::b8g8r8a8_unorm || f == format::b8g8r8x8_unorm;
	const bool r10 = f == format::r10g10b10a2_unorm, b10 = f == format::b10g10r10a2_unorm, hdr = f == format::r16g16b16a16_float;
	if (!rgba && !bgra && !r10 && !b10 && !hdr) return false;
	out.resize(size_t(w) * h * 4);
	for (uint32_t y = 0; y < h; ++y) {
		const uint8_t *row = src + size_t(y) * pitch;
		uint8_t *o = &out[size_t(y) * w * 4];
		for (uint32_t x = 0; x < w; ++x, o += 4) {
			int r, g, b;
			if (hdr) {
				const uint16_t *q = reinterpret_cast<const uint16_t *>(row) + size_t(x) * 4;
				const float c[3] = { half_f(q[0]), half_f(q[1]), half_f(q[2]) };
				int v[3];
				for (int k = 0; k < 3; ++k) { const float l = std::max(0.f, std::min(c[k], 1.f)); v[k] = int(255.f * (l <= .0031308f ? l * 12.92f : 1.055f * std::pow(l, 1.f / 2.4f) - .055f) + .5f); }
				r = v[0]; g = v[1]; b = v[2];
			} else {
				uint32_t c; memcpy(&c, row + size_t(x) * 4, 4);
				if (r10 || b10) { r = int(c & 1023) >> 2; g = int((c >> 10) & 1023) >> 2; b = int((c >> 20) & 1023) >> 2; if (b10) std::swap(r, b); }
				else { r = int(c & 255); g = int((c >> 8) & 255); b = int((c >> 16) & 255); if (bgra) std::swap(r, b); }
			}
			o[0] = uint8_t(b); o[1] = uint8_t(g); o[2] = uint8_t(r); o[3] = 255;
		}
	}
	return true;
}

// เก็บรูป (WIC) + คัดลอก (เธรดแยก) · path ว่าง = ชื่อใหม่ JPG 95 · มี = เขียนทับไฟล์ของ ReShade (ชนิดตามนามสกุล)
void shot_save(std::vector<uint8_t> bgrx, UINT w, UINT h, std::wstring path)
{
	g_shotState = 1;
	bool ok = false;
	const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	std::wstring ext;
	if (!path.empty()) { const size_t d = path.find_last_of(L'.'); if (d != std::wstring::npos) for (wchar_t c : path.substr(d)) ext += wchar_t(towlower(c)); }
	GUID cont = GUID_ContainerFormatJpeg;
	if (ext == L".png") cont = GUID_ContainerFormatPng;
	else if (ext == L".bmp") cont = GUID_ContainerFormatBmp;
	else if (ext != L".jpg" && ext != L".jpeg") path.clear(); // jxl ฯลฯ: ไม่เขียนทับ เก็บเป็น jpg ใหม่
	if (path.empty()) {
		SYSTEMTIME st; GetLocalTime(&st);
		wchar_t name[96]; swprintf(name, 96, L"\\FiveM %04d-%02d-%02d %02d-%02d-%02d-%03d.jpg", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
		path = shot_dir() + name; cont = GUID_ContainerFormatJpeg;
	}
	IWICImagingFactory *fac = nullptr; IWICStream *str = nullptr; IWICBitmapEncoder *enc = nullptr; IWICBitmapFrameEncode *fr = nullptr; IPropertyBag2 *bag = nullptr;
	if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fac))) &&
	    SUCCEEDED(fac->CreateStream(&str)) && SUCCEEDED(str->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
	    SUCCEEDED(fac->CreateEncoder(cont, nullptr, &enc)) && SUCCEEDED(enc->Initialize(str, WICBitmapEncoderNoCache)) &&
	    SUCCEEDED(enc->CreateNewFrame(&fr, &bag))) {
		if (cont == GUID_ContainerFormatJpeg) {
			PROPBAG2 opt = {}; opt.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
			VARIANT val; VariantInit(&val); val.vt = VT_R4; val.fltVal = .95f;
			bag->Write(1, &opt, &val);
		}
		std::vector<uint8_t> bgr(size_t(w) * h * 3);
		for (size_t i = 0; i < size_t(w) * h; ++i) memcpy(&bgr[i * 3], &bgrx[i * 4], 3);
		WICPixelFormatGUID pf = GUID_WICPixelFormat24bppBGR;
		ok = SUCCEEDED(fr->Initialize(bag)) && SUCCEEDED(fr->SetSize(w, h)) && SUCCEEDED(fr->SetPixelFormat(&pf)) && pf == GUID_WICPixelFormat24bppBGR &&
		     SUCCEEDED(fr->WritePixels(h, w * 3, UINT(bgr.size()), bgr.data())) && SUCCEEDED(fr->Commit()) && SUCCEEDED(enc->Commit());
	}
	if (bag) bag->Release(); if (fr) fr->Release(); if (enc) enc->Release(); if (str) str->Release(); if (fac) fac->Release();
	if (SUCCEEDED(co)) CoUninitialize();
	const bool saved = ok;
	bool clip = false;
	if (g_shotClip) { clip = clip_set(bgrx.data(), w, h); ok = clip && ok; }
	const DWORD seq = GetClipboardSequenceNumber();
	g_shotState = ok ? 2 : 3;
	g_shotBusy = false;
	if (saved && clip && g_shotLink) shot_link(bgrx, w, h, path, seq);
}

void shot_to_clip(std::wstring path)
{
	g_shotState = 1;
	bool ok = false;
	const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
	IWICImagingFactory *fac = nullptr; IWICBitmapDecoder *dec = nullptr; IWICBitmapFrameDecode *fr = nullptr; IWICFormatConverter *cv = nullptr;
	for (int tryN = 0; tryN < 20 && dec == nullptr; ++tryN) { // ReShade เขียนไฟล์ในเธรดของมัน รอให้เปิดได้
		if (fac == nullptr && FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&fac)))) break;
		if (FAILED(fac->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))) { dec = nullptr; Sleep(150); }
	}
	UINT w = 0, h = 0;
	std::vector<uint8_t> px;
	if (dec != nullptr && SUCCEEDED(dec->GetFrame(0, &fr)) && SUCCEEDED(fac->CreateFormatConverter(&cv)) &&
	    SUCCEEDED(cv->Initialize(fr, GUID_WICPixelFormat32bppBGR, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) &&
	    SUCCEEDED(cv->GetSize(&w, &h)) && w > 0 && h > 0 && w <= 16384 && h <= 16384) {
		px.resize(size_t(w) * 4 * h);
		if (SUCCEEDED(cv->CopyPixels(nullptr, w * 4, UINT(px.size()), px.data()))) ok = clip_set(px.data(), w, h);
	}
	if (cv) cv->Release(); if (fr) fr->Release(); if (dec) dec->Release(); if (fac) fac->Release();
	if (SUCCEEDED(co)) CoUninitialize();
	const DWORD seq = GetClipboardSequenceNumber();
	g_shotState = ok ? 2 : 3;
	g_shotBusy = false;
	if (ok && g_shotLink) shot_link(px, w, h, path, seq);
}
// PrintScreen ของ ReShade: บันทึกเสร็จแล้ว (ในเธรดวาด) → เฟรมถัดไปถ่ายใหม่ก่อน HUD แล้วเขียนทับไฟล์เดิม
bool ends_with(const std::wstring &a, const wchar_t *b) { const size_t n = wcslen(b); return a.size() >= n && a.compare(a.size() - n, n, b) == 0; }
void on_screenshot(effect_runtime *, const char *path)
{
	if (path == nullptr) return;
	const int n = MultiByteToWideChar(CP_UTF8, 0, path, -1, nullptr, 0);
	std::wstring w(n > 0 ? n - 1 : 0, L'\0');
	if (n > 1) MultiByteToWideChar(CP_UTF8, 0, path, -1, &w[0], n);
	const std::wstring stem = w.substr(0, w.find_last_of(L'.'));
	if (ends_with(stem, L" Before") || ends_with(stem, L" Overlay")) return; // รูปก่อนเอฟเฟกต์ / รูปติดเมนู ReShade: ไม่แตะ
	if (g_shotBusy.exchange(true)) return;
	if (g_shotHud) { if (g_shotClip) std::thread(shot_to_clip, w).detach(); else g_shotBusy = false; return; }
	g_shotPath = w; g_shotWait = 0; g_shotArm = 1;
}

void extra_load()
{
	char v[32] = {}; size_t n = sizeof(v);
	if (reshade::get_config_value(nullptr, "ZAN", "Petal", v, &n)) g_petal = std::max(0, std::min(atoi(v), 3));
	n = sizeof(v); v[0] = 0; if (reshade::get_config_value(nullptr, "ZAN", "FullSky", v, &n)) g_fsky = std::max(0, std::min(atoi(v), zfsky::N - 1));
	n = sizeof(v); v[0] = 0; if (reshade::get_config_value(nullptr, "ZAN", "FullSkyAmt", v, &n) && v[0]) g_fskyAmt = std::max(.2f, std::min(float(atof(v)), 1.f));
	auto sky_i = [](const char *key, int hi, int def) { char b[8] = {}; size_t k = sizeof(b); return reshade::get_config_value(nullptr, "ZAN", key, b, &k) && b[0] ? std::max(0, std::min(atoi(b), hi)) : def; };
	const int fs = g_fsky; // ยังไม่เคยตั้งแบบใหม่ = ย้ายจากแบบเดิมที่เลือกไว้
	g_skyAuto = sky_i("SkyAuto", 1, 1);
	g_skyDay = sky_i("SkyDay", zfsky::N - 1, fs == 3 || fs == 4 || fs == 6 ? fs : 0);
	g_skyNight = sky_i("SkyNight", zfsky::N - 1, fs == 1 || fs == 2 || fs == 5 ? fs : 0);
	n = sizeof(v); v[0] = 0; if (reshade::get_config_value(nullptr, "ZAN", "UpCur", v, &n)) g_upCur = v;
	n = sizeof(v); v[0] = 0; if (reshade::get_config_value(nullptr, "ZAN", "LampLight", v, &n) && v[0]) g_lampAmt = clamp01(float(atof(v)));
	n = sizeof(v); v[0] = 0; if (reshade::get_config_value(nullptr, "ZAN", "UpReq", v, &n)) g_upReq = v;
	n = sizeof(v); v[0] = 0; if (reshade::get_config_value(nullptr, "ZAN", "ShotClip", v, &n)) g_shotClip = v[0] != '0';
	n = sizeof(v); v[0] = 0; if (reshade::get_config_value(nullptr, "ZAN", "ShotLink", v, &n)) g_shotLink = v[0] == '1';
	n = sizeof(v); v[0] = 0; if (reshade::get_config_value(nullptr, "ZAN", "ShotHud", v, &n)) g_shotHud = v[0] == '1';
	n = sizeof(v); v[0] = 0; if (reshade::get_config_value(nullptr, "ZAN", "ShotKey", v, &n)) g_shotKey = uint32_t(std::max(0, std::min(atoi(v), 254)));
	if (slider_repair()) {
		if (g_fskyAmt <= .205f) { g_fskyAmt = 1; reshade::set_config_value(nullptr, "ZAN", "FullSkyAmt", "1.00"); }
		if (g_lampAmt <= .005f) { g_lampAmt = 1; reshade::set_config_value(nullptr, "ZAN", "LampLight", "1.00"); }
	}
}

bool draw_world()
{
	using namespace zui;
	bool ch = false, tools = false, togged = false;
	// ธีมของหน้า Zan (คืนค่าเดิมตอนจบ)
	ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 8.f);
	ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, 8.f);
	ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 12.f);
	ImGui::PushStyleVar(ImGuiStyleVar_TabRounding, 8.f);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 5));
	ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(1.f, 1.f, 1.f, .07f));
	ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(1.f, 1.f, 1.f, .11f));
	ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(1.f, 1.f, 1.f, .15f));
	ImGui::PushStyleColor(ImGuiCol_SliderGrab, v4(SUN2));
	ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, v4(SUN1));
	ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(1.f, 1.f, 1.f, .07f));
	ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(1.f, 1.f, 1.f, .13f));
	ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(1.f, 1.f, 1.f, .19f));
	ImGui::PushStyleColor(ImGuiCol_Tab, ImVec4(1.f, 1.f, 1.f, .06f));
	ImGui::PushStyleColor(ImGuiCol_TabHovered, v4(alpha(SUN1, 140)));
	ImGui::PushStyleColor(ImGuiCol_TabActive, v4(alpha(SUN1, 200)));
	ImGui::PushStyleColor(ImGuiCol_CheckMark, v4(SUN2));
	ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(1.f, 1.f, 1.f, .08f));
	ImGui::PushStyleColor(ImGuiCol_HeaderHovered, v4(alpha(SUN1, 110)));
	constexpr int N_COLORS = 14, N_VARS = 5;

	// ===== พื้นหลังหน้า Zan: ม่วงเข้มไล่ลงไปอมสีธีม (วาดใต้ทุกอย่าง เริ่มจากตรงนี้ถึงล่างหน้าต่าง) =====
	{
		ImDrawList *dl = ImGui::GetWindowDrawList();
		const ImVec2 p = ImGui::GetCursorScreenPos(), wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
		const ImVec2 a(wp.x, p.y - 6), z(wp.x + ws.x, std::max(p.y + 10, wp.y + ws.y));
		const ImU32 top = mixc(IM_COL32(18, 8, 32, 255), SUN1, .10f), bot = mixc(IM_COL32(26, 10, 30, 255), SUN2, .16f);
		dl->AddRectFilledMultiColor(a, z, top, top, bot, bot);
		dl->AddCircleFilled(ImVec2(z.x - 40, a.y + 30), 120.f, alpha(SUN2, 14), 40);
		dl->AddCircleFilled(ImVec2(a.x + 30, z.y - 60), 160.f, alpha(SUN1, 12), 40);
	}

	// ===== หัว: โลโก้ Z + ชื่อ + สวิตช์ =====
	{
		ImDrawList *dl = ImGui::GetWindowDrawList();
		const ImVec2 p = ImGui::GetCursorScreenPos();
		const float w = ImGui::GetContentRegionAvail().x, h = 66.f, t = float(ImGui::GetTime());
		const ImVec2 q(p.x + w, p.y + h);
		grad_round(dl, p, q, alpha(SUN1, 52), alpha(SUN2, 34), 16.f);
		dl->AddRect(p, q, alpha(mixc(SUN1, SUN2, .5f), g_world ? 110 : 50), 16.f, 0, 1.f);
		dl->PushClipRect(p, q, true);
		const float sx = p.x + std::fmod(t * 60.f, w + 240.f) - 120.f; // แสงกวาดช้า ๆ
		dl->AddRectFilledMultiColor(ImVec2(sx - 70, p.y), ImVec2(sx, q.y), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 16), IM_COL32(255, 255, 255, 16), IM_COL32(255, 255, 255, 0));
		dl->AddRectFilledMultiColor(ImVec2(sx, p.y), ImVec2(sx + 70, q.y), IM_COL32(255, 255, 255, 16), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 16));
		dl->PopClipRect();
		const float fs = ImGui::GetFontSize();
		const ImVec2 l0(p.x + 14, p.y + (h - 40) * .5f), l1(l0.x + 40, l0.y + 40);
		dl->AddRectFilled(ImVec2(l0.x - 3, l0.y - 3), ImVec2(l1.x + 3, l1.y + 3), alpha(SUN1, 50), 14.f);
		grad_round(dl, l0, l1, SUN1, SUN2, 12.f);
		const ImVec2 zs = ImGui::CalcTextSize("Z");
		dl->AddText(ImGui::GetFont(), fs * 1.5f, ImVec2(l0.x + 20 - zs.x * .75f, l0.y + 20 - zs.y * .75f), INK, "Z");
		const float tx = l1.x + 14;
		dl->AddText(ImGui::GetFont(), fs * 1.45f, ImVec2(tx + 1, p.y + 11), IM_COL32(0, 0, 0, 120), "ZAN WORLD");
		dl->AddText(ImGui::GetFont(), fs * 1.45f, ImVec2(tx, p.y + 10), mixc(SUN2, CREAM, .25f), "ZAN WORLD");
		dl->AddText(ImVec2(tx, p.y + 14 + fs * 1.45f), SUB, "ถนน ทางเดิน ใบไม้ · วาดลงรูปของเกมโดยตรง ไม่ซ้อนจอ");
		const char *st = g_world ? "เปิด" : "ปิด";
		const ImVec2 ss = ImGui::CalcTextSize(st);
		dl->AddText(ImVec2(q.x - 70 - ss.x, p.y + (h - ss.y) * .5f), g_world ? CREAM : SUB, st);
		ImGui::SetCursorScreenPos(ImVec2(q.x - 62, p.y + (h - 24) * .5f));
		if (toggle("##world", &g_world)) { ch = true; togged = true; }
		ImGui::SetCursorScreenPos(ImVec2(p.x, q.y + 8));
		ImGui::Dummy(ImVec2(w, 0));
	}

	// หมุนสีอยู่ = รอให้หยุดหมุนแป๊บนึงค่อยเปลี่ยนในเกม (ไม่ทำใหม่ทุกเฟรมที่ลาก)
	if (g_colorDirty != 0 && GetTickCount64() - g_colorDirty > 250) { g_colorDirty = 0; ch = true; }

	// ===== หลอดโหลด (เฉพาะตอนกดเปลี่ยน) =====
	// คิดจาก ทำเสร็จ / (เสร็จ + ค้าง) ของรอบที่กด · เดินหน้าอย่างเดียว ไหลนุ่ม · เกิน 45 วิถือว่าจบ · เสร็จ = เขียว 1.6 วิ แล้วหาย
	if (g_world) {
		const float barY = ImGui::GetCursorPos().y;
		static uint64_t sess = 0; static bool fin = true; static float shown = 0; static double doneAt = -10, startAt = 0;
		const double now = ImGui::GetTime();
		if (g_changeAt != sess) { sess = g_changeAt; fin = false; shown = 0; startAt = now; }
		if (!fin) {
			const int done = g_jobsDone.load(), left = g_jobsLeft.load() + std::max(0, g_jobsBusy.load());
			const bool busy = (left > 0 || g_scan || g_doneGen != g_gen) && now - startAt < 45;
			if (busy || now - startAt < .4) {
				float target = done + left > 0 ? float(done) / float(done + left) : .9f;
				target = std::min(target, .97f);
				if (target > shown) shown = std::min(target, shown + std::max(.002f, (target - shown) * .12f));
				fancy_bar(std::max(.03f, shown), false);
			} else { fin = true; doneAt = now; }
		}
		if (fin && now - doneAt < 1.6) fancy_bar(1.f, true);
		if (ImGui::GetCursorPos().y == barY) ImGui::Dummy(ImVec2(1, 32)); // 4.21.32 เว้นที่ไว้เสมอ เมนูไม่ขยับหนีเมาส์ตอนหลอดโหลดโผล่/หาย
	} else {
		ImGui::PushStyleColor(ImGuiCol_Text, v4(AMBER));
		ImGui::TextWrapped("ปิดอยู่ ทุกอย่างเป็นแบบเดิมของเกม · กดเลือกแบบด้านล่าง ตัวเสริมจะเปิดให้เอง");
		ImGui::PopStyleColor();
	}

	// 4.20.72 สถานะจริง: รูปในเกมตอนนี้ที่ตัวเสริมจะเปลี่ยน / เปลี่ยนแล้ว
	if (g_world && !g_scan && g_doneGen == g_gen) {
		int want = 0;
		for (auto &e : g_orig) if (e.second->shown != 0 || want_sig(e.second->hash, nullptr) != 0) { ++want; break; }
		if (want == 0) {
			ImGui::PushStyleColor(ImGuiCol_Text, v4(AMBER));
			ImGui::TextWrapped(g_orig.empty() ? "ยังไม่เจอรูปถนน/ต้นไม้ที่เกมโหลด · ขับไปรอบเมืองสักพัก ถ้ายังไม่เปลี่ยน ออกแล้วเข้าเซิร์ฟใหม่ (ตัวเสริมต้องเห็นตอนเกมโหลดพื้นผิว)"
			                                  : "ยังไม่มีอะไรให้เปลี่ยน · เลือกแบบในแท็บ ถนน / ทางเดิน / ใบไม้ ก่อน");
			ImGui::PopStyleColor();
		}
	}

	// นับรูปที่จด/อยู่ในรายชื่อ ต่อหมวด (ป้าย "ต้องจดรูปก่อน")
	for (int &c : g_kindCnt) c = 0;
	for (auto &m : g_marks) if (m.second > 0 && m.second < KIND_N) ++g_kindCnt[m.second];
	for (auto &b : g_builtin) if (b.second > 0 && b.second < KIND_N) ++g_kindCnt[b.second];

	ImGui::Spacing();
	if (g_pk.phase > 0) ch |= pick_panel(); // 4.20.89 กรอบจดรูป: หน้าต่างเล็ก เหลือแค่ส่วนกรอบ
	// ===== เมนูด้านซ้าย (4.20.86 แทนแท็บด้านบน) =====
	static int tab = 1; // 1 ถนน · 2 ใบไม้ · 5 จดรูป · 7 ท้องฟ้า น้ำ ไฟ · 8 เอฟเฟกต์ ถ่ายรูป (4.21.15) (4.21.04 เอาชุดสำเร็จ ท้องฟ้า เมือง ออก)
	zui::sl_frame(tab);
	if (g_pk.phase == 0) {
		static const struct { const char *n; int tab; } NAV[] = { { "ถนน", 1 }, { "ทางเดิน", 3 }, { "ใบไม้ หญ้า", 2 }, { "ผนังตึก", 6 }, { "ท้องฟ้า น้ำ", 7 }, { "เอฟเฟกต์", 8 }, { "จดรูป", 5 } };
		ImDrawList *dl = ImGui::GetWindowDrawList();
		const float navW = sl_on() ? 6.f : 112.f; // หน้าต่างทดสอบบน CI แคบ
		ImGui::BeginGroup();
		for (int i = 0; i < int(sizeof(NAV) / sizeof(NAV[0])); ++i) {
			ImGui::PushID(900 + i);
			const ImVec2 p = ImGui::GetCursorScreenPos(), q(p.x + navW, p.y + 34);
			if (ImGui::InvisibleButton("##nav", ImVec2(navW, 34))) tab = NAV[i].tab;
			const bool on = tab == NAV[i].tab, hov = ImGui::IsItemHovered();
			if (on) { dl->AddRectFilled(ImVec2(p.x - 2, p.y - 2), ImVec2(q.x + 2, q.y + 2), alpha(SUN1, 50), 12.f); grad_round(dl, p, q, SUN1, SUN2, 10.f); }
			else dl->AddRectFilled(p, q, hov ? IM_COL32(255, 255, 255, 24) : IM_COL32(255, 255, 255, 10), 10.f);
			const float fh = ImGui::GetFontSize();
			dl->AddCircleFilled(ImVec2(p.x + 14, p.y + 17), 3.5f, on ? INK : alpha(SUN2, hov ? 255 : 170), 12);
			dl->AddText(ImVec2(p.x + 26, p.y + (34 - fh) * .5f), on ? INK : hov ? CREAM : SUB, NAV[i].n);
			ImGui::PopID();
		}
		ImGui::EndGroup();
	}
	if (g_pk.phase == 0) {
	ImGui::SameLine(0, 12);
	ImGui::BeginGroup();
	{
		// ----- ถนน -----
		if (tab == 1) {
			tab_hint("ตัวเสริมหาถนนทั้งเมืองให้เอง ไม่ต้องจด");
			// 4.21.04 เจ้าของ: ถนนต้องเนียน → ผิวเรียบทั้งเส้น 7 แบบ + หลอดสีถนน
			card_begin("ถนน", GOLD, g_style[1] > 0 ? KSTY[1].s[g_style[1]].name : "ต้นฉบับเกม", g_style[1] > 0 ? GOLD : GREY);
			ch |= style_tiles(1);
			if (g_style[1] > 0) hue_row("สีถนน", g_roadHue, true);
			dark_row(g_roadDark);
			pct_row("เปียกเงา", "##wet", g_wet, 0, 1, "ปิด", "ถนนเข้ม สีลึก เงาสะท้อนแสงไฟเหมือนมีน้ำบาง ๆ ทั่วทั้งถนน (ไม่มีแอ่ง) · ใช้กับแบบถนนไหนก็ได้");
			card_end();
			// 4.20.96 เจ้าของอยากได้เส้นขาวจั๊ว · เส้น/ลูกศรของ GTA เป็นรูปแยก (ไม่ได้อยู่ในรูปถนน) ต้องจดด้วยกรอบจดรูปก่อน
			// 4.20.97 ล็อกขาวจั๊ว (lock_styles) เลือกได้แค่สีจากหลอด
			card_begin("เส้นถนน ทางม้าลาย ลูกศร", IM_COL32(245, 245, 245, 255), g_lineHue > 0 ? "สีจากหลอด" : "ขาวจั๊ว", GOLD); // 4.21.26 รายชื่อเส้นติดมาในตัวแล้ว
			hue_row("สีเส้น", g_lineHue, false);
			card_end();
			ch |= kind_card("เสาไฟ / เสาเหล็ก", 24, IM_COL32(200, 205, 215, 255), true); // 4.21.10 จดเสาในกรอบจดรูปก่อน
			card_begin("ภาพคม HD", CYAN, g_hd > 0 ? "เปิด" : "ปิด", g_hd > 0 ? CYAN : GREY);
			pct_row("ความคม", "##hd", g_hd, 0, 1, "ปิด", "ลายถนน ทางเดิน ใบไม้ หญ้า กำแพง เปลือกไม้ คมขึ้น (ทำจากลายเดิมของเกม) · กำแพงกับเปลือกไม้ต้องจดรูปก่อน");
			card_end();
		}
		// ----- ทางเดิน (4.21.04 แยกจากแท็บถนน) -----
		if (tab == 3) {
			tab_hint("ปูลายใหม่ทั้งทางเดิน ร่องและเงาเข้ากับแสงในเกม");
			card_begin("ทางเดิน", IM_COL32(220, 200, 160, 255), g_style[2] > 0 ? KSTY[2].s[g_style[2]].name : "ต้นฉบับเกม", g_style[2] > 0 ? GOLD : GREY);
			ch |= style_tiles(2);
			dark_row(g_walkDark);
			card_end();
		}
		// ----- ใบไม้ -----
		if (tab == 2) {
			tab_hint("หาใบไม้และหญ้าให้เองทั้งเมือง · กดวงกลมสีเลือกสีสำเร็จ หรือวงรุ้งหมุนเลือกสีเอง");
			ch |= kind_card("ใบไม้", 3, GREEN, true);
			ch |= kind_card("หญ้า", 4, IM_COL32(120, 200, 90, 255), true); // 4.21.10
		}
		// ----- ผนังตึก (4.21.07) -----
		if (tab == 6) {
			tab_hint("เปลี่ยนสีผนังตึกและบ้าน ลายอิฐ รอยต่อ หน้าต่าง ยังเป็นของเดิม · แบบหลายสี = แต่ละตึกได้สีไม่เหมือนกัน");
			card_begin("ผนังตึก / บ้าน", IM_COL32(230, 180, 140, 255), g_style[6] > 0 ? KSTY[6].s[g_style[6]].name : "ต้นฉบับเกม", g_style[6] > 0 ? GOLD : GREY);
			ch |= style_tiles(6);
			if (is_custom(6, g_style[6])) ch |= color_row("สี", 6);
			card_end();
		}
		// ----- ท้องฟ้า น้ำ ไฟถนน (4.21.15) -----
		if (tab == 7) {
			// 4.21.20 เปลี่ยนทั้งท้องฟ้า
			card_begin("เปลี่ยนทั้งท้องฟ้า", IM_COL32(120, 190, 255, 255), sky_on() == 0 ? "ของเกม" : g_skyAuto > 0 ? "ตามเวลา" : zfsky::NAMES[g_fsky], sky_on() > 0 ? CYAN : GREY);
			bool byTime = g_skyAuto > 0;
			if (toggle("##skyauto", &byTime)) { g_skyAuto = byTime ? 1 : 0; reshade::set_config_value(nullptr, "ZAN", "SkyAuto", byTime ? "1" : "0"); sky_apply(g_rt); }
			ImGui::SameLine(0, 10);
			ImGui::TextUnformatted("เปลี่ยนตามเวลาในเมือง");
			if (byTime) {
				static const int DAY[4] = { 0, 4, 3, 6 }, NIGHT[4] = { 0, 1, 2, 5 };
				for (int part = 0; part < 2; ++part) {
					std::atomic<int> &g = part == 0 ? g_skyDay : g_skyNight;
					ImGui::TextDisabled(part == 0 ? "กลางวัน" : "กลางคืน");
					for (int i = 0; i < 4; ++i) {
						const int s = part == 0 ? DAY[i] : NIGHT[i];
						if (i % 2 != 0) ImGui::SameLine(0, 6);
						ImGui::PushID(780 + part * 10 + i);
						if (tile(zfsky::NAMES[s], g == s, 150, CYAN, 32) && g != s) {
							g = s;
							char v[4]; snprintf(v, sizeof(v), "%d", s); reshade::set_config_value(nullptr, "ZAN", part == 0 ? "SkyDay" : "SkyNight", v);
							sky_apply(g_rt);
						}
						ImGui::PopID();
					}
				}
			} else for (int i = 0; i < zfsky::N; ++i) {
				if (i % 2 != 0) ImGui::SameLine(0, 6);
				ImGui::PushID(760 + i);
				if (tile(zfsky::NAMES[i], g_fsky == i, 150, CYAN, 32) && g_fsky != i) {
					g_fsky = i;
					char v[4]; snprintf(v, sizeof(v), "%d", i); reshade::set_config_value(nullptr, "ZAN", "FullSky", v);
					sky_apply(g_rt);
				}
				ImGui::PopID();
			}
			if (sky_on() > 0) {
				const float was = g_fskyAmt;
				pct_row("ความเข้ม", "##fsky", g_fskyAmt, .2f, 1, "", "ลดลง = เห็นฟ้าเดิมของเกมปนอยู่");
				if (g_fskyAmt != was) { char v[16]; snprintf(v, sizeof(v), "%.2f", g_fskyAmt); reshade::set_config_value(nullptr, "ZAN", "FullSkyAmt", v); }
			}
			ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + row_w());
			ImGui::TextDisabled(g_skyAuto > 0 ? "เช้าใช้แบบกลางวัน เย็นเป็นฟ้าของเกม พอมืดแบบกลางคืนค่อย ๆ โผล่ขึ้นมาเอง" : "ใช้แบบเดียวทั้งวันทั้งคืน · แบบกลางคืนสวยสุดตอนในเกมมืด");
			if (sky_on() > 0 && g_fskyFound == 0) ImGui::TextColored(v4(AMBER), "ยังไม่เจอเอฟเฟกต์ ZanSky · ออกเกมแล้วเข้าใหม่");
			ImGui::PopTextWrapPos();
			card_end();
			tab_hint("เปลี่ยนรูปของเกมโดยตรง ไม่ซ้อนจอ · ต้องจดรูปก่อน (เมนูซ้าย จดรูป → เปิดกรอบจดรูป ลากคลุมเมฆ ดาว น้ำ หรือโคมไฟ) · ทีมงานจดแล้วทุกคนได้เอง");
			ch |= kind_card("เมฆ", 10, IM_COL32(235, 240, 250, 255), true);
			ch |= kind_card("ดาวกลางคืน / ออโรร่า", 11, IM_COL32(150, 120, 255, 255), false);
			ch |= kind_card("น้ำ ทะเล สระ", 15, IM_COL32(80, 180, 240, 255), true);
			ch |= kind_card("ไฟถนน / โคมไฟ", 16, IM_COL32(255, 170, 70, 255), true);
		}
		// ----- เอฟเฟกต์ ถ่ายรูป (4.21.15) -----
		if (tab == 8) {
			tab_hint("ของพวกนี้ไม่แตะเกม ปิดได้ทุกเมื่อ");
			card_begin("ของร่วงบนจอ", IM_COL32(255, 170, 200, 255), g_petal == 0 ? "ปิด" : g_petal == 1 ? "ซากุระ" : g_petal == 2 ? "ใบไม้แดง" : "หิมะ", g_petal > 0 ? SUN2 : GREY);
			{
				static const char *const PN[] = { "ปิด", "กลีบซากุระ", "ใบไม้แดง", "หิมะ" };
				for (int i = 0; i < 4; ++i) {
					if (i % 2 != 0) ImGui::SameLine(0, 6);
					ImGui::PushID(700 + i);
					if (tile(PN[i], g_petal == i, 150, SUN2, 32) && g_petal != i) {
						g_petal = i;
						char v[4]; snprintf(v, sizeof(v), "%d", i);
						reshade::set_config_value(nullptr, "ZAN", "Petal", v);
						petal_apply(g_rt);
					}
					ImGui::PopID();
				}
				ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + row_w());
				ImGui::TextDisabled("วาดทับจอแบบเอฟเฟกต์ ReShade · กลางจอจางลงไม่บังเป้า · สีตามแสงในฉาก กลางคืนไม่เรืองแสง");
				if (g_petal > 0 && g_petalFound == 0) ImGui::TextColored(v4(AMBER), "ยังไม่เจอเอฟเฟกต์ ZanPetals · ออกเกมแล้วเข้าใหม่ (ReShade โหลดเอฟเฟกต์ตอนเปิดเกม)");
				ImGui::PopTextWrapPos();
			}
			card_end();
			card_begin("Zan Upscale", CYAN, g_upReq.empty() ? (g_upCur == "perf" ? "ลื่น" : g_upCur == "quality" ? "สวย" : g_upCur == "ultra" ? "สวยสุด" : "ปิด") : "รอเข้าเกมรอบหน้า", g_upReq.empty() ? (g_upCur.empty() || g_upCur == "off" ? GREY : CYAN) : AMBER);
			{
				static const char *const UK[] = { "off", "perf", "quality", "ultra" };
				static const char *const UN[] = { "ปิด", "ลื่น x0.75", "สวย x1.5", "สวยสุด x2" };
				const std::string &cur = g_upReq.empty() ? g_upCur : g_upReq;
				for (int i = 0; i < 4; ++i) {
					if (i % 2 != 0) ImGui::SameLine(0, 6);
					ImGui::PushID(720 + i);
					const bool on = cur == UK[i] || (i == 0 && cur.empty());
					if (tile(UN[i], on, 150, CYAN, 32) && !on) {
						g_upReq = (g_upCur == UK[i] || (i == 0 && g_upCur.empty())) ? std::string() : std::string(UK[i]);
						reshade::set_config_value(nullptr, "ZAN", "UpReq", g_upReq.c_str());
					}
					ImGui::PopID();
				}
				ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + row_w());
				ImGui::TextDisabled("ความละเอียดที่เกมวาด + Zan Sharp ลับภาพ · ลื่น = FPS เพิ่ม · สวย/สวยสุด = ภาพเนียนขึ้น กินการ์ดจอ");
				ImGui::TextDisabled("เกมอ่านค่านี้ตอนเปิด โปรแกรม Zan Booster ตั้งให้ตอนปิดเกม แล้วเห็นผลรอบหน้า (ตั้งในเมนูกราฟิกของเกมได้ทันทีที่ Frame Scaling)");
				ImGui::PopTextWrapPos();
			}
			card_end();
			card_begin("ถ่ายรูปติดรีเชด", GOLD, g_shotState == 2 ? "คัดลอกแล้ว" : nullptr, GREEN);
			{
				ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + row_w());
				ImGui::Text("กด %s ในเกม รูปมีเอฟเฟกต์ครบ ไม่ติดเมนูและ HUD ของเกม", g_shotKey != 0 ? key_name(g_shotKey).c_str() : "PrintScreen");
				ImGui::TextDisabled("เก็บที่ รูปภาพ\\Zan Booster\\FiveM (โปรแกรมตั้งให้)");
				ImGui::PopTextWrapPos();
				row_label("ปุ่มถ่ายรูป");
				if (g_shotBind) {
					const uint32_t k = g_rt != nullptr ? g_rt->last_key_pressed() : 0;
					if (k == VK_ESCAPE) g_shotBind = false;
					else if (k > VK_XBUTTON2 && k != VK_SHIFT && k != VK_CONTROL && k != VK_MENU && k != VK_LWIN && k != VK_RWIN && k != VK_HOME) {
						g_shotKey = k == VK_SNAPSHOT ? 0 : k; g_shotBind = false;
						char t[8]; snprintf(t, sizeof(t), "%u", g_shotKey); reshade::set_config_value(nullptr, "ZAN", "ShotKey", t);
					}
					if (tile("กดปุ่มที่ต้องการ... (Esc ยกเลิก)", true, 240, GOLD, 30)) g_shotBind = false;
				} else {
					if (tile((g_shotKey != 0 ? key_name(g_shotKey) : std::string("PrintScreen")).c_str(), false, 130, GOLD, 30)) g_shotBind = true;
					ImGui::SameLine(0, 6);
					if (tile("เปลี่ยนปุ่ม", false, 100, GOLD, 30)) g_shotBind = true;
					if (g_shotKey != 0) { ImGui::SameLine(0, 6); if (tile("กลับเป็น PrintScreen", false, 150, GREY, 30)) { g_shotKey = 0; reshade::set_config_value(nullptr, "ZAN", "ShotKey", "0"); } }
				}
				row_label("คัดลอกรูป");
				if (toggle("##shotclip", &g_shotClip)) reshade::set_config_value(nullptr, "ZAN", "ShotClip", g_shotClip ? "1" : "0");
				ImGui::SameLine(0, 10);
				ImGui::AlignTextToFramePadding();
				ImGui::TextDisabled(g_shotClip ? "ถ่ายแล้วเปิด X / Discord กด Ctrl+V ได้เลย" : "ไม่คัดลอก");
				if (g_shotState == 3) ImGui::TextColored(v4(AMBER), "รูปล่าสุดคัดลอกไม่ได้ เปิดจากโฟลเดอร์แทน");
				if (g_shotClip) { // 4.21.31
					row_label("วางเป็นลิงก์");
					if (toggle("##shotlink", &g_shotLink)) { reshade::set_config_value(nullptr, "ZAN", "ShotLink", g_shotLink ? "1" : "0"); g_linkState = 0; }
					ImGui::SameLine(0, 10);
					ImGui::AlignTextToFramePadding();
					ImGui::TextDisabled(g_shotLink ? "วางในช่องลิงก์รูปของมือถือในเกมได้" : "ปิดอยู่ วางได้เฉพาะรูป");
					ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + row_w());
					ImGui::TextDisabled("รูปจะขึ้นเน็ต ใครมีลิงก์เปิดดูได้ เก็บไว้ไม่เกิน 30 วัน ต้องเปิดโปรแกรม Zan Booster ไว้ด้วย");
					if (g_shotLink && g_linkState == 1) ImGui::TextColored(v4(GOLD), "กำลังทำลิงก์...");
					if (g_shotLink && g_linkState == 2) ImGui::TextColored(v4(GREEN), "ลิงก์พร้อมแล้ว กด Ctrl+V ได้เลย");
					if (g_shotLink && g_linkState == 3) ImGui::TextColored(v4(AMBER), "ทำลิงก์ไม่ได้ เช็กว่าเปิด Zan Booster อยู่และเน็ตใช้ได้ แล้วถ่ายใหม่");
					ImGui::PopTextWrapPos();
				}
			}
			card_end();
		}
		// ----- จดรูป / ขั้นสูง -----
		if (tab == 5) {
			tools = true;
			card_begin("กรอบจดรูป (ง่ายสุด)", SUN2, "ใหม่", SUN2); // 4.20.89
			ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + row_w());
			ImGui::TextUnformatted("ลากกรอบคลุมถนน ทางเดิน หรือใบไม้ที่ยังไม่เปลี่ยน แล้วกดหา ตัวเสริมจะวาดเส้นล้อมส่วนที่เจอ แล้วถามว่าคืออะไร");
			ImGui::PopTextWrapPos();
			ImGui::Spacing();
			if (tile("เปิดกรอบจดรูป", true, 180, SUN2, 36)) { g_pk.phase = 5; g_pk.msg = nullptr; g_world = true; }
			card_end();
			card_begin("หาให้อัตโนมัติ", GREEN);
			if (ImGui::Checkbox("ถนนทั้งเมือง", &g_autoRoad)) { reshade::set_config_value(nullptr, "ZAN", "AutoRoad", g_autoRoad ? "1" : "0"); ch = true; }
			ImGui::SameLine(0, 24);
			if (ImGui::Checkbox("ใบไม้ทั้งเมือง", &g_autoTree)) { reshade::set_config_value(nullptr, "ZAN", "AutoTree", g_autoTree ? "1" : "0"); ch = true; }
			if (ImGui::Checkbox("จดถนนให้อัตโนมัติ (ดูว่าเกมวาดรูปไหนเป็นพื้น แม่นขึ้นทุกครั้งที่เล่น)", &g_autoMark)) reshade::set_config_value(nullptr, "ZAN", "AutoMark", g_autoMark ? "1" : "0");
			if (g_autoMark) {
				int nr = 0, nn = 0;
				for (auto &m : g_markInfo) if (m.second.rfind("auto", 0) == 0) { if (m.second == "auto") ++nr; else ++nn; }
				ImGui::TextDisabled(nr + nn > 0 ? "จดเองแล้ว: ถนน %d · ไม่ใช่ถนน %d (เก็บใน Zan_Tex.ini)" : "ยังไม่ได้จด · ขับรถไปรอบเมืองสักพัก ตัวเสริมจะจดเอง", nr, nn);
			}
			card_end();
			card_begin("ตารางรูปทั้งหมด (ขั้นสูง)", AMBER);
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(.78f, .82f, .89f, 1.f));
			ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + row_w());
			ImGui::TextUnformatted("1. กด \"เริ่มจดรูป\"");
			ImGui::TextUnformatted("2. หารูปถนนหรือทางเดินที่ยังไม่เปลี่ยน");
			ImGui::TextUnformatted("3. ชี้เมาส์ที่รูป ส่วนนั้นในเกมจะเป็นสีชมพู");
			ImGui::TextUnformatted("4. คลิกรูป แล้วเลือกว่าเป็นอะไร");
			ImGui::PopStyleColor();
			ImGui::PopTextWrapPos();
			ImGui::Spacing();
			if (!g_adv) {
				if (tile("เริ่มจดรูป", false, 160, AMBER)) {
					g_adv = true; reshade::set_config_value(nullptr, "ZAN", "Advanced", "1");
					g_record = true; reshade::set_config_value(nullptr, "ZAN", "Record", "1");
					g_show = 3; g_page = 0;
				}
			} else ImGui::TextColored(v4(GREEN), "เปิดส่วนจดรูปแล้ว อยู่ด้านล่าง");
			card_end();
		}
		ImGui::EndGroup();
	}
	}
	ImGui::PopStyleColor(N_COLORS);
	ImGui::PopStyleVar(N_VARS);
	if (ch) {
		if (!togged && !g_world) g_world = true; // 4.20.72 เลือกแบบ/ชุด/สี = เปิดใช้ให้เลย (ปิดเองได้ที่สวิตช์)
		changed();
	}
	ImGui::Spacing();
	return tools;
}

// เดาชนิดรูปจากสีเฉลี่ย (สุ่มอ่าน 256 จุด) ให้หารูปถนนในรายการง่ายขึ้น
// 4.20.41 คืน 4 = น่าจะเป็นยางมะตอย (ถนนทั้งเมืองเปลี่ยนให้เอง): เทาเข้ม ไม่มีสี ลายสม่ำเสมอ รูปใหญ่
// 4.20.46 เส้นเลน (คืน 7) / ลูกศร (คืน 9): รูปโปร่งใส ส่วนทึบเป็นขาว/เหลือง ขอบคม (ควัน/เมฆโปร่งแบบนุ่ม ไม่นับ)
// รูปยาว (ยาวกว่ากว้าง 2 เท่าขึ้นไป) = เส้น · รูปเกือบจัตุรัส = ลูกศร/ตัวหนังสือบนถนน
int marking_guess(const resource_desc &d, const subresource_data &s, tkind t)
{
	const uint32_t W = d.texture.width, H = d.texture.height;
	if (W < 64 || H < 64 || s.data == nullptr) return 0;
	const uint8_t *p = static_cast<const uint8_t *>(s.data);
	const bool bc = t == tkind::bc1 || t == tkind::bc23;
	const bool bc3 = d.texture.format >= format::bc3_typeless && d.texture.format <= format::bc3_unorm_srgb;
	const uint32_t cw = bc ? (W + 3) / 4 : W, ch = bc ? (H + 3) / 4 : H;
	int tot = 0, opq = 0, soft = 0; double r = 0, g = 0, b = 0;
	for (int i = 0; i < 24; ++i)
		for (int j = 0; j < 24; ++j) {
			const uint32_t x = (cw * (2 * j + 1)) / 48, y = (ch * (2 * i + 1)) / 48;
			float px[16][4]; int np = 16;
			if (bc) {
				const uint8_t *blk = p + size_t(y) * s.row_pitch + size_t(x) * (t == tkind::bc1 ? 8 : 16);
				zroad::bc_decode_color(blk + (t == tkind::bc1 ? 0 : 8), t == tkind::bc1, px);
				if (t == tkind::bc23) {
					if (bc3) {
						const float a0 = blk[0] / 255.f, a1 = blk[1] / 255.f; float pal[8] = { a0, a1 };
						if (blk[0] > blk[1]) for (int k = 1; k <= 6; ++k) pal[k + 1] = ((7 - k) * a0 + k * a1) / 7;
						else { for (int k = 1; k <= 4; ++k) pal[k + 1] = ((5 - k) * a0 + k * a1) / 5; pal[6] = 0; pal[7] = 1; }
						uint64_t bits = 0; for (int k = 0; k < 6; ++k) bits |= uint64_t(blk[2 + k]) << (8 * k);
						for (int q = 0; q < 16; ++q) px[q][3] = pal[(bits >> (3 * q)) & 7];
					} else {
						for (int q = 0; q < 16; ++q) px[q][3] = ((blk[q / 2] >> ((q & 1) * 4)) & 15) / 15.f;
					}
				}
			} else {
				np = 1;
				const uint8_t *q = p + size_t(y) * s.row_pitch + size_t(x) * 4; const bool bg = t == tkind::bgra;
				px[0][0] = q[bg ? 2 : 0] / 255.f; px[0][1] = q[1] / 255.f; px[0][2] = q[bg ? 0 : 2] / 255.f; px[0][3] = q[3] / 255.f;
			}
			for (int q = 0; q < np; ++q) {
				++tot;
				const float a = px[q][3];
				if (a > .85f) { ++opq; r += px[q][0]; g += px[q][1]; b += px[q][2]; }
				else if (a > .15f) ++soft;
			}
		}
	if (tot == 0 || opq < tot * .03 || opq > tot * .75 || soft > tot * .2) return 0;
	r /= opq; g /= opq; b /= opq;
	const double L = (r + g + b) / 3, sat = std::max({ r, g, b }) - std::min({ r, g, b });
	const bool white = sat < .12 && L > .5;
	const bool yellow = r > .5 && g > .38 && b < r - .2 && r - g < .3;
	if (!white && !yellow) return 0;
	return float(std::max(W, H)) / float(std::min(W, H)) >= 2.f ? 7 : 9;
}

// 4.20.63 รูปท้องฟ้า (โชว์ในหน้าหารูปแบบ "ท้องฟ้า"): ไม่มีสี และ มืดเกือบดำ (ดาว/ดวงจันทร์บนพื้นดำ) หรือ ขาวเทาสว่าง/ฟ้าอ่อน (เมฆ)
bool sky_guess(const resource_desc &d, const subresource_data &s)
{
	const tkind t = tex_kind(d.texture.format);
	if (t == tkind::none || s.data == nullptr) return false;
	const uint8_t *p = static_cast<const uint8_t *>(s.data);
	const uint32_t W = d.texture.width, H = d.texture.height;
	const bool bc = t == tkind::bc1 || t == tkind::bc23;
	const uint32_t cw = bc ? (W + 3) / 4 : W, ch = bc ? (H + 3) / 4 : H;
	double r = 0, g = 0, b = 0, sat = 0, dark = 0; int n = 0;
	for (int i = 0; i < 12; ++i)
		for (int j = 0; j < 12; ++j) {
			const uint32_t x = (cw * (2 * j + 1)) / 24, y = (ch * (2 * i + 1)) / 24;
			float c[3];
			if (bc) {
				float blk[16][4];
				zroad::bc_decode_color(p + size_t(y) * s.row_pitch + size_t(x) * (t == tkind::bc1 ? 8 : 16) + (t == tkind::bc1 ? 0 : 8), t == tkind::bc1, blk);
				c[0] = (blk[0][0] + blk[15][0]) / 2; c[1] = (blk[0][1] + blk[15][1]) / 2; c[2] = (blk[0][2] + blk[15][2]) / 2;
			} else {
				const uint8_t *q = p + size_t(y) * s.row_pitch + size_t(x) * 4; const bool bg = t == tkind::bgra;
				c[0] = q[bg ? 2 : 0] / 255.f; c[1] = q[1] / 255.f; c[2] = q[bg ? 0 : 2] / 255.f;
			}
			r += c[0]; g += c[1]; b += c[2]; ++n;
			sat += std::max({ c[0], c[1], c[2] }) - std::min({ c[0], c[1], c[2] });
			dark += (c[0] + c[1] + c[2]) < .15f;
		}
	r /= n; g /= n; b /= n; sat /= n; dark /= n;
	const double L = (r + g + b) / 3;
	if (b > .7 && std::fabs(r - .5) < .2 && std::fabs(g - .5) < .2) return false; // normal map
	if (dark > .85) return true;                                                   // พื้นดำ (ดาว ดวงจันทร์)
	return sat < .14 && L > .45 && b >= r - .02;                                   // ขาวเทา / ฟ้าอ่อน (เมฆ)
}

int tex_guess(const resource_desc &d, const subresource_data &s)
{
	const tkind t = tex_kind(d.texture.format);
	if (t == tkind::none || s.data == nullptr) return 0;
	const uint8_t *p = static_cast<const uint8_t *>(s.data);
	const uint32_t W = d.texture.width, H = d.texture.height;
	const bool bc = t == tkind::bc1 || t == tkind::bc23;
	const uint32_t cw = bc ? (W + 3) / 4 : W, ch = bc ? (H + 3) / 4 : H;
	bool alpha = t == tkind::bc23; // มีจุดโปร่งใส = ใบไม้ / ลายสีบนพื้น (เส้นถนน) · ไม่มี = พื้นทึบ
	// สีเฉลี่ยของบล็อก (หรือจุด) ที่ x, y
	auto at = [&](uint32_t x, uint32_t y, float *c) {
		if (bc) {
			float blk[16][4];
			alpha |= zroad::bc_decode_color(p + size_t(y) * s.row_pitch + size_t(x) * (t == tkind::bc1 ? 8 : 16) + (t == tkind::bc1 ? 0 : 8), t == tkind::bc1, blk);
			c[0] = (blk[0][0] + blk[15][0]) / 2; c[1] = (blk[0][1] + blk[15][1]) / 2; c[2] = (blk[0][2] + blk[15][2]) / 2;
		} else {
			const uint8_t *q = p + size_t(y) * s.row_pitch + size_t(x) * 4; const bool bg = t == tkind::bgra;
			c[0] = q[bg ? 2 : 0] / 255.f; c[1] = q[1] / 255.f; c[2] = q[bg ? 0 : 2] / 255.f; alpha |= q[3] < 250;
		}
	};
	auto lumAt = [&](uint32_t x, uint32_t y) { float c[3]; at(x, y, c); return (c[0] + c[1] + c[2]) / 3.f; };
	double lsum = 0, lsq = 0, r = 0, g = 0, b = 0, sat = 0; int n = 0;
	double reg[4][4] = {}; // 4.20.44 ค่าเฉลี่ยรายโซน 4x4 (ยางมะตอยสม่ำเสมอทั้งรูป · เสื้อผ้า/ของ = รูปรวมหลายส่วน โซนต่างกันมาก)
	for (int i = 0; i < 16; ++i)
		for (int j = 0; j < 16; ++j) {
			const uint32_t x = (cw * (2 * j + 1)) / 32, y = (ch * (2 * i + 1)) / 32;
			float c[3]; at(x, y, c);
			r += c[0]; g += c[1]; b += c[2];
			const double l = (c[0] + c[1] + c[2]) / 3.0; lsum += l; lsq += l * l; reg[i / 4][j / 4] += l / 16;
			sat += std::max({ c[0], c[1], c[2] }) - std::min({ c[0], c[1], c[2] }); ++n;
		}
	r /= n; g /= n; b /= n; sat /= n;
	if (b > .7 && std::fabs(r - .5) < .2 && std::fabs(g - .5) < .2) return 3;
	// 4.20.51 เลิกหาเส้นเลน/ลูกศร (ไปโดนผมตัวละครแทน) → เส้นและลูกศรคงแบบเดิมของเกม
	const double L = (r + g + b) / 3;
	const double sd = std::sqrt(std::max(0.0, lsq / n - (lsum / n) * (lsum / n)));
	double rs = 0, rq = 0;
	for (auto &row : reg) for (double v : row) { rs += v; rq += v * v; }
	const double regSd = std::sqrt(std::max(0.0, rq / 16 - (rs / 16) * (rs / 16)));
	// 4.20.44 ลายต่อกันได้ (ขอบซ้ายต่อขอบขวา ขอบบนต่อขอบล่าง) = พื้นถนนที่ปูซ้ำ · รูปเสื้อผ้า/เสา/ของ ขอบไม่ต่อกัน
	auto seam = [&](bool vert) {
		const uint32_t len = vert ? ch : cw, last = (vert ? cw : ch) - 1;
		if (last < 2) return false;
		double wrap = 0, in = 0;
		for (uint32_t k = 0; k < 32; ++k) {
			const uint32_t v = (len * (2 * k + 1)) / 64;
			const float a = vert ? lumAt(0, v) : lumAt(v, 0), z = vert ? lumAt(last, v) : lumAt(v, last), a2 = vert ? lumAt(1, v) : lumAt(v, 1);
			wrap += std::fabs(a - z); in += std::fabs(a - a2);
		}
		return wrap / 32 < in / 32 * 2.5 + .05;
	};
	// 4.20.47 เม็ดหิน: ในบล็อก 4x4 มีจุดสว่าง/มืดต่างกันพอสมควร (ยางมะตอย) · โลหะ/พลาสติก/สีเรียบ ต่างกันน้อย
	auto grain = [&]() {
		if (!bc) return true;
		double sum = 0; int cnt = 0;
		for (int i = 0; i < 8; ++i)
			for (int j = 0; j < 8; ++j) {
				const uint32_t x = (cw * (2 * j + 1)) / 16, y = (ch * (2 * i + 1)) / 16;
				float blk[16][4];
				zroad::bc_decode_color(p + size_t(y) * s.row_pitch + size_t(x) * (t == tkind::bc1 ? 8 : 16) + (t == tkind::bc1 ? 0 : 8), t == tkind::bc1, blk);
				float lo = 9, hi = -9;
				for (auto &q : blk) { const float l = (q[0] + q[1] + q[2]) / 3; lo = std::min(lo, l); hi = std::max(hi, l); }
				sum += hi - lo; ++cnt;
			}
		const double g = sum / cnt;
		return g > .035 && g < .30;
	};
	// ยางมะตอย: ไม่มีสี มืดกว่ากำแพง/ทางเดิน ทึบ (เส้นถนน = รูปโปร่งใสวางทับ ไม่ใช่ถนน) สม่ำเสมอ และปูต่อกันได้
	const bool sq2 = W >= 512 && H >= 512 && W <= H * 2 && H <= W * 2; // 4.20.51 รวมรูปถนนผืนยาว (กว้าง:สูง ไม่เกิน 2 เท่า)
	// 4.20.62 รับถนนแบบ BC3 (มีช่องโปร่งใส) ด้วย ถนนหลายเส้นเป็นแบบนี้ · ตอนนี้กั้นด้วยการวาดพื้นแล้ว ไม่ไปโดนของอื่น
	if (sat < .09 && L > .05 && L < .50 && sd < .30 && regSd < .07 && sq2 && bc && grain() && seam(true) && seam(false)) return 4;
	// 4.20.46 คอนกรีตกลางถนน/ทางเดิน (เทาสว่างกว่ายางมะตอย) + อิฐแดงตรงแยก → แบบทางเดินของประเทศ
	if (bc && !alpha && sq2 && regSd < .07 && sd < .30 && grain()) { // 4.20.47 มีเม็ด (ไม่ใช่ตู้/เสา)
		const bool grey = sat < .08 && L >= .48 && L < .62, brick = W >= 512 && H >= 512 && r > g + .04 && r > b + .06 && L > .2 && L < .55;
		if ((grey || brick) && seam(true) && seam(false)) return 8;
	}
	if (sat < .09 && L > .1 && L < .75) return 1;
	// 4.20.45 ใบไม้: รวมปาล์ม/ใบเขียวอมเหลือง (เขียวพอ ๆ กับแดง) ที่มีจุดโปร่งใส · หญ้า: เขียวชัด ทึบ
	if (alpha && g > b && g >= r - .08 && sat > .03 && L < .80 && W >= 64 && H >= 64) return 5; // 4.20.62 หลวมขึ้น: ปาล์ม/ใบอมเหลือง/ใบซีด
	if (g > r + .03 && g > b + .06 && sat > .07 && ((alpha && W >= 64 && H >= 64) || (W >= 256 && H >= 256))) return alpha ? 5 : 6;
	if (g > r + .02 && g > b + .04 && sat > .05) return 2;
	return 0;
}

void marks_load()
{
	FILE *f = nullptr;
	if (_wfopen_s(&f, g_file.c_str(), L"r") != 0 || f == nullptr) return;
	char line[256];
	while (fgets(line, sizeof(line), f)) {
		unsigned long long h = 0; char kind[32] = {};
		if (sscanf_s(line, "%llx=%31s", &h, kind, unsigned(sizeof(kind))) == 2) {
			if (strcmp(kind, "None") == 0) { if (strstr(line, "auto-no") == nullptr) { g_marks[h] = 0; g_markInfo[h] = ""; } continue; } // 4.20.75 ไม่เอา "ไม่ใช่" ที่จดอัตโนมัติ (จดผิด) // ไม่ใช่ถนน (กันตัวหาเองจับผิด)
			for (int k = 1; k < KIND_N; ++k) {
				std::string n = KINDS[k];
				n.erase(std::remove(n.begin(), n.end(), ' '), n.end());
				if (n == kind) { g_marks[h] = k; const char *rest = strchr(line, ' '); g_markInfo[h] = rest ? std::string(rest + 1, strcspn(rest + 1, "\r\n")) : ""; if (k == 22 && g_markInfo[h].rfind("auto", 0) == 0) { g_marks.erase(h); g_markInfo.erase(h); } } // 4.21.07 ความเงาที่เดาเองของรุ่นก่อนผิดเยอะ ไม่เอา
			}
		}
	}
	fclose(f);
}

// 4.20.99 รายการถนนออนไลน์ (โปรแกรมดึงมาเขียน Zan_Shared.txt ตอนเกมปิด) = ที่ทีมงาน/ลูกค้าหลายเครื่องจดตรงกัน · ใช้แบบเดียวกับรายชื่อในตัว
// ไม่นับในแม่นแบบม็อด (เซิร์ฟอื่นที่ยังไม่มีใครจด ถนนต้องยังหาเองได้) · รายชื่อในตัวมาก่อน
void shared_load()
{
	std::wstring p = g_file.substr(0, g_file.size() - 11) + L"Zan_Shared.txt";
	FILE *f = nullptr;
	if (_wfopen_s(&f, p.c_str(), L"r") != 0 || f == nullptr) return;
	char line[128];
	while (fgets(line, sizeof(line), f)) {
		unsigned long long h = 0; char kind[32] = {};
		if (sscanf_s(line, "%llx=%31s", &h, kind, unsigned(sizeof(kind))) != 2 || g_builtin.count(h)) continue;
		if (strcmp(kind, "None") == 0) { g_builtin[h] = 0; ++g_sharedN; continue; }
		for (int k = 1; k < KIND_N; ++k) {
			std::string n = KINDS[k];
			n.erase(std::remove(n.begin(), n.end(), ' '), n.end());
			if (n == kind) { if (!car_kind(k) && k != 22) { g_builtin[h] = k; ++g_sharedN; } break; }
		}
	}
	fclose(f);
}

std::string marks_text()
{
	std::string s = "[Zan textures]\n";
	char b[160];
	for (auto &m : g_marks) {
		std::string n = m.second > 0 && m.second < KIND_N ? KINDS[m.second] : "None";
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

// 4.20.54 จดถนนทีละรูป (ทำรายชื่อแบบม็อดถนน): โชว์รูปที่น่าจะเป็นพื้น ทีละรูป ส่วนนั้นในเกมเป็นสีชมพู กดว่าใช่ถนนไหม
std::unordered_set<uint64_t> g_skip;
void orig_trim(device *dev);
void draw_review(device *dev, uint64_t &hovered) // เรียกตอนถือ g_mtx
{
	if (!ImGui::CollapsingHeader("จดถนน (ทำรายชื่อแบบม็อด)", 0)) return;
	int nRoad = 0, nWalk = 0, nNo = 0;
	for (auto &m : g_marks) { if (m.second == 1) ++nRoad; else if (m.second == 2) ++nWalk; else if (m.second == 0) ++nNo; }
	ImGui::Text("จดแล้ว: ถนน %d · ทางเดิน %d · ไม่ใช่ %d · รายชื่อในตัว %d", nRoad, nWalk, nNo, int(g_builtin.size()));
	if (ImGui::Checkbox("แม่นแบบม็อด (ถนนเปลี่ยนเฉพาะที่อยู่ในรายชื่อ)", &g_exact)) { reshade::set_config_value(nullptr, "ZAN", "Exact", g_exact ? "1" : "0"); ++g_gen; }
	if (!g_record) {
		ImGui::TextWrapped("กดเริ่ม แล้วขับรถไปเรื่อย ๆ ให้เกมโหลดถนน ตัวเสริมจะโชว์รูปทีละรูป ส่วนที่เป็นสีชมพูในเกมคือรูปนั้น");
		if (ImGui::Button("เริ่มจดถนน", ImVec2(200, 0))) { g_record = true; reshade::set_config_value(nullptr, "ZAN", "Record", "1"); }
		return;
	}
	// รูปที่รอตรวจ: ที่ตัวเสริมเดาว่าเป็นพื้นก่อน แล้วค่อยรูปเทาใหญ่อื่น ๆ · ต้องโชว์สีชมพูได้ (มีต้นฉบับ)
	uint64_t best = 0, bestKey = 0; int left = 0;
	for (auto &e : g_tex) {
		const tex_info &t = e.second;
		if (listed(t.hash) || g_skip.count(t.hash) || !g_orig.count(e.first)) continue;
		auto a = g_auto.find(t.hash);
		const bool guess = a != g_auto.end() && (a->second == 1 || a->second == 2);
		if (!guess && !(t.cat == 1 && t.w >= 512 && t.h >= 512)) continue;
		++left;
		const uint64_t key = (guess ? (1ull << 62) : 0) + t.seq;
		if (key > bestKey) { bestKey = key; best = e.first; }
	}
	ImGui::Text("รอตรวจ %d รูป", left);
	ImGui::SameLine();
	if (ImGui::Button("หยุดจด")) {
		g_record = false; reshade::set_config_value(nullptr, "ZAN", "Record", "0"); g_skip.clear();
		{ self_scope self; for (auto &e : g_tex) if (e.second.view.handle != 0) dev->destroy_resource_view(e.second.view); }
		g_tex.clear(); orig_trim(dev);
		return;
	}
	if (best == 0) { ImGui::TextWrapped("ไม่มีรูปรอตรวจแล้ว ขับไปที่ใหม่ ให้เกมโหลดถนนเพิ่ม"); return; }
	tex_info &t = g_tex[best];
	if (t.view.handle == 0 && !is_gone(best, false)) {
		const resource r = { best };
		self_scope self;
		if (!dev->create_resource_view(r, resource_usage::shader_resource, resource_view_desc(format_to_default_typed(t.fmt, 0)), &t.view)) t.view = { 0 };
	}
	hovered = t.hash; // ส่วนนี้ในเกมเป็นสีชมพู
	if (t.view.handle != 0) ImGui::Image(t.view.handle, ImVec2(220, 220), ImVec2(0, 0), ImVec2(1, 1), ImVec4(1, 1, 1, 1), ImVec4(0, 0, 0, 0));
	ImGui::TextWrapped("ดูในเกม: ส่วนที่เป็นสีชมพูคือรูปนี้ (%u x %u)", t.w, t.h);
	auto mark = [&](int k) {
		g_marks[t.hash] = k;
		char inf[64]; snprintf(inf, sizeof(inf), "%ux%u %s", t.w, t.h, fmt_name(t.fmt));
		g_markInfo[t.hash] = inf;
		marks_save();
		++g_gen;
	};
	if (ImGui::Button("ถนน", ImVec2(110, 34))) mark(1);
	ImGui::SameLine();
	if (ImGui::Button("ทางเดิน", ImVec2(110, 34))) mark(2);
	ImGui::SameLine();
	if (ImGui::Button("ไม่ใช่ถนน", ImVec2(110, 34))) mark(0);
	ImGui::SameLine();
	if (ImGui::Button("ไม่แน่ใจ ข้าม", ImVec2(120, 34))) g_skip.insert(t.hash);
	ImGui::TextDisabled("ไม่เห็นสีชมพูตรงไหนเลย = กดข้าม");
	ImGui::Spacing();
}

// ปิดหารูป: ทิ้งต้นฉบับของรูปที่ไม่ได้จด (คืนแรม)
void orig_trim(device *dev) // เรียกตอนถือ g_mtx
{
	std::vector<uint64_t> drop;
	for (auto &e : g_orig) if (!listed(e.second->hash) && !g_auto.count(e.second->hash) && e.second->rep.handle == 0) drop.push_back(e.first);
	for (uint64_t h : drop) orig_forget(dev, h);
}

// ทดสอบบน CI (ZAN_PICKOPEN=1): เปิดเมนู ReShade + เลือกแท็บ Zan เอง
int g_tstOv = 0;
void test_overlay(effect_runtime *rt) { static int n = 0; ++g_tstOv; if (g_overlayOpen && ++n >= 3 && n < 12) ImGui::SetWindowFocus("Zan"); (void)rt;
	if (g_overlayOpen && g_tstOv % 50 == 0) { const ImVec2 q = zui::mpos(); FILE *f = nullptr; if (fopen_s(&f, "Zan_Box.txt", "a") == 0 && f != nullptr) { fprintf(f, "dbg rs fixed mouse=%.0f,%.0f\n", q.x, q.y); fclose(f); } }
	if (g_tstOv % 50 == 0) { FILE *f = nullptr; if (fopen_s(&f, "Zan_Box.txt", "a") == 0 && f != nullptr) { const ImGuiIO &io = ImGui::GetIO(); uint32_t rx = 9999, ry = 9999; rt->get_mouse_cursor_position(&rx, &ry); fprintf(f, "dbg rs=%u,%u key=%d win=%d ov=%d open=%d n=%d mouse=%.0f,%.0f down=%d cap=%d\n", rx, ry, int(rt->is_mouse_button_down(0)), int(rt->get_hwnd() != nullptr), g_tstOv, int(g_overlayOpen), n, io.MousePos.x, io.MousePos.y, int(io.MouseDown[0]), int(io.WantCaptureMouse)); fclose(f); } } }
void draw_overlay(effect_runtime *rt)
{
	device *const dev = rt->get_device();
	if (g_rt != rt) { g_rt = rt; if (g_petalFound != 1) petal_apply(rt); }
	gone_drain();
	std::lock_guard<hmutex> lock(g_mtx);
	{ self_scope self; for (resource_view v : g_dead) dev->destroy_resource_view(v); }
	g_dead.clear();

	++g_overlayTick;
	uint64_t hovered = 0; // รูปที่ชี้อยู่เฟรมนี้ → สีชมพูในเกม
	struct flash_end { uint64_t &h; ~flash_end() { if (h != g_flash) { g_flash = h; ++g_gen; } } } fe{ hovered };

	if (!draw_world()) return; // 4.20.69 ส่วนจดรูปอยู่ในแท็บ "จดรูป" เท่านั้น
	draw_review(dev, hovered); // 4.20.54 โชว์ทุกคน (พับไว้) ไม่ต้องตั้ง Advanced
	if (!g_adv || !ImGui::CollapsingHeader("ขั้นสูง: ตารางรูปทั้งหมด (จดทีละรูป)", 0)) return; // 4.20.46 ซ่อนหมด (เปิดได้ด้วย ReShade.ini [ZAN] Advanced=1)

	if (ImGui::Checkbox("แสดงรูปในเกม", &g_record)) {
		reshade::set_config_value(nullptr, "ZAN", "Record", g_record ? "1" : "0");
		if (!g_record) {
			{ self_scope self; for (auto &e : g_tex) if (e.second.view.handle != 0) dev->destroy_resource_view(e.second.view); }
			g_tex.clear(); orig_trim(dev);
		}
	}
	ImGui::SameLine();
	ImGui::TextDisabled("ชี้รูป = ส่วนนั้นในเกมเป็นสีชมพู");
	if (!g_record) {
		ImGui::TextWrapped("ใช้เมื่อมีของที่ไม่ใช่ถนนโดนเปลี่ยน หรืออยากเปลี่ยนทางเดิน/ต้นไม้ด้วย: เปิด \"แสดงรูปในเกม\" แล้วขับไปที่ใหม่ให้เกมโหลดรูป");
		return;
	}
	ImGui::TextWrapped("ชี้เมาส์ที่รูป = ส่วนนั้นในเกมเป็นสีชมพู ดูได้เลยว่าคือถนนหรือไม่ · คลิกรูปเพื่อเลือกว่าเป็นอะไร หรือ \"ไม่ใช่ถนน\" · กรอบเหลือง = ถนนที่หาเจอเอง · สีเขียว = จดเอง");
	if (ImGui::Checkbox("เฉพาะรูปใหญ่", &g_bigOnly)) g_page = 0;
	ImGui::SameLine();
	const char *shows[] = { "ทุกรูป", "ยังไม่จด", "จดแล้ว", "พื้นสีเทา (ถนน / ทางเดิน)", "สีเขียว (ใบไม้ / หญ้า)", "ที่หาเจอเอง (ถนน ใบไม้ หญ้า)", "ท้องฟ้า (เมฆ / ดาว / ดวงจันทร์)" };
	ImGui::SetNextItemWidth(230);
	if (ImGui::Combo("แสดง", &g_show, shows, 7, -1)) g_page = 0;
	ImGui::SameLine();
	if (ImGui::Button("คัดลอกรายการที่จด")) ImGui::SetClipboardText(marks_text().c_str());

	std::vector<std::pair<uint64_t, uint64_t>> list; // seq, handle (ใหม่สุดก่อน)
	for (auto &e : g_tex) {
		const tex_info &t = e.second;
		if (g_bigOnly && g_show != 6 && (t.w < 512 || t.h < 512)) continue; // ท้องฟ้า: รูปดาว/ดวงจันทร์มักเล็ก โชว์ทุกขนาด
		const bool marked = g_marks.count(t.hash) != 0;
		if ((g_show == 1 && marked) || (g_show == 2 && !marked) || (g_show == 3 && t.cat != 1 && t.cat != 4 && t.cat != 8) || (g_show == 4 && t.cat != 2 && t.cat != 5 && t.cat != 6) || (g_show == 5 && !g_auto.count(t.hash)) || (g_show == 6 && !t.sky)) continue;
		list.emplace_back(t.seq, e.first);
	}
	std::sort(list.rbegin(), list.rend());

	constexpr int PER = 40;
	const int pages = std::max(1, int((list.size() + PER - 1) / PER));
	g_page = std::min(g_page, pages - 1);
	if (ImGui::ArrowButton("##prev", ImGuiDir_Left) && g_page > 0) --g_page;
	ImGui::SameLine(); ImGui::Text("หน้า %d / %d (ใหม่สุดก่อน)", g_page + 1, pages); ImGui::SameLine();
	if (ImGui::ArrowButton("##next", ImGuiDir_Right) && g_page < pages - 1) ++g_page;

	const float th = 112.0f;
	const int cols = std::max(1, int(ImGui::GetContentRegionAvail().x / (th + 8)));
	for (int i = g_page * PER, n = 0; i < int(list.size()) && n < PER; ++i, ++n) {
		tex_info &t = g_tex[list[i].second];
		if (t.view.handle == 0 && !is_gone(list[i].second, false)) {
			const resource r = { list[i].second };
			self_scope self;
			if (!dev->create_resource_view(r, resource_usage::shader_resource, resource_view_desc(format_to_default_typed(t.fmt, 0)), &t.view)) t.view = { 0 };
		}
		if (n % cols != 0) ImGui::SameLine();
		char id[40]; snprintf(id, sizeof(id), "##t%016llX", (unsigned long long)t.hash);
		auto mk = g_marks.find(t.hash);
		const bool manual = mk != g_marks.end() && mk->second > 0, isAuto = g_auto.count(t.hash) != 0 && mk == g_marks.end();
		const ImVec4 bg = manual ? ImVec4(0.1f, 0.6f, 0.3f, 1.0f) : isAuto ? ImVec4(.85f, .65f, .15f, 1.f) : ImVec4(0, 0, 0, 0);
		if (t.view.handle != 0) {
			// จดเอง = รูปอมเขียว · ถนนที่หาเจอเอง = พื้นหลังเหลือง
			if (ImGui::ImageButton(id, t.view.handle, ImVec2(th, th), ImVec2(0, 0), ImVec2(1, 1), bg, manual ? ImVec4(.45f, 1.f, .5f, 1.f) : ImVec4(1, 1, 1, 1))) ImGui::OpenPopup(id);
		} else if (ImGui::Button(id + 2, ImVec2(th, th))) ImGui::OpenPopup(id);
		if (ImGui::IsItemHovered()) {
			if (g_orig.count(list[i].second)) hovered = t.hash; // ชี้ = สีชมพูในเกม
			if (ImGui::BeginTooltip()) { // รูปใหญ่ ดูง่ายว่าเป็นถนนไหม
				if (t.view.handle != 0) ImGui::Image(t.view.handle, ImVec2(320, 320), ImVec2(0, 0), ImVec2(1, 1), ImVec4(1, 1, 1, 1), ImVec4(0, 0, 0, 0));
				const int k = kind_of(t.hash);
				ImGui::Text("%u x %u %s\n%s%s", t.w, t.h, fmt_name(t.fmt), k > 0 ? KINDS_TH[k] : mk != g_marks.end() ? "ไม่ใช่ถนน" : "ไม่เปลี่ยน", isAuto ? " (หาเจอเอง)" : "");
				ImGui::TextDisabled(g_orig.count(list[i].second) ? "ดูในเกม: ส่วนที่เป็นสีชมพูคือรูปนี้" : "รูปนี้โชว์สีชมพูในเกมไม่ได้");
				ImGui::EndTooltip();
			}
		}
		if (ImGui::BeginPopup(id, 0)) {
			ImGui::TextDisabled("รูปนี้คือ");
			const int cur = kind_of(t.hash);
			for (int k = 0; k < KIND_N; ++k) {
				if (car_kind(k)) continue;
				if (ImGui::Selectable(k == 0 ? "ไม่ใช่ถนน (ไม่ต้องเปลี่ยน)" : KINDS_TH[k], cur == k, 0, ImVec2(0, 0))) {
					if (k == 0) {
						if (g_auto.count(t.hash)) { g_marks[t.hash] = 0; g_markInfo[t.hash] = ""; } // ตัวหาเองจับผิด: จำไว้ว่าไม่ใช่
						else { g_marks.erase(t.hash); g_markInfo.erase(t.hash); }
					} else {
						g_marks[t.hash] = k;
						char inf[64]; snprintf(inf, sizeof(inf), "%ux%u %s", t.w, t.h, fmt_name(t.fmt));
						g_markInfo[t.hash] = inf;
						if (!g_world) { g_world = true; world_save(); lut_build(); } // จดรูปแรก = เปิดใช้ให้เลย
					}
					marks_save();
					++g_gen; // เปลี่ยนรูปนี้ในเกมทันที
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
		g_logFile = g_file.substr(0, g_file.size() - 11) + L"Zan_Log.txt";
		g_refFile = g_file.substr(0, g_file.size() - 11) + L"Zan_Ref.txt";
		g_colFile = g_file.substr(0, g_file.size() - 11) + L"Zan_Collect.bin";
		marks_load();
		for (const auto &b : ZAN_ROADS) if (b.k >= 0 && b.k < KIND_N && b.k != 22) g_builtin[b.h] = b.k;
		for (const auto &c : zclean::LIST) { g_clean[c.h] = c.k; g_builtin[c.h] = c.k == zclean::LINE ? 8 : 1; } // 4.21.26
		{ // ทดสอบบน CI: เพิ่มรหัสรูปทดสอบเข้ารายชื่อ (รหัส=ชนิด;รหัส=ชนิด)
			char v[256] = {}; if (GetEnvironmentVariableA("ZAN_CLEANADD", v, sizeof(v)) > 0) for (const char *c = v; c != nullptr && *c; c = strchr(c, ';') ? strchr(c, ';') + 1 : nullptr) {
				unsigned long long h = 0; int k = 0;
				if (sscanf_s(c, "%llx=%d", &h, &k) == 2) { g_clean[h] = k; g_builtin[h] = k == zclean::LINE ? 8 : 1; }
			}
		}
		g_exact = false; // 4.21.02 ไม่เปิดแม่นแบบม็อดเองแล้ว (รายชื่อมีถนนเกิน 30 = เซิร์ฟที่ยังไม่มีใครจดถนนจะไม่เปลี่ยน) เปิดได้จาก ini Exact=1 · เดิม 4.20.71 นับเฉพาะรูปถนน (รายชื่อมีหมวดอื่นด้วย) · ถนนมากพอ = ใช้แบบม็อดเป็นค่าเริ่ม
		{ char v[8] = {}; size_t n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "Exact", v, &n)) g_exact = v[0] == '1'; }
		shared_load(); // 4.20.99 หลังคิดแม่นแบบม็อด (รายการออนไลน์ไม่เปิดแม่นแบบม็อด)
		// 4.20.86 สีหน้า Zan ตามธีมของโปรแกรม (โปรแกรมเขียน UiA/UiB = rrggbb ตอนเกมปิด) · ไม่มี = พระอาทิตย์ตก
		for (int i = 0; i < 2; ++i) {
			char v[16] = {}; size_t n = sizeof(v); unsigned int c = 0;
			if (reshade::get_config_value(nullptr, "ZAN", i ? "UiB" : "UiA", v, &n) && strlen(v) == 6 && sscanf_s(v, "%6x", &c) == 1)
				(i ? zui::SUN2 : zui::SUN1) = IM_COL32((c >> 16) & 255, (c >> 8) & 255, c & 255, 255);
		}
		world_load();
		{ char v[8] = {}; size_t n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "Advanced", v, &n)) g_adv = v[0] == '1'; }
		{ char v[8] = {}; size_t n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "Record", v, &n)) g_record = g_adv && v[0] == '2'; } // 4.21.30 โหมดจดรูปไม่ค้างข้ามรอบ (กินแรมเป็น GB) เปิดใหม่ตอนจะจด
		{ char v[8] = {}; size_t n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "AutoRoad", v, &n)) g_autoRoad = v[0] != '0'; }
		{ char v[8] = {}; size_t n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "AutoTree", v, &n)) g_autoTree = v[0] != '0'; }
		{ char v[8] = {}; size_t n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "AutoMark", v, &n)) g_autoMark = v[0] != '0'; }
		{ char v[8] = {}; size_t n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "Collect", v, &n)) g_collect = v[0] == '2'; } // 4.21.30 ปิดแล้ว (1 = ของเดิม เขียนไฟล์ ~100 MB ทุกนาทีตอนเล่น = กระตุก) จะเก็บอีกใส่ 2 // 4.20.79 เก็บรูปให้ทีมงาน
		{ MEMORYSTATUSEX ms = { sizeof(ms) }; if (GlobalMemoryStatusEx(&ms)) { g_origCap = std::max(size_t(640) << 20, std::min(size_t(1536) << 20, size_t(ms.ullTotalPhys / 8))); g_cacheCap = std::max(size_t(384) << 20, std::min(size_t(1024) << 20, size_t(ms.ullTotalPhys / 12))); } }
		g_show = 5; // 4.20.41 ถนนทั้งเมืองหาให้เอง → หน้ารูปเปิดมาที่ "ถนนที่หาเจอเอง" ไว้ตรวจ (ไม่เปิดหารูปเอง ประหยัดแรม)
		reshade::register_event<reshade::addon_event::create_resource>(safe_cb<on_create_resource>::call);
		reshade::register_event<reshade::addon_event::init_resource>(safe_cb<on_init_resource>::call);
		reshade::register_event<reshade::addon_event::init_resource_view>(safe_cb<on_init_resource_view>::call);
		reshade::register_event<reshade::addon_event::destroy_resource_view>(safe_cb<on_destroy_resource_view>::call);
		reshade::register_event<reshade::addon_event::update_texture_region>(safe_cb<on_update_texture>::call);
		reshade::register_event<reshade::addon_event::destroy_resource>(safe_cb<on_destroy_resource>::call);
		reshade::register_event<reshade::addon_event::present>(safe_cb<on_present>::call);
		reshade::register_event<reshade::addon_event::push_descriptors>(safe_cb<on_push_descriptors>::call);
		reshade::register_event<reshade::addon_event::draw>(safe_cb<on_draw>::call); // 4.20.96 คืนรูปเดิมหลังกรอบจดรูป
		reshade::register_event<reshade::addon_event::draw_indexed>(safe_cb<on_draw_indexed>::call);
		reshade::register_event<reshade::addon_event::reset_command_list>(safe_cb<on_reset_cmd>::call); // 4.21.30
		reshade::register_event<reshade::addon_event::bind_pipeline_states>(safe_cb<on_bind_states>::call); // 4.21.20
		reshade::register_event<reshade::addon_event::bind_pipeline>(safe_cb<on_bind_pipeline>::call);
		reshade::register_event<reshade::addon_event::bind_render_targets_and_depth_stencil>(safe_cb<on_bind_rts>::call);
		reshade::register_event<reshade::addon_event::destroy_device>(safe_cb<on_destroy_device>::call);
		extra_load();
		petal_write(g_file.substr(0, g_file.size() - 11)); // 4.21.15 ของร่วงบนจอ
		reshade::register_event<reshade::addon_event::map_buffer_region>(safe_cb<on_map_buffer>::call); // 4.21.20 ทิศกล้อง
		reshade::register_event<reshade::addon_event::unmap_buffer_region>(safe_cb<on_unmap_buffer>::call);
		reshade::register_event<reshade::addon_event::update_buffer_region>(safe_cb<on_update_buffer>::call);
		reshade::register_event<reshade::addon_event::reshade_begin_effects>(safe_cb<on_begin_effects>::call);
		reshade::register_event<reshade::addon_event::destroy_effect_runtime>(safe_cb<on_destroy_runtime>::call);
		reshade::register_event<reshade::addon_event::reshade_reloaded_effects>(safe_cb<on_reloaded_effects>::call);
		reshade::register_event<reshade::addon_event::reshade_screenshot>(safe_cb<on_screenshot>::call);
		reshade::register_event<reshade::addon_event::reshade_present>(safe_cb<on_reshade_present>::call);
		reshade::register_event<reshade::addon_event::reshade_open_overlay>(safe_cb<on_open_overlay>::call);
		reshade::register_overlay("Zan", safe_cb<draw_overlay>::call);
		if (GetEnvironmentVariableA("ZAN_PICKOPEN", nullptr, 0) > 0) reshade::register_event<reshade::addon_event::reshade_overlay>(safe_cb<test_overlay>::call);
		break;
	}
	case DLL_PROCESS_DETACH:
		reshade::unregister_addon(mod);
		{ // ปกติหยุดเธรดไปแล้วตอนปิดการ์ดจอ · ถ้ายังค้าง ห้ามรอใน DllMain (ค้าง) ปล่อยไป ไม่งั้นโปรแกรมปิดแบบพัง
			std::lock_guard<std::mutex> lock(g_cacheMtx);
			g_stop = true;
		}
		g_cv.notify_all();
		for (auto &w : g_workers) if (w.joinable()) w.detach();
		break;
	}
	return TRUE;
}
