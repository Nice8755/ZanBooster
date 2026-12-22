//go:build windows

package main

// mic.go: ไมค์ร้องเพลง · ตั้งค่าและคำสั่งจากหน้าโปรแกรม (ตัวทำเสียงอยู่ใน micengine.go)
// 4.21.28 เลิกใช้ Voicemeeter (หน่วงเสียง 0.2 วินาที) เหลือแค่สายเสียงเสมือน VB-CABLE ที่เกมเห็นเป็นไมค์
// VB-CABLE ห้ามติดตั้งรวมกับโปรแกรมอื่น (ใบอนุญาต) จึงเปิดหน้าโหลดให้ลูกค้าติดตั้งเอง แล้วที่เหลือตั้งให้

import (
	"encoding/json"
	"math"
	"os"
	"path/filepath"
	"regexp"
	"runtime"
	"sort"
	"strings"
	"time"

	"golang.org/x/sys/windows/registry"
)

const cableOutName = "CABLE Output (VB-Audio Virtual Cable)"

// พรีเซ็ต -> ความดังเพลงในไมค์ (dB) · ตัวเสียงร้องอยู่ใน vocalPresets
var micPresets = map[string]float64{
	"ballad": -8, "natural": -8, "pop": -7, "hall": -9, "echo": -8, "rap": -10, "dry": -8,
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
	Cable   bool   `json:"cable"` // ตั้งด้วยระบบใหม่แล้ว (ไฟล์จากรุ่น Voicemeeter ไม่มีค่านี้)
	// ออโต้จูน: ดู keyNum · Speed 0 เนียน 1 ชัด 2 หุ่นยนต์
	Key    int     `json:"key"`
	Minor  bool    `json:"minor"`
	Speed  int     `json:"speed"`
	NoMon  bool    `json:"noMon"`  // ไม่ฟังเสียงตัวเองในหูฟัง
	MusVol float64 `json:"musVol"` // ปรับเพลงในไมค์เพิ่ม/ลด dB
	Spot   bool    `json:"spot"`   // ส่งเพลงจาก Spotify เข้าไมค์ด้วย
	Rev    int     `json:"rev"`
	EngVer string  `json:"engVer"`
}

type micResult struct {
	Ok       bool     `json:"ok"`
	Msg      string   `json:"msg,omitempty"`
	Need     string   `json:"need,omitempty"`
	Cable    bool     `json:"cable"` // ติดตั้งสายเสียงเสมือนแล้ว
	Mics     []string `json:"mics,omitempty"`
	Mic      string   `json:"mic,omitempty"`
	Preset   string   `json:"preset,omitempty"`
	Autotune bool     `json:"autotune"`
	Setup    bool     `json:"setup"`
	Key      int      `json:"key"`
	Minor    bool     `json:"minor"`
	Speed    int      `json:"speed"`
	Mon      bool     `json:"mon"`
	MusVol   float64  `json:"musVol"`
	Spot     bool     `json:"spot"`
	Live     *micLive `json:"live,omitempty"`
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
	c.MusVol = math.Max(-18, math.Min(12, c.MusVol))
	if c.Speed < 0 || c.Speed > 2 {
		c.Speed = 1
	}
	return c, ok
}

// micBase สถานะปัจจุบันที่หน้าจอต้องรู้ทุกครั้ง
func (a *app) micBase(c micCfg) micResult {
	has := cableIn() != ""
	return micResult{Cable: has, Mic: c.Mic, Preset: c.Preset, Autotune: c.Autotune, Setup: c.Setup && c.Cable && has, Key: c.Key, Minor: c.Minor, Speed: c.Speed, Mon: !c.NoMon, MusVol: c.MusVol, Spot: c.Spot}
}

func (a *app) micSave(c micCfg) {
	b, _ := json.MarshalIndent(c, "", " ")
	tmp := a.micCfgPath() + ".tmp" // ตัวทำเสียงอ่านไฟล์นี้อยู่ ห้ามให้เห็นครึ่งไฟล์
	if os.WriteFile(tmp, b, 0644) == nil && os.Rename(tmp, a.micCfgPath()) != nil {
		_ = os.WriteFile(a.micCfgPath(), b, 0644)
	}
}

// ---------------------------------------------------------------- อุปกรณ์ --

// virtualDev อุปกรณ์เสมือนที่ไม่ใช่ไมค์/หูฟังจริง
var virtualDev = regexp.MustCompile(`(?i)VB-Audio|Voicemeeter|Voicemod|Steam Streaming|Virtual Audio`)

// cableOut ปลายสายฝั่งที่เกมเห็นเป็นไมค์
func cableOut() string { return micFind(cableOutName) }

// cableIn ปลายสายฝั่งที่เราส่งเสียงเข้า (ชื่อหน้าอาจเป็น CABLE Input หรือ Speakers)
func cableIn() string {
	for _, d := range audioList(0) {
		if strings.HasSuffix(d.name, "(VB-Audio Virtual Cable)") && !strings.Contains(strings.ToLower(d.name), "16ch") && !strings.Contains(strings.ToLower(d.name), "16 ch") {
			return d.id
		}
	}
	return ""
}

func realDevs(flow int) []string {
	var l []string
	for _, d := range audioList(flow) {
		if !virtualDev.MatchString(d.name) {
			l = append(l, d.name)
		}
	}
	return l
}

// micDefaultReal ไมค์หลักของ Windows ค้างที่อุปกรณ์เสมือน = เปลี่ยนกลับเป็นไมค์จริง
func micDefaultReal(c micCfg) {
	if !virtualDev.MatchString(winDefaultName(1)) {
		return
	}
	id := micFind(c.Mic)
	for _, d := range audioList(1) {
		if d.id == c.OldRec && !virtualDev.MatchString(d.name) {
			id = d.id
		}
	}
	if id != "" {
		_ = winSetDefaultID(id)
	}
}

// playDefaultReal ตัวติดตั้งสายเสียงเสมือน/Voicemeeter แย่งเป็นลำโพงหลัก = เสียงเงียบทั้งเครื่อง เปลี่ยนกลับเป็นหูฟังจริง
func playDefaultReal(c micCfg) {
	if !virtualDev.MatchString(winDefaultName(0)) {
		return
	}
	id := ""
	want := micPick(realDevs(0), c.Hp, "", hpGood, hpBad)
	for _, d := range audioList(0) {
		if virtualDev.MatchString(d.name) {
			continue
		}
		if d.id == c.OldPlay || (id == "" && (d.name == want || want == "")) {
			id = d.id
		}
	}
	if id != "" {
		_ = winSetDefaultID(id)
	}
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

// ---------------------------------------------------------------- bindings --

func (a *app) micAsync(op string, arg string, reqID int) bool {
	go func() {
		runtime.LockOSThread()
		var r micResult
		c := a.micLoad()
		switch op {
		case "info":
			r = a.micInfo()
		case "install":
			openURL("https://vb-audio.com/Cable/")
			r = a.micBase(c)
			r.Ok = true
		case "setup":
			r = a.micSetup(arg)
		case "preset":
			if _, ok := micPresets[arg]; ok {
				c.Preset = arg
				r = a.micSetTo(c)
			} else {
				r = micResult{Msg: "ไม่มีพรีเซ็ตนี้"}
			}
		case "autotune":
			c.Autotune = arg == "on"
			r = a.micSetTo(c)
		case "tune": // {"key":0..13,"minor":bool,"speed":0..2}
			_ = json.Unmarshal([]byte(arg), &struct {
				Key   *int  `json:"key"`
				Minor *bool `json:"minor"`
				Speed *int  `json:"speed"`
			}{&c.Key, &c.Minor, &c.Speed})
			r = a.micSetTo(c)
		case "monitor": // ได้ยินเสียงตัวเองในหูฟัง
			c.NoMon = arg != "on"
			r = a.micSetTo(c)
		case "music": // {"vol":dB,"spot":bool}
			_ = json.Unmarshal([]byte(arg), &struct {
				Vol  *float64 `json:"vol"`
				Spot *bool    `json:"spot"`
			}{&c.MusVol, &c.Spot})
			r = a.micSetTo(c)
		case "live":
			r = a.micBase(c)
			if l, ok := micLiveRead(); ok {
				r.Ok, r.Live = true, &l
			}
		case "undo":
			r = a.micUndo()
		case "karaoke":
			r = a.micKaraoke(arg)
		default:
			r = micResult{Msg: "ไม่รู้จักคำสั่ง"}
		}
		a.emitGpu(reqID, r)
	}()
	return true
}

func (a *app) micInfo() micResult {
	r := a.micBase(a.micLoad())
	r.Ok, r.Mics = true, realDevs(1)
	return r
}

// micSetup arg = JSON {"mic":""} (ว่าง = เลือกให้เอง)
func (a *app) micSetup(arg string) micResult {
	var want struct{ Mic string }
	_ = json.Unmarshal([]byte(arg), &want)
	c := a.micLoad()
	r := a.micBase(c)
	if cableIn() == "" {
		r.Need, r.Msg = "cable", "ยังไม่เจอ VB-CABLE ติดตั้งเสร็จแล้วรีสตาร์ทเครื่องหนึ่งรอบ"
		return r
	}
	mics := realDevs(1)
	r.Mics = mics
	if len(mics) == 0 {
		r.Msg = "ไม่เจอไมค์ เสียบแล้วกดใหม่"
		return r
	}
	def := winDefault(1)
	saved := want.Mic
	if saved == "" {
		saved = c.Mic
	}
	mic := micPick(mics, saved, def.name, micGood, micBad)
	if mic == "" {
		r.Need, r.Msg = "pick", "เลือกไมค์ให้หน่อย มีหลายตัวจนเดาไม่ถูก"
		return r
	}
	if !virtualDev.MatchString(def.name) {
		c.OldRec = def.id
	}
	if !c.Cable { // ครั้งแรกของระบบใหม่
		c.NoMon = true
		vmLeave()
	}
	playDefaultReal(c)
	c.Mic, c.Setup, c.Cable = mic, true, true
	r = a.micSetTo(c)
	r.Mics = mics
	return r
}

func (a *app) micSetTo(c micCfg) micResult {
	msg := a.micApply(c)
	r := a.micBase(a.micLoad())
	r.Ok, r.Msg = msg == "", msg
	return r
}

// micUndo คืนไมค์/ลำโพงหลักของ Windows ปิดตัวทำเสียง (ไม่ถอนไดรเวอร์)
func (a *app) micUndo() micResult {
	c := a.micLoad()
	c.Setup, c.Autotune = false, false
	a.micSave(c)
	for i := 0; i < 20 && mutexExists(micMutexName); i++ {
		time.Sleep(200 * time.Millisecond)
	}
	vmLeave()
	lhCleanup()
	micDefaultReal(c)
	playDefaultReal(c)
	r := a.micBase(c)
	r.Ok = true
	return r
}

// ---------------------------------------------------------------- ของรุ่นเก่า --

func startupDir() string {
	return filepath.Join(os.Getenv("APPDATA"), "Microsoft", "Windows", "Start Menu", "Programs", "Startup")
}

// vmLeave เก็บของที่รุ่น Voicemeeter ตั้งไว้: ไม่เปิดเองตอนเปิดเครื่อง, แอปที่ตั้งให้เสียงออก AUX (ตอนนี้จะเงียบ) คืนเป็นค่าปกติ · ไม่ถอน Voicemeeter
func vmLeave() {
	_ = os.Remove(filepath.Join(startupDir(), "Voicemeeter (Zan Mic).lnk"))
	aux := ""
	for _, d := range audioList(0) {
		if strings.HasPrefix(strings.ToLower(d.name), "voicemeeter aux input") {
			aux = strings.ToLower(d.id)
		}
	}
	if aux == "" {
		return
	}
	root := `Software\Microsoft\Multimedia\Audio\DefaultEndpoint`
	k, err := registry.OpenKey(registry.CURRENT_USER, root, registry.ENUMERATE_SUB_KEYS)
	if err != nil {
		return
	}
	defer k.Close()
	names, _ := k.ReadSubKeyNames(-1)
	for _, n := range names {
		s, err := registry.OpenKey(registry.CURRENT_USER, root+`\`+n, registry.QUERY_VALUE)
		if err != nil {
			continue
		}
		p, _, _ := s.GetStringValue("")
		d, _, _ := s.GetStringValue("000_000")
		s.Close()
		if !strings.Contains(strings.ToLower(d), aux) {
			continue
		}
		for _, pid := range pidsByName(filepath.Base(strings.ReplaceAll(p, "/", `\`))) {
			_, _ = appRoute([]uint32{pid}, "")
		}
		_ = registry.DeleteKey(registry.CURRENT_USER, root+`\`+n)
	}
}
