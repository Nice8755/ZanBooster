// Zan add-on for ReShade (Zan Booster Premium) · ขั้น 1: แท็บ "Zan" ในเมนู ReShade + ตัวจดพื้นผิว
// - ตัวจดพื้นผิว: ตอนเกมโหลดรูปพื้นผิว (มีข้อมูลรูปตอนสร้าง) จำรหัสรูปไว้ ให้เจ้าของกดรูปแล้วเลือกว่าเป็น ถนน/ทางเดิน/ใบไม้ ...
//   บันทึกลง Zan_Tex.ini ข้างไฟล์ตัวเสริม ไว้ใช้ทำขั้น 2 (สลับเป็นรูปของ Zan)
// - ยังไม่เปลี่ยนรูปในเกม · ปิดตัวจด = ไม่ทำอะไรเลย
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

using namespace reshade::api;

namespace {

struct tex_info {
	uint64_t hash = 0;
	uint32_t w = 0, h = 0;
	format fmt = format::unknown;
	uint64_t seq = 0;
	resource_view view = { 0 };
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

void add_tex(resource res, const resource_desc &d, uint64_t hash)
{
	std::lock_guard<std::mutex> lock(g_mtx);
	tex_info &t = g_tex[res.handle];
	if (t.view.handle != 0 && t.hash != hash) { g_dead.push_back(t.view); t.view = { 0 }; }
	t.hash = hash; t.w = d.texture.width; t.h = d.texture.height; t.fmt = d.texture.format; t.seq = ++g_seq;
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
	if (!g_record || init == nullptr || init->data == nullptr || !keep(dev, d)) return;
	add_tex(res, d, tex_hash(d, init[0]));
}

bool on_update_texture(device *dev, const subresource_data &data, resource dst, uint32_t sub, const subresource_box *box)
{
	if (!g_record || sub != 0 || data.data == nullptr) return false;
	const resource_desc d = dev->get_resource_desc(dst);
	if (!keep(dev, d)) return false;
	if (box != nullptr && (uint32_t(box->right - box->left) != d.texture.width || uint32_t(box->bottom - box->top) != d.texture.height)) return false;
	add_tex(dst, d, tex_hash(d, data));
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
	ImGui::TextDisabled("Step 1: texture finder. Nothing in the game changes yet.");
	ImGui::Separator();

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
	const char *shows[] = { "All", "Not marked", "Marked" };
	ImGui::SetNextItemWidth(130);
	if (ImGui::Combo("Show", &g_show, shows, 3, -1)) g_page = 0;
	ImGui::SameLine();
	if (ImGui::Button("Copy marks")) ImGui::SetClipboardText(marks_text().c_str());

	std::vector<std::pair<uint64_t, uint64_t>> list; // seq, handle (ใหม่สุดก่อน)
	for (auto &e : g_tex) {
		const tex_info &t = e.second;
		if (g_bigOnly && (t.w < 512 || t.h < 512)) continue;
		const bool marked = g_marks.count(t.hash) != 0;
		if ((g_show == 1 && marked) || (g_show == 2 && !marked)) continue;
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
			if (ImGui::ImageButton(id, t.view.handle, ImVec2(th, th), ImVec2(0, 0), ImVec2(1, 1), bg, ImVec4(1, 1, 1, 1))) ImGui::OpenPopup(id);
		} else if (ImGui::Button(id + 2, ImVec2(th, th))) ImGui::OpenPopup(id);
		if (ImGui::IsItemHovered())
			ImGui::SetTooltip("%016llX\n%u x %u %s\n%s", (unsigned long long)t.hash, t.w, t.h, fmt_name(t.fmt), mk != g_marks.end() ? KINDS[mk->second] : "not marked");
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
		{ char v[8] = {}; size_t n = sizeof(v); if (reshade::get_config_value(nullptr, "ZAN", "Record", v, &n)) g_record = v[0] == '1'; }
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
