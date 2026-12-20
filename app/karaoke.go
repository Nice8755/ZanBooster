//go:build windows

package main

// karaoke.go (4.21.28): หน้าต่างเพลงคาราโอเกะของ Zan (ZanBooster.exe --karaoke "ชื่อเพลง")
// YouTube ใน WebView2 แยกจากหน้าโปรแกรม เสียงออก Voicemeeter AUX Input = เพลงเข้าหูฟัง + ไมค์ในเกม
// ไม่ใช้เบราว์เซอร์ของลูกค้า: Windows บางตัวไม่มี Edge และตั้งเสียงแยกแอปให้เบราว์เซอร์ = เสียงทุกแท็บเข้าไมค์หมด

import (
	"net/url"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"sync/atomic"
	"time"
	"unsafe"

	webview2 "github.com/jchv/go-webview2"
	"golang.org/x/sys/windows"
	"golang.org/x/sys/windows/registry"
)

const (
	karaTitle = "Zan Karaoke"
	karaEvent = `Local\ZanBoosterKaraokeReady` // ตั้งเมื่อเสียงของหน้าต่างออก AUX แล้ว
)

var pFindWindowW = windows.NewLazySystemDLL("user32.dll").NewProc("FindWindowW")

func auxInputID() string {
	for _, d := range audioList(0) {
		if strings.HasPrefix(strings.ToLower(d.name), "voicemeeter aux input") {
			return d.id
		}
	}
	return ""
}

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
	if q == "" {
		q = "คาราโอเกะ เพลงฮิต"
	} else if l := strings.ToLower(q); !strings.Contains(l, "karaoke") && !strings.Contains(l, "คาราโอเกะ") && !strings.Contains(l, "backing") && !strings.Contains(l, "instrumental") {
		q += " คาราโอเกะ" // เอาเพลงที่ไม่มีเสียงนักร้อง
	}
	return "https://www.youtube.com/results?search_query=" + strings.ReplaceAll(url.QueryEscape(q), "+", "%20")
}

// เปิดช่องเสียง (เงียบ) ตั้งแต่หน้าโหลด จะได้ตั้งทางออกเสียงเสร็จก่อนเพลงเริ่ม
const karaInit = `if(window.top===window){try{const c=new AudioContext(),o=c.createOscillator(),g=c.createGain();g.gain.value=0;o.connect(g);g.connect(c.destination);o.start();setTimeout(()=>c.close(),20000)}catch(e){}}`

// karaOnClose เรียก f ตอนหน้าต่างกำลังจะปิด (ช่องเสียงยังอยู่)
func karaOnClose(hwnd uintptr, f func()) {
	u := windows.NewLazySystemDLL("user32.dll")
	var old uintptr
	ran := false
	cb := windows.NewCallback(func(h, msg, w, l uintptr) uintptr {
		if msg == 0x0010 && !ran {
			ran = true
			f()
		}
		r, _, _ := u.NewProc("CallWindowProcW").Call(old, h, msg, w, l)
		return r
	})
	old, _, _ = u.NewProc("SetWindowLongPtrW").Call(hwnd, ^uintptr(3), cb) // GWLP_WNDPROC = -4
}

// karaLeft หน้าต่างเพลงดับกลางคัน (ไม่ได้คืนค่า): Windows ยังจำว่า WebView2 ออก AUX อยู่
func karaLeft() bool {
	root := `Software\Microsoft\Multimedia\Audio\DefaultEndpoint`
	k, err := registry.OpenKey(registry.CURRENT_USER, root, registry.ENUMERATE_SUB_KEYS)
	if err != nil {
		return false
	}
	defer k.Close()
	names, _ := k.ReadSubKeyNames(-1)
	for _, n := range names {
		if s, err := registry.OpenKey(registry.CURRENT_USER, root+`\`+n, registry.QUERY_VALUE); err == nil {
			p, _, _ := s.GetStringValue("")
			d, _, _ := s.GetStringValue("000_000")
			s.Close()
			if strings.HasSuffix(strings.ToLower(p), `\msedgewebview2.exe`) && d != "" {
				return true
			}
		}
	}
	return false
}

// karaGuard หน้าโปรแกรมคอยเก็บค่าที่ค้าง
func karaGuard() {
	t, _ := windows.UTF16PtrFromString(karaTitle)
	for {
		time.Sleep(10 * time.Second)
		if h, _, _ := pFindWindowW.Call(0, uintptr(unsafe.Pointer(t))); h != 0 || !karaLeft() {
			continue
		}
		for _, p := range childPids(windows.GetCurrentProcessId(), "msedgewebview2.exe") {
			_, _ = appRoute([]uint32{p}, "")
		}
	}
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
	w.Init(karaInit)
	w.Navigate(karaURL(q))
	self := windows.GetCurrentProcessId()
	var stop atomic.Bool
	fin := make(chan struct{})
	go func() {
		defer close(fin)
		en, _ := windows.UTF16PtrFromString(karaEvent)
		ev, _ := windows.CreateEvent(nil, 1, 0, en)
		seen := map[uint32]bool{}
		for i := 0; !stop.Load(); i++ {
			if i < 100 || i%10 == 0 { // ทุก 0.3 วิ ช่วงแรก แล้วทุก 3 วิ (โปรเซสเสียงของหน้าเว็บเปิดใหม่ได้)
				id := ""
				for _, p := range childPids(self, "msedgewebview2.exe") {
					if seen[p] {
						continue
					}
					if id == "" {
						if id = auxInputID(); id == "" {
							break
						}
					}
					// Windows รับเฉพาะโปรเซสที่เปิดช่องเสียงแล้ว (ที่เหลือคืน E_INVALIDARG) ลองใหม่ไปเรื่อย ๆ จนเจอ
					if n, err := appRoute([]uint32{p}, id); err == nil && n > 0 {
						seen[p] = true
						windows.SetEvent(ev)
					}
				}
			}
			time.Sleep(300 * time.Millisecond)
		}
		windows.CloseHandle(ev)
	}()
	karaOnClose(uintptr(w.Window()), func() { // คืนค่าก่อนปิด: ไม่งั้นเสียงหน้าโปรแกรม Zan (WebView2 ไฟล์เดียวกัน) ตามไปออกไมค์ด้วย
		stop.Store(true)
		for _, p := range childPids(self, "msedgewebview2.exe") {
			_, _ = appRoute([]uint32{p}, "")
		}
	})
	w.Run()
	stop.Store(true)
	select {
	case <-fin:
	case <-time.After(3 * time.Second):
	}
}

// micKaraoke เปิดหน้าต่างเพลง (มีอยู่แล้ว = ปิดตัวเดิมเปิดเพลงใหม่) แล้วรอจนเสียงออกไมค์จริง
func (a *app) micKaraoke(q string) micResult {
	c := a.micLoad()
	r := a.micBase(c)
	if !c.Setup {
		r.Msg = "กดตั้งค่าให้อัตโนมัติก่อน"
		return r
	}
	if auxInputID() == "" {
		r.Need, r.Msg = "mixer", "ไม่เจอช่อง Voicemeeter AUX Input ลองกดตั้งค่าใหม่อีกครั้ง"
		return r
	}
	t, _ := windows.UTF16PtrFromString(karaTitle)
	for i := 0; i < 20; i++ {
		h, _, _ := pFindWindowW.Call(0, uintptr(unsafe.Pointer(t)))
		if h == 0 {
			break
		}
		if i%10 == 0 {
			pPostMessage.Call(h, 0x0010, 0, 0) // WM_CLOSE
		}
		time.Sleep(200 * time.Millisecond)
	}
	time.Sleep(400 * time.Millisecond)
	en, _ := windows.UTF16PtrFromString(karaEvent)
	ev, err := windows.CreateEvent(nil, 1, 0, en)
	if ev != 0 {
		_ = err
		windows.ResetEvent(ev)
		defer windows.CloseHandle(ev)
	}
	exe, err := os.Executable()
	if err != nil {
		r.Msg = err.Error()
		return r
	}
	cmd := exec.Command(exe, "--karaoke", q)
	if err := cmd.Start(); err != nil {
		r.Msg = "เปิดหน้าต่างเพลงไม่ได้: " + err.Error()
		return r
	}
	cmd.Process.Release()
	if s, _ := windows.WaitForSingleObject(ev, 25000); s == windows.WAIT_OBJECT_0 {
		r.Ok = true
		return r
	}
	r.Need, r.Msg = "mixer", "เปิดเพลงแล้ว แต่ Windows ไม่ให้ตั้งเสียงออกไมค์เอง ตั้งครั้งเดียวในหน้าที่เปิดให้: เลือก Microsoft Edge WebView2 แล้วเปลี่ยน Output เป็น Voicemeeter AUX Input"
	openURL("ms-settings:apps-volume")
	return r
}
