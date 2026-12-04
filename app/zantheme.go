package main

// zantheme.go (4.20.70): หน้าตา ReShade ให้เข้ากับตัวเสริม Zan (พื้นน้ำเงินเข้ม ปุ่มทอง ขอบมน)
//   ตั้งใน ReShade.ini [STYLE] (StyleIndex=4 = Custom Advanced ของ ReShade อ่านสีทีละช่องจาก ini) ตอนเกมปิดเท่านั้น
//   เก็บค่าเดิมไว้ใน ReShade.zantheme แล้วคืนให้ตอนถอน ReShade · ลูกค้าเลือกธีมอื่นเองไว้ (ไม่ใช่ค่าเริ่ม) = ไม่ยุ่ง

import (
	"os"
	"path/filepath"
	"strings"
)

// ลำดับและชื่อตาม ImGui 1.90 (ImGui::GetStyleColorName) ที่ ReShade 6.3 ใช้
var zanThemeColors = [][2]string{
	{"Text", "0.93,0.94,0.97,1.00"},
	{"TextDisabled", "0.55,0.59,0.67,1.00"},
	{"WindowBg", "0.055,0.065,0.095,0.97"},
	{"ChildBg", "0.00,0.00,0.00,0.00"},
	{"PopupBg", "0.07,0.08,0.12,0.98"},
	{"Border", "0.25,0.28,0.36,0.60"},
	{"BorderShadow", "0.00,0.00,0.00,0.00"},
	{"FrameBg", "0.09,0.11,0.16,1.00"},
	{"FrameBgHovered", "0.13,0.16,0.23,1.00"},
	{"FrameBgActive", "0.16,0.20,0.28,1.00"},
	{"TitleBg", "0.07,0.08,0.12,1.00"},
	{"TitleBgActive", "0.10,0.12,0.18,1.00"},
	{"TitleBgCollapsed", "0.07,0.08,0.12,0.80"},
	{"MenuBarBg", "0.08,0.09,0.13,1.00"},
	{"ScrollbarBg", "0.05,0.06,0.09,0.60"},
	{"ScrollbarGrab", "0.24,0.27,0.35,1.00"},
	{"ScrollbarGrabHovered", "0.62,0.46,0.12,1.00"},
	{"ScrollbarGrabActive", "1.00,0.77,0.28,1.00"},
	{"CheckMark", "1.00,0.77,0.28,1.00"},
	{"SliderGrab", "1.00,0.77,0.28,1.00"},
	{"SliderGrabActive", "1.00,0.86,0.45,1.00"},
	{"Button", "0.13,0.16,0.23,1.00"},
	{"ButtonHovered", "0.45,0.34,0.10,1.00"},
	{"ButtonActive", "0.62,0.46,0.12,1.00"},
	{"Header", "0.16,0.20,0.28,1.00"},
	{"HeaderHovered", "0.45,0.34,0.10,1.00"},
	{"HeaderActive", "0.62,0.46,0.12,1.00"},
	{"Separator", "0.25,0.28,0.36,0.70"},
	{"SeparatorHovered", "0.25,0.82,1.00,0.70"},
	{"SeparatorActive", "0.25,0.82,1.00,1.00"},
	{"ResizeGrip", "0.25,0.82,1.00,0.25"},
	{"ResizeGripHovered", "0.25,0.82,1.00,0.60"},
	{"ResizeGripActive", "0.25,0.82,1.00,0.90"},
	{"Tab", "0.10,0.12,0.17,1.00"},
	{"TabHovered", "0.45,0.34,0.10,1.00"},
	{"TabActive", "0.62,0.46,0.12,1.00"},
	{"TabUnfocused", "0.08,0.09,0.13,1.00"},
	{"TabUnfocusedActive", "0.30,0.23,0.08,1.00"},
	{"DockingPreview", "0.25,0.82,1.00,0.50"},
	{"DockingEmptyBg", "0.05,0.06,0.09,1.00"},
	{"PlotLines", "0.25,0.82,1.00,1.00"},
	{"PlotLinesHovered", "1.00,0.77,0.28,1.00"},
	{"PlotHistogram", "0.25,0.82,1.00,1.00"},
	{"PlotHistogramHovered", "1.00,0.77,0.28,1.00"},
	{"TableHeaderBg", "0.10,0.12,0.18,1.00"},
	{"TableBorderStrong", "0.25,0.28,0.36,1.00"},
	{"TableBorderLight", "0.18,0.20,0.27,1.00"},
	{"TableRowBg", "0.00,0.00,0.00,0.00"},
	{"TableRowBgAlt", "1.00,1.00,1.00,0.03"},
	{"TextSelectedBg", "0.25,0.82,1.00,0.35"},
	{"DragDropTarget", "1.00,0.77,0.28,0.90"},
	{"NavHighlight", "1.00,0.77,0.28,1.00"},
	{"NavWindowingHighlight", "1.00,1.00,1.00,0.70"},
	{"NavWindowingDimBg", "0.05,0.06,0.09,0.30"},
	{"ModalWindowDimBg", "0.03,0.04,0.06,0.55"},
}

var zanThemeRound = [][2]string{
	{"WindowRounding", "8.000000"},
	{"ChildRounding", "6.000000"},
	{"FrameRounding", "6.000000"},
	{"PopupRounding", "8.000000"},
	{"GrabRounding", "6.000000"},
	{"TabRounding", "6.000000"},
	{"ScrollbarRounding", "8.000000"},
}

const zanThemeIndex = "4" // Custom Advanced

// zanTheme: ตั้งธีม Zan ให้ ReShade (เรียกตอนเกมปิดเท่านั้น ReShade เขียน ini ทับตอนปิดเกม)
func zanTheme(plugins string) {
	ini := filepath.Join(plugins, "ReShade.ini")
	mark := filepath.Join(plugins, "ReShade.zantheme")
	if !fileExists(ini) {
		return
	}
	idx := u8IniGet(ini, "STYLE", "StyleIndex")
	if fileExists(mark) {
		if idx == zanThemeIndex || (idx != "" && idx != "2") {
			return // ตั้งแล้ว / ลูกค้าเปลี่ยนเป็นธีมอื่นเองทีหลัง = ไม่ยุ่ง
		}
		// ติดตั้ง ReShade ใหม่ ini กลับเป็นค่าเริ่ม → ตั้งใหม่ ไม่เขียนทับค่าเดิมที่เก็บไว้
		zanThemeWrite(ini)
		return
	}
	if idx != "" && idx != "2" {
		return // ลูกค้าเลือกธีมเองไว้ (2 = Default ของ ReShade)
	}
	var b strings.Builder
	b.WriteString("StyleIndex=" + idx + "\n")
	for _, kv := range zanThemeRound {
		b.WriteString(kv[0] + "=" + u8IniGet(ini, "STYLE", kv[0]) + "\n")
	}
	for _, kv := range zanThemeColors {
		b.WriteString(kv[0] + "=" + u8IniGet(ini, "STYLE", kv[0]) + "\n")
	}
	if err := os.WriteFile(mark, []byte(b.String()), 0o644); err != nil {
		return
	}
	zanThemeWrite(ini)
}

func zanThemeWrite(ini string) {
	for _, kv := range zanThemeColors {
		u8IniSet(ini, "STYLE", kv[0], kv[1])
	}
	for _, kv := range zanThemeRound {
		u8IniSet(ini, "STYLE", kv[0], kv[1])
	}
	u8IniSet(ini, "STYLE", "StyleIndex", zanThemeIndex) // ตั้งท้ายสุด (ตั้งสีไม่ครบ = ยังไม่เปลี่ยนธีม)
}

// zanThemeUndo: ถอน ReShade → คืนธีมเดิม (เฉพาะถ้ายังเป็นธีม Zan อยู่)
func zanThemeUndo(plugins string) {
	ini := filepath.Join(plugins, "ReShade.ini")
	mark := filepath.Join(plugins, "ReShade.zantheme")
	b, err := os.ReadFile(mark)
	if err != nil {
		return
	}
	if fileExists(ini) && u8IniGet(ini, "STYLE", "StyleIndex") == zanThemeIndex {
		idx := "2"
		for _, l := range strings.Split(strings.ReplaceAll(string(b), "\r", ""), "\n") {
			k, v, ok := strings.Cut(l, "=")
			if !ok {
				continue
			}
			if k == "StyleIndex" {
				if v != "" {
					idx = v
				}
				continue
			}
			if v != "" {
				u8IniSet(ini, "STYLE", k, v)
			}
		}
		u8IniSet(ini, "STYLE", "StyleIndex", idx)
	}
	os.Remove(mark)
}
