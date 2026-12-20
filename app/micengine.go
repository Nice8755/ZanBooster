//go:build windows

package main

// micengine.go (4.21.28): ตัวทำเสียงร้องของ Zan (ZanBooster.exe --mic) ทำงานเบื้องหลัง ปิดหน้าโปรแกรมแล้วยังร้องต่อได้
// ไมค์ -> vocal.go -> CABLE Input (VB-CABLE) -> เกมเห็นเป็นไมค์ชื่อ CABLE Output
// เพลง = สำเนาเสียงของหน้าต่างคาราโอเกะ/Spotify (micwasapi.go wsTap) ผสมเข้าไปพร้อมกัน หน่วงให้ตรงกับเสียงร้อง
// ตัวนี้เปิดอยู่ = ไมค์หลักของ Windows เป็น CABLE Output · ปิดหรือปิดเครื่อง = คืนไมค์จริงให้ก่อน จะได้ไม่เงียบในเกม
// หน้าโปรแกรมสั่งผ่าน mic.json (Rev เพิ่มทุกครั้งที่เปลี่ยน) และอ่านสถานะสดผ่านหน่วยความจำร่วม (ไม่เขียนดิสก์)

import (
	"encoding/binary"
	"encoding/json"
	"errors"
	"fmt"
	"math"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"runtime/debug"
	"strings"
	"sync/atomic"
	"time"
	"unsafe"

	"golang.org/x/sys/windows"
)

const (
	micMutexName = `Local\ZanBoosterMicEngine`
	micLiveName  = `Local\ZanBoosterMicLive`
	micLiveSize  = 4096
)

type micLive struct {
	Ok     bool    `json:"ok"`
	Err    string  `json:"err,omitempty"`
	Ver    string  `json:"ver"`
	Rev    int     `json:"rev"`
	At     int64   `json:"at"`
	Blocks uint32  `json:"blocks"`
	Sing   bool    `json:"sing"`
	Lvl    float64 `json:"lvl"`  // dB
	In     float64 `json:"in"`   // โน้ตที่ร้อง (MIDI)
	Note   float64 `json:"note"` // โน้ตที่ดึงไป
	Music  bool    `json:"music"`
	Key    int     `json:"key"` // คีย์ที่ใช้อยู่ 0..11, 12 = ทุกโน้ต
	Minor  bool    `json:"minor"`
	Found  bool    `json:"found"` // หาคีย์จากเพลงเจอแล้ว
	Bpm    float64 `json:"bpm"`
	MusErr string  `json:"musErr,omitempty"`
	Cab    float64 `json:"cab"` // ดีเลย์ในสายเสียงเสมือน (ms)
}

// ---- สถานะสด: 4 ไบต์แรก = ความยาว ตามด้วย JSON ----

func micLiveMap() ([]byte, func()) {
	n, _ := windows.UTF16PtrFromString(micLiveName)
	h, err := windows.CreateFileMapping(windows.InvalidHandle, nil, windows.PAGE_READWRITE, 0, micLiveSize, n)
	if h == 0 {
		_ = err
		return nil, func() {}
	}
	p, err := windows.MapViewOfFile(h, windows.FILE_MAP_READ|windows.FILE_MAP_WRITE, 0, 0, micLiveSize)
	if err != nil {
		windows.CloseHandle(h)
		return nil, func() {}
	}
	return unsafe.Slice((*byte)(*(*unsafe.Pointer)(unsafe.Pointer(&p))), micLiveSize), func() { windows.UnmapViewOfFile(p); windows.CloseHandle(h) }
}

func micLiveRead() (l micLive, ok bool) {
	if !mutexExists(micMutexName) {
		return
	}
	m, done := micLiveMap()
	defer done()
	for i := 0; m != nil && i < 5; i++ {
		n := binary.LittleEndian.Uint32(m)
		if n > 0 && n < micLiveSize-4 {
			b := append([]byte(nil), m[4:4+n]...)
			if json.Unmarshal(b, &l) == nil {
				return l, time.Now().UnixMilli()-l.At < 4000
			}
		}
		time.Sleep(3 * time.Millisecond)
	}
	return
}

// ---- เธรดเสียง ----

const musicWait = wsRate * 30 / 1000 // หน่วงเพลงให้ตรงกับเสียงร้อง (หูฟัง + ไมค์ + ตัวทำเสียง)

type micCore struct {
	par    atomic.Pointer[vocalParams] // ค่าใหม่ที่รอให้เธรดเสียงหยิบ
	voc    atomic.Pointer[vocal]
	blocks atomic.Uint32
	err    atomic.Value
	mic    atomic.Value // id ของไมค์
	mon    atomic.Bool
	stop   atomic.Bool
	cable  *ring
	ear    *ring
	mus    [2]*ring // คาราโอเกะ, Spotify
	done   chan struct{}
}

func (m *micCore) run() {
	defer close(m.done)
	defer audioThread()()
	for !m.stop.Load() {
		err := func() (err error) {
			defer func() {
				if x := recover(); x != nil {
					err = fmt.Errorf("%v", x)
				}
			}()
			return m.capture()
		}()
		m.voc.Store(nil)
		if err != nil {
			m.err.Store(err.Error())
		}
		for i := 0; i < 10 && !m.stop.Load(); i++ {
			time.Sleep(100 * time.Millisecond)
		}
	}
}

func (m *micCore) capture() error {
	id, _ := m.mic.Load().(string)
	if id == "" {
		return errors.New("ไม่เจอไมค์ เสียบไมค์แล้วรอสักครู่")
	}
	w, err := wsOpen(id, 1)
	if err != nil {
		if strings.Contains(err.Error(), "80070005") {
			return errors.New("Windows ไม่ให้ใช้ไมค์ เปิดที่ การตั้งค่า > ความเป็นส่วนตัว > ไมโครโฟน")
		}
		return errors.New("เปิดไมค์ไม่ได้ " + err.Error())
	}
	defer w.close()
	v := newVocal(wsRate)
	var cur vocalParams
	var lev musLevel
	const N = 2048
	var b [12][]float32
	for i := range b {
		b[i] = make([]float32, N)
	}
	if err := hrErr("Start", w.c.call(10)); err != nil {
		return err
	}
	bad := 0
	for !m.stop.Load() {
		if np := m.par.Swap(nil); np != nil {
			cur = *np
			v.set(cur)
			m.voc.Store(v)
		}
		if s, _ := windows.WaitForSingleObject(w.ev, 500); s != windows.WAIT_OBJECT_0 {
			if bad++; bad > 4 {
				return errors.New("ไมค์ไม่ส่งเสียง ลองถอดเสียบใหม่")
			}
			continue
		}
		bad = 0
		g := float32(dbAmp(cur.MusDb))
		err := w.read(b[0], b[1], func(l, r []float32, _ uint64) {
			n := len(l)
			oL, oR, mL, mR, dL, dR := b[2][:n], b[3][:n], b[4][:n], b[5][:n], b[6][:n], b[7][:n]
			clear(mL)
			clear(mR)
			for _, q := range m.mus {
				if q.pull(b[8][:n], b[9][:n]) {
					for i := range mL {
						mL[i] += b[8][i]
						mR[i] += b[9][i]
					}
				}
			}
			lev.run(mL, mR)
			v.process(l, r, oL, oR, mL, mR, dL, dR)
			if m.mon.Load() {
				m.ear.push(oL, oR)
			}
			for i := range oL {
				oL[i] = softTop(oL[i] + dL[i]*g)
				oR[i] = softTop(oR[i] + dR[i]*g)
			}
			m.cable.push(oL, oR)
			m.blocks.Add(1)
		})
		if err != nil {
			return errors.New("ไมค์หลุด กำลังต่อใหม่")
		}
	}
	return nil
}

// musLevel ปรับเพลงให้ดังเท่ากันทุกเครื่อง: หูฟังบางรุ่นมีตัวเร่งเสียงใน Windows สำเนาที่ดักได้ดังเกินจริงถึง 20 dB
// ช่วงแรกของเพลงจับไว แล้วค่อย ๆ ไหล ท่อนเบา/ดังของเพลงยังอยู่
type musLevel struct {
	p, g float64
	n, q int
}

func (m *musLevel) run(l, r []float32) {
	e := 0.0
	for i := range l {
		e += float64(l[i])*float64(l[i]) + float64(r[i])*float64(r[i])
	}
	e /= float64(2*len(l)) + 1e-9
	if m.g == 0 {
		m.g = 1
	}
	if e > 1e-7 {
		m.q = 0
		if m.n == 0 {
			m.p = e
		}
		m.n += len(l)
		tau := 8.0
		if m.n < 3*wsRate {
			tau = .5
		}
		m.p += (e - m.p) * (1 - math.Exp(-float64(len(l))/wsRate/tau))
	} else if m.q += len(l); m.q > 3*wsRate {
		m.n = 0
	}
	to := math.Max(dbAmp(-30), math.Min(dbAmp(14), dbAmp(-19)/math.Sqrt(m.p+1e-12)))
	if m.n == 0 {
		to = m.g
	}
	st := (to - m.g) / float64(len(l))
	for i := range l {
		m.g += st
		l[i] *= float32(m.g)
		r[i] *= float32(m.g)
	}
}

// softTop กันเสียงแตกตอนเพลงกับเสียงร้องดังพร้อมกัน
func softTop(x float32) float32 {
	a := math.Abs(float64(x))
	if a <= .8 {
		return x
	}
	return float32(math.Copysign(.8+.2*math.Tanh((a-.8)/.2), float64(x)))
}

func (c *micCfg) params(musDb float64) vocalParams {
	p := vocalParams{Preset: vocalPresets[c.Preset], Key: tuneOffKey, Minor: c.Minor, Speed: c.Speed, MusDb: musDb}
	if c.Autotune {
		p.Key = c.keyNum()
	}
	return p
}

// keyNum ค่าใน mic.json: 0 = หาจากเพลง (ไฟล์เก่าไม่มีค่านี้), 1..12 = C..B, 13 = ทุกโน้ต
func (c *micCfg) keyNum() int { return c.Key - 1 }

// micFind id ของไมค์ที่ตั้งไว้ (ถอดเสียบช่องใหม่ชื่อยังเหมือนเดิม)
func micFind(name string) string {
	for _, d := range audioList(1) {
		if d.name == name {
			return d.id
		}
	}
	return ""
}

// earID หูฟังที่ใช้ฟังเสียงตัวเอง = ลำโพงหลักของ Windows
func earID() string {
	if d := winDefault(0); !virtualDev.MatchString(d.name) {
		return d.id
	}
	return ""
}

// karaPid โปรเซสเจ้าของหน้าต่างเพลง
func karaPid() uint32 {
	t, _ := windows.UTF16PtrFromString(karaTitle)
	h, _, _ := pFindWindowW.Call(0, uintptr(unsafe.Pointer(t)))
	if h == 0 {
		return 0
	}
	var pid uint32
	windows.GetWindowThreadProcessId(windows.HWND(h), &pid)
	return pid
}

// treeRoot ตัวแม่ของกลุ่ม = ตัวที่มีที่เหลือทั้งหมดเป็นลูกหลาน (ดักเสียงตัวนี้ตัวเดียวได้ทั้งกลุ่ม)
func treeRoot(l []uint32, exe string) uint32 {
	for _, p := range l {
		if len(childPids(p, exe)) == len(l)-1 {
			return p
		}
	}
	return 0
}

// karaSound ตัวเล่นเสียงของหน้าต่างเพลง · ดักที่ตัวหน้าต่างเองไม่ได้ Windows ไม่นับ WebView2 เป็นลูกของมัน
func karaSound() uint32 {
	p := karaPid()
	if p == 0 {
		return 0
	}
	return treeRoot(childPids(p, "msedgewebview2.exe"), "msedgewebview2.exe")
}

func spotifyPid() uint32 { return treeRoot(pidsByName("Spotify.exe"), "Spotify.exe") }

// onShutdown เรียก f ตอน Windows กำลังปิดเครื่อง/ออกจากระบบ
func onShutdown(f func()) {
	go func() {
		runtime.LockOSThread()
		u := windows.NewLazySystemDLL("user32.dll")
		c, _ := windows.UTF16PtrFromString("STATIC")
		n, _ := windows.UTF16PtrFromString("ZanBoosterMic")
		h, _, _ := u.NewProc("CreateWindowExW").Call(0, uintptr(unsafe.Pointer(c)), uintptr(unsafe.Pointer(n)), 0, 0, 0, 0, 0, 0, 0, 0, 0)
		if h == 0 {
			return
		}
		def := u.NewProc("DefWindowProcW")
		cb := windows.NewCallback(func(h, msg, w, l uintptr) uintptr {
			if msg == 0x0011 { // QUERYENDSESSION
				return 1
			}
			if msg == 0x0016 && w != 0 { // ENDSESSION
				f()
				return 0
			}
			r, _, _ := def.Call(h, msg, w, l)
			return r
		})
		u.NewProc("SetWindowLongPtrW").Call(h, ^uintptr(3), cb)
		get, disp := u.NewProc("GetMessageW"), u.NewProc("DispatchMessageW")
		var m [8]uintptr
		for {
			if r, _, _ := get.Call(uintptr(unsafe.Pointer(&m[0])), 0, 0, 0); int32(r) <= 0 {
				return
			}
			disp.Call(uintptr(unsafe.Pointer(&m[0])))
		}
	}()
}

func runMicEngine() {
	mn, _ := windows.UTF16PtrFromString(micMutexName)
	mx, err := windows.CreateMutex(nil, false, mn)
	if err != nil {
		return
	}
	defer windows.CloseHandle(mx)
	runtime.LockOSThread()
	pCoInitializeEx.Call(0, 0)
	debug.SetGCPercent(400)
	a := &app{dataDir: filepath.Join(os.Getenv("ProgramData"), "ZanBooster")}
	live, done := micLiveMap()
	defer done()
	var st micLive
	c := a.micLoad()
	var off atomic.Bool
	giveBack := func() { // คืนไมค์จริงให้ Windows
		off.Store(true)
		micDefaultReal(a.micLoad())
	}
	onShutdown(giveBack)
	defer giveBack()

	m := &micCore{cable: newRing(96, false), ear: newRing(96, false), done: make(chan struct{})}
	for i := range m.mus {
		m.mus[i] = newRing(musicWait, true)
	}
	m.mic.Store(micFind(c.Mic))
	out := newOut(m.cable, true, cableIn, cableOut)
	var ear *wsOut
	var taps [2]*wsTap
	go m.run()
	defer func() {
		m.stop.Store(true)
		for _, t := range taps {
			if t != nil {
				t.stop.Store(true)
			}
		}
		select {
		case <-m.done:
		case <-time.After(2 * time.Second):
		}
		out.close()
		ear.close()
	}()

	var mod time.Time
	last, stale := uint32(0), 0
	for tick := 0; ; tick++ {
		if fi, err := os.Stat(a.micCfgPath()); err == nil && !fi.ModTime().Equal(mod) {
			if n, ok := a.micLoadOk(); ok {
				mod = fi.ModTime()
				if !n.Setup || !n.Cable || n.EngVer != appVersion {
					return
				}
				if n.Mic != c.Mic {
					m.mic.Store(micFind(n.Mic))
					m.stop.Store(true) // เปิดไมค์ตัวใหม่
					<-m.done
					m.stop.Store(false)
					m.done = make(chan struct{})
					go m.run()
				}
				c = n
				p := c.params(micPresets[c.Preset] + c.MusVol)
				m.par.Store(&p)
				m.mon.Store(!c.NoMon)
			}
		}
		if m.voc.Load() == nil && m.par.Load() == nil { // ไมค์เปิดใหม่: ส่งค่าให้อีกรอบ
			p := c.params(micPresets[c.Preset] + c.MusVol)
			m.par.Store(&p)
		}
		if m.mon.Load() != (ear != nil) {
			if ear == nil {
				ear = newOut(m.ear, false, earID, nil)
			} else {
				ear.close()
				ear = nil
			}
		}
		if tick%4 == 0 {
			want := [2]uint32{karaSound(), 0}
			if c.Spot {
				want[1] = spotifyPid()
			}
			for i, t := range taps {
				if t != nil && (t.dead.Load() || (want[i] != 0 && t.pid != want[i]) || (i == 1 && !c.Spot)) {
					t.stop.Store(true)
					if s, _ := t.err.Load().(string); s != "" {
						st.MusErr = s
					}
					taps[i], t = nil, nil
				}
				if t == nil && want[i] != 0 {
					taps[i] = newTap(want[i], m.mus[i])
				}
			}
		}
		if tick%50 == 49 { // ไมค์หลุดแล้วเสียบใหม่
			if id := micFind(c.Mic); id != "" {
				m.mic.Store(id)
			}
		}
		b := m.blocks.Load()
		if b == last {
			stale++
		} else {
			stale = 0
		}
		last = b
		st.Err = ""
		if s, _ := m.err.Load().(string); stale > 4 {
			st.Err = s
		}
		if !out.ok.Load() && tick > 50 {
			s, _ := out.err.Load().(string)
			st.Err = "ส่งเสียงเข้าสายเสียงเสมือนไม่ได้ ลองรีสตาร์ทเครื่องหนึ่งรอบ " + s
		}
		ok := b > 0 && stale < 5 && out.ok.Load()
		if ok && !st.Ok && !off.Load() { // เสียงเดินแล้วค่อยสลับไมค์หลัก
			_ = winSetDefaultByName(1, cableOutName)
		}
		st.Ok, st.Rev, st.Blocks = ok, c.Rev, b
		st.Cab = math.Round(math.Float64frombits(out.cab.Load()))
		if ok {
			st.Err = ""
		}
		if x := m.voc.Load(); x != nil {
			st.Sing, st.Lvl = x.Sing, math.Round(ampDb(x.Level))
			st.In, st.Note = 0, 0
			if hz := x.Hz; hz > 0 {
				st.In, st.Note = math.Round(hzMidi(hz)*100)/100, x.Note
			}
			st.Music = x.ear.level > 1e-6
			if st.Music {
				st.MusErr = ""
			}
			st.Found = x.ear.key >= 0
			st.Key, st.Minor = x.curKey()
			st.Bpm = 0
			if bt := x.ear.beat; bt > 0 {
				st.Bpm = math.Round(60 / bt)
			}
		}
		if live != nil {
			st.Ver, st.At = appVersion, time.Now().UnixMilli()
			if j, _ := json.Marshal(st); len(j) < micLiveSize-4 {
				copy(live[4:], j)
				binary.LittleEndian.PutUint32(live, uint32(len(j)))
			}
		}
		time.Sleep(200 * time.Millisecond)
	}
}

// micEngineEnsure เปิดตัวทำเสียงถ้ายังไม่มี / เปลี่ยนตัวเก่าหลังอัปเดต · เรียกหลัง micSave แล้ว
func (a *app) micEngineEnsure() {
	c := a.micLoad()
	if !c.Setup || !c.Cable || cableIn() == "" {
		return
	}
	if c.EngVer != appVersion {
		c.EngVer = appVersion
		a.micSave(c)
		for i := 0; i < 24 && mutexExists(micMutexName); i++ { // ตัวเก่าเห็นเลขรุ่นใหม่แล้วปิดเอง
			time.Sleep(250 * time.Millisecond)
		}
	}
	if mutexExists(micMutexName) {
		return
	}
	exe, err := os.Executable()
	if err != nil {
		return
	}
	cm := exec.Command(exe, "--mic")
	if cm.Start() == nil {
		cm.Process.Release()
	}
}

// micGuard หน้าโปรแกรมคอยดูว่าตัวทำเสียงยังอยู่
func (a *app) micGuard() {
	runtime.LockOSThread()
	for {
		a.micEngineEnsure()
		time.Sleep(10 * time.Second)
	}
}

// micApply บันทึกค่าใหม่แล้วรอจนตัวทำเสียงรับไปใช้จริง คืนข้อความถ้าไม่สำเร็จ
func (a *app) micApply(c micCfg) string {
	c.Rev++
	c.EngVer = a.micLoad().EngVer
	a.micSave(c)
	a.micEngineEnsure()
	msg := "ตัวทำเสียงไม่ตอบ ลองกดใหม่อีกครั้ง"
	for i := 0; i < 60; i++ {
		if l, ok := micLiveRead(); ok && l.Rev == c.Rev {
			if l.Ok {
				return ""
			}
			if l.Err != "" {
				msg = l.Err
			}
		}
		time.Sleep(200 * time.Millisecond)
	}
	return msg
}

// lhCleanup เอา Light Host ที่รุ่นก่อนตั้งไว้ออก (เฉพาะที่ Zan เป็นคนตั้ง) คืนไฟล์ตั้งค่าเดิม · ไม่ถอนโปรแกรมของผู้ใช้
func lhCleanup() {
	lnk := filepath.Join(startupDir(), "Light Host (Zan Mic).lnk")
	if !fileExists(lnk) {
		return
	}
	_ = os.Remove(lnk)
	for _, pid := range pidsByName("Light Host.exe") {
		if p, err := os.FindProcess(int(pid)); err == nil {
			_ = p.Kill()
		}
	}
	set := filepath.Join(os.Getenv("APPDATA"), "Light Host", "Light Host.settings")
	if b, err := os.ReadFile(set + ".zanbak"); err == nil {
		time.Sleep(300 * time.Millisecond)
		if os.WriteFile(set, b, 0644) == nil {
			_ = os.Remove(set + ".zanbak")
		}
	}
}
