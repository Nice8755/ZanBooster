//go:build windows

package main

// micengine.go (4.21.28): ตัวทำเสียงร้องของ Zan (ZanBooster.exe --mic) ทำงานเบื้องหลัง ปิดหน้าโปรแกรมแล้วยังร้องต่อได้
// รับเสียงจากช่อง insert ของ Voicemeeter (VBVMR_AudioCallback) -> vocal.go -> คืนช่องเดิม · ไม่ต้องใช้ Light Host / Graillon แล้ว
// ตัวนี้ปิด/พัง = Voicemeeter ปล่อยเสียงไมค์ผ่านตรง ๆ ไม่เงียบ
// หน้าโปรแกรมสั่งผ่าน mic.json (Rev เพิ่มทุกครั้งที่เปลี่ยน) และอ่านสถานะสดผ่านหน่วยความจำร่วม (ไม่เขียนดิสก์)

import (
	"encoding/binary"
	"encoding/json"
	"math"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"runtime/debug"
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

// ช่องของ Potato: 5 ช่องเครื่อง x2, VAIO 10-17, AUX 18-25, VAIO3 26-33
const (
	chMic   = 0
	chMusic = 18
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

type vmAudioInfo struct{ sr, nbs int32 }

type vmAudioBuf struct {
	sr, nbs, nbi, nbo int32
	r, w              [128]*float32
}

var (
	mePar     atomic.Pointer[vocalParams] // ค่าใหม่ที่รอให้เธรดเสียงหยิบ
	meCur     vocalParams
	meVoc     atomic.Pointer[vocal]
	meRestart atomic.Bool
	meBlocks  atomic.Uint32
)

func micAudioCB(_, cmd, data, _ uintptr) uintptr {
	p := *(*unsafe.Pointer)(unsafe.Pointer(&data))
	switch int32(cmd) {
	case 1: // STARTING
		if i := (*vmAudioInfo)(p); i != nil && i.sr >= 8000 {
			v := newVocal(float64(i.sr))
			v.set(meCur)
			meVoc.Store(v)
		}
	case 3: // CHANGE
		meRestart.Store(true)
	case 10: // BUFFER_IN
		b := (*vmAudioBuf)(p)
		if b == nil || b.nbs <= 0 {
			return 0
		}
		n := int(b.nbs)
		for c := 0; c < int(b.nbi) && c < int(b.nbo) && c < 128; c++ {
			if b.r[c] != nil && b.w[c] != nil && b.r[c] != b.w[c] {
				copy(unsafe.Slice(b.w[c], n), unsafe.Slice(b.r[c], n))
			}
		}
		v := meVoc.Load()
		if np := mePar.Swap(nil); np != nil {
			meCur = *np
			if v != nil {
				v.set(meCur)
			}
		}
		if v == nil || v.sr != float64(b.sr) || int(b.nbo) < 34 || int(b.nbi) < 34 {
			return 0
		}
		s := func(x *float32) []float32 { return unsafe.Slice(x, n) }
		v.process(s(b.r[chMic]), s(b.r[chMic+1]), s(b.w[chMic]), s(b.w[chMic+1]),
			s(b.r[chMusic]), s(b.r[chMusic+1]), s(b.w[chMusic]), s(b.w[chMusic+1]))
		meBlocks.Add(1)
	}
	return 0
}

// ---- ค่าที่ตั้งใน Voicemeeter ตอนตัวนี้ทำงาน: ปิดเอฟเฟกต์ของ Voicemeeter ทั้งหมด (วัดแล้วอยู่หลังช่อง insert เสมอ = กินหางรีเวิร์บ)

func micEngineLines(p micPreset) []string {
	return append(micPresetLines(micPreset{Music: p.Music}),
		"Patch.insert[0]=0", "Patch.insert[1]=0", "Patch.PostFxInsert=0")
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

func runMicEngine() {
	mn, _ := windows.UTF16PtrFromString(micMutexName)
	m, err := windows.CreateMutex(nil, false, mn)
	if err != nil {
		return
	}
	defer windows.CloseHandle(m)
	runtime.LockOSThread()
	debug.SetGCPercent(400)
	a := &app{dataDir: filepath.Join(os.Getenv("ProgramData"), "ZanBooster")}
	live, done := micLiveMap()
	defer done()
	var st micLive
	publish := func() {
		if live == nil {
			return
		}
		st.Ver, st.At = appVersion, time.Now().UnixMilli()
		b, _ := json.Marshal(st)
		if len(b) < micLiveSize-4 {
			copy(live[4:], b)
			binary.LittleEndian.PutUint32(live, uint32(len(b)))
		}
	}
	cb := windows.NewCallback(micAudioCB)
	for {
		c, ok := a.micLoadOk()
		if ok && (!c.Setup || c.EngVer != appVersion) {
			return
		}
		st = micLive{Rev: c.Rev, Err: "Voicemeeter ยังไม่เปิด"}
		publish()
		if v, err := vmOpen(false); err == nil {
			quit := a.micEngineRun(v, cb, &st, publish)
			v.logout.Call()
			if quit {
				return
			}
		}
		time.Sleep(1500 * time.Millisecond)
	}
}

// micEngineRun ทำงานจน Voicemeeter ปิด (false) หรือถูกสั่งเลิก (true)
func (a *app) micEngineRun(v *vmAPI, cb uintptr, st *micLive, publish func()) bool {
	c := a.micLoad()
	pr := c.params(micPresets[c.Preset].Music)
	meCur = pr
	meVoc.Store(nil)
	name := make([]byte, 64)
	copy(name, "Zan Booster")
	r, _, _ := v.cbReg.Call(1, cb, 0, uintptr(unsafe.Pointer(&name[0])))
	if int32(r) != 0 {
		st.Err = "มีโปรแกรมอื่นใช้ช่องเสียงของ Voicemeeter อยู่: " + windows.ByteSliceToString(name)
		if int32(r) < 0 {
			st.Err = "ต่อช่องเสียงของ Voicemeeter ไม่ได้"
		}
		publish()
		time.Sleep(2 * time.Second)
		return false
	}
	defer v.cbUnreg.Call()
	defer v.cbStop.Call()
	vmSet(v, micEngineLines(micPresets[c.Preset]))
	v.cbStart.Call()
	var mod time.Time
	last, stale := meBlocks.Load(), 0
	mus := micPresets[c.Preset].Music
	gain, _ := windows.BytePtrFromString("Strip[6].Gain")
	for tick := 0; ; tick++ {
		time.Sleep(200 * time.Millisecond)
		if meRestart.Swap(false) {
			v.cbStart.Call()
		}
		v.dirty.Call()
		var t int32
		if rr, _, _ := v.vtype.Call(uintptr(unsafe.Pointer(&t))); rr != 0 {
			return false // Voicemeeter ปิดไปแล้ว
		}
		changed := false
		if fi, err := os.Stat(a.micCfgPath()); err == nil && !fi.ModTime().Equal(mod) {
			if n, ok := a.micLoadOk(); ok {
				mod = fi.ModTime()
				if !n.Setup || n.EngVer != appVersion { // เลิก/มีรุ่นใหม่: คืนปุ่มของ Voicemeeter ให้ใช้แทน
					vmSet(v, micPresetLines(micPresets[n.Preset]))
					vmSettle(v) // รอให้รับค่าก่อนออกจากระบบ
					return true
				}
				if n.Rev != c.Rev || st.Rev != n.Rev {
					vmSet(v, micEngineLines(micPresets[n.Preset]))
					mus = micPresets[n.Preset].Music
				}
				c, changed = n, true
			}
		}
		if tick%5 == 4 && !changed { // ลูกค้าเลื่อนความดังเพลงเอง = เสียงร้องปรับตาม
			var g float32
			if rr, _, _ := v.getF.Call(uintptr(unsafe.Pointer(gain)), uintptr(unsafe.Pointer(&g))); rr == 0 && math.Abs(float64(g)-mus) > .2 {
				mus, changed = float64(g), true
			}
		}
		if changed {
			np := c.params(mus)
			mePar.Store(&np)
		}
		b := meBlocks.Load()
		if b == last {
			stale++
		} else {
			stale = 0
		}
		last = b
		if stale == 10 { // เสียงไม่เดิน 2 วินาที (เปลี่ยนไมค์/หูฟัง): สั่งเริ่มใหม่
			v.cbStart.Call()
			stale = 0
			st.Err = "รอเสียงจาก Voicemeeter"
			st.Ok = false
		} else if b > 0 && stale == 0 {
			st.Ok, st.Err = true, ""
		}
		st.Rev, st.Blocks = c.Rev, b
		if x := meVoc.Load(); x != nil {
			st.Sing, st.Lvl = x.Sing, math.Round(ampDb(x.Level))
			st.In, st.Note = 0, 0
			if hz := x.Hz; hz > 0 {
				st.In, st.Note = math.Round(hzMidi(hz)*100)/100, x.Note
			}
			st.Music = x.ear.level > 1e-6
			k := x.ear.key
			st.Found = k >= 0
			st.Key, st.Minor = x.curKey()
			st.Bpm = 0
			if bt := x.ear.beat; bt > 0 {
				st.Bpm = math.Round(60 / bt)
			}
		}
		publish()
	}
}

// micEngineEnsure เปิดตัวทำเสียงถ้ายังไม่มี / เปลี่ยนตัวเก่าหลังอัปเดต · เรียกหลัง micSave แล้ว
func (a *app) micEngineEnsure() {
	c := a.micLoad()
	if !c.Setup || vmDir() == "" {
		return
	}
	lhCleanup()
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

// micApply บันทึกค่าใหม่แล้วรอจนตัวทำเสียงรับไปใช้จริง คืนข้อความถ้าไม่สำเร็จ
func (a *app) micApply(c micCfg) string {
	c.Rev++
	c.EngVer = a.micLoad().EngVer
	a.micSave(c)
	if v, err := vmOpen(true); err != nil { // เปิด Voicemeeter ให้ถ้าปิดอยู่
		return err.Error()
	} else {
		vmClose(v)
	}
	a.micEngineEnsure()
	msg := "ตัวทำเสียงไม่ตอบ ลองกดใหม่อีกครั้ง"
	for i := 0; i < 60; i++ {
		if l, ok := micLiveRead(); ok && l.Rev == c.Rev {
			if l.Ok {
				return ""
			}
			msg = l.Err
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
