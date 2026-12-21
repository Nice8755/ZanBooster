package main

// zancustom.go (4.20.32): เขียนพรีเซ็ต Zan (z1-z5 + ภาพที่ปรับเอง) ลง Zan_Custom.ini จากตัวโปรแกรม
// เดิม engine เป็นคนเขียน แต่ engine หาโฟลเดอร์ FiveM เอง ซึ่งบางเครื่องไม่ตรงกับโฟลเดอร์ที่หน้าโปรแกรมใช้
// → ขึ้นว่า "ยังไม่ได้ติดตั้ง ReShade" ทั้งที่ติดตั้งแล้ว ปุ่มพรีเซ็ตและปุ่มพร้อมใช้พรีเซ็ตใช้ไม่ได้
// ตอนนี้ใช้โฟลเดอร์เดียวกับหน้า ReShade (dir ที่ส่งมา) เสมอ

import (
	"os"
	"path/filepath"
	"regexp"
	"strings"
)

var (
	zcKeyRx  = regexp.MustCompile(`^[A-Za-z]+$`)
	zcValRx  = regexp.MustCompile(`^-?[0-9.]+(/-?[0-9.]+){0,2}$`)
	zcNameRx = regexp.MustCompile(`^[\p{Thai}A-Za-z][\p{Thai}A-Za-z0-9_]{0,23}$`) // 4.20.40 ชื่อไทยได้
)

// 4.20.40 ชื่อไฟล์พรีเซ็ต Zan เดิม (อังกฤษ) → ชื่อไทยใหม่ · เขียนไฟล์ไทยแล้วลบไฟล์เดิม ถ้า ReShade ใช้ไฟล์เดิมอยู่ย้ายไปไฟล์ไทยให้
var zanPresetOldName = map[string]string{
	"กลางคืนไฟส้ม": "Night_Tungsten",
	"ฟิล์มอุ่น":     "Portra_Warm",
	"กลางวันใส":    "Clear_Day",
	"หม่นสบายตา":   "Eterna_Calm",
	"หนังโรง":      "Vision_Cinema",
}

// zanCustomBody: "Name=val;Name=a/b/c" → เนื้อไฟล์พรีเซ็ต (เฉพาะค่าที่ถูกรูปแบบ)
func zanCustomBody(opt string) string {
	var l []string
	for _, kv := range strings.Split(opt, ";") {
		k, v, ok := strings.Cut(kv, "=")
		if ok && zcKeyRx.MatchString(k) && zcValRx.MatchString(v) {
			l = append(l, k+"="+strings.ReplaceAll(v, "/", ","))
		}
	}
	return "Techniques=ZanGrade@ZanGrade.fx\r\nTechniqueSorting=ZanGrade@ZanGrade.fx\r\n\r\n[ZanGrade.fx]\r\n" + strings.Join(l, "\r\n") + "\r\n"
}

// zanCustom: arg = "set:<ค่า>" ใส่พรีเซ็ต · "off" กลับไปพรีเซ็ตที่ใช้ก่อนหน้า
// m: ok / nofivem / noreshade / running / nozan (ReShade ไม่ได้ติดตั้งผ่าน Zan Booster)
func (a *app) zanCustom(dir, arg string) reshadeState {
	if !licGet().Premium {
		return reshadeState{Msg: "พรีเซ็ต Zan เป็นฟีเจอร์พรีเมียม"}
	}
	if dir == "" || !dirExists(filepath.Join(dir, "FiveM.app")) {
		return reshadeState{Msg: "nofivem"}
	}
	_, plugins, _ := reshadePaths(dir)
	ini := filepath.Join(plugins, "ReShade.ini")
	if !fileExists(ini) {
		return reshadeState{Msg: "noreshade"}
	}
	if fivemRunningAny() {
		return reshadeState{Msg: "running"}
	}
	if !fileExists(filepath.Join(plugins, "ReShade.zanver")) {
		return reshadeState{Msg: "nozan"}
	}
	f := filepath.Join(plugins, "Zan_Custom.ini")
	cur := u8IniGet(ini, "GENERAL", "PresetPath")
	m := a.zanMemoGet()
	// 4.20.37 "file:<ชื่อ>|<ค่า>" = เขียนพรีเซ็ตเป็นไฟล์ Zan_<ชื่อ>.ini ไว้ให้เลือกจากรายการพรีเซ็ตในเมนู ReShade (ไม่สลับพรีเซ็ตที่ใช้อยู่)
	if rest, ok := strings.CutPrefix(arg, "file:"); ok {
		name, opt, _ := strings.Cut(rest, "|")
		if !zcNameRx.MatchString(name) || strings.EqualFold(name, "Custom") || strings.HasPrefix(strings.ToLower(name), "preset") {
			return reshadeState{Msg: "ชื่อพรีเซ็ตไม่ถูกต้อง"}
		}
		nf := filepath.Join(plugins, "Zan_"+name+".ini")
		if b, err := os.ReadFile(nf); err == nil && string(b) != zanCustomBody(opt) { // 4.21.27 ลูกค้าปรับเองในเกมไว้ = เก็บของเดิมไว้ข้าง ๆ
			_ = os.WriteFile(nf+".zanbak", b, 0o644)
		}
		if err := os.WriteFile(nf, []byte(zanCustomBody(opt)), 0o644); err != nil {
			return reshadeState{Msg: "เขียนไฟล์พรีเซ็ตไม่ได้: " + err.Error()}
		}
		if old, ok := zanPresetOldName[name]; ok {
			of := filepath.Join(plugins, "Zan_"+old+".ini")
			if strings.EqualFold(filepath.Base(cur), filepath.Base(of)) {
				reshadeSetPreset(plugins, nf)
			}
			os.Remove(of)
		}
		return reshadeState{OK: true, Msg: "ok"}
	}
	if arg == "off" {
		if m.Prev != "" && fileExists(m.Prev) {
			reshadeSetPreset(plugins, m.Prev)
		}
	} else {
		opt, ok := strings.CutPrefix(arg, "set:")
		if !ok {
			return reshadeState{Msg: "ไม่รู้จักคำสั่ง"}
		}
		if err := os.WriteFile(f, []byte(zanCustomBody(opt)), 0o644); err != nil {
			return reshadeState{Msg: "เขียนไฟล์พรีเซ็ตไม่ได้: " + err.Error()}
		}
		if cur != "" && !strings.EqualFold(filepath.Base(cur), "Zan_Custom.ini") && !zanPresetRx.MatchString(filepath.Base(cur)) {
			m.Prev = cur
			a.zanMemoSet(m)
		}
		reshadeSetPreset(plugins, f)
	}
	st := a.reshadeStatus(dir)
	st.OK, st.Msg = true, "ok"
	return st
}
