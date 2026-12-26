package main

import (
	_ "embed"
	"encoding/json"
	"os"
	"path/filepath"
	"regexp"
)

// ฉากเปิดตามธีม (4.21.38): หน้าโปรแกรมโหลดด้วย SetHtml ทำให้ localStorage ใช้ไม่ได้ในโปรแกรมจริง
// หน้าโลโก้เลยอ่านธีมไม่เจอและขึ้นฉากเดิมทุกครั้ง → เก็บเป็นไฟล์ splash.json แล้วส่งให้หน้าโลโก้ก่อนหน้าเว็บเริ่ม
type splashCfg struct {
	A   string `json:"a"`
	B   string `json:"b"`
	C   string `json:"c"`
	G1  string `json:"g1"`
	G2  string `json:"g2"`
	Tx  string `json:"tx"`
	Sub string `json:"sub"`
	Fx  string `json:"fx"`
}

// สีและฉากของธีมในตัว ใช้ครั้งแรกหลังอัปเดตตอนยังไม่มี splash.json (สร้างจาก themeApply ในหน้าโปรแกรม)
//
//go:embed splash_themes.json
var splashThemes []byte

var (
	splashHex = regexp.MustCompile(`^#[0-9a-fA-F]{6}$`)
	splashFx  = regexp.MustCompile(`^[a-z]{2,12}$`)
)

func splashParse(b []byte) (splashCfg, bool) {
	var c splashCfg
	if json.Unmarshal(b, &c) != nil || !splashFx.MatchString(c.Fx) {
		return c, false
	}
	for _, h := range []string{c.A, c.B, c.C, c.G1, c.G2, c.Tx, c.Sub} {
		if !splashHex.MatchString(h) {
			return c, false
		}
	}
	return c, true
}

func (a *app) splashSave(s string) bool {
	c, ok := splashParse([]byte(s))
	if !ok {
		return false
	}
	b, _ := json.Marshal(c)
	p := filepath.Join(a.dataDir, "splash.json")
	if old, err := os.ReadFile(p); err == nil && string(old) == string(b) {
		return true
	}
	return os.WriteFile(p, b, 0o644) == nil
}

// splashInit คืนสคริปต์สั้น ๆ ที่รันก่อนหน้าเว็บ บอกฉากกับการเปิดเสียง (ว่าง = ใช้ค่าเริ่มต้น)
func (a *app) splashInit() string {
	var set struct {
		Theme string `json:"theme"`
		Snd   *bool  `json:"snd"`
		Xmas  *bool  `json:"xmasOpen"`
	}
	if b, err := os.ReadFile(filepath.Join(a.dataDir, "settings.json")); err == nil {
		_ = json.Unmarshal(b, &set)
	}
	js := ""
	b, _ := os.ReadFile(filepath.Join(a.dataDir, "splash.json"))
	c, ok := splashParse(b)
	if !ok {
		var m map[string]json.RawMessage
		if json.Unmarshal(splashThemes, &m) == nil {
			c, ok = splashParse(m[set.Theme])
		}
	}
	if ok {
		o, _ := json.Marshal(c)
		js = "window.__zbSplash=" + string(o) + ";"
	}
	if set.Snd != nil && !*set.Snd {
		js += "window.__zbSnd=0;"
	}
	if set.Xmas != nil && !*set.Xmas {
		js += "window.__zbXmas=0;"
	}
	return js
}
