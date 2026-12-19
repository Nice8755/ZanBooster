//go:build windows

package main

// zanshot.go (4.21.15): ของที่ตั้งจากเมนูตัวเสริมในเกม แล้วโปรแกรมทำให้ตอนเกมปิด
//   - ถ่ายรูปติดรีเชด: ReShade.ini [SCREENSHOT] เก็บรูปที่ รูปภาพ\Zan Booster\FiveM เป็น JPG 95 (ลง X ได้ ไม่เกินขนาด)
//     ตั้งเฉพาะครั้งแรก และเฉพาะถ้าลูกค้ายังไม่ได้ตั้งที่เก็บรูปเอง · ค่าเดิมเก็บใน ReShade.zanshot คืนตอนถอด ReShade
//     ตัวเสริมคัดลอกรูปเข้าคลิปบอร์ดเอง ([ZAN] ShotClip)
//   - Zan Upscale จากในเกม: ตัวเสริมเขียน [ZAN] UpReq → ตั้ง SamplingMode + Zan Sharp ให้ แล้วเขียน UpCur กลับ

import (
	"os"
	"path/filepath"
	"strings"

	"golang.org/x/sys/windows"
)

var zanShotKeys = []string{"SavePath", "FileFormat", "JPEGQuality", "ClearAlpha", "SaveOverlayShot"}

func zanShotDir() string {
	dir, err := windows.KnownFolderPath(windows.FOLDERID_Pictures, 0)
	if err != nil || dir == "" {
		h, _ := os.UserHomeDir()
		dir = filepath.Join(h, "Pictures")
	}
	return filepath.Join(dir, "Zan Booster", "FiveM")
}

// zanShot: เรียกตอนเกมปิดเท่านั้น (ReShade เขียน ini ทับตอนปิดเกม)
func zanShot(plugins string) {
	ini := filepath.Join(plugins, "ReShade.ini")
	mark := filepath.Join(plugins, "ReShade.zanshot")
	if !fileExists(ini) || fileExists(mark) {
		return
	}
	cur := u8IniGet(ini, "SCREENSHOT", "SavePath")
	if cur != "" && !strings.EqualFold(filepath.Clean(cur), filepath.Clean(plugins)) && cur != "." && cur != ".\\" {
		_ = os.WriteFile(mark, []byte("custom=1\n"), 0o644) // ลูกค้าตั้งที่เก็บเอง ไม่ยุ่ง
		return
	}
	var b strings.Builder
	for _, k := range zanShotKeys {
		b.WriteString(k + "=" + u8IniGet(ini, "SCREENSHOT", k) + "\n")
	}
	if err := os.WriteFile(mark, []byte(b.String()), 0o644); err != nil {
		return
	}
	d := zanShotDir()
	_ = os.MkdirAll(d, 0o755)
	u8IniSet(ini, "SCREENSHOT", "SavePath", d)
	u8IniSet(ini, "SCREENSHOT", "FileFormat", "2")
	u8IniSet(ini, "SCREENSHOT", "JPEGQuality", "95")
	u8IniSet(ini, "SCREENSHOT", "ClearAlpha", "1")
	u8IniSet(ini, "SCREENSHOT", "SaveOverlayShot", "0")
}

// zanShotUndo: ถอด ReShade → คืนค่าที่เก็บรูปเดิม
func zanShotUndo(plugins string) {
	ini := filepath.Join(plugins, "ReShade.ini")
	mark := filepath.Join(plugins, "ReShade.zanshot")
	b, err := os.ReadFile(mark)
	if err != nil {
		return
	}
	if fileExists(ini) && !strings.Contains(string(b), "custom=1") && strings.EqualFold(u8IniGet(ini, "SCREENSHOT", "SavePath"), zanShotDir()) {
		for _, l := range strings.Split(strings.ReplaceAll(string(b), "\r", ""), "\n") {
			if k, v, ok := strings.Cut(l, "="); ok && k != "" {
				u8IniSet(ini, "SCREENSHOT", k, v)
			}
		}
	}
	os.Remove(mark)
}

// zanUpTick: Zan Upscale ที่กดจากในเกม (ตอนเกมปิด)
func zanUpTick(plugins string) {
	ini := filepath.Join(plugins, "ReShade.ini")
	if !fileExists(ini) {
		return
	}
	if req := strings.TrimSpace(u8IniGet(ini, "ZAN", "UpReq")); req != "" {
		if m, ok := upModes[req]; ok && licGet().Premium {
			if writeSampling(zanDataDir, m.Sampling) == "" {
				writeZanSharp(plugins, req)
			}
		}
		u8IniSet(ini, "ZAN", "UpReq", "")
	}
	cur := "off"
	if s, ok := readSampling(); ok {
		cur = "custom"
		for k, m := range upModes {
			if m.Sampling == s {
				cur = k
				break
			}
		}
	}
	if u8IniGet(ini, "ZAN", "UpCur") != cur {
		u8IniSet(ini, "ZAN", "UpCur", cur)
	}
}
