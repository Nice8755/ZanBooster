//go:build windows

package main

// gamedetect.go (4.20.14): หาเกมที่กำลังเล่น ไม่ล็อกแค่ FiveM
// 1) FiveM (ตัวเดิม)  2) เกมดังที่รู้ชื่อไฟล์  3) โปรแกรมเต็มจอที่อยู่ในโฟลเดอร์เกม (Steam / Epic / Riot / Xbox / Ubisoft / EA / GOG / Battle.net)
// อ่านอย่างเดียว ไม่แตะไฟล์หรือหน่วยความจำของเกม

import (
	"path/filepath"
	"regexp"
	"strings"
	"sync"
	"unsafe"

	"golang.org/x/sys/windows"
)

var knownGames = map[string]string{
	"valorant-win64-shipping.exe": "VALORANT", "cs2.exe": "Counter-Strike 2", "r5apex.exe": "Apex Legends", "r5apex_dx12.exe": "Apex Legends",
	"fortniteclient-win64-shipping.exe": "Fortnite", "gta5.exe": "GTA V", "gta5_enhanced.exe": "GTA V Enhanced", "rdr2.exe": "Red Dead Redemption 2",
	"robloxplayerbeta.exe": "Roblox", "league of legends.exe": "League of Legends", "dota2.exe": "Dota 2", "overwatch.exe": "Overwatch 2",
	"cod.exe": "Call of Duty", "tslgame.exe": "PUBG", "rustclient.exe": "Rust", "escapefromtarkov.exe": "Escape from Tarkov",
	"eldenring.exe": "Elden Ring", "genshinimpact.exe": "Genshin Impact", "zenlesszonezero.exe": "Zenless Zone Zero", "starrail.exe": "Honkai: Star Rail",
	"marvel-win64-shipping.exe": "Marvel Rivals", "rainbowsix.exe": "Rainbow Six Siege", "rainbowsix_vulkan.exe": "Rainbow Six Siege",
	"rocketleague.exe": "Rocket League", "destiny2.exe": "Destiny 2", "deltaforceclient-win64-shipping.exe": "Delta Force",
	"minecraft.windows.exe": "Minecraft", "bf2042.exe": "Battlefield 2042", "ragemp_v.exe": "RAGE:MP", "altv.exe": "alt:V",
	"wutheringwaves-win64-shipping.exe": "Wuthering Waves", "naraka.exe": "NARAKA", "pointblank.exe": "Point Blank", "rov.exe": "RoV",
	// 4.20.58 เพิ่มเกม + โปรแกรมจำลองมือถือ (Free Fire / PUBG Mobile / ROV บนคอม)
	"lostark.exe": "Lost Ark", "blackdesert64.exe": "Black Desert", "warframe.x64.exe": "Warframe", "discovery.exe": "THE FINALS",
	"pathofexile_x64.exe": "Path of Exile", "helldivers2.exe": "HELLDIVERS 2", "palworld-win64-shipping.exe": "Palworld",
	"cyberpunk2077.exe": "Cyberpunk 2077", "bg3.exe": "Baldur's Gate 3", "bg3_dx11.exe": "Baldur's Gate 3", "witcher3.exe": "The Witcher 3",
	"stalker2-win64-shipping.exe": "S.T.A.L.K.E.R. 2", "hd-player.exe": "BlueStacks", "androidemulatorex.exe": "GameLoop",
	"dnplayer.exe": "LDPlayer", "mumuplayer.exe": "MuMu Player", "mumunxdevice.exe": "MuMu Player",
}

var (
	gameDirRx       = regexp.MustCompile(`(?i)\\(steamapps\\common|epic games|riot games|xboxgames|ubisoft game launcher\\games|ea games|gog galaxy\\games|battle\.net|games)\\`)
	notGameRx       = regexp.MustCompile(`(?i)launch|crash|anticheat|easyanticheat|battleye|setup|unins|update|redist|helper|service|report|steamwebhelper|cefsubprocess|overlay|^steam\.exe$|^battle\.net\.exe$`)
	// 4.20.58 โปรแกรมทั่วไปที่ชอบเปิดเต็มจอ (ดูหนัง/เว็บ/งาน) ไม่ใช่เกม
	notAppRx = regexp.MustCompile(`(?i)^(chrome|msedge|firefox|opera|opera_gx|brave|vivaldi|whale|iexplore|vlc|potplayer.*|mpc-h[ct].*|mpv|wmplayer|video\.ui|microsoft\.media\.player|photos|powerpnt|winword|excel|acrobat|acrord32|obs64|obs32|discord|spotify|zanbooster|explorer|applicationframehost|searchhost|searchapp|shellexperiencehost|startmenuexperiencehost|lockapp|textinputhost|teams|ms-teams|zoom|code|devenv|mstsc|vmware|virtualbox.*|parsecd|moonlight|anydesk|teamviewer|line|telegram|whatsapp|netflix|notepad|cmd|powershell|windowsterminal|taskmgr)\.exe$`)
	// โฟลเดอร์/ไฟล์ที่บอกว่าเป็นเกม (Unreal / Unity) ถึงไม่ได้ลงในโฟลเดอร์เกมของ launcher
	engineRx = regexp.MustCompile(`(?i)\\binaries\\win64\\|-win64-shipping\.exe$|\\game[s]?\\|\\garena\\|\\steamlibrary\\`)
	pGetWindowRect  = user32.NewProc("GetWindowRect")
	pMonitorFromWin = user32.NewProc("MonitorFromWindow")
	pGetMonitorInfo = user32.NewProc("GetMonitorInfoW")
	otherGame       struct {
		sync.Mutex
		pid        uint32
		exe, title string
	}
)

func procImagePath(pid uint32) string {
	h, err := windows.OpenProcess(windows.PROCESS_QUERY_LIMITED_INFORMATION, false, pid)
	if err != nil {
		return ""
	}
	defer windows.CloseHandle(h)
	buf := make([]uint16, 1024)
	n := uint32(len(buf))
	if windows.QueryFullProcessImageName(h, 0, &buf[0], &n) != nil {
		return ""
	}
	return windows.UTF16ToString(buf[:n])
}

// หน้าต่างเต็มจอ (ทั้งแบบเต็มจอจริงและแบบไร้ขอบ)
func windowFullscreen(hwnd uintptr) bool {
	var wr, mi [10]int32 // RECT = 4 int32 · MONITORINFO = cbSize + rcMonitor + rcWork + dwFlags
	if r, _, _ := pGetWindowRect.Call(hwnd, uintptr(unsafe.Pointer(&wr[0]))); r == 0 {
		return false
	}
	mon, _, _ := pMonitorFromWin.Call(hwnd, 2) // MONITOR_DEFAULTTONEAREST
	mi[0] = 40
	if r, _, _ := pGetMonitorInfo.Call(mon, uintptr(unsafe.Pointer(&mi[0]))); r == 0 {
		return false
	}
	return wr[0] <= mi[1] && wr[1] <= mi[2] && wr[2] >= mi[3] && wr[3] >= mi[4]
}

// playingGame: (pid, ชื่อเกม, เป็น FiveM ไหม) · all = false → หาแค่ FiveM
func playingGame(all bool) (uint32, string, bool) {
	if p, n := gtaProcess(); p != 0 {
		return p, n, true
	}
	if !all {
		return 0, "", false
	}
	snap, err := windows.CreateToolhelp32Snapshot(windows.TH32CS_SNAPPROCESS, 0)
	if err != nil {
		return 0, "", false
	}
	defer windows.CloseHandle(snap)
	procs := map[uint32]string{}
	var pe windows.ProcessEntry32
	pe.Size = uint32(unsafe.Sizeof(pe))
	var kPid uint32
	var kName string
	for err := windows.Process32First(snap, &pe); err == nil; err = windows.Process32Next(snap, &pe) {
		l := strings.ToLower(windows.UTF16ToString(pe.ExeFile[:]))
		procs[pe.ProcessID] = l
		if t, ok := knownGames[l]; ok && kPid == 0 {
			kPid, kName = pe.ProcessID, t
		}
	}
	otherGame.Lock()
	defer otherGame.Unlock()
	if otherGame.pid != 0 && procs[otherGame.pid] == otherGame.exe { // ยังเล่นเกมเดิมอยู่ (สลับมาหน้าอื่นก็ยังนับ)
		return otherGame.pid, otherGame.title, false
	}
	otherGame.pid = 0
	if kPid != 0 {
		return kPid, kName, false
	}
	fg := windows.GetForegroundWindow()
	if fg == 0 {
		return 0, "", false
	}
	var pid uint32
	windows.GetWindowThreadProcessId(fg, &pid)
	exe := procs[pid]
	if pid == 0 || exe == "" || notGameRx.MatchString(exe) || !windowFullscreen(uintptr(fg)) {
		return 0, "", false
	}
	path := procImagePath(pid)
	if path == "" || notAppRx.MatchString(exe) || strings.Contains(strings.ToLower(path), `\windows\`) {
		return 0, "", false
	}
	// 4.20.58 เดิมนับเฉพาะเกมในโฟลเดอร์ของ Steam/Epic/Riot → ตอนนี้รวมเกม Unreal/Unity และโฟลเดอร์ชื่อ Game(s)/Garena ด้วย
	if !gameDirRx.MatchString(path) && !engineRx.MatchString(path) && !fileExists(filepath.Join(filepath.Dir(path), "UnityPlayer.dll")) {
		return 0, "", false
	}
	title := strings.TrimSuffix(filepath.Base(path), filepath.Ext(path))
	title = strings.TrimSuffix(strings.TrimSuffix(title, "-Win64-Shipping"), "_x64")
	otherGame.pid, otherGame.exe, otherGame.title = pid, exe, title
	return pid, title, false
}
