//go:build windows

package main

// zanlink.go (4.21.31): ถ่ายรูปแล้ววางเป็นลิงก์ · ลูกค้าเปิดเองในเมนูตัวเสริม ([ZAN] ShotLink ค่าเริ่ม = ปิด)
//   ตัวเสริมถ่ายเสร็จ → เขียน plugins\Zan_Shot.req (บรรทัด 1 = เลขรอบ, 2 = ที่อยู่รูป) → ตรงนี้ส่งรูปขึ้น zan-stats
//   → เขียน plugins\Zan_Shot.res (เลขรอบ + ลิงก์ หรือ "error") → ตัวเสริมใส่ลิงก์ในคลิปบอร์ดคู่กับรูป
//   ทำในโปรแกรม ไม่ทำในตัวเสริม: ตัวเสริมอยู่ในเกม ห้ามต่อเน็ตเอง

import (
	"bytes"
	"encoding/json"
	"errors"
	"image"
	"image/jpeg"
	_ "image/png"
	"io"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"time"
)

const zanLinkMax = 1400000 // เซิร์ฟเวอร์รับไม่เกิน 1.5 MB

// zanLinkParse: อ่านคำขอจากตัวเสริม
func zanLinkParse(b []byte) (id, path string, ok bool) {
	l := strings.Split(strings.ReplaceAll(strings.TrimPrefix(string(b), "\ufeff"), "\r", ""), "\n")
	if len(l) < 2 {
		return
	}
	id, path = strings.TrimSpace(l[0]), strings.TrimSpace(l[1])
	return id, path, id != "" && path != ""
}

// zanLinkAllowed: ส่งได้เฉพาะรูปในโฟลเดอร์ถ่ายรูปเท่านั้น
func zanLinkAllowed(path string, dirs ...string) bool {
	switch strings.ToLower(filepath.Ext(path)) {
	case ".jpg", ".jpeg", ".png":
	default:
		return false
	}
	p := filepath.Clean(path)
	for _, d := range dirs {
		if d == "" || !filepath.IsAbs(d) {
			continue
		}
		if strings.EqualFold(filepath.Dir(p), filepath.Clean(d)) {
			return true
		}
	}
	return false
}

// zanLinkJPEG: เข้ารหัสใหม่ให้ไม่เกินขนาด (ข้อมูลแฝงในไฟล์เดิมไม่ติดไปด้วย)
func zanLinkJPEG(m image.Image) ([]byte, error) {
	for {
		for _, q := range []int{90, 82, 72, 60} {
			var b bytes.Buffer
			if err := jpeg.Encode(&b, m, &jpeg.Options{Quality: q}); err != nil {
				return nil, err
			}
			if b.Len() <= zanLinkMax {
				return b.Bytes(), nil
			}
		}
		r := m.Bounds()
		if r.Dx() < 640 || r.Dy() < 360 {
			return nil, errors.New("too big")
		}
		m = zanLinkHalf(m)
	}
}

func zanLinkHalf(m image.Image) image.Image {
	r := m.Bounds()
	w, h := r.Dx()/2, r.Dy()/2
	o := image.NewRGBA(image.Rect(0, 0, w, h))
	for y := 0; y < h; y++ {
		for x := 0; x < w; x++ {
			var s [3]uint32
			for k := 0; k < 4; k++ {
				cr, cg, cb, _ := m.At(r.Min.X+x*2+k&1, r.Min.Y+y*2+k>>1).RGBA()
				s[0] += cr
				s[1] += cg
				s[2] += cb
			}
			i := o.PixOffset(x, y)
			o.Pix[i], o.Pix[i+1], o.Pix[i+2], o.Pix[i+3] = uint8(s[0]>>10), uint8(s[1]>>10), uint8(s[2]>>10), 255
		}
	}
	return o
}

func zanLinkSend(path string) (string, error) {
	raw, err := os.ReadFile(path)
	if err != nil {
		return "", err
	}
	cfg, _, err := image.DecodeConfig(bytes.NewReader(raw))
	if err != nil {
		return "", err
	}
	if cfg.Width > 16384 || cfg.Height > 16384 {
		return "", errors.New("size")
	}
	m, _, err := image.Decode(bytes.NewReader(raw))
	if err != nil {
		return "", err
	}
	b, err := zanLinkJPEG(m)
	if err != nil {
		return "", err
	}
	c := &http.Client{Timeout: 15 * time.Second}
	r, err := c.Post(zanShareURL+"/img", "image/jpeg", bytes.NewReader(b))
	if err != nil {
		return "", err
	}
	defer r.Body.Close()
	var res struct {
		OK   bool   `json:"ok"`
		URL  string `json:"url"`
		Code string `json:"code"`
	}
	if err := json.NewDecoder(io.LimitReader(r.Body, 4096)).Decode(&res); err != nil {
		return "", err
	}
	if !res.OK || !strings.HasPrefix(res.URL, zanShareURL+"/i/") {
		return "", errors.New("server " + res.Code)
	}
	return res.URL, nil
}

// zanLinkTick: มีคำขอ = ทำให้ แล้วตอบกลับ
func zanLinkTick(plugins string) {
	req := filepath.Join(plugins, "Zan_Shot.req")
	b, err := os.ReadFile(req)
	if err != nil {
		return
	}
	st, serr := os.Stat(req)
	id, path, ok := zanLinkParse(b)
	_ = os.Remove(req)
	if !ok || serr != nil || time.Since(st.ModTime()) > time.Minute || !licGet().Premium {
		return
	}
	out := "error"
	save := u8IniGet(filepath.Join(plugins, "ReShade.ini"), "SCREENSHOT", "SavePath")
	if !filepath.IsAbs(save) { // ว่าง หรือ .\ = ข้าง ReShade
		save = filepath.Join(plugins, save)
	}
	if zanLinkAllowed(path, save, zanShotDir()) {
		if u, err := zanLinkSend(path); err == nil {
			out = u
		}
	}
	tmp := filepath.Join(plugins, "Zan_Shot.tmp")
	if os.WriteFile(tmp, []byte(id+"\n"+out+"\n"), 0o644) == nil {
		_ = os.Rename(tmp, filepath.Join(plugins, "Zan_Shot.res"))
	}
}

// zanLinkLoop: เริ่มจาก zanWatch · ดูแค่ไฟล์เดียว
func zanLinkLoop() {
	for {
		time.Sleep(300 * time.Millisecond)
		zanDirMu.Lock()
		d := zanDir
		zanDirMu.Unlock()
		if d != "" {
			_, plugins, _ := reshadePaths(d)
			zanLinkTick(plugins)
		}
	}
}
