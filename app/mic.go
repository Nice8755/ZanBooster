//go:build windows

package main

// mic.go: ไมค์ร้องเพลง (4.21.20) · ไมค์ USB ตัวเดียวร้องสดในเกม ไม่ต้องมีซาวด์การ์ด/มิกเซอร์
// Voicemeeter Potato (ฟรี) = มิกเซอร์ + เอฟเฟกต์เสียงร้อง สั่งผ่าน VoicemeeterRemote64.dll
//   ไมค์ (Strip 0) -> A1 หูฟัง + B1 ไมค์เสมือน · เพลง (AUX, Strip 6) -> A1 + B1 · เสียงเกม (VAIO, Strip 5) -> A1 เท่านั้น
// เสียงร้อง (ออโต้จูน รีเวิร์บ เอคโค่ ปรับเข้ากับเพลง) ทำในตัวเองตั้งแต่ 4.21.28: vocal.go + micengine.go
// ตั้งไมค์/ลำโพงหลักของ Windows ผ่าน IPolicyConfig · ทุกอย่างที่เปลี่ยนเก็บค่าเดิมใน mic.json คืนได้ (micUndo)

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"runtime"
	"sort"
	"strings"
	"syscall"
	"time"
	"unsafe"

	"golang.org/x/sys/windows"
)

type micPreset struct {
	Den, Gate, Comp, Rev, Dly, Music float64
}

// ค่าปุ่ม Voicemeeter 0..10 · Music = dB ของเพลงใต้เสียงร้อง · ทุกชุดมี reverb
var micPresets = map[string]micPreset{
	"ballad":  {3, 2, 4, 4.5, 1.5, -8},
	"natural": {3, 2, 3, 1.5, 0, -8},
	"pop":     {3, 2.5, 5.5, 2.5, 1, -7},
	"hall":    {3, 2, 4, 7, 2.5, -9},
	"echo":    {3, 2, 4, 3, 4, -8},
	"rap":     {4, 3, 6, 0.8, 0, -10},
	"dry":     {3, 1, 2, 1, 0, -8},
}

type micCfg struct {
	Mic      string `json:"mic"`
	Hp       string `json:"hp"`
	Preset   string `json:"preset"`
	Autotune bool   `json:"autotune"`
	// ค่าเดิมของ Windows ก่อนตั้ง (คืนตอน micUndo)
	OldPlay string `json:"oldPlay"`
	OldRec  string `json:"oldRec"`
	Setup   bool   `json:"setup"`
	// ออโต้จูน: ดู keyNum · Speed 0 เนียน 1 ชัด 2 หุ่นยนต์
	Key    int    `json:"key"`
	Minor  bool   `json:"minor"`
	Speed  int    `json:"speed"`
	NoMon  bool   `json:"noMon"` // ไม่ฟังเสียงตัวเองในหูฟัง (เสียงย้อนมาช้ากว่าปากนิดหนึ่ง)
	Rev    int    `json:"rev"`
	EngVer string `json:"engVer"`
}

type micResult struct {
	Ok       bool     `json:"ok"`
	Msg      string   `json:"msg,omitempty"`
	Reboot   bool     `json:"reboot,omitempty"`
	Need     string   `json:"need,omitempty"`
	Fail     []string `json:"fail,omitempty"`
	Vm       bool     `json:"vm"`
	Running  bool     `json:"running"`
	Mics     []string `json:"mics,omitempty"`
	Outs     []string `json:"outs,omitempty"`
	Mic      string   `json:"mic,omitempty"`
	Hp       string   `json:"hp,omitempty"`
	Preset   string   `json:"preset,omitempty"`
	Autotune bool     `json:"autotune"`
	Setup    bool     `json:"setup"`
	Key      int      `json:"key"`
	Minor    bool     `json:"minor"`
	Speed    int      `json:"speed"`
	Mon      bool     `json:"mon"`
	Live     *micLive `json:"live,omitempty"`
	WinSet   bool     `json:"winSet,omitempty"`
}

func (a *app) micCfgPath() string { return filepath.Join(a.dataDir, "mic.json") }

func (a *app) micLoad() micCfg { c, _ := a.micLoadOk(); return c }

func (a *app) micLoadOk() (micCfg, bool) {
	c := micCfg{Speed: 1}
	ok := false
	if b, err := os.ReadFile(a.micCfgPath()); err == nil {
		ok = json.Unmarshal(b, &c) == nil
	}
	if _, has := micPresets[c.Preset]; !has {
		c.Preset = "ballad"
	}
	if c.Key < 0 || c.Key > 13 {
		c.Key = 0
	}
	if c.Speed < 0 || c.Speed > 2 {
		c.Speed = 1
	}
	return c, ok
}

// micBase สถานะปัจจุบันที่หน้าจอต้องรู้ทุกครั้ง
func (a *app) micBase(c micCfg) micResult {
	return micResult{Vm: vmDir() != "", Mic: c.Mic, Hp: c.Hp, Preset: c.Preset, Autotune: c.Autotune, Setup: c.Setup, Key: c.Key, Minor: c.Minor, Speed: c.Speed, Mon: !c.NoMon}
}

func (a *app) micSave(c micCfg) {
	b, _ := json.MarshalIndent(c, "", " ")
	tmp := a.micCfgPath() + ".tmp" // ตัวทำเสียงอ่านไฟล์นี้อยู่ ห้ามให้เห็นครึ่งไฟล์
	if os.WriteFile(tmp, b, 0644) == nil && os.Rename(tmp, a.micCfgPath()) != nil {
		_ = os.WriteFile(a.micCfgPath(), b, 0644)
	}
}

// ---------------------------------------------------------------- Voicemeeter --

func vmDir() string {
	for _, d := range []string{os.Getenv("ProgramFiles(x86)"), os.Getenv("ProgramFiles")} {
		p := filepath.Join(d, "VB", "Voicemeeter")
		if fileExists(filepath.Join(p, "VoicemeeterRemote64.dll")) && (fileExists(filepath.Join(p, "voicemeeter8x64.exe")) || fileExists(filepath.Join(p, "voicemeeter8.exe"))) {
			return p
		}
	}
	return ""
}

func vmExe() string {
	d := vmDir()
	if d == "" {
		return ""
	}
	for _, n := range []string{"voicemeeter8x64.exe", "voicemeeter8.exe"} {
		if p := filepath.Join(d, n); fileExists(p) {
			return p
		}
	}
	return ""
}

type vmAPI struct {
	login, logout, run, vtype, dirty, setW, inN, inDesc, outN, outDesc, getF, cbReg, cbStart, cbStop, cbUnreg *windows.LazyProc
}

var vmOnce *vmAPI

func vmLoad() (*vmAPI, error) {
	if vmOnce != nil {
		return vmOnce, nil
	}
	d := vmDir()
	if d == "" {
		return nil, errors.New("ยังไม่ได้ติดตั้ง Voicemeeter Potato")
	}
	dll := windows.NewLazyDLL(filepath.Join(d, "VoicemeeterRemote64.dll"))
	if err := dll.Load(); err != nil {
		return nil, err
	}
	v := &vmAPI{
		login: dll.NewProc("VBVMR_Login"), logout: dll.NewProc("VBVMR_Logout"),
		run: dll.NewProc("VBVMR_RunVoicemeeter"), vtype: dll.NewProc("VBVMR_GetVoicemeeterType"),
		dirty: dll.NewProc("VBVMR_IsParametersDirty"), setW: dll.NewProc("VBVMR_SetParametersW"),
		inN: dll.NewProc("VBVMR_Input_GetDeviceNumber"), inDesc: dll.NewProc("VBVMR_Input_GetDeviceDescW"),
		outN: dll.NewProc("VBVMR_Output_GetDeviceNumber"), outDesc: dll.NewProc("VBVMR_Output_GetDeviceDescW"),
		getF: dll.NewProc("VBVMR_GetParameterFloat"), cbReg: dll.NewProc("VBVMR_AudioCallbackRegister"), cbStart: dll.NewProc("VBVMR_AudioCallbackStart"),
		cbStop: dll.NewProc("VBVMR_AudioCallbackStop"), cbUnreg: dll.NewProc("VBVMR_AudioCallbackUnregister"),
	}
	vmOnce = v
	return v, nil
}

// vmOpen ล็อกอิน + เปิด Potato ถ้ายังไม่เปิด · ต้อง vmClose ทุกครั้ง
func vmOpen(start bool) (*vmAPI, error) {
	v, err := vmLoad()
	if err != nil {
		return nil, err
	}
	r, _, _ := v.login.Call()
	if int32(r) < 0 {
		return nil, fmt.Errorf("ต่อ Voicemeeter ไม่ได้ (%d)", int32(r))
	}
	if int32(r) == 1 {
		if !start {
			v.logout.Call()
			return nil, errors.New("Voicemeeter ยังไม่เปิด")
		}
		v.run.Call(6) // 6 = Potato x64
	}
	var t int32
	for i := 0; i < 40; i++ {
		time.Sleep(500 * time.Millisecond)
		if rr, _, _ := v.vtype.Call(uintptr(unsafe.Pointer(&t))); rr == 0 {
			break
		}
	}
	if t == 0 {
		v.logout.Call()
		return nil, errors.New("Voicemeeter ไม่ยอมเปิด ลองเปิด Voicemeeter Potato เองแล้วกดใหม่")
	}
	if t != 3 {
		v.logout.Call()
		return nil, errors.New("ตอนนี้เปิด Voicemeeter รุ่นอื่นอยู่ (Basic/Banana) ปิดก่อน: Menu > Shut down Voicemeeter Engine")
	}
	vmSettle(v)
	return v, nil
}

func vmSettle(v *vmAPI) {
	time.Sleep(300 * time.Millisecond)
	for i := 0; i < 60; i++ {
		if r, _, _ := v.dirty.Call(); r != 1 {
			return
		}
		time.Sleep(50 * time.Millisecond)
	}
}

func vmClose(v *vmAPI) { vmSettle(v); v.logout.Call() }

// vmSet ส่งสคริปต์ Voicemeeter ทีละบรรทัด คืนบรรทัดที่ไม่ผ่าน
func vmSet(v *vmAPI, lines []string) []string {
	var fail []string
	for _, l := range lines {
		p, _ := windows.UTF16PtrFromString(l)
		if r, _, _ := v.setW.Call(uintptr(unsafe.Pointer(p))); r != 0 {
			fail = append(fail, l)
		}
	}
	return fail
}

func vmQuote(s string) string { return `"` + strings.ReplaceAll(s, `"`, "") + `"` }

var vmSkip = regexp.MustCompile(`(?i)VB-Audio|Voicemeeter`)

func vmDevices(v *vmAPI, input bool) []string {
	n, desc := v.outN, v.outDesc
	if input {
		n, desc = v.inN, v.inDesc
	}
	cnt, _, _ := n.Call()
	seen := map[string]bool{}
	var out []string
	for i := 0; i < int(int32(cnt)); i++ {
		var t int32
		name := make([]uint16, 512)
		hw := make([]uint16, 512)
		desc.Call(uintptr(i), uintptr(unsafe.Pointer(&t)), uintptr(unsafe.Pointer(&name[0])), uintptr(unsafe.Pointer(&hw[0])))
		s := windows.UTF16ToString(name)
		if t == 3 && s != "" && !vmSkip.MatchString(s) && !seen[s] { // 3 = WDM
			seen[s] = true
			out = append(out, s)
		}
	}
	return out
}

func micPick(items []string, saved, winDef string, good, bad *regexp.Regexp) string {
	has := func(s string) bool {
		for _, x := range items {
			if x == s {
				return true
			}
		}
		return false
	}
	if saved != "" && has(saved) {
		return saved
	}
	if len(items) == 1 {
		return items[0]
	}
	if winDef != "" && has(winDef) {
		return winDef
	}
	type sc struct {
		n string
		s int
	}
	var l []sc
	for _, x := range items {
		s := 0
		if good.MatchString(x) {
			s += 3
		}
		if bad.MatchString(x) {
			s -= 3
		}
		l = append(l, sc{x, s})
	}
	sort.SliceStable(l, func(i, j int) bool { return l[i].s > l[j].s })
	if len(l) > 0 && l[0].s > 0 && (len(l) == 1 || l[0].s > l[1].s) {
		return l[0].n
	}
	return ""
}

var (
	micGood = regexp.MustCompile(`(?i)USB|Fifine|Maono|HyperX|Yeti|Blue|Rode|Shure|AT20|Elgato|Razer|Samson|Mic|ไมค์`)
	micBad  = regexp.MustCompile(`(?i)Stereo Mix|Line In|Webcam|Camera|Array`)
	hpGood  = regexp.MustCompile(`(?i)Headphone|Headset|Earphone|USB|หูฟัง`)
	hpBad   = regexp.MustCompile(`(?i)HDMI|NVIDIA|AMD High|Display|Monitor|SPDIF|Digital`)
)

func micPresetLines(p micPreset) []string {
	return []string{
		fmt.Sprintf("Strip[0].Denoiser=%.1f", p.Den),
		fmt.Sprintf("Strip[0].Gate=%.1f", p.Gate),
		fmt.Sprintf("Strip[0].Comp=%.1f", p.Comp),
		fmt.Sprintf("Strip[0].Reverb=%.1f", p.Rev),
		fmt.Sprintf("Strip[0].Delay=%.1f", p.Dly),
		fmt.Sprintf("Strip[6].Gain=%.1f", p.Music),
		"FX.reverb.On=1", "FX.delay.On=1",
	}
}

// ---------------------------------------------------------------- bindings --

func (a *app) micAsync(op string, arg string, reqID int) bool {
	go func() {
		runtime.LockOSThread()
		var r micResult
		switch op {
		case "info":
			r = a.micInfo()
		case "install":
			r = a.micInstall()
		case "setup":
			r = a.micSetup(arg)
		case "preset":
			r = a.micPresetApply(arg)
		case "autotune":
			c := a.micLoad()
			c.Autotune = arg == "on"
			r = a.micSetTo(c)
		case "tune": // {"key":0..13,"minor":bool,"speed":0..2}
			c := a.micLoad()
			_ = json.Unmarshal([]byte(arg), &struct {
				Key   *int  `json:"key"`
				Minor *bool `json:"minor"`
				Speed *int  `json:"speed"`
			}{&c.Key, &c.Minor, &c.Speed})
			r = a.micSetTo(c)
		case "monitor": // ได้ยินเสียงตัวเองในหูฟัง
			r = a.micMonitor(arg == "on")
		case "live":
			r = a.micBase(a.micLoad())
			if l, ok := micLiveRead(); ok {
				r.Ok, r.Live = true, &l
			}
		case "undo":
			r = a.micUndo()
		case "karaoke":
			r = a.micKaraoke(arg)
		case "vm":
			if e := vmExe(); e != "" {
				openURL(e)
			}
			r = micResult{Ok: true}
		default:
			r = micResult{Msg: "ไม่รู้จักคำสั่ง"}
		}
		a.emitGpu(reqID, r)
	}()
	return true
}

func (a *app) micInfo() micResult {
	c := a.micLoad()
	r := a.micBase(c)
	r.Ok = true
	if r.Vm {
		if v, err := vmOpen(false); err == nil {
			r.Running = true
			r.Mics = vmDevices(v, true)
			r.Outs = vmDevices(v, false)
			if g, ok := vmGet(v, "Strip[0].A1"); ok && c.Setup && (g == 0) != c.NoMon { // ปรับใน Voicemeeter เอง = ใช้ค่านั้น
				c.NoMon = g == 0
				a.micSave(c)
				r.Mon = !c.NoMon
			}
			vmClose(v)
		}
	}
	return r
}

func vmGet(v *vmAPI, name string) (float32, bool) {
	var g float32
	p, _ := windows.BytePtrFromString(name)
	r, _, _ := v.getF.Call(uintptr(unsafe.Pointer(p)), uintptr(unsafe.Pointer(&g)))
	return g, r == 0
}

func (a *app) micMonitor(on bool) micResult {
	c := a.micLoad()
	v, err := vmOpen(true)
	if err != nil {
		return micResult{Msg: err.Error()}
	}
	defer vmClose(v)
	vmSet(v, []string{fmt.Sprintf("Strip[0].A1=%d", b2i(on))})
	c.NoMon = !on
	a.micSave(c)
	r := a.micBase(c)
	r.Ok = true
	return r
}

func b2i(b bool) int {
	if b {
		return 1
	}
	return 0
}

func (a *app) micInstall() micResult {
	if vmDir() != "" {
		return micResult{Ok: true, Vm: true, Msg: "ติดตั้งไว้แล้ว"}
	}
	wg, err := exec.LookPath("winget")
	if err != nil {
		openURL("https://vb-audio.com/Voicemeeter/potato.htm")
		return micResult{Msg: "เครื่องนี้ไม่มี winget เปิดหน้าดาวน์โหลด Voicemeeter Potato ให้แล้ว ติดตั้งเสร็จรีสตาร์ทเครื่องหนึ่งรอบ"}
	}
	cmd := exec.Command(wg, "install", "--id", "VB-Audio.Voicemeeter.Potato", "-e", "--silent",
		"--accept-package-agreements", "--accept-source-agreements")
	cmd.SysProcAttr = &syscall.SysProcAttr{HideWindow: true, CreationFlags: 0x08000000}
	out, _ := cmd.CombinedOutput()
	if vmDir() == "" {
		s := strings.TrimSpace(string(out))
		if len(s) > 300 {
			s = s[len(s)-300:]
		}
		return micResult{Msg: "ติดตั้งไม่สำเร็จ " + s}
	}
	return micResult{Ok: true, Vm: true, Reboot: true, Msg: "ติดตั้งแล้ว ต้องรีสตาร์ทเครื่องหนึ่งรอบให้ไดรเวอร์เสียงทำงาน"}
}

// micSetup arg = JSON {"mic":"","hp":""} (ว่าง = เลือกให้เอง)
func (a *app) micSetup(arg string) micResult {
	var want struct{ Mic, Hp string }
	_ = json.Unmarshal([]byte(arg), &want)
	c := a.micLoad()
	v, err := vmOpen(true)
	if err != nil {
		return micResult{Msg: err.Error(), Vm: vmDir() != ""}
	}
	mics, outs := vmDevices(v, true), vmDevices(v, false)
	if len(mics) == 0 || len(outs) == 0 {
		vmClose(v)
		return micResult{Vm: true, Running: true, Msg: "ไม่เจอไมค์หรือหูฟัง เสียบแล้วกดใหม่"}
	}
	defPlay, defRec := winDefaultName(0), winDefaultName(1)
	saved := func(w, s string) string {
		if w != "" {
			return w
		}
		return s
	}
	mic := micPick(mics, saved(want.Mic, c.Mic), defRec, micGood, micBad)
	hp := micPick(outs, saved(want.Hp, c.Hp), defPlay, hpGood, hpBad)
	if mic == "" || hp == "" {
		vmClose(v)
		return micResult{Vm: true, Running: true, Need: "pick", Mics: mics, Outs: outs, Mic: mic, Hp: hp, Msg: "เลือกไมค์กับหูฟังให้หน่อย มีหลายตัวจนเดาไม่ถูก"}
	}
	lines := []string{"Strip[0].device.wdm=" + vmQuote(mic), "Bus[0].device.wdm=" + vmQuote(hp)}
	fail := vmSet(v, lines)
	time.Sleep(2 * time.Second)
	var rt []string
	for s := 0; s <= 7; s++ {
		for _, b := range []string{"A1", "A2", "A3", "A4", "A5", "B1", "B2", "B3"} {
			rt = append(rt, fmt.Sprintf("Strip[%d].%s=0", s, b))
		}
	}
	rt = append(rt,
		`Strip[0].Label="Mic"`, `Strip[5].Label="Game"`, `Strip[6].Label="Music"`,
		fmt.Sprintf("Strip[0].A1=%d", b2i(!c.NoMon)), "Strip[0].B1=1", // ไมค์ -> หูฟัง + ไมค์เสมือน
		"Strip[6].A1=1", "Strip[6].B1=1", // เพลง -> หูฟัง + ไมค์เสมือน
		"Strip[5].A1=1", // เสียงเกม -> หูฟังอย่างเดียว ไม่ย้อนเข้าไมค์
		"Strip[0].Mute=0", "Strip[0].Gain=0", "Bus[0].Mute=0", "Bus[5].Mute=0",
	)
	fail = append(fail, vmSet(v, rt)...)
	vmClose(v)

	// ค่าเดิมของ Windows เก็บครั้งแรกครั้งเดียว
	if !c.Setup {
		c.OldPlay, c.OldRec = winDefaultID(0), winDefaultID(1)
	}
	winSet := winSetDefaultByName(0, "Voicemeeter Input") == nil
	if winSetDefaultByName(1, "Voicemeeter Out B1") != nil {
		winSet = false
	}
	vmAutostart(true)
	c.Mic, c.Hp, c.Setup = mic, hp, true
	msg := a.micApply(c)
	if msg != "" { // ตัวทำเสียงไม่ขึ้น: ใช้ปุ่มเอฟเฟกต์ของ Voicemeeter ไปก่อน
		if v, err := vmOpen(false); err == nil {
			vmSet(v, micPresetLines(micPresets[c.Preset]))
			vmClose(v)
		}
	}
	r := a.micBase(c)
	r.Ok, r.Running, r.Fail, r.WinSet, r.Msg = true, true, fail, winSet, msg
	return r
}

func (a *app) micPresetApply(name string) micResult {
	if _, ok := micPresets[name]; !ok {
		return micResult{Msg: "ไม่มีพรีเซ็ตนี้"}
	}
	c := a.micLoad()
	c.Preset = name
	return a.micSetTo(c)
}

func (a *app) micSetTo(c micCfg) micResult {
	msg := a.micApply(c)
	r := a.micBase(a.micLoad())
	r.Ok, r.Running, r.Msg = msg == "", true, msg
	return r
}

// micUndo คืนลำโพง/ไมค์หลักของ Windows เป็นค่าเดิม ปิดออโต้จูน เอา Voicemeeter ออกจากเปิดเครื่อง (ไม่ถอนโปรแกรม)
func (a *app) micUndo() micResult {
	c := a.micLoad()
	if c.OldPlay != "" {
		_ = winSetDefaultID(c.OldPlay)
	}
	if c.OldRec != "" {
		_ = winSetDefaultID(c.OldRec)
	}
	vmAutostart(false)
	lhCleanup()
	c.Setup, c.Autotune = false, false
	a.micSave(c)
	return micResult{Ok: true, Vm: vmDir() != ""}
}

// ---------------------------------------------------------------- autostart --

func startupDir() string {
	return filepath.Join(os.Getenv("APPDATA"), "Microsoft", "Windows", "Start Menu", "Programs", "Startup")
}

// autoLnk สร้าง/ลบทางลัดในโฟลเดอร์ Startup ของผู้ใช้ (ไม่แตะ registry Run)
func autoLnk(name, target string, on bool) {
	lnk := filepath.Join(startupDir(), name+".lnk")
	if !on || target == "" {
		_ = os.Remove(lnk)
		return
	}
	_ = writeShortcut(lnk, target, "", filepath.Dir(target))
}

func vmAutostart(on bool)            { autoLnk("Voicemeeter (Zan Mic)", vmExe(), on) }
