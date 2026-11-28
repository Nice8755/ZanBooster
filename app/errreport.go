package main

// errreport.go (4.20.13): หน้าโปรแกรมเจอ error เอง → ส่งข้อความสั้น ๆ เข้าห้องรายงานปัญหา (webhook เดียวกับปุ่มแจ้งปัญหา)
// ส่งแค่ข้อความ error เวอร์ชัน และหน้าที่เปิดอยู่ ไม่มีรหัสเครื่อง ชื่อผู้ใช้ หรือไฟล์ใด ๆ · ลูกค้าปิดได้ในหน้าเกี่ยวกับ
// กันห้องรายงานล้น: รอบละไม่เกิน 5 ครั้ง วันละไม่เกิน 3 ครั้งต่อเครื่อง (ฝั่งหน้าจอส่งข้อความเดิมซ้ำแค่ครั้งเดียวต่อเวอร์ชัน)

import (
	"bytes"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"os"
	"path/filepath"
	"regexp"
	"strings"
	"sync"
	"time"
)

var (
	errMu      sync.Mutex
	errN       int
	userPathRx = regexp.MustCompile(`(?i)([a-z]:[\\/]+users[\\/]+)[^\\/\s"']+`)
)

func (a *app) errReport(msg, page string) bool {
	msg = strings.TrimSpace(msg)
	if reportWebhook == "" || msg == "" {
		return false
	}
	errMu.Lock()
	defer errMu.Unlock()
	if errN >= 5 {
		return false
	}
	day, n := time.Now().Format("2006-01-02"), 0
	stamp := filepath.Join(a.dataDir, "err_day.txt")
	if b, err := os.ReadFile(stamp); err == nil {
		var d string
		if fmt.Sscan(string(b), &d, &n); d != day {
			n = 0
		}
	}
	if n >= 3 {
		return false
	}
	errN++
	os.WriteFile(stamp, []byte(fmt.Sprintf("%s %d", day, n+1)), 0o644)
	msg = userPathRx.ReplaceAllString(msg, "${1}…")
	if page = trimRunes(page, 60); page == "" {
		page = "-"
	}
	payload := map[string]any{
		"username": "Zan Booster",
		"embeds": []any{map[string]any{
			"title":       "โปรแกรมเจอ error เอง",
			"description": "```\n" + trimRunes(msg, 1500) + "\n```",
			"color":       0xffb547,
			"fields": []any{
				map[string]any{"name": "เวอร์ชัน", "value": appVersion, "inline": true},
				map[string]any{"name": "หน้า", "value": page, "inline": true},
			},
			"footer": map[string]any{"text": "ส่งอัตโนมัติ · ไม่มีข้อมูลส่วนตัว"},
		}},
	}
	b, _ := json.Marshal(payload)
	go func() {
		req, err := http.NewRequest("POST", reportWebhook, bytes.NewReader(b))
		if err != nil {
			return
		}
		req.Header.Set("Content-Type", "application/json")
		req.Header.Set("User-Agent", "ZanBooster/"+appVersion)
		if r, err := (&http.Client{Timeout: 20 * time.Second}).Do(req); err == nil {
			io.Copy(io.Discard, r.Body)
			r.Body.Close()
		}
	}()
	return true
}
