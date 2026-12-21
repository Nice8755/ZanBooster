//go:build windows

package main

import (
	"bytes"
	"image"
	"image/jpeg"
	"io"
	"math/rand"
	"net/http"
	"os"
	"path/filepath"
	"testing"
)

func TestZanLinkParseAllowed(t *testing.T) {
	id, p, ok := zanLinkParse([]byte("12\r\nC:\\รูป\\a.jpg\r\n"))
	if !ok || id != "12" || p != `C:\รูป\a.jpg` {
		t.Fatal(id, p, ok)
	}
	if _, _, ok := zanLinkParse([]byte("12")); ok {
		t.Fatal("one line accepted")
	}
	for p, want := range map[string]bool{`C:\รูป\a.jpg`: true, `c:\รูป\A.PNG`: true, `C:\รูป\..\x\a.jpg`: false, `C:\รูป\sub\a.jpg`: false, `C:\รูป\a.txt`: false, `D:\a.jpg`: false} {
		if zanLinkAllowed(p, "", `.\`, `C:\รูป\`) != want {
			t.Errorf("%s want %v", p, want)
		}
	}
}

// ส่งขึ้นเซิร์ฟเวอร์จริง (รันเองเท่านั้น: ZAN_NETTEST=1)
func TestZanLinkLive(t *testing.T) {
	if os.Getenv("ZAN_NETTEST") == "" {
		t.Skip()
	}
	m := image.NewRGBA(image.Rect(0, 0, 640, 360))
	for i := range m.Pix {
		m.Pix[i] = uint8(i / 4000)
	}
	var b bytes.Buffer
	_ = jpeg.Encode(&b, m, nil)
	p := filepath.Join(t.TempDir(), "a.jpg")
	_ = os.WriteFile(p, b.Bytes(), 0o644)
	u, err := zanLinkSend(p)
	if err != nil {
		t.Fatal(err)
	}
	r, err := http.Get(u)
	if err != nil {
		t.Fatal(err)
	}
	defer r.Body.Close()
	g, _ := io.ReadAll(r.Body)
	if c, err := jpeg.DecodeConfig(bytes.NewReader(g)); r.StatusCode != 200 || err != nil || c.Width != 640 {
		t.Fatal(r.StatusCode, err)
	}
}

// ภาพที่บีบยากที่สุด (จุดสุ่ม) ก็ต้องไม่เกินขนาดที่เซิร์ฟเวอร์รับ
func TestZanLinkJPEGSize(t *testing.T) {
	m := image.NewRGBA(image.Rect(0, 0, 2560, 1440))
	rand.New(rand.NewSource(1)).Read(m.Pix)
	b, err := zanLinkJPEG(m)
	if err != nil || len(b) > zanLinkMax {
		t.Fatal(len(b), err)
	}
	c, err := jpeg.DecodeConfig(bytes.NewReader(b))
	if err != nil || c.Width*1440 != c.Height*2560 {
		t.Fatal(c, err)
	}
}
