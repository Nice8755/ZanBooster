package main

// zandiag.go (4.20.77): ปุ่ม "ส่งข้อมูลตัวเสริม" · ลูกค้าบอกว่าตัวเสริม Zan ไม่เปลี่ยนอะไร → ส่ง Zan_Log.txt + บรรทัดสำคัญของ ReShade.log
// + ค่า [ZAN]/[ADDON] ใน ReShade.ini เข้าห้องรายงานปัญหา (REPORT_WEBHOOK) ให้ดูว่าติดขั้นไหน
// ไม่มีรหัสเครื่อง ชื่อผู้ใช้ในเส้นทางไฟล์ถูกตัดออก · ลูกค้าได้ "รหัสส่ง" ไว้บอกทีมงาน · กันส่งถี่ 2 นาที วันละ 5 ครั้ง

import (
	"bytes"
	"crypto/rand"
	"encoding/json"
	"fmt"
	"io"
	"mime/multipart"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"time"
)

type zanDiagResult struct {
	OK   bool   `json:"ok"`
	Msg  string `json:"m,omitempty"`
	Code string `json:"code,omitempty"`
}

func zanDiagCode() string {
	const al = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"
	b := make([]byte, 6)
	rand.Read(b)
	for i := range b {
		b[i] = al[int(b[i])%len(al)]
	}
	return string(b)
}

// zanLogLines: บรรทัดของ ReShade.log ที่เกี่ยวกับการโหลดตัวเสริม/ข้อผิดพลาด (ท้ายไฟล์ ไม่เกิน max บรรทัด)
func zanLogLines(path string, max int) string {
	b, err := os.ReadFile(path)
	if err != nil {
		return "(ไม่มีไฟล์)"
	}
	if len(b) > 4<<20 {
		b = b[len(b)-(4<<20):]
	}
	var keep []string
	for _, l := range strings.Split(strings.ReplaceAll(string(b), "\r", ""), "\n") {
		ll := strings.ToLower(l)
		if strings.Contains(ll, "add-on") || strings.Contains(ll, "addon") || strings.Contains(ll, "zan") || strings.Contains(ll, "error") ||
			strings.Contains(ll, "warning") || strings.Contains(ll, "skipping") || strings.Contains(ll, "initializing") || strings.Contains(ll, "running") ||
			strings.Contains(ll, "loaded") || strings.Contains(ll, "d3d") || strings.Contains(ll, "dxgi") || strings.Contains(ll, "vulkan") {
			keep = append(keep, l)
		}
	}
	if len(keep) > max {
		keep = keep[len(keep)-max:]
	}
	return strings.Join(keep, "\n")
}

func iniSection(path, sec string) string {
	b, err := os.ReadFile(path)
	if err != nil {
		return "(ไม่มีไฟล์)"
	}
	var out []string
	in := false
	for _, l := range strings.Split(strings.ReplaceAll(string(b), "\r", ""), "\n") {
		t := strings.TrimSpace(l)
		if strings.HasPrefix(t, "[") {
			in = strings.EqualFold(t, "["+sec+"]")
			continue
		}
		if in && t != "" {
			out = append(out, t)
		}
	}
	return strings.Join(out, "\n")
}

func fileInfoLine(p string) string {
	fi, err := os.Stat(p)
	if err != nil {
		return "ไม่มี"
	}
	return fmt.Sprintf("%d ไบต์ · แก้ล่าสุด %s", fi.Size(), fi.ModTime().Format("2006-01-02 15:04"))
}

func (a *app) zanDiag(dir string) zanDiagResult {
	reportMu.Lock()
	defer reportMu.Unlock()
	if reportWebhook == "" {
		return zanDiagResult{Msg: "เวอร์ชันนี้ส่งข้อมูลไม่ได้"}
	}
	if dir == "" || !dirExists(filepath.Join(dir, "FiveM.app")) {
		return zanDiagResult{Msg: "ยังไม่เจอโฟลเดอร์ FiveM ตั้งในแท็บเครื่องมือก่อน"}
	}
	stamp := filepath.Join(a.dataDir, "zandiag_last.txt")
	now, day, n, last := time.Now(), time.Now().Format("2006-01-02"), 0, int64(0)
	if b, err := os.ReadFile(stamp); err == nil {
		var d string
		if fmt.Sscan(string(b), &d, &n, &last); d != day {
			n = 0
		}
	}
	if wait := 120 - (now.Unix() - last); wait > 0 && wait <= 120 {
		return zanDiagResult{Msg: fmt.Sprintf("เพิ่งส่งไป รออีก %d วินาทีแล้วค่อยส่งใหม่", wait)}
	}
	if n >= 5 {
		return zanDiagResult{Msg: "วันนี้ส่งครบแล้ว พรุ่งนี้ค่อยส่งใหม่"}
	}

	_, plugins, cfx := reshadePaths(dir)
	st := a.reshadeStatus(dir)
	ini := filepath.Join(plugins, "ReShade.ini")
	addon := zanAddonPath(plugins)
	same := "ไม่มีไฟล์"
	if ob, err := os.ReadFile(addon); err == nil {
		same = "ไม่ตรงกับในโปรแกรม (ตัวเก่า)"
		if bytes.Equal(ob, zanAddonBytes()) {
			same = "ตรงกับในโปรแกรม"
		}
	}
	zlog := "(ไม่มีไฟล์ = ตัวเสริมไม่ได้โหลดในเกม หรือยังไม่ได้เข้าเกมหลังอัปเดต 4.20.75)"
	if b, err := os.ReadFile(filepath.Join(plugins, "Zan_Log.txt")); err == nil {
		if len(b) > 6000 {
			b = b[len(b)-6000:]
		}
		zlog = string(b)
	}
	var dlls []string
	for _, f := range []string{"dxgi.dll", "d3d11.dll", "d3d12.dll", "opengl32.dll", "ReShade64.dll"} {
		if fileExists(filepath.Join(plugins, f)) {
			dlls = append(dlls, f)
		}
	}
	marks := 0
	var markLines []string // 4.20.88 รายการรูปที่จด (รหัสรูป=ชนิด) ไว้ทำรายชื่อในตัว ไม่มีข้อมูลเครื่อง
	if b, err := os.ReadFile(filepath.Join(plugins, "Zan_Tex.ini")); err == nil {
		for _, l := range strings.Split(string(b), "\n") {
			l = strings.TrimSpace(l)
			if k, _, ok := strings.Cut(l, "="); ok && len(k) == 16 {
				marks++
				if len(markLines) < 3000 {
					markLines = append(markLines, trimRunes(l, 120))
				}
			}
		}
	}
	plan := "ฟรี"
	if s := licGet(); s.Premium {
		plan = "Premium"
	}
	code := zanDiagCode()

	var t strings.Builder
	fmt.Fprintf(&t, "Zan Booster %s · รหัสส่ง %s · %s\n", appVersion, code, now.Format("2006-01-02 15:04:05"))
	fmt.Fprintf(&t, "สถานะ: %s · Windows build %d · FiveM เปิดอยู่: %v\n", plan, winBuild(), fivemRunningAny())
	if g := gpuNames(); len(g) > 0 {
		fmt.Fprintf(&t, "การ์ดจอ: %s\n", strings.Join(g, " / "))
	}
	fmt.Fprintf(&t, "\n== ReShade ==\nติดตั้ง: %v · ปิดอยู่: %v · รุ่น: %s · ชนิด: %s (ต้องเป็น Addon)\nDLL ใน plugins: %s\n",
		st.Installed, st.Disabled, st.Version, st.Kind, strings.Join(dlls, ", "))
	fmt.Fprintf(&t, "Zan.addon64: %s · %s\nZan_Tex.ini: %d รูปที่จด\n", fileInfoLine(addon), same, marks)
	fmt.Fprintf(&t, "ReShade.log: %s\nZan_Log.txt: %s\n", fileInfoLine(filepath.Join(plugins, "ReShade.log")), fileInfoLine(filepath.Join(plugins, "Zan_Log.txt")))
	if zanCollectOwner() { // 4.20.81 เครื่องเก็บรูป: บอกสถานะ (ไม่มีรหัสเครื่อง)
		fmt.Fprintf(&t, "เก็บรูป: Collect=%s · Zan_Collect.bin: %s · zip: %s\n", u8IniGet(ini, "ZAN", "Collect"), fileInfoLine(filepath.Join(plugins, "Zan_Collect.bin")), fileInfoLine(filepath.Join(zanDesktop(), "Zan_Collect.zip")))
	}
	fmt.Fprintf(&t, "\n== ReShade.ini [ZAN] ==\n%s\n\n== ReShade.ini [ADDON] ==\n%s\n\n== ReShade.ini [GENERAL] ==\n%s\n", iniSection(ini, "ZAN"), iniSection(ini, "ADDON"), iniSection(ini, "GENERAL"))
	fmt.Fprintf(&t, "\n== CitizenFX.ini [Game] ==\n%s\n", iniSection(cfx, "Game"))
	fmt.Fprintf(&t, "\n== Zan_Log.txt ==\n%s\n", zlog)
	fmt.Fprintf(&t, "\n== ReShade.log (บรรทัดสำคัญ) ==\n%s\n", zanLogLines(filepath.Join(plugins, "ReShade.log"), 220))
	fmt.Fprintf(&t, "\n== Zan_Tex.ini ==\n%s\n", strings.Join(markLines, "\n"))
	text := userPathRx.ReplaceAllString(t.String(), "${1}…")

	payload := map[string]any{
		"username":         "Zan Booster",
		"allowed_mentions": map[string]any{"parse": []string{}},
		"embeds": []map[string]any{{
			"title":       "ข้อมูลตัวเสริม Zan · v" + appVersion,
			"description": "รหัสส่ง **" + code + "** · ลูกค้ากดส่งจากการ์ดตัวเสริม",
			"color":       0xD4AF37,
			"fields": []map[string]any{
				{"name": "ReShade", "value": trimRunes(fmt.Sprintf("%s %s", st.Kind, st.Version), 60) + " ", "inline": true},
				{"name": "ตัวเสริม", "value": same, "inline": true},
				{"name": "Zan_Log", "value": map[bool]string{true: "มี", false: "ไม่มี"}[fileExists(filepath.Join(plugins, "Zan_Log.txt"))], "inline": true},
			},
			"timestamp": now.UTC().Format(time.RFC3339),
		}},
	}
	pj, _ := json.Marshal(payload)
	var body bytes.Buffer
	mw := multipart.NewWriter(&body)
	_ = mw.WriteField("payload_json", string(pj))
	fw, _ := mw.CreateFormFile("files[0]", "zan-diag-"+code+".txt")
	fw.Write([]byte(text))
	mw.Close()
	req, _ := http.NewRequest("POST", reportWebhook, &body)
	req.Header.Set("Content-Type", mw.FormDataContentType())
	req.Header.Set("User-Agent", "ZanBooster/"+appVersion)
	resp, err := (&http.Client{Timeout: 40 * time.Second}).Do(req)
	if err != nil {
		return zanDiagResult{Msg: "ส่งไม่ได้ เช็กอินเทอร์เน็ตแล้วลองใหม่"}
	}
	defer resp.Body.Close()
	io.Copy(io.Discard, resp.Body)
	if resp.StatusCode >= 300 {
		return zanDiagResult{Msg: fmt.Sprintf("ส่งไม่สำเร็จ (HTTP %d)", resp.StatusCode)}
	}
	os.WriteFile(stamp, []byte(fmt.Sprintf("%s %d %d", day, n+1, now.Unix())), 0o644)
	return zanDiagResult{OK: true, Code: code}
}
