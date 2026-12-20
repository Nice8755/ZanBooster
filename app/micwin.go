//go:build windows

package main

// micwin.go: ลำโพง/ไมค์หลักของ Windows (Core Audio + IPolicyConfig) และแตกไฟล์ zip ให้ mic.go

import (
	"archive/zip"
	"errors"
	"io"
	"os"
	"path/filepath"
	"strings"
	"unsafe"

	"golang.org/x/sys/windows"
)

var (
	pCoTaskMemFree      = ole32.NewProc("CoTaskMemFree")
	pPropVariantClear   = ole32.NewProc("PropVariantClear")
	clsidMMDevEnum, _   = windows.GUIDFromString("{BCDE0395-E52F-467C-8E3D-C4579291692E}")
	iidMMDevEnum, _     = windows.GUIDFromString("{A95664D2-9614-4F35-A746-DE8DB63617E6}")
	clsidPolicyCfg, _   = windows.GUIDFromString("{870AF99C-171D-4F9E-AF0D-E63DF40C2BC9}")
	iidPolicyCfg, _     = windows.GUIDFromString("{F8679F50-850A-41CF-9C72-430F290290C8}")
	fmtidDevFriendly, _ = windows.GUIDFromString("{A45C254E-DF1C-4EFD-8020-67D146A850E0}")
)

type propKey struct {
	fmtid windows.GUID
	pid   uint32
}

type propVar struct {
	vt         uint16
	r1, r2, r3 uint16
	val        *uint16
	pad        uintptr
}

type audioDev struct{ id, name string }

// withCOM เรียก f พร้อม COM ที่เปิดแล้ว (เธรดต้องถูกล็อกโดยผู้เรียก)
func withCOM(f func() error) error {
	if r, _, _ := pCoInitializeEx.Call(0, 0x2); r == 0 || r == 1 {
		defer pCoUninitialize.Call()
	}
	return f()
}

func mmEnum() (*comObj, error) {
	var e *comObj
	if r, _, _ := pCoCreateInstance.Call(uintptr(unsafe.Pointer(&clsidMMDevEnum)), 0, 23, uintptr(unsafe.Pointer(&iidMMDevEnum)), uintptr(unsafe.Pointer(&e))); r != 0 || e == nil {
		return nil, errors.New("MMDeviceEnumerator")
	}
	return e, nil
}

func devInfo(d *comObj) audioDev {
	var out audioDev
	var pid *uint16
	if d.call(5, uintptr(unsafe.Pointer(&pid))) == 0 && pid != nil {
		out.id = windows.UTF16PtrToString(pid)
		pCoTaskMemFree.Call(uintptr(unsafe.Pointer(pid)))
	}
	var st *comObj
	if d.call(4, 0 /* STGM_READ */, uintptr(unsafe.Pointer(&st))) == 0 && st != nil {
		k := propKey{fmtidDevFriendly, 14}
		var v propVar
		if st.call(5, uintptr(unsafe.Pointer(&k)), uintptr(unsafe.Pointer(&v))) == 0 && v.vt == 31 /* VT_LPWSTR */ && v.val != nil {
			out.name = windows.UTF16PtrToString(v.val)
		}
		pPropVariantClear.Call(uintptr(unsafe.Pointer(&v)))
		st.call(2)
	}
	return out
}

// flow 0 = ลำโพง (render), 1 = ไมค์ (capture)
func audioList(flow int) []audioDev {
	var l []audioDev
	_ = withCOM(func() error {
		e, err := mmEnum()
		if err != nil {
			return err
		}
		defer e.call(2)
		var col *comObj
		if e.call(3, uintptr(flow), 1 /* ACTIVE */, uintptr(unsafe.Pointer(&col))) != 0 || col == nil {
			return errors.New("EnumAudioEndpoints")
		}
		defer col.call(2)
		var n uint32
		col.call(3, uintptr(unsafe.Pointer(&n)))
		for i := uint32(0); i < n; i++ {
			var d *comObj
			if col.call(4, uintptr(i), uintptr(unsafe.Pointer(&d))) == 0 && d != nil {
				l = append(l, devInfo(d))
				d.call(2)
			}
		}
		return nil
	})
	return l
}

func winDefault(flow int) audioDev {
	var out audioDev
	_ = withCOM(func() error {
		e, err := mmEnum()
		if err != nil {
			return err
		}
		defer e.call(2)
		var d *comObj
		if e.call(4, uintptr(flow), 0 /* eConsole */, uintptr(unsafe.Pointer(&d))) == 0 && d != nil {
			out = devInfo(d)
			d.call(2)
		}
		return nil
	})
	return out
}

func winDefaultName(flow int) string { return winDefault(flow).name }
func winDefaultID(flow int) string   { return winDefault(flow).id }

func winSetDefaultID(id string) error {
	if id == "" {
		return errors.New("no id")
	}
	return withCOM(func() error {
		var pc *comObj
		if r, _, _ := pCoCreateInstance.Call(uintptr(unsafe.Pointer(&clsidPolicyCfg)), 0, 1, uintptr(unsafe.Pointer(&iidPolicyCfg)), uintptr(unsafe.Pointer(&pc))); r != 0 || pc == nil {
			return errors.New("PolicyConfig")
		}
		defer pc.call(2)
		var bad error
		for role := 0; role < 3; role++ { // console, multimedia, communications
			if pc.call(13, wstr(id), uintptr(role)) != 0 {
				bad = errors.New("SetDefaultEndpoint")
			}
		}
		return bad
	})
}

// winSetDefaultByName หาอุปกรณ์ที่ชื่อขึ้นต้นด้วย prefix แล้วตั้งเป็นค่าหลัก
func winSetDefaultByName(flow int, prefix string) error {
	p := strings.ToLower(prefix)
	for _, d := range audioList(flow) {
		if strings.HasPrefix(strings.ToLower(d.name), p) {
			return winSetDefaultID(d.id)
		}
	}
	return errors.New("not found: " + prefix)
}

func unzipTo(zipPath, dir string) error {
	zr, err := zip.OpenReader(zipPath)
	if err != nil {
		return err
	}
	defer zr.Close()
	root, _ := filepath.Abs(dir)
	for _, f := range zr.File {
		dst := filepath.Join(root, f.Name)
		if !strings.HasPrefix(dst, root+string(os.PathSeparator)) {
			continue // กันชื่อไฟล์ที่พาออกนอกโฟลเดอร์
		}
		if f.FileInfo().IsDir() {
			_ = os.MkdirAll(dst, 0755)
			continue
		}
		_ = os.MkdirAll(filepath.Dir(dst), 0755)
		rc, err := f.Open()
		if err != nil {
			return err
		}
		w, err := os.Create(dst)
		if err != nil {
			rc.Close()
			return err
		}
		_, err = io.Copy(w, rc)
		w.Close()
		rc.Close()
		if err != nil {
			return err
		}
	}
	return nil
}

// ---- เสียงแยกแอป (4.21.22): ตั้งให้แอปหนึ่งส่งเสียงออกอุปกรณ์ที่กำหนด แบบเดียวกับ Volume mixer ของ Windows
// ใช้ Windows.Media.Internal.AudioPolicyConfig (ไม่มีเอกสารทางการ, IID ต่างกันตามรุ่น Windows) ใช้ไม่ได้ = คืน error ให้ผู้ใช้ตั้งเอง

var (
	combase                 = windows.NewLazySystemDLL("combase.dll")
	pWindowsCreateString    = combase.NewProc("WindowsCreateString")
	pWindowsDeleteString    = combase.NewProc("WindowsDeleteString")
	pRoGetActivationFactory = combase.NewProc("RoGetActivationFactory")
	iidAudioPolicyNew, _    = windows.GUIDFromString("{AB3D4648-E242-459F-B02F-541C70306324}") // Windows 10 21H2+ / 11
	iidAudioPolicyOld, _    = windows.GUIDFromString("{2A59116D-6C4F-45E0-A74F-707E3FEF9258}") // Windows 10 ก่อน 21H2
)

func hstr(s string) (uintptr, error) {
	u, _ := windows.UTF16FromString(s)
	var h uintptr
	if r, _, _ := pWindowsCreateString.Call(uintptr(unsafe.Pointer(&u[0])), uintptr(len(u)-1), uintptr(unsafe.Pointer(&h))); r != 0 {
		return 0, errors.New("WindowsCreateString")
	}
	return h, nil
}

// appRoute ตั้งให้ทุกโปรเซสในรายการ pids เล่นเสียงออก devID (render) ทั้ง console และ multimedia
func appRoute(pids []uint32, devID string) (int, error) {
	if err := combase.Load(); err != nil {
		return 0, err
	}
	n := 0
	err := withCOM(func() error {
		cls, err := hstr("Windows.Media.Internal.AudioPolicyConfig")
		if err != nil {
			return err
		}
		defer pWindowsDeleteString.Call(cls)
		var f *comObj
		for _, iid := range []*windows.GUID{&iidAudioPolicyNew, &iidAudioPolicyOld} {
			if r, _, _ := pRoGetActivationFactory.Call(cls, uintptr(unsafe.Pointer(iid)), uintptr(unsafe.Pointer(&f))); r == 0 && f != nil {
				break
			}
			f = nil
		}
		if f == nil {
			return errors.New("Windows รุ่นนี้ไม่ให้ตั้งเสียงแยกแอปจากโปรแกรม")
		}
		defer f.call(2)
		full := `\\?\SWD#MMDEVAPI#` + devID + `#{e6327cad-dcec-4949-ae8a-991e976a79d2}`
		var h uintptr // ว่าง = คืนค่าเริ่มต้นของ Windows
		if devID != "" {
			h, err = hstr(full)
		}
		if err != nil {
			return err
		}
		defer pWindowsDeleteString.Call(h)
		for _, pid := range pids {
			ok := true
			for role := 0; role < 2; role++ { // eConsole, eMultimedia
				// 25 = SetPersistedDefaultAudioEndpoint(pid, flow=eRender, role, deviceId)
				if f.call(25, uintptr(pid), 0, uintptr(role), h) != 0 {
					ok = false
				}
			}
			if ok {
				n++
			}
		}
		if n == 0 {
			return errors.New("ตั้งเสียงแยกแอปไม่สำเร็จ")
		}
		return nil
	})
	return n, err
}

func pidsByName(exe string) []uint32 {
	var out []uint32
	snap, err := windows.CreateToolhelp32Snapshot(windows.TH32CS_SNAPPROCESS, 0)
	if err != nil {
		return out
	}
	defer windows.CloseHandle(snap)
	var e windows.ProcessEntry32
	e.Size = uint32(unsafe.Sizeof(e))
	for err = windows.Process32First(snap, &e); err == nil; err = windows.Process32Next(snap, &e) {
		if strings.EqualFold(windows.UTF16ToString(e.ExeFile[:]), exe) {
			out = append(out, e.ProcessID)
		}
	}
	return out
}
