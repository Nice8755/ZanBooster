//go:build windows

package main

import (
	"regexp"
	"strings"
	"testing"
)

// ทุกข้อความที่โชว์ในเมนู ReShade ของเอฟเฟกต์ Zan ต้องเป็นภาษาไทยหลังแปล (กันลืมแปลตอนเพิ่มค่าใหม่)
func TestZanThaiFxAllLabels(t *testing.T) {
	zgLoad()
	thai := regexp.MustCompile(`\p{Thai}`)
	ui := regexp.MustCompile(`ui_(label|category|items) = "([^"]*)"`)
	srcs := map[string]string{"ZanGrade": zgSrc, "ZanSharp": zsTmpl}
	for _, s := range zanStyles {
		srcs[s.Name] = zanStyleFx(s.Name, s.Label, s.Name)
	}
	srcs["ZanGradeN"] = zanStyleFx("ZanGradeN", "Zan Grade Night", "")
	for name, src := range srcs {
		out := zanThaiFx(src)
		n := 0
		for _, m := range ui.FindAllStringSubmatch(out, -1) {
			n++
			if !thai.MatchString(m[2]) {
				t.Errorf("%s: ยังไม่ได้แปล %s = %q", name, m[1], m[2])
			}
		}
		if n == 0 {
			t.Errorf("%s: ไม่เจอข้อความเมนูเลย", name)
		}
		// ชื่อค่าข้างใน (ที่พรีเซ็ตใช้) ต้องไม่เปลี่ยน
		if strings.Count(out, "uniform ") != strings.Count(src, "uniform ") {
			t.Errorf("%s: จำนวนค่าเปลี่ยน", name)
		}
	}
}
