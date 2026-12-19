//go:build windows

package main

// mic.go: ไมค์ร้องเพลง (4.21.20) · ไมค์ USB ตัวเดียวร้องสดในเกม ไม่ต้องมีซาวด์การ์ด/มิกเซอร์
// Voicemeeter Potato (ฟรี) = มิกเซอร์ + เอฟเฟกต์เสียงร้อง สั่งผ่าน VoicemeeterRemote64.dll
//   ไมค์ (Strip 0) -> A1 หูฟัง + B1 ไมค์เสมือน · เพลง (AUX, Strip 6) -> A1 + B1 · เสียงเกม (VAIO, Strip 5) -> A1 เท่านั้น
// ออโต้จูน = Light Host (โอเพนซอร์ส) + Graillon 2 Free ใน Patch Insert ของ Strip 0 (ก่อน Comp/Reverb ทุกพรีเซ็ตได้ด้วย)
// ตั้งไมค์/ลำโพงหลักของ Windows ผ่าน IPolicyConfig · ทุกอย่างที่เปลี่ยนเก็บค่าเดิมใน mic.json คืนได้ (micUndo)

import (
	"debug/pe"
	"encoding/json"
	"encoding/xml"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/url"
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
	"golang.org/x/sys/windows/registry"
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
	Lh       bool     `json:"lh"`
	Gr       bool     `json:"gr"`
	LhDev    bool     `json:"lhDev,omitempty"`
	LhPlug   bool     `json:"lhPlug,omitempty"`
	WinSet   bool     `json:"winSet,omitempty"`
}

func (a *app) micCfgPath() string { return filepath.Join(a.dataDir, "mic.json") }

func (a *app) micLoad() micCfg {
	var c micCfg
	if b, err := os.ReadFile(a.micCfgPath()); err == nil {
		_ = json.Unmarshal(b, &c)
	}
	if _, ok := micPresets[c.Preset]; !ok {
		c.Preset = "ballad"
	}
	return c
}

func (a *app) micSave(c micCfg) {
	b, _ := json.MarshalIndent(c, "", " ")
	_ = os.WriteFile(a.micCfgPath(), b, 0644)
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
	login, logout, run, vtype, dirty, setW, inN, inDesc, outN, outDesc *windows.LazyProc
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
			r = a.micAutotune(arg == "on")
		case "undo":
			r = a.micUndo()
		case "karaoke":
			r = a.micKaraoke(arg)
		case "graillon":
			openURL("https://www.auburnsounds.com/products/Graillon.html")
			r = micResult{Ok: true}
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
	r := micResult{Ok: true, Vm: vmDir() != "", Mic: c.Mic, Hp: c.Hp, Preset: c.Preset, Autotune: c.Autotune, Setup: c.Setup}
	r.Lh = lhFind() != ""
	r.Gr = graillonDll("") != "" || graillonAny()
	if r.Vm {
		if v, err := vmOpen(false); err == nil {
			r.Running = true
			r.Mics = vmDevices(v, true)
			r.Outs = vmDevices(v, false)
			vmClose(v)
		}
	}
	return r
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
		"Strip[0].A1=1", "Strip[0].B1=1", // ไมค์ -> หูฟัง + ไมค์เสมือน
		"Strip[6].A1=1", "Strip[6].B1=1", // เพลง -> หูฟัง + ไมค์เสมือน
		"Strip[5].A1=1", // เสียงเกม -> หูฟังอย่างเดียว ไม่ย้อนเข้าไมค์
		"Strip[0].Mute=0", "Strip[0].Gain=0", "Bus[0].Mute=0", "Bus[5].Mute=0",
	)
	fail = append(fail, vmSet(v, rt)...)
	fail = append(fail, vmSet(v, micPresetLines(micPresets[c.Preset]))...)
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
	a.micSave(c)
	return micResult{Ok: true, Vm: true, Running: true, Setup: true, Mic: mic, Hp: hp, Preset: c.Preset, Autotune: c.Autotune, Fail: fail, WinSet: winSet}
}

func (a *app) micPresetApply(name string) micResult {
	p, ok := micPresets[name]
	if !ok {
		return micResult{Msg: "ไม่มีพรีเซ็ตนี้"}
	}
	c := a.micLoad()
	v, err := vmOpen(true)
	if err != nil {
		return micResult{Msg: err.Error(), Vm: vmDir() != ""}
	}
	fail := vmSet(v, micPresetLines(p))
	vmClose(v)
	c.Preset = name
	a.micSave(c)
	return micResult{Ok: len(fail) == 0, Vm: true, Running: true, Preset: name, Fail: fail, Setup: c.Setup, Autotune: c.Autotune}
}

func (a *app) micAutotune(on bool) micResult {
	c := a.micLoad()
	r := micResult{Vm: vmDir() != "", Preset: c.Preset, Setup: c.Setup}
	if on {
		lh := lhFind()
		if lh == "" {
			if err := lhDownload(); err != nil {
				openURL("https://github.com/rolandoislas/LightHost/releases")
				r.Need, r.Msg = "lighthost", "โหลด Light Host เองไม่ได้ ("+err.Error()+") เปิดหน้าดาวน์โหลดให้แล้ว ลงเสร็จกดเปิดออโต้จูนอีกครั้ง"
				return r
			}
			lh = lhFind()
		}
		r.Lh = lh != ""
		arch := peArch(lh)
		gr := graillonDll(arch)
		r.Gr = gr != "" || graillonAny()
		if !r.Gr {
			openURL("https://www.auburnsounds.com/products/Graillon.html")
			r.Need, r.Msg = "graillon", "ยังไม่มี Graillon 2 (ออโต้จูนฟรี) เปิดหน้าโหลดให้แล้ว เลือก FREE edition ตอนติดตั้งติ๊ก VST2 64-bit ด้วย แล้วกดเปิดออโต้จูนอีกครั้ง"
			return r
		}
		dev, plug := lhConfigure(lh, gr)
		r.LhDev, r.LhPlug = dev, plug
		startDetached(lh)
		lhAutostart(lh, true)
	}
	v, err := vmOpen(true)
	if err != nil {
		r.Msg = err.Error()
		return r
	}
	val := 0
	if on {
		val = 1
	}
	// insert ก่อน FX = ออโต้จูนก่อน Comp/Reverb
	r.Fail = vmSet(v, []string{"Patch.PostFxInsert=0", fmt.Sprintf("Patch.insert[0]=%d", val), fmt.Sprintf("Patch.insert[1]=%d", val)})
	vmClose(v)
	if !on {
		lhAutostart("", false)
	}
	c.Autotune = on
	a.micSave(c)
	r.Ok, r.Running, r.Autotune = true, true, on
	return r
}

// micUndo คืนลำโพง/ไมค์หลักของ Windows เป็นค่าเดิม ปิดออโต้จูน เอา Voicemeeter ออกจากเปิดเครื่อง (ไม่ถอนโปรแกรม)
func (a *app) micUndo() micResult {
	c := a.micLoad()
	if v, err := vmOpen(false); err == nil {
		vmSet(v, []string{"Patch.insert[0]=0", "Patch.insert[1]=0"})
		vmClose(v)
	}
	if c.OldPlay != "" {
		_ = winSetDefaultID(c.OldPlay)
	}
	if c.OldRec != "" {
		_ = winSetDefaultID(c.OldRec)
	}
	vmAutostart(false)
	lhAutostart("", false)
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
func lhAutostart(lh string, on bool) { autoLnk("Light Host (Zan Mic)", lh, on) }

func startDetached(p string) {
	c := exec.Command(p)
	c.Dir = filepath.Dir(p)
	_ = c.Start()
	if c.Process != nil {
		_ = c.Process.Release()
	}
}

// ---------------------------------------------------------------- Light Host + Graillon --

func lhRoot() string { return filepath.Join(os.Getenv("LOCALAPPDATA"), "ZanBooster", "LightHost") }

func lhFind() string {
	roots := []string{lhRoot(), filepath.Join(os.Getenv("ProgramFiles"), "Light Host"), filepath.Join(os.Getenv("ProgramFiles(x86)"), "Light Host")}
	for _, r := range roots {
		var hit string
		_ = filepath.WalkDir(r, func(p string, d os.DirEntry, err error) error {
			if err != nil || hit != "" {
				return nil
			}
			if d.IsDir() && strings.Count(strings.TrimPrefix(p, r), string(os.PathSeparator)) > 3 {
				return filepath.SkipDir
			}
			n := strings.ToLower(d.Name())
			if !d.IsDir() && strings.HasSuffix(n, ".exe") && strings.Contains(n, "light") && strings.Contains(n, "host") && !strings.Contains(n, "setup") && !strings.Contains(n, "unins") {
				hit = p
			}
			return nil
		})
		if hit != "" {
			return hit
		}
	}
	return ""
}

func lhDownload() error {
	req, _ := http.NewRequest("GET", "https://api.github.com/repos/rolandoislas/LightHost/releases/latest", nil)
	req.Header.Set("User-Agent", "ZanBooster")
	resp, err := (&http.Client{Timeout: 20 * time.Second}).Do(req)
	if err != nil {
		return err
	}
	defer resp.Body.Close()
	var rel struct {
		Assets []struct {
			Name string `json:"name"`
			URL  string `json:"browser_download_url"`
		} `json:"assets"`
	}
	if err := json.NewDecoder(resp.Body).Decode(&rel); err != nil {
		return err
	}
	pick := -1
	for i, as := range rel.Assets {
		n := strings.ToLower(as.Name)
		if !(strings.HasSuffix(n, ".exe") || strings.HasSuffix(n, ".zip")) || strings.Contains(n, "mac") || strings.Contains(n, "linux") {
			continue
		}
		if pick < 0 || strings.Contains(n, "win") {
			pick = i
		}
	}
	if pick < 0 {
		return errors.New("ไม่เจอไฟล์สำหรับ Windows")
	}
	as := rel.Assets[pick]
	if err := os.MkdirAll(lhRoot(), 0755); err != nil {
		return err
	}
	dst := filepath.Join(lhRoot(), filepath.Base(as.Name))
	r2, err := (&http.Client{Timeout: 120 * time.Second}).Get(as.URL)
	if err != nil {
		return err
	}
	defer r2.Body.Close()
	f, err := os.Create(dst)
	if err != nil {
		return err
	}
	_, err = io.Copy(f, r2.Body)
	f.Close()
	if err != nil {
		return err
	}
	n := strings.ToLower(as.Name)
	if strings.HasSuffix(n, ".zip") {
		return unzipTo(dst, lhRoot())
	}
	if strings.Contains(n, "setup") || strings.Contains(n, "install") {
		c := exec.Command(dst)
		return c.Run()
	}
	return nil
}

func peArch(p string) string {
	f, err := pe.Open(p)
	if err != nil {
		return ""
	}
	defer f.Close()
	switch f.FileHeader.Machine {
	case pe.IMAGE_FILE_MACHINE_AMD64:
		return "x64"
	case pe.IMAGE_FILE_MACHINE_I386:
		return "x86"
	}
	return ""
}

func vstRoots() []string {
	pf, pf86, cf := os.Getenv("ProgramFiles"), os.Getenv("ProgramFiles(x86)"), os.Getenv("CommonProgramFiles")
	return []string{filepath.Join(cf, "VST2"), filepath.Join(pf, "VSTPlugins"), filepath.Join(pf, "Steinberg", "VSTPlugins"),
		filepath.Join(cf, "Steinberg", "VST2"), filepath.Join(pf86, "VSTPlugins"), filepath.Join(pf86, "Steinberg", "VSTPlugins")}
}

// graillonDll หา Graillon แบบ VST2 (.dll) ที่ตรงกับ Light Host (x64/x86) · arch ว่าง = ตัวไหนก็ได้
func graillonDll(arch string) string {
	for _, r := range vstRoots() {
		var hit string
		_ = filepath.WalkDir(r, func(p string, d os.DirEntry, err error) error {
			if err != nil || hit != "" {
				return nil
			}
			n := strings.ToLower(d.Name())
			if !d.IsDir() && strings.Contains(n, "graillon") && strings.HasSuffix(n, ".dll") && (arch == "" || peArch(p) == arch) {
				hit = p
			}
			return nil
		})
		if hit != "" {
			return hit
		}
	}
	return ""
}

func graillonAny() bool {
	m, _ := filepath.Glob(filepath.Join(os.Getenv("CommonProgramFiles"), "VST3", "*Graillon*"))
	return len(m) > 0
}

// lhConfigure เขียนไฟล์ตั้งค่าของ Light Host เอง (%APPDATA%\Light Host\Light Host.settings, รูปแบบ JUCE PropertiesFile)
// เสียง = ASIO "Voicemeeter Insert" ช่อง 1+2 (ไมค์) · ใส่ Graillon (VST2) เข้าเชน · สำรองไฟล์เดิมเป็น .zanbak
func lhConfigure(lh, gr string) (dev, plug bool) {
	for _, p := range procByPath(lh) {
		_ = p.Kill()
	}
	time.Sleep(800 * time.Millisecond)
	asio := ""
	if k, err := registry.OpenKey(registry.LOCAL_MACHINE, `SOFTWARE\ASIO`, registry.ENUMERATE_SUB_KEYS); err == nil {
		names, _ := k.ReadSubKeyNames(-1)
		k.Close()
		for _, n := range names {
			l := strings.ToLower(n)
			if strings.Contains(l, "voicemeeter") && strings.Contains(l, "insert") {
				asio = n
				break
			}
		}
	}
	dir := filepath.Join(os.Getenv("APPDATA"), "Light Host")
	_ = os.MkdirAll(dir, 0755)
	file := filepath.Join(dir, "Light Host.settings")
	vals := lhRead(file)
	if b, err := os.ReadFile(file); err == nil {
		bak := file + ".zanbak"
		if !fileExists(bak) {
			_ = os.WriteFile(bak, b, 0644)
		}
	}
	if asio != "" {
		vals["audioDeviceState"] = lhVal{Xml: fmt.Sprintf(`<DEVICESETUP deviceType="ASIO" audioOutputDeviceName=%q audioInputDeviceName=%q audioDeviceRate="48000" audioDeviceBufferSize="256" audioDeviceInChans="11" audioDeviceOutChans="11"/>`, xmlEsc(asio), xmlEsc(asio))}
		dev = true
	}
	if gr != "" {
		name, ver, fmtName := "Graillon 2", "", "VST"
		st, _ := os.Stat(gr)
		ft := int64(0)
		if st != nil {
			ft = st.ModTime().UnixMilli()
		}
		pl := fmt.Sprintf(`<KNOWNPLUGINS><PLUGIN name=%q format=%q category="Effect" manufacturer="Auburn Sounds" version=%q file=%q uid="0" isInstrument="0" fileTime="%x" numInputs="2" numOutputs="2" isShell="0"/></KNOWNPLUGINS>`,
			name, fmtName, ver, xmlEsc(gr), ft)
		vals["pluginList"] = lhVal{Xml: pl}
		vals["pluginListActive"] = lhVal{Xml: pl}
		vals["plugin-order-"+name+ver+fmtName] = lhVal{Val: "1"}
		vals["plugin-bypass-"+name+ver+fmtName] = lhVal{Val: "0"}
		plug = true
	}
	_ = lhWrite(file, vals)
	return
}

type lhVal struct{ Val, Xml string }

func xmlEsc(s string) string {
	var b strings.Builder
	_ = xml.EscapeText(&b, []byte(s))
	return b.String()
}

// lhRead อ่าน <PROPERTIES><VALUE name val/> หรือ <VALUE name><xml/></VALUE>
func lhRead(file string) map[string]lhVal {
	m := map[string]lhVal{}
	b, err := os.ReadFile(file)
	if err != nil {
		return m
	}
	var doc struct {
		Values []struct {
			Name  string `xml:"name,attr"`
			Val   string `xml:"val,attr"`
			Inner string `xml:",innerxml"`
		} `xml:"VALUE"`
	}
	if xml.Unmarshal(b, &doc) != nil {
		return m
	}
	for _, v := range doc.Values {
		if in := strings.TrimSpace(v.Inner); in != "" {
			m[v.Name] = lhVal{Xml: in}
		} else {
			m[v.Name] = lhVal{Val: v.Val}
		}
	}
	return m
}

func lhWrite(file string, m map[string]lhVal) error {
	keys := make([]string, 0, len(m))
	for k := range m {
		keys = append(keys, k)
	}
	sort.Strings(keys)
	var b strings.Builder
	b.WriteString("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n\r\n<PROPERTIES>\r\n")
	for _, k := range keys {
		v := m[k]
		if v.Xml != "" {
			fmt.Fprintf(&b, "  <VALUE name=\"%s\">\r\n    %s\r\n  </VALUE>\r\n", xmlEsc(k), v.Xml)
		} else {
			fmt.Fprintf(&b, "  <VALUE name=\"%s\" val=\"%s\"/>\r\n", xmlEsc(k), xmlEsc(v.Val))
		}
	}
	b.WriteString("</PROPERTIES>\r\n")
	return os.WriteFile(file, []byte(b.String()), 0644)
}

func procByPath(exe string) []*os.Process {
	var out []*os.Process
	if exe == "" {
		return out
	}
	snap, err := windows.CreateToolhelp32Snapshot(windows.TH32CS_SNAPPROCESS, 0)
	if err != nil {
		return out
	}
	defer windows.CloseHandle(snap)
	var pe32 windows.ProcessEntry32
	pe32.Size = uint32(unsafe.Sizeof(pe32))
	base := strings.ToLower(filepath.Base(exe))
	for err = windows.Process32First(snap, &pe32); err == nil; err = windows.Process32Next(snap, &pe32) {
		if strings.ToLower(windows.UTF16ToString(pe32.ExeFile[:])) == base {
			if p, e := os.FindProcess(int(pe32.ProcessID)); e == nil {
				out = append(out, p)
			}
		}
	}
	return out
}

// micKaraoke เปิด YouTube ใน Edge แล้วตั้งให้เสียงของ Edge ออก Voicemeeter AUX Input (เพลงเข้าหูฟัง + ไมค์ในเกม)
// แยกเป็น Edge เพื่อไม่ให้เบราว์เซอร์ที่ใช้ทั่วไปส่งเสียงอื่นเข้าไมค์ · arg = คำค้น (ว่าง = karaoke)
func (a *app) micKaraoke(q string) micResult {
	c := a.micLoad()
	r := micResult{Vm: vmDir() != "", Setup: c.Setup, Preset: c.Preset, Autotune: c.Autotune}
	if !c.Setup {
		r.Msg = "กดตั้งค่าให้อัตโนมัติก่อน"
		return r
	}
	edge := ""
	for _, d := range []string{os.Getenv("ProgramFiles(x86)"), os.Getenv("ProgramFiles")} {
		if p := filepath.Join(d, "Microsoft", "Edge", "Application", "msedge.exe"); fileExists(p) {
			edge = p
			break
		}
	}
	if edge == "" {
		r.Need, r.Msg = "mixer", "ไม่เจอ Microsoft Edge เปิดเพลงในแอปอื่นแล้วตั้งเสียงออก Voicemeeter AUX Input ในหน้าตั้งเสียงแยกแอป"
		return r
	}
	q = strings.TrimSpace(q)
	if q == "" {
		q = "karaoke"
	}
	u := "https://www.youtube.com/results?search_query=" + strings.ReplaceAll(url.QueryEscape(q), "+", "%20")
	// เปิดผ่าน explorer (microsoft-edge:) ให้ Edge ไม่ติดสิทธิ์ Admin ของ Zan Booster
	cmd := exec.Command(filepath.Join(os.Getenv("WINDIR"), "explorer.exe"), "microsoft-edge:"+u)
	_ = cmd.Start()
	if cmd.Process != nil {
		_ = cmd.Process.Release()
	}
	aux := ""
	for _, d := range audioList(0) {
		if strings.HasPrefix(strings.ToLower(d.name), "voicemeeter aux input") {
			aux = d.id
			break
		}
	}
	if aux == "" {
		r.Need, r.Msg = "mixer", "ไม่เจอช่อง Voicemeeter AUX Input ลองกดตั้งค่าใหม่อีกครั้ง"
		return r
	}
	// รอ Edge เปิดโปรเซสเสียง แล้วตั้งทุกโปรเซสของ Edge (Windows จำไว้ให้ครั้งต่อไป)
	var lastErr error
	for i := 0; i < 8; i++ {
		time.Sleep(1500 * time.Millisecond)
		if n, err := appRoute(pidsByName("msedge.exe"), aux); err == nil && n > 0 {
			r.Ok = true
			lastErr = nil
			if i >= 2 {
				break
			}
		} else {
			lastErr = err
		}
	}
	if !r.Ok {
		r.Need = "mixer"
		r.Msg = "ตั้งให้ Edge ออกไมค์เองไม่ได้ ตั้งเองครั้งเดียว: ในหน้าที่เปิดให้ เลือก Microsoft Edge แล้วเปลี่ยน Output เป็น Voicemeeter AUX Input"
		if lastErr != nil {
			r.Msg += " (" + lastErr.Error() + ")"
		}
		openURL("ms-settings:apps-volume")
	}
	return r
}
