//go:build windows

package main

// karaoke.go (4.21.28): หน้าต่างเพลงคาราโอเกะของ Zan (ZanBooster.exe --karaoke "ชื่อเพลง")
// YouTube ใน WebView2 แยกจากหน้าโปรแกรม เสียงออกหูฟังตามปกติ ตัวทำเสียง (micengine.go) ดักสำเนาเสียงของหน้าต่างนี้เข้าไมค์เอง
// ไม่ใช้เบราว์เซอร์ของลูกค้า: Windows บางตัวไม่มี Edge และจะดักเสียงทุกแท็บไปหมด

import (
	"net/url"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"time"
	"unsafe"

	webview2 "github.com/jchv/go-webview2"
	"golang.org/x/sys/windows"
)

const karaTitle = "Zan Karaoke"

var pFindWindowW = windows.NewLazySystemDLL("user32.dll").NewProc("FindWindowW")

// childPids โปรเซสลูกหลานของ root ที่ชื่อตรง
func childPids(root uint32, exe string) []uint32 {
	var out []uint32
	snap, err := windows.CreateToolhelp32Snapshot(windows.TH32CS_SNAPPROCESS, 0)
	if err != nil {
		return out
	}
	defer windows.CloseHandle(snap)
	par := map[uint32]uint32{}
	name := map[uint32]string{}
	var e windows.ProcessEntry32
	e.Size = uint32(unsafe.Sizeof(e))
	for err = windows.Process32First(snap, &e); err == nil; err = windows.Process32Next(snap, &e) {
		par[e.ProcessID] = e.ParentProcessID
		name[e.ProcessID] = windows.UTF16ToString(e.ExeFile[:])
	}
	for pid, n := range name {
		if !strings.EqualFold(n, exe) {
			continue
		}
		for p, i := par[pid], 0; p != 0 && i < 8; p, i = par[p], i+1 {
			if p == root {
				out = append(out, pid)
				break
			}
		}
	}
	return out
}

func karaURL(q string) string {
	q = strings.TrimSpace(q)
	if u, err := url.Parse(q); err == nil && u.Scheme == "https" { // วางลิงก์เพลงมาเลย
		if h := strings.ToLower(u.Host); h == "youtu.be" || h == "youtube.com" || strings.HasSuffix(h, ".youtube.com") {
			return u.String()
		}
	}
	if q == "" {
		q = "คาราโอเกะ เพลงฮิต"
	} else if l := strings.ToLower(q); !strings.Contains(l, "karaoke") && !strings.Contains(l, "คาราโอเกะ") && !strings.Contains(l, "backing") && !strings.Contains(l, "instrumental") {
		q += " คาราโอเกะ" // เอาเพลงที่ไม่มีเสียงนักร้อง
	}
	return "https://www.youtube.com/results?search_query=" + strings.ReplaceAll(url.QueryEscape(q), "+", "%20")
}

func runKaraoke(q string) {
	if !hasWebView2() {
		installWebView2()
	}
	os.Setenv("WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS", "--autoplay-policy=no-user-gesture-required --disable-extensions --disable-sync")
	w := webview2.NewWithOptions(webview2.WebViewOptions{
		AutoFocus:     true,
		DataPath:      filepath.Join(os.Getenv("LOCALAPPDATA"), "ZanBooster", "Karaoke"),
		WindowOptions: webview2.WindowOptions{Title: karaTitle, Width: 1100, Height: 720, IconId: 2, Center: true},
	})
	if w == nil {
		return
	}
	defer w.Destroy()
	w.Navigate(karaURL(q))
	w.Run()
}

// micKaraoke เปิดหน้าต่างเพลง (มีอยู่แล้ว = ปิดตัวเดิมเปิดเพลงใหม่)
func (a *app) micKaraoke(q string) micResult {
	c := a.micLoad()
	r := a.micBase(c)
	if !c.Setup {
		r.Msg = "กดตั้งค่าให้อัตโนมัติก่อน"
		return r
	}
	t, _ := windows.UTF16PtrFromString(karaTitle)
	if old := karaPid(); old != 0 {
		kids := childPids(old, "msedgewebview2.exe")
		if h, _, _ := pFindWindowW.Call(0, uintptr(unsafe.Pointer(t))); h != 0 {
			pPostMessage.Call(h, 0x0010, 0, 0) // WM_CLOSE
		}
		for i := 0; i < 40 && (karaPid() != 0 || anyAlive(kids)); i++ { // รอปิดสนิท ไม่งั้นหน้าต่างใหม่แย่งโฟลเดอร์กันแล้วล้ม
			time.Sleep(200 * time.Millisecond)
		}
	}
	exe, err := os.Executable()
	if err != nil {
		r.Msg = err.Error()
		return r
	}
	for try := 0; try < 3; try++ {
		cmd := exec.Command(exe, "--karaoke", q)
		if err := cmd.Start(); err != nil {
			r.Msg = "เปิดหน้าต่างเพลงไม่ได้: " + err.Error()
			return r
		}
		gone := make(chan struct{})
		go func() { _ = cmd.Wait(); close(gone) }()
		for i := 0; i < 80; i++ {
			if karaPid() != 0 {
				r.Ok = true
				return r
			}
			select {
			case <-gone: // ตัวเก่ายังปิดไม่เสร็จ: ลองใหม่
				i = 80
			case <-time.After(250 * time.Millisecond):
			}
		}
		time.Sleep(1500 * time.Millisecond)
	}
	r.Msg = "หน้าต่างเพลงไม่ขึ้น ลองกดใหม่อีกครั้ง"
	return r
}

func anyAlive(pids []uint32) bool {
	for _, p := range pids {
		if h, err := windows.OpenProcess(windows.SYNCHRONIZE, false, p); err == nil {
			s, _ := windows.WaitForSingleObject(h, 0)
			windows.CloseHandle(h)
			if s != windows.WAIT_OBJECT_0 {
				return true
			}
		}
	}
	return false
}
