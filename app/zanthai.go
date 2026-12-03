package main

// zanthai.go (4.20.40): ReShade ส่วนของ Zan เป็นภาษาไทย
// - ฟอนต์: ฟอนต์ตั้งต้นของ ReShade ไม่มีอักษรไทย (ขึ้นเป็น ?) → ตั้ง [STYLE] Font เป็น Tahoma (มีในทุก Windows) ตอนเกมปิด
//   เก็บค่าเดิมไว้ใน ReShade.zanfont แล้วคืนให้ตอนถอน ReShade · ลูกค้าตั้งฟอนต์อื่นไว้เอง = ไม่ยุ่ง
// - ชื่อเมนูในเอฟเฟกต์ Zan (ZanGrade / ZanQV / ZanNVE / ZanGradeN / ZanSharp) แปลไทยตอนเขียนไฟล์
//   แปลเฉพาะข้อความที่โชว์ (ui_label / ui_category / ui_items) ชื่อค่าข้างในไม่เปลี่ยน พรีเซ็ตเดิมใช้ต่อได้
// - เมนูหลักของ ReShade เอง (Home, Settings ...) เป็นของ ReShade ไม่มีภาษาไทย แก้จากฝั่งเราไม่ได้

import (
	"os"
	"path/filepath"
	"strings"
)

// ชื่อหมวด (เลขนำหน้าคงไว้ ReShade เรียงตามชื่อ)
var zanThaiCat = map[string]string{
	"01. Light & Clarity": "01. แสงและความคมชัด",
	"02. Color":           "02. สี",
	"03. Skin":            "03. ผิวคน",
	"04. Split Toning":    "04. โทนสีมืด/สว่าง",
	"05. Sky":             "05. ท้องฟ้า",
	"06. Street Lights":   "06. ไฟถนน",
	"07. Bloom":           "07. แสงฟุ้ง",
	"08. Road":            "08. ถนน",
	"09. Foliage":         "09. ต้นไม้",
	"10. Water":           "10. น้ำ",
	"11. Film":            "11. ฟิล์ม",
	"12. Lens":            "12. เลนส์",
	"13. Weather":         "13. อากาศ",
	"14. HUD & Day/Night": "14. HUD และกลางวัน/กลางคืน",
}

var zanThaiLabel = map[string]string{
	// เอฟเฟกต์
	"Zan Grade (Zan Booster)":                "Zan ปรับภาพ (Zan Booster)",
	"Zan QV (custom) (Zan Booster)":          "Zan QV ปรับเอง (Zan Booster)",
	"Zan NVE (custom) (Zan Booster)":         "Zan NVE ปรับเอง (Zan Booster)",
	"Zan Grade Night (Zan Booster)":          "Zan ปรับภาพ กลางคืน (Zan Booster)",
	"Zan Sharp (Zan Booster)":                "Zan เพิ่มความคม (Zan Booster)",
	"Sharpness":                              "ความคม",
	"Clarity":                                "ความชัดของรายละเอียด",
	// 01 แสงและความคมชัด
	"Dehaze (black point)":                       "ลดหมอก (จุดดำ)",
	"White point":                                "จุดขาว",
	"Exposure":                                   "ความสว่าง",
	"Contrast (film curve)":                      "คอนทราสต์ (แบบฟิล์ม)",
	"Clarity (local detail)":                     "ความชัดของรายละเอียด",
	"Sharpen":                                    "ความคม",
	"Filmic HDR tonemap":                         "โทนภาพแบบฟิล์ม HDR",
	"Depth shading (fake AO)":                    "เงาตามระยะ (AO จำลอง)",
	"Horizon dehaze (distance clarity)":          "ลดหมอกที่ขอบฟ้า (ไกลแล้วชัด)",
	"Auto night mode (brighter lights at night)": "โหมดกลางคืนอัตโนมัติ (ไฟสว่างขึ้นตอนกลางคืน)",
	"Auto dehaze (hazy/foggy mornings)":          "ลดหมอกอัตโนมัติ (เช้าหมอกลง)",
	"Warm sunlight on lit surfaces (sunny only)": "แดดอุ่นบนพื้นที่โดนแดด (เฉพาะวันแดดออก)",
	"Gloss pop (cars, glass, metal)":             "ความเงา (รถ กระจก โลหะ)",
	"Atmospheric distance haze":                  "หมอกบาง ๆ ตามระยะไกล",
	"Atmosphere color":                           "สีหมอกระยะไกล",
	"Horizon position":                           "ตำแหน่งขอบฟ้า",
	// 02 สี
	"Red curve":                   "เส้นโค้งสีแดง",
	"Green curve":                 "เส้นโค้งสีเขียว",
	"Blue curve":                  "เส้นโค้งสีน้ำเงิน",
	"Saturation":                  "ความสดของสี",
	"Vibrance":                    "ความสดแบบนุ่ม (ไม่แตะผิว)",
	"Temperature (blue - orange)": "อุณหภูมิสี (ฟ้า - ส้ม)",
	"Tint (green - pink)":         "อมสี (เขียว - ชมพู)",
	// 03 ผิว
	"Skin protection": "รักษาสีผิว",
	"Skin brightness": "ผิวสว่างขึ้น",
	// 04 โทนมืด/สว่าง
	"Shadow color shift (R,G,B)":    "สีในส่วนมืด (แดง,เขียว,น้ำเงิน)",
	"Highlight color shift (R,G,B)": "สีในส่วนสว่าง (แดง,เขียว,น้ำเงิน)",
	"Split toning strength":         "ความแรงของโทนมืด/สว่าง",
	// 05 ท้องฟ้า
	"Deep blue sky":                  "ฟ้าสีน้ำเงินเข้ม",
	"Cloud definition":               "เมฆชัดขึ้น",
	"Cloud amount (- fewer / + more)": "ปริมาณเมฆ (- น้อยลง / + มากขึ้น)",
	"Cloud drift speed":              "ความเร็วเมฆลอย",
	"Sky gradient color":             "ไล่สีท้องฟ้า",
	"Sky top color":                  "สีฟ้าด้านบน",
	"Sky horizon color":              "สีฟ้าที่ขอบฟ้า",
	"Aurora (night sky)":             "แสงเหนือ (ฟ้ากลางคืน)",
	"Aurora color (bottom)":          "สีแสงเหนือ (ล่าง)",
	"Aurora color (top)":             "สีแสงเหนือ (บน)",
	"Aurora height":                  "ความสูงแสงเหนือ",
	"Sun shafts (god rays)":          "ลำแสงแดด",
	"Sun shaft color":                "สีลำแสงแดด",
	"Aurora motion speed":            "ความเร็วแสงเหนือ",
	// 06 ไฟถนน
	"Light color":                    "สีไฟ",
	"Two-color street lights":        "ไฟถนนสองสี",
	"Color for orange/yellow lights": "สีของไฟส้ม/เหลือง",
	"Color for white/LED lights":     "สีของไฟขาว/LED",
	"Emissive boost (windows, lamps, signs at night)": "ไฟเปล่งแสงชัดขึ้น (หน้าต่าง โคมไฟ ป้าย ตอนกลางคืน)",
	"Neon signs boost (night)":       "ป้ายนีออนสดขึ้น (กลางคืน)",
	"Light color strength":           "ความแรงของสีไฟ",
	"Light glow":                     "ไฟเรืองแสง",
	// 07 แสงฟุ้ง
	"Bloom strength":  "ความแรงแสงฟุ้ง",
	"Bloom threshold": "จุดเริ่มแสงฟุ้ง",
	// 08 ถนน
	"Road darkness (asphalt)":                       "ความเข้มถนน (ยางมะตอย)",
	"Road cool tone":                                "ถนนโทนเย็น",
	"Road gloss (wet sheen)":                        "ถนนเงา (เหมือนเปียก)",
	"Clean road surface (smooth stains, remove dirt)": "ถนนสะอาด (ลบคราบ ลดรอยสกปรก)",
	"Crisp lane markings (white lines, crosswalks)": "เส้นถนนคมชัด (เส้นขาว ทางม้าลาย)",
	"Smooth road (strong: hides stains/patches, also fades road shadows)": "ถนนเรียบ (แรง: ซ่อนคราบ/รอยปะ แต่เงาบนถนนจางลงด้วย)",
	"Light grey asphalt (fresh road look)":          "ยางมะตอยเทาอ่อน (เหมือนถนนใหม่)",
	// 09 ต้นไม้
	"Foliage color":          "สีต้นไม้",
	"Foliage color strength": "ความแรงของสีต้นไม้",
	"Foliage saturation":     "ความสดของต้นไม้",
	"Foliage brightness":     "ความสว่างของต้นไม้",
	// 10 น้ำ
	"Water saturation": "ความสดของน้ำ",
	// 11 ฟิล์ม
	"Film fade (lifted blacks)": "ฟิล์มซีด (ดำไม่สุด)",
	"Film grain":                "เกรนฟิล์ม",
	"Vignette":                  "ขอบภาพมืด",
	// 12 เลนส์
	"Lens flare (sun) + light streaks": "แสงแฟลร์ (ดวงอาทิตย์) + เส้นแสง",
	"Halation (film red glow)":         "แสงฟุ้งแดงแบบฟิล์ม",
	"Chromatic aberration":             "สีเหลื่อมขอบภาพ",
	// 13 อากาศ
	"Auto rain/wet look (overcast detection)": "ฝน/พื้นเปียกอัตโนมัติ (ดูจากฟ้าครึ้ม)",
	"Raindrops on screen":                     "หยดฝนบนจอ",
	"Raindrops mode":                          "หยดฝนขึ้นเมื่อไหร่",
	"Distance fog":                            "หมอกระยะไกล",
	"Mist (whole screen haze)": "หมอกทั้งจอ",
	"Mist color":               "สีหมอกทั้งจอ",
	"Soft dreamy blur":         "ภาพนุ่มฟุ้ง (เบลอนวล)",
	"Fog color":                               "สีหมอก",
	// 14 HUD
	"Protect game HUD (mask from Zan Booster)": "ไม่แต่ง HUD ของเกม (ใช้ขอบเขตจาก Zan Booster)",
	"Day/Night role":                           "ใช้ช่วงไหน",
}

var zanThaiItems = map[string]string{
	`Auto (when it rains)\0Always on\0`: `อัตโนมัติ (ตอนฝนตก)\0เปิดตลอด\0`,
	`Always\0Day only\0Night only\0`:    `ตลอดเวลา\0เฉพาะกลางวัน\0เฉพาะกลางคืน\0`,
}

var zanThaiRep *strings.Replacer

// zanThaiFx: แปลข้อความที่โชว์ในเมนู ReShade ของไฟล์เอฟเฟกต์ Zan
func zanThaiFx(s string) string {
	if zanThaiRep == nil {
		var p []string
		for en, th := range zanThaiLabel {
			p = append(p, `ui_label = "`+en+`"`, `ui_label = "`+th+`"`)
		}
		for en, th := range zanThaiCat {
			p = append(p, `ui_category = "`+en+`"`, `ui_category = "`+th+`"`)
		}
		for en, th := range zanThaiItems {
			p = append(p, `ui_items = "`+en+`"`, `ui_items = "`+th+`"`)
		}
		zanThaiRep = strings.NewReplacer(p...)
	}
	return zanThaiRep.Replace(s)
}

// zanThaiFont: ให้ ReShade ใช้ฟอนต์ที่มีอักษรไทย (เรียกตอนเกมปิดเท่านั้น ReShade เขียน ini ทับตอนปิดเกม)
func zanThaiFont(plugins string) {
	ini := filepath.Join(plugins, "ReShade.ini")
	mark := filepath.Join(plugins, "ReShade.zanfont")
	if !fileExists(ini) {
		return
	}
	font := u8IniGet(ini, "STYLE", "Font")
	if font != "" {
		return // ลูกค้าตั้งฟอนต์เองไว้ (หรือตั้งไทยไปแล้ว) ไม่ยุ่ง
	}
	if fileExists(mark) {
		// 4.20.61 เคยตั้งแล้วแต่ ini ถูกรีเซ็ต (ติดตั้ง ReShade ใหม่) ฟอนต์กลับเป็นค่าเริ่ม = ตัวไทยเป็น ? → ตั้งใหม่ ไม่เขียน mark ทับ (ค่าเดิมยังอยู่)
		if t := zanTahoma(); t != "" {
			u8IniSet(ini, "STYLE", "Font", t)
			if s := u8IniGet(ini, "STYLE", "FontSize"); s == "" || strings.HasPrefix(s, "13") {
				u8IniSet(ini, "STYLE", "FontSize", "15.000000")
			}
		}
		return
	}
	win := os.Getenv("WINDIR")
	if win == "" {
		win = `C:\Windows`
	}
	tahoma := filepath.Join(win, "Fonts", "tahoma.ttf")
	if !fileExists(tahoma) {
		return
	}
	size := u8IniGet(ini, "STYLE", "FontSize")
	if err := os.WriteFile(mark, []byte(font+"|"+size), 0o644); err != nil {
		return
	}
	u8IniSet(ini, "STYLE", "Font", tahoma)
	if size == "" || strings.HasPrefix(size, "13") {
		u8IniSet(ini, "STYLE", "FontSize", "15.000000") // ตัวไทยขนาด 13 เล็กอ่านยาก
	}
}

func zanTahoma() string {
	win := os.Getenv("WINDIR")
	if win == "" {
		win = `C:\Windows`
	}
	if t := filepath.Join(win, "Fonts", "tahoma.ttf"); fileExists(t) {
		return t
	}
	return ""
}

// zanThaiFontUndo: ถอน ReShade → คืนฟอนต์เดิม
func zanThaiFontUndo(plugins string) {
	ini := filepath.Join(plugins, "ReShade.ini")
	mark := filepath.Join(plugins, "ReShade.zanfont")
	b, err := os.ReadFile(mark)
	if err != nil {
		return
	}
	if fileExists(ini) {
		font, size, _ := strings.Cut(string(b), "|")
		if strings.EqualFold(filepath.Base(u8IniGet(ini, "STYLE", "Font")), "tahoma.ttf") {
			u8IniSet(ini, "STYLE", "Font", font)
			if size != "" && strings.HasPrefix(u8IniGet(ini, "STYLE", "FontSize"), "15") {
				u8IniSet(ini, "STYLE", "FontSize", size)
			}
		}
	}
	os.Remove(mark)
}
