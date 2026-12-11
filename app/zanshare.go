package main

// zanshare.go (4.20.99): รายการถนนออนไลน์ของตัวเสริม Zan
// - ดึงรายการรวม (zan-stats /roads) มาเขียน plugins\Zan_Shared.txt ตอนเกมปิด → ตัวเสริมโหลดตอนเปิดเกม (ไม่ต้องออกเวอร์ชันใหม่)
// - ส่งรายการที่เครื่องนี้จด (Zan_Tex.ini) ขึ้นไปช่วยกันจด: ส่งแค่รหัสรูป + ชนิด + จดเอง/อัตโนมัติ และรหัสเครื่องแบบย้อนกลับไม่ได้ (sha256)
//   เซิร์ฟเวอร์รับเข้ารายการเมื่อจดตรงกันอย่างน้อย 2 เครื่อง (เครื่องทีมงานนับ 2)

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"io"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"time"
)

const zanShareURL = "https://zan-stats.zanhub.workers.dev"

var (
	zanShareMu   sync.Mutex
	zanShareLast time.Time
)

// zanShareSync: เรียกตอนเกมปิด (zanAddonRefresh) · ทำงานเบื้องหลัง ไม่เกินทุก 10 นาที
func zanShareSync(plugins string) {
	zanShareMu.Lock()
	if time.Since(zanShareLast) < 10*time.Minute {
		zanShareMu.Unlock()
		return
	}
	zanShareLast = time.Now()
	zanShareMu.Unlock()
	go func() {
		defer func() { recover() }()
		zanShareSend(plugins)
		zanShareFetch(plugins)
	}()
}

func zanShareFetch(plugins string) {
	c := &http.Client{Timeout: 20 * time.Second}
	r, err := c.Get(zanShareURL + "/roads")
	if err != nil {
		return
	}
	defer r.Body.Close()
	b, err := io.ReadAll(io.LimitReader(r.Body, 4<<20))
	if err != nil || r.StatusCode != 200 || !bytes.HasPrefix(b, []byte("[Zan shared]")) {
		return
	}
	out := filepath.Join(plugins, "Zan_Shared.txt")
	if old, err := os.ReadFile(out); err == nil && bytes.Equal(old, b) {
		return
	}
	if fivemRunningAny() {
		return // ตัวเสริมอ่านตอนเปิดเกม เขียนตอนเกมปิดเท่านั้น
	}
	tmp := out + ".tmp"
	if os.WriteFile(tmp, b, 0o644) == nil {
		_ = os.Rename(tmp, out)
	}
}

// zanShareLines: รายการที่จดในเครื่อง → "HEX Kind m|a" (ไม่ส่ง "ไม่ใช่" ที่จดอัตโนมัติ)
func zanShareLines(ini []byte) string {
	var sb strings.Builder
	for _, l := range strings.Split(string(ini), "\n") {
		l = strings.TrimSpace(l)
		h, rest, ok := strings.Cut(l, "=")
		if !ok || len(h) != 16 {
			continue
		}
		f := strings.Fields(rest)
		if len(f) == 0 || strings.Contains(rest, "auto-no") {
			continue
		}
		src := "m"
		if len(f) > 1 && f[1] == "auto" {
			src = "a"
		}
		sb.WriteString(strings.ToUpper(h) + " " + f[0] + " " + src + "\n")
	}
	return sb.String()
}

func zanShareSend(plugins string) {
	ini, err := os.ReadFile(filepath.Join(plugins, "Zan_Tex.ini"))
	if err != nil || len(ini) == 0 {
		return
	}
	m := zanShareLines(ini)
	if m == "" {
		return
	}
	sum := sha256.Sum256([]byte(m))
	stamp := filepath.Join(plugins, "Zan_Tex.sent")
	if b, err := os.ReadFile(stamp); err == nil && string(b) == hex.EncodeToString(sum[:]) {
		return // ส่งรายการนี้ไปแล้ว
	}
	id := sha256.Sum256([]byte(machineCode(machineGuid())))
	body, _ := json.Marshal(map[string]string{"u": hex.EncodeToString(id[:8]), "v": appVersion, "m": m})
	c := &http.Client{Timeout: 30 * time.Second}
	r, err := c.Post(zanShareURL+"/marks", "application/json", bytes.NewReader(body))
	if err != nil {
		return
	}
	defer r.Body.Close()
	var res struct {
		OK bool `json:"ok"`
	}
	if r.StatusCode == 200 && json.NewDecoder(io.LimitReader(r.Body, 4096)).Decode(&res) == nil && res.OK {
		_ = os.WriteFile(stamp, []byte(hex.EncodeToString(sum[:])), 0o644)
	}
}
