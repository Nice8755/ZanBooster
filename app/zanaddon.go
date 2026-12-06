package main

// zanaddon.go (4.20.33): ตัวเสริม Zan ของ ReShade (แท็บ "Zan" ในเมนู ReShade) · Premium · ลูกค้ากดใช้/ไม่ใช้เอง
// ใช้ = เขียน Zan.addon64 ลงโฟลเดอร์ plugins ข้าง ReShade · ไม่ใช้ = ลบออก (เกมกลับเป็นเหมือนเดิม)
// ตัวไฟล์สร้างจาก addon/zan.cpp ตอน build (tools/build-addon.ps1) ฝังมากับ exe

import (
	"archive/zip"
	"bytes"
	"embed"
	"os"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
)

//go:embed assets/addon
var addonFS embed.FS

const zanAddonFile = "Zan.addon64"

func zanAddonBytes() []byte {
	b, _ := addonFS.ReadFile("assets/addon/zan.addon64")
	return b
}

func zanAddonPath(plugins string) string { return filepath.Join(plugins, zanAddonFile) }

// ค่าของตัวเสริมอยู่ใน ReShade.ini หมวด [ZAN] (ตัวเสริมอ่านตอนเกมเปิด) · โปรแกรมแก้ได้ตอนเกมปิดเท่านั้น (ReShade เขียนทับตอนปิดเกม)
var (
	zanCfgKeyRx = regexp.MustCompile(`^(World|Style([1-9]|1[0-9]|2[0-3])|Amount([1-9]|1[0-9]|2[0-3])|RoadDark|WalkDark|Wet|HD)$`) // 4.20.71 ทุกหมวด (KIND_N 24) + ถนนเปียก + HD
	zanCfgValRx = regexp.MustCompile(`^-?[0-9]{1,2}(\.[0-9]{1,2})?$`)
	zanCfgKeys  = []string{"World", "Style1", "Style2", "Style3", "Style4", "Style5", "Style6", "Style7", "Style10", "Style11", "Style12", "Style13", "Style15", "Style16", "Amount1", "Amount2", "Amount3", "Amount4", "RoadDark", "Wet", "HD"}
)

func zanAddonCfgGet(plugins string) string {
	ini := filepath.Join(plugins, "ReShade.ini")
	var out []string
	for _, k := range zanCfgKeys {
		if v := u8IniGet(ini, "ZAN", k); v != "" {
			out = append(out, k+"="+v)
		}
	}
	n := 0 // 4.20.37 จำนวนรูปที่จดไว้ (Zan_Tex.ini) · 0 = ตัวเสริมยังไม่เปลี่ยนอะไร
	if b, err := os.ReadFile(filepath.Join(plugins, "Zan_Tex.ini")); err == nil {
		for _, l := range strings.Split(string(b), "\n") {
			if k, _, ok := strings.Cut(strings.TrimSpace(l), "="); ok && len(k) == 16 {
				n++
			}
		}
	}
	out = append(out, "Marks="+strconv.Itoa(n))
	return strings.Join(out, ";")
}

// zanAddonCfg: "World=1;Style1=7;..." → ReShade.ini [ZAN]
func (a *app) zanAddonCfg(dir, opt string) reshadeState {
	if !licGet().Premium {
		return reshadeState{Msg: "ตัวเสริม Zan เป็นฟีเจอร์พรีเมียม"}
	}
	if dir == "" || !dirExists(filepath.Join(dir, "FiveM.app")) {
		return reshadeState{Msg: "ยังไม่เจอโฟลเดอร์ FiveM ตั้งในแท็บเครื่องมือก่อน"}
	}
	if fivemRunningAny() {
		return reshadeState{Msg: "ปิด FiveM ก่อน แล้วกดใหม่"}
	}
	_, plugins, _ := reshadePaths(dir)
	ini := filepath.Join(plugins, "ReShade.ini")
	if !fileExists(ini) {
		return reshadeState{Msg: "ยังไม่ได้ติดตั้ง ReShade"}
	}
	for _, kv := range strings.Split(opt, ";") {
		k, v, ok := strings.Cut(kv, "=")
		if ok && zanCfgKeyRx.MatchString(k) && zanCfgValRx.MatchString(v) {
			u8IniSet(ini, "ZAN", k, v)
		}
	}
	st := a.reshadeStatus(dir)
	st.OK, st.Msg = true, "addoncfg"
	return st
}

// zanAddonRefresh: โปรแกรมอัปเดตแล้วตัวเสริมเปลี่ยน → เขียนตัวใหม่ทับ (เฉพาะตอนเกมปิด)
func zanAddonRefresh(plugins string) {
	f := zanAddonPath(plugins)
	if !fileExists(f) || fivemRunningAny() {
		return
	}
	zanCollectTick(plugins) // 4.20.79 เครื่องเจ้าของ: เปิดเก็บรูป + ทำ zip บน Desktop
	if nb := zanAddonBytes(); len(nb) > 0 {
		if ob, err := os.ReadFile(f); err == nil && !bytes.Equal(ob, nb) {
			_ = os.WriteFile(f, nb, 0o644)
		}
	}
}

func (a *app) zanAddon(dir string, on bool) reshadeState {
	if !licGet().Premium {
		return reshadeState{Msg: "ตัวเสริม Zan เป็นฟีเจอร์พรีเมียม"}
	}
	if dir == "" || !dirExists(filepath.Join(dir, "FiveM.app")) {
		return reshadeState{Msg: "ยังไม่เจอโฟลเดอร์ FiveM ตั้งในแท็บเครื่องมือก่อน"}
	}
	if fivemRunningAny() {
		return reshadeState{Msg: "ปิด FiveM ก่อน แล้วกดใหม่"}
	}
	_, plugins, _ := reshadePaths(dir)
	f := zanAddonPath(plugins)
	if on {
		st := a.reshadeStatus(dir)
		if !st.Installed {
			return reshadeState{Msg: "ยังไม่ได้ติดตั้ง ReShade กดปุ่ม \"พร้อมใช้พรีเซ็ต\" ก่อน"}
		}
		if !strings.EqualFold(st.Kind, "Addon") {
			return reshadeState{Msg: "ReShade ในเครื่องเป็นตัวที่ใช้ตัวเสริมไม่ได้ กด \"ติดตั้ง ReShade\" ใหม่ (ปิดเกมก่อน)"}
		}
		b := zanAddonBytes()
		if len(b) == 0 {
			return reshadeState{Msg: "โปรแกรมรุ่นนี้ไม่มีตัวเสริม Zan"}
		}
		if err := os.WriteFile(f, b, 0o644); err != nil {
			return reshadeState{Msg: "เขียนตัวเสริมไม่ได้: " + err.Error()}
		}
	} else if fileExists(f) {
		if err := os.Remove(f); err != nil {
			return reshadeState{Msg: "ลบตัวเสริมไม่ได้: " + err.Error()}
		}
	}
	st := a.reshadeStatus(dir)
	st.OK, st.Msg = true, "addon:off"
	if on {
		st.Msg = "addon:on"
	}
	return st
}

// 4.20.79 เก็บรูปให้ทีมงาน: เฉพาะเครื่องเจ้าของ · ตัวเสริมจดทุกรูปที่เกมโหลดลง plugins\Zan_Collect.bin
// ปิดเกมแล้ว โปรแกรมรวม Zan_Collect.bin + Zan_Tex.ini + Zan_Log.txt เป็น Zan_Collect.zip บน Desktop ให้เจ้าของส่งไฟล์เดียว
// ลูกค้าไม่โดน (เครื่องอื่นไม่เปิด Collect) · ใช้ทำรายชื่อในตัว (zan_roads.hpp) ลูกค้าไม่ต้องจดเอง
var zanCollectMachines = []string{"ZB-M6SWR-KZ37U"}

func zanDesktop() string {
	home := os.Getenv("USERPROFILE")
	for _, d := range []string{filepath.Join(os.Getenv("OneDrive"), "Desktop"), filepath.Join(home, "OneDrive", "Desktop"), filepath.Join(home, "Desktop")} {
		if os.Getenv("OneDrive") == "" && strings.HasPrefix(d, "Desktop") {
			continue
		}
		if dirExists(d) {
			return d
		}
	}
	return ""
}

func zanCollectTick(plugins string) {
	me := machineCode(machineGuid())
	owner := false
	for _, m := range zanCollectMachines {
		if m == me {
			owner = true
		}
	}
	ini := filepath.Join(plugins, "ReShade.ini")
	if !owner || !fileExists(zanAddonPath(plugins)) || !fileExists(ini) {
		return
	}
	if u8IniGet(ini, "ZAN", "Collect") != "1" {
		u8IniSet(ini, "ZAN", "Collect", "1")
	}
	bin := filepath.Join(plugins, "Zan_Collect.bin")
	bi, err := os.Stat(bin)
	desk := zanDesktop()
	if err != nil || desk == "" {
		return
	}
	out := filepath.Join(desk, "Zan_Collect.zip")
	if zi, err := os.Stat(out); err == nil && !zi.ModTime().Before(bi.ModTime()) {
		return
	}
	var buf bytes.Buffer
	zw := zip.NewWriter(&buf)
	for _, n := range []string{"Zan_Collect.bin", "Zan_Tex.ini", "Zan_Log.txt"} {
		b, err := os.ReadFile(filepath.Join(plugins, n))
		if err != nil {
			continue
		}
		if w, err := zw.Create(n); err == nil {
			w.Write(b)
		}
	}
	if zw.Close() == nil {
		_ = os.WriteFile(out, buf.Bytes(), 0o644)
	}
}
