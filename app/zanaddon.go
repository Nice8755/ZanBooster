package main

// zanaddon.go (4.20.33): ตัวเสริม Zan ของ ReShade (แท็บ "Zan" ในเมนู ReShade) · Premium · ลูกค้ากดใช้/ไม่ใช้เอง
// ใช้ = เขียน Zan.addon64 ลงโฟลเดอร์ plugins ข้าง ReShade · ไม่ใช้ = ลบออก (เกมกลับเป็นเหมือนเดิม)
// ตัวไฟล์สร้างจาก addon/zan.cpp ตอน build (tools/build-addon.ps1) ฝังมากับ exe

import (
	"archive/zip"
	"bytes"
	"embed"
	"encoding/json"
	"fmt"
	"mime/multipart"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"time"

	"golang.org/x/sys/windows"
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

// zanUiTheme: "rrggbb,rrggbb" → ReShade.ini [ZAN] UiA/UiB (สีหน้า Zan ในเกมตามธีมของโปรแกรม) · 4.20.86
// เขียนเฉพาะตอนเกมปิดและติดตั้ง ReShade แล้ว (ไม่ใช่ = ข้ามเงียบ ๆ) · ไม่ต้องเป็นพรีเมียม (แค่สีหน้าเมนู)
var zanUiColRx = regexp.MustCompile(`^[0-9a-f]{6}$`)

func (a *app) zanUiTheme(dir, val string) reshadeState {
	c1, c2, ok := strings.Cut(strings.ToLower(val), ",")
	if !ok || !zanUiColRx.MatchString(c1) || !zanUiColRx.MatchString(c2) {
		return reshadeState{Msg: "สีไม่ถูกต้อง"}
	}
	if dir == "" || fivemRunningAny() {
		return reshadeState{Msg: "skip"}
	}
	_, plugins, _ := reshadePaths(dir)
	ini := filepath.Join(plugins, "ReShade.ini")
	if !fileExists(ini) {
		return reshadeState{Msg: "skip"}
	}
	if u8IniGet(ini, "ZAN", "UiA") != c1 {
		u8IniSet(ini, "ZAN", "UiA", c1)
	}
	if u8IniGet(ini, "ZAN", "UiB") != c2 {
		u8IniSet(ini, "ZAN", "UiB", c2)
	}
	return reshadeState{OK: true, Msg: "uitheme"}
}

// zanAddonRefresh: โปรแกรมอัปเดตแล้วตัวเสริมเปลี่ยน → เขียนตัวใหม่ทับ (เฉพาะตอนเกมปิด)
func zanAddonRefresh(plugins string) {
	f := zanAddonPath(plugins)
	if !fileExists(f) || fivemRunningAny() {
		return
	}
	zanCollectTick(plugins) // 4.20.79 เครื่องเจ้าของ: เปิดเก็บรูป + ทำ zip บน Desktop
	zanShareSync(plugins)   // 4.20.99 รายการถนนออนไลน์: ส่งที่จด + ดึงรายการรวม
	zanUpTick(plugins)      // 4.21.15 Zan Upscale ที่กดจากเมนูในเกม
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
var zanCollectMachines = []string{"ZB-M6SWR-KZ37U", "ZB-GHHEC-4SX2E"}

func zanDesktop() string {
	// 4.20.81 Desktop จริงจาก Windows (ย้ายไป D:\ / OneDrive ก็เจอ) → สำรอง: เดาเส้นทาง → เอกสาร
	if p, err := windows.KnownFolderPath(windows.FOLDERID_Desktop, 0); err == nil && dirExists(p) {
		return p
	}
	home := os.Getenv("USERPROFILE")
	for _, d := range []string{filepath.Join(os.Getenv("OneDrive"), "Desktop"), filepath.Join(home, "OneDrive", "Desktop"), filepath.Join(home, "Desktop")} {
		if os.Getenv("OneDrive") == "" && strings.HasPrefix(d, "Desktop") {
			continue
		}
		if dirExists(d) {
			return d
		}
	}
	if p, err := windows.KnownFolderPath(windows.FOLDERID_Documents, 0); err == nil && dirExists(p) {
		return p
	}
	return ""
}

func zanCollectOwner() bool {
	me := machineCode(machineGuid())
	for _, m := range zanCollectMachines {
		if m == me {
			return true
		}
	}
	return false
}

type zanCollectResult struct {
	OK   bool   `json:"ok"`
	Msg  string `json:"m"`
	Code string `json:"code,omitempty"`
}

// zanCollectOpen (4.20.81): ปุ่มในโปรแกรม = ทำ zip ใหม่ (ถ้าเกมปิด) แล้วเปิดโฟลเดอร์ชี้ไฟล์ ไม่ต้องหาเอง · บอกเหตุผลถ้ายังไม่มี
func (a *app) zanCollectOpen(dir string) zanCollectResult {
	if !zanCollectOwner() {
		return zanCollectResult{Msg: "เครื่องนี้ไม่ได้เปิดเก็บรูป ส่งรหัสเครื่องนี้ให้ Claude", Code: machineCode(machineGuid())}
	}
	if dir == "" || !dirExists(filepath.Join(dir, "FiveM.app")) {
		return zanCollectResult{Msg: "ยังไม่เจอโฟลเดอร์ FiveM ตั้งในแท็บเครื่องมือก่อน"}
	}
	_, plugins, _ := reshadePaths(dir)
	if !fileExists(zanAddonPath(plugins)) {
		return zanCollectResult{Msg: "ยังไม่ได้ติดตั้งตัวเสริม Zan กดติดตั้งก่อน"}
	}
	if fivemRunningAny() {
		return zanCollectResult{Msg: "ปิดเกมก่อน แล้วกดอีกครั้ง"}
	}
	zanCollectTick(plugins)
	if !fileExists(filepath.Join(plugins, "Zan_Collect.bin")) {
		return zanCollectResult{Msg: "เปิดเก็บรูปแล้ว แต่ยังไม่มีข้อมูล เข้าเกมเล่นสักพัก (อย่างน้อย 2 นาที) ปิดเกม แล้วกดอีกครั้ง"}
	}
	out := filepath.Join(zanDesktop(), "Zan_Collect.zip")
	if !fileExists(out) {
		return zanCollectResult{Msg: "ทำไฟล์ไม่สำเร็จ"}
	}
	if err := zanCollectUpload(out); err != "" { // 4.20.82 ส่งเข้าห้องรายงานเลย ส่งไม่ได้ = เปิดโฟลเดอร์ให้ส่งเอง
		_ = exec.Command("explorer", "/select,", out).Start()
		return zanCollectResult{Msg: err + " เปิดโฟลเดอร์ให้แล้ว ส่งไฟล์ Zan_Collect.zip เองได้"}
	}
	return zanCollectResult{OK: true, Msg: out}
}

// zanCollectUpload: ส่ง zip เข้าห้องรายงาน (REPORT_WEBHOOK) แบ่งไฟล์ละไม่เกิน 9 MB (ดิสรับไม่เกิน 10 MB ต่อข้อความ)
// ไฟล์ใหญ่ = .zip.001 .zip.002 ... ต่อกันกลับด้วย copy /b หรือ cat
func zanCollectUpload(path string) string {
	if reportWebhook == "" {
		return "เวอร์ชันนี้ส่งไม่ได้"
	}
	b, err := os.ReadFile(path)
	if err != nil || len(b) == 0 {
		return "อ่านไฟล์ไม่ได้"
	}
	const part = 9 << 20
	n := (len(b) + part - 1) / part
	if n > 20 {
		return "ไฟล์ใหญ่เกินไป"
	}
	code := zanDiagCode()
	cl := &http.Client{Timeout: 3 * time.Minute}
	for i := 0; i < n; i++ {
		end := (i + 1) * part
		if end > len(b) {
			end = len(b)
		}
		name := "zan-collect-" + code + ".zip"
		if n > 1 {
			name += fmt.Sprintf(".%03d", i+1)
		}
		pj, _ := json.Marshal(map[string]any{
			"username":         "Zan Booster",
			"allowed_mentions": map[string]any{"parse": []string{}},
			"content":          fmt.Sprintf("ไฟล์เก็บรูปตัวเสริม Zan · v%s · รหัส %s · ส่วน %d/%d · %.1f MB", appVersion, code, i+1, n, float64(len(b))/(1<<20)),
		})
		var body bytes.Buffer
		mw := multipart.NewWriter(&body)
		_ = mw.WriteField("payload_json", string(pj))
		fw, _ := mw.CreateFormFile("files[0]", name)
		fw.Write(b[i*part : end])
		mw.Close()
		ok := false
		for try := 0; try < 3 && !ok; try++ {
			req, _ := http.NewRequest("POST", reportWebhook, bytes.NewReader(body.Bytes()))
			req.Header.Set("Content-Type", mw.FormDataContentType())
			req.Header.Set("User-Agent", "ZanBooster/"+appVersion)
			resp, err := cl.Do(req)
			if err == nil {
				resp.Body.Close()
				ok = resp.StatusCode < 300
				if resp.StatusCode == 429 {
					time.Sleep(3 * time.Second)
				}
			} else {
				time.Sleep(2 * time.Second)
			}
		}
		if !ok {
			return fmt.Sprintf("ส่งส่วนที่ %d/%d ไม่ได้", i+1, n)
		}
		time.Sleep(1500 * time.Millisecond)
	}
	return ""
}

func zanCollectTick(plugins string) {
	ini := filepath.Join(plugins, "ReShade.ini")
	if !zanCollectOwner() || !fileExists(zanAddonPath(plugins)) || !fileExists(ini) {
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
