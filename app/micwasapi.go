//go:build windows

package main

// micwasapi.go (4.21.28): รับไมค์ / ส่งเข้าสายเสียงเสมือน / ส่งเข้าหูฟัง / ดักเสียงเฉพาะแอป ด้วย WASAPI ตรง ๆ
// เหตุที่ไม่ผ่าน Voicemeeter: ตัวนั้นทำงานทีละ 22 ms ปรับไม่ลง (วัดในเครื่องเจ้าของ)

import (
	"errors"
	"fmt"
	"math"
	"runtime"
	"sync"
	"sync/atomic"
	"syscall"
	"time"
	"unsafe"

	"golang.org/x/sys/windows"
)

const wsRate = 48000

var (
	iidAudioClient, _  = windows.GUIDFromString("{1CB9AD4C-DBFA-4C32-B178-C2F568A703B2}")
	iidAudioClient3, _ = windows.GUIDFromString("{7ED4EE07-8E67-4CD4-8C1A-2B7A5987AD42}")
	iidCaptureCl, _    = windows.GUIDFromString("{C8ADBD64-E71E-48A0-A4DE-185C395CD317}")
	iidRenderCl, _     = windows.GUIDFromString("{F294ACFC-3146-4483-A7BF-ADDCA7C260E2}")
	iidUnknown, _      = windows.GUIDFromString("{00000000-0000-0000-C000-000000000046}")
	iidAgile, _        = windows.GUIDFromString("{94EA2B94-E9CC-49E0-C0FF-EE64CA8F5B90}")
	iidActDone, _      = windows.GUIDFromString("{41D949AB-9862-444A-80F6-C261334DA5EB}")
	pActivateAudio     = windows.NewLazySystemDLL("mmdevapi.dll").NewProc("ActivateAudioInterfaceAsync")
	pAvSetMm           = windows.NewLazySystemDLL("avrt.dll").NewProc("AvSetMmThreadCharacteristicsW")
)

// เสียงสเตอริโอ float 48k ทุกช่องทาง
type wsFormat struct {
	tag, ch            uint16
	rate, bps          uint32
	align, bits, extra uint16
}

var wsFmt = wsFormat{3, 2, wsRate, wsRate * 8, 8, 32, 0}

// audioThread ให้ Windows ถือว่าเธรดนี้เป็นงานเสียง
func audioThread() func() {
	runtime.LockOSThread()
	pCoInitializeEx.Call(0, 0)
	var idx uint32
	n, _ := windows.UTF16PtrFromString("Pro Audio")
	pAvSetMm.Call(uintptr(unsafe.Pointer(n)), uintptr(unsafe.Pointer(&idx)))
	return func() { pCoUninitialize.Call() }
}

func hrErr(what string, r uintptr) error {
	if int32(r) >= 0 {
		return nil
	}
	return fmt.Errorf("%s %08X", what, uint32(r))
}

// ---------------------------------------------------------------- ที่พักเสียง --

// ring พักเสียงระหว่างสองอุปกรณ์ที่นาฬิกาไม่ตรงกัน: อ่านเร็ว/ช้าขึ้นไม่เกิน 0.4% ให้ค้างอยู่เท่าที่ต้องใช้
type ring struct {
	mu     sync.Mutex
	b      [][2]float32
	w      int64
	r      float64
	on     bool
	chunk  float64 // ก้อนที่เข้ามาทีละเท่าไหร่
	low    float64 // ระดับต่ำสุดของช่วงนี้ (ก่อนก้อนใหม่มา) = ดีเลย์ที่เผื่อไว้จริง
	n      int
	err    float64
	rate   float64
	target float64
	base   float64
	calm   int
	fixed  bool // เป้าคงที่ (เพลง: หน่วงให้ตรงเสียงร้อง)
	miss   int
}

func newRing(target float64, fixed bool) *ring {
	return &ring{b: make([][2]float32, 1<<15), target: target, base: target, rate: 1, low: 1e9, fixed: fixed}
}

func (q *ring) push(l, r []float32) {
	q.mu.Lock()
	q.chunk = math.Max(q.chunk*.999, float64(len(l)))
	for i := range l {
		q.b[q.w&int64(len(q.b)-1)] = [2]float32{l[i], r[i]}
		q.w++
	}
	q.mu.Unlock()
}

// pull เติม l/r ให้เต็ม คืน false ถ้าไม่มีเสียงเลย
func (q *ring) pull(l, r []float32) bool {
	q.mu.Lock()
	defer q.mu.Unlock()
	n := float64(len(l))
	fill := float64(q.w) - q.r
	if over := q.target + 2*q.chunk + n + wsRate/50; q.on && fill > over { // ค้างเยอะผิดปกติ (เครื่องสะดุด) ตัดทิ้ง
		q.r = float64(q.w) - q.target - q.chunk - n
		fill = q.target + q.chunk + n
	}
	if !q.on {
		if fill < q.target+q.chunk+n || q.chunk == 0 {
			for i := range l {
				l[i], r[i] = 0, 0
			}
			return false
		}
		q.r = float64(q.w) - q.target - q.chunk - n
		q.on, q.low, q.n, q.rate = true, 1e9, 0, 1
	}
	m := int64(len(q.b) - 1)
	for i := range l {
		k := int64(math.Floor(q.r))
		if k+3 > q.w { // ขาด: เงียบแล้วตั้งต้นใหม่ ครั้งหน้าเผื่อเพิ่ม
			q.on = false
			q.miss++
			if !q.fixed && q.target < wsRate/50 {
				q.target += 48
			}
			q.calm = 0
			for ; i < len(l); i++ {
				l[i], r[i] = 0, 0
			}
			return true
		}
		f := float32(q.r - float64(k))
		p0, p1, p2, p3 := q.b[(k-1)&m], q.b[k&m], q.b[(k+1)&m], q.b[(k+2)&m]
		l[i] = herm(p0[0], p1[0], p2[0], p3[0], f)
		r[i] = herm(p0[1], p1[1], p2[1], p3[1], f)
		q.r += q.rate
	}
	if v := float64(q.w) - q.r; v < q.low {
		q.low = v
	}
	q.n += len(l)
	if q.n >= wsRate/4 {
		e := q.low - q.target
		q.err += (e - q.err) * .5
		q.rate = 1 + math.Max(-.004, math.Min(.004, q.err/wsRate*.8))
		q.low, q.n = 1e9, 0
		if q.calm++; !q.fixed && q.calm > 240 && q.target > q.base { // นิ่ง 1 นาที ลองลดดีเลย์
			q.target -= 24
			q.calm = 0
		}
	}
	return true
}

func (q *ring) ms() float64 {
	q.mu.Lock()
	defer q.mu.Unlock()
	return (float64(q.w) - q.r) / wsRate * 1000
}

func herm(a, b, c, d, t float32) float32 {
	c1 := .5 * (c - a)
	c2 := a - 2.5*b + 2*c - .5*d
	c3 := .5*(d-a) + 1.5*(b-c)
	return ((c3*t+c2)*t+c1)*t + b
}

// ---------------------------------------------------------------- อุปกรณ์ --

func mmDevice(id string) (*comObj, error) {
	e, err := mmEnum()
	if err != nil {
		return nil, err
	}
	defer e.call(2)
	var d *comObj
	if id == "" {
		e.call(4, 0, 0, uintptr(unsafe.Pointer(&d)))
	} else {
		e.call(5, wstr(id), uintptr(unsafe.Pointer(&d)))
	}
	if d == nil {
		return nil, errors.New("ไม่เจออุปกรณ์เสียง")
	}
	return d, nil
}

type wsStream struct {
	c, s *comObj
	ev   windows.Handle
	buf  uint32
	per  float64 // ms
	on   bool    // เริ่มเล่นแล้ว
	excl bool    // ถืออุปกรณ์คนเดียว: 16 บิต เขียนเต็มบัฟเฟอร์ทุกรอบ
}

func (w *wsStream) close() {
	if w == nil {
		return
	}
	if w.c != nil {
		w.c.call(11)
	}
	if w.s != nil {
		w.s.call(2)
	}
	if w.c != nil {
		w.c.call(2)
	}
	if w.ev != 0 {
		windows.CloseHandle(w.ev)
	}
}

const (
	wsEvent   = 0x00040000
	wsConvert = 0x80000000 | 0x08000000 // AUTOCONVERTPCM | SRC_DEFAULT_QUALITY
	wsLoop    = 0x00020000
)

func (w *wsStream) finish(svc *windows.GUID) error {
	w.ev, _ = windows.CreateEvent(nil, 0, 0, nil)
	if err := hrErr("SetEventHandle", w.c.call(13, uintptr(w.ev))); err != nil {
		return err
	}
	w.c.call(4, uintptr(unsafe.Pointer(&w.buf)))
	if err := hrErr("GetService", w.c.call(14, uintptr(unsafe.Pointer(svc)), uintptr(unsafe.Pointer(&w.s)))); err != nil {
		return err
	}
	return nil
}

// wsOpen flow 0 = ส่งออก 1 = รับเข้า · ขอจังหวะสั้นที่สุดที่ไดรเวอร์ให้ (IAudioClient3) ไม่ได้ = จังหวะปกติ 10 ms
func wsOpen(id string, flow int) (*wsStream, error) {
	svc := &iidRenderCl
	if flow == 1 {
		svc = &iidCaptureCl
	}
	d, err := mmDevice(id)
	if err != nil {
		return nil, err
	}
	defer d.call(2)
	w := &wsStream{}
	if d.call(3, uintptr(unsafe.Pointer(&iidAudioClient3)), 23, 0, uintptr(unsafe.Pointer(&w.c))) == 0 && w.c != nil {
		var def, fund, min, max uint32
		f := uintptr(unsafe.Pointer(&wsFmt))
		if w.c.call(18, f, uintptr(unsafe.Pointer(&def)), uintptr(unsafe.Pointer(&fund)), uintptr(unsafe.Pointer(&min)), uintptr(unsafe.Pointer(&max))) == 0 && min > 0 && min < def &&
			w.c.call(20, wsEvent, uintptr(min), f, 0) == 0 {
			w.per = float64(min) * 1000 / wsRate
			if err := w.finish(svc); err == nil {
				return w, nil
			}
		}
		w.close()
		w = &wsStream{}
	}
	if err := hrErr("Activate", d.call(3, uintptr(unsafe.Pointer(&iidAudioClient)), 23, 0, uintptr(unsafe.Pointer(&w.c)))); err != nil {
		return nil, err
	}
	var def, min int64
	w.c.call(9, uintptr(unsafe.Pointer(&def)), uintptr(unsafe.Pointer(&min)))
	w.per = float64(def) / 1e4
	if err := hrErr("Initialize", w.c.call(3, 0, wsEvent|wsConvert, 0, 0, uintptr(unsafe.Pointer(&wsFmt)), 0)); err != nil {
		w.close()
		return nil, err
	}
	if err := w.finish(svc); err != nil {
		w.close()
		return nil, err
	}
	return w, nil
}

// wsOpenExcl ส่งออกแบบถืออุปกรณ์คนเดียว ข้ามตัวผสมเสียงของ Windows
// วัดกับ VB-CABLE: แบบปกติ 75-145 ms ไม่นิ่ง, แบบนี้ 38-51 ms (ผ่าน Voicemeeter 214 ms)
func wsOpenExcl(id string) (*wsStream, error) {
	d, err := mmDevice(id)
	if err != nil {
		return nil, err
	}
	defer d.call(2)
	w := &wsStream{excl: true}
	if err := hrErr("Activate", d.call(3, uintptr(unsafe.Pointer(&iidAudioClient)), 23, 0, uintptr(unsafe.Pointer(&w.c)))); err != nil {
		return nil, err
	}
	f := wsFormat{1, 2, wsRate, wsRate * 4, 4, 16, 0}
	per := uintptr(30000) // 3 ms
	if err := hrErr("Initialize", w.c.call(3, 1, wsEvent, per, per, uintptr(unsafe.Pointer(&f)), 0)); err != nil {
		w.close()
		return nil, err
	}
	if err := w.finish(&iidRenderCl); err != nil {
		w.close()
		return nil, err
	}
	w.per = float64(w.buf) * 1000 / wsRate
	return w, nil
}

// read อ่านทุกก้อนที่รออยู่ ส่งให้ f · qpc = เวลาของตัวอย่างแรก (100 ns)
func (w *wsStream) read(sl, sr []float32, f func(l, r []float32, qpc uint64)) error {
	for {
		var n, fl uint32
		var p unsafe.Pointer
		var pos, qpc uint64
		r := w.s.call(3, uintptr(unsafe.Pointer(&p)), uintptr(unsafe.Pointer(&n)), uintptr(unsafe.Pointer(&fl)), uintptr(unsafe.Pointer(&pos)), uintptr(unsafe.Pointer(&qpc)))
		if err := hrErr("GetBuffer", r); err != nil {
			return err
		}
		if n == 0 || p == nil {
			return nil
		}
		for at := 0; at < int(n); {
			k := int(n) - at
			if k > len(sl) {
				k = len(sl)
			}
			if fl&2 != 0 { // เงียบ
				clear(sl[:k])
				clear(sr[:k])
			} else {
				b := unsafe.Slice((*[2]float32)(p), int(n))[at : at+k]
				for i := range b {
					sl[i], sr[i] = b[i][0], b[i][1]
				}
			}
			f(sl[:k], sr[:k], qpc+uint64(at)*10000000/wsRate)
			at += k
		}
		w.s.call(4, uintptr(n))
	}
}

// ---------------------------------------------------------------- ส่งออก --

// wsOut เธรดส่งเสียงจาก q ออกอุปกรณ์ · id ฟังก์ชัน = อ่านใหม่ทุกครั้งที่เปิด (หูฟังหลักเปลี่ยนได้)
func pcm16(x float32) int16 {
	return int16(math.Max(-1, math.Min(1, float64(x))) * 32767)
}

type wsOut struct {
	q    *ring
	excl bool
	tail func() string // ปลายสายเสมือน: ถือไว้ตลอดและเลือกจังหวะที่ดีเลย์ต่ำสุด
	cab  atomic.Uint64 // float64 ms ที่วัดได้ในสาย
	stop atomic.Bool
	ok   atomic.Bool
	per  atomic.Uint64 // float64 ms
	err  atomic.Value
	done chan struct{}
	hold *wsStream
}

func newOut(q *ring, excl bool, id, tail func() string) *wsOut {
	o := &wsOut{q: q, excl: excl, tail: tail, done: make(chan struct{})}
	go func() {
		defer close(o.done)
		defer audioThread()()
		defer func() { o.hold.close() }()
		for !o.stop.Load() {
			err := o.run(id)
			o.ok.Store(false)
			if err != nil {
				o.err.Store(err.Error())
			}
			for i := 0; i < 10 && !o.stop.Load(); i++ {
				time.Sleep(100 * time.Millisecond)
			}
		}
	}()
	return o
}

func (o *wsOut) close() {
	if o == nil {
		return
	}
	o.stop.Store(true)
	<-o.done
}

// openCable เปิดสายเสียงเสมือนให้ดีเลย์ต่ำสุด (วัดบนเครื่องเจ้าของ 4.21.29)
// VB-CABLE ได้ดีเลย์สุ่มใหม่ทุกครั้งที่เปิด (24-35 ms แล้วคงที่ตลอดรอบนั้น) และทุกครั้งที่มีโปรแกรมเปิดไมค์ CABLE Output ใหม่ จะค้างเพิ่มทีละ ~10 ms ถึง 90
// จึงถือปลายสายไว้เองตลอด (โปรแกรมอื่นเปิดปิดแล้วไม่ขยับ) แล้วเปิดต้นสายซ้ำจนได้จังหวะที่ดี วัดด้วยสัญญาณเบามาก (-44 dB) ก่อนเริ่มส่งเสียงจริง
func (o *wsOut) openCable(id string) (*wsStream, error) {
	if o.hold != nil && o.hold.c.call(4, uintptr(unsafe.Pointer(&o.hold.buf))) != 0 { // อุปกรณ์หลุดไปแล้ว
		o.hold.close()
		o.hold = nil
	}
	if o.hold == nil && o.tail != nil {
		if t := o.tail(); t != "" {
			if h, err := wsOpen(t, 1); err == nil {
				h.c.call(10)
				o.hold = h
			}
		}
	}
	best := 1e9
	for try := 0; ; try++ {
		w, err := wsOpenExcl(id)
		if err != nil || o.hold == nil || o.stop.Load() {
			return w, err
		}
		ms, err := cableProbe(w, o.hold)
		if err != nil {
			w.close()
			return nil, err
		}
		o.cab.Store(math.Float64bits(ms))
		best = math.Min(best, ms)
		// วัดไม่ได้ = 0 ใช้เลย · เครื่องที่พื้นสูงกว่านี้: ลองพอแล้วเอาค่าที่ใกล้ดีที่สุดที่เคยได้
		if ms <= 25.5+float64(try*try)/40 || (try >= 8 && ms <= best+1.5) || try >= 20 {
			w.on = true
			return w, nil
		}
		w.close()
	}
}

// qpcMs นาฬิกาเดียวกับที่ WASAPI ใช้บอกเวลาของเสียง
func qpcMs() float64 {
	var c, f int64
	pQPC.Call(uintptr(unsafe.Pointer(&c)))
	pQPF.Call(uintptr(unsafe.Pointer(&f)))
	return float64(c) * 1000 / float64(f)
}

// cableProbe เริ่มเล่น w แล้ววัดว่ากี่ ms ถึงโผล่ที่ h (เทียบนาฬิกาของอุปกรณ์ ไม่ใช่เวลาที่เราอ่าน ไม่งั้นแกว่ง 10 ms) · 0 = ไม่เจอสัญญาณ
func cableProbe(w, h *wsStream) (float64, error) {
	var l, r [1024]float32
	_ = h.read(l[:], r[:], func(a, b []float32, _ uint64) {}) // ทิ้งของค้าง
	ev := []windows.Handle{w.ev, h.ev}
	var at, sum float64
	got := 0
	n, wait := 0, false
	put := func() error {
		var p unsafe.Pointer
		if err := hrErr("GetBuffer", w.s.call(3, uintptr(w.buf), uintptr(unsafe.Pointer(&p)))); err != nil || p == nil {
			return err
		}
		b := unsafe.Slice((*[2]int16)(p), int(w.buf))
		clear(b)
		if n++; n%20 == 10 { // ทุก ~60 ms
			for i := 0; i < 6; i++ {
				b[i] = [2]int16{200, 200}
			}
			at, wait = qpcMs(), true
		}
		return hrErr("ReleaseBuffer", w.s.call(4, uintptr(w.buf), 0))
	}
	if err := put(); err != nil {
		return 0, err
	}
	if err := hrErr("Start", w.c.call(10)); err != nil {
		return 0, err
	}
	for t0 := time.Now(); got < 3 && time.Since(t0) < 500*time.Millisecond; {
		s, _ := windows.WaitForMultipleObjects(ev, false, 300)
		switch s {
		case windows.WAIT_OBJECT_0:
			if err := put(); err != nil {
				return 0, err
			}
		case windows.WAIT_OBJECT_0 + 1:
			_ = h.read(l[:], r[:], func(a, b []float32, qpc uint64) {
				for i, x := range a {
					if wait && math.Abs(float64(x)) > .0006 {
						sum += float64(qpc)/1e4 + float64(i)*1000/wsRate - at
						got, wait = got+1, false
					}
				}
			})
		default:
			return 0, errors.New("สายเสียงเสมือนไม่ตอบ")
		}
	}
	if got < 2 {
		return 0, nil
	}
	return sum / float64(got), nil
}

func (o *wsOut) run(id func() string) error {
	cur := id()
	if cur == "" {
		return errors.New("ไม่เจออุปกรณ์ส่งเสียง")
	}
	var w *wsStream
	err := errors.New("")
	if o.excl {
		w, err = o.openCable(cur)
	}
	if err != nil { // แอปอื่นใช้อยู่ = แบบปกติ ช้ากว่านิดหนึ่ง
		w, err = wsOpen(cur, 0)
	}
	if err != nil {
		return err
	}
	defer w.close()
	o.per.Store(math.Float64bits(w.per))
	l, r := make([]float32, w.buf), make([]float32, w.buf)
	keep := uint32(w.per*wsRate/1000 + .5)
	fill := func() error {
		var pad uint32
		if err := hrErr("Padding", w.c.call(6, uintptr(unsafe.Pointer(&pad)))); err != nil {
			return err
		}
		want := keep // เก็บไว้ก้อนเดียว ก้อนถัดไปเติมตอน Windows หยิบไปแล้ว
		if want > w.buf {
			want = w.buf
		}
		if !w.excl && pad >= want {
			return nil
		}
		n := want - pad
		if n > keep {
			n = keep
		}
		if w.excl {
			n = w.buf
		}
		var p unsafe.Pointer
		if err := hrErr("GetBuffer", w.s.call(3, uintptr(n), uintptr(unsafe.Pointer(&p)))); err != nil || p == nil {
			return err
		}
		o.q.pull(l[:n], r[:n])
		if w.excl {
			b := unsafe.Slice((*[2]int16)(p), int(n))
			for i := range b {
				b[i] = [2]int16{pcm16(l[i]), pcm16(r[i])}
			}
		} else {
			b := unsafe.Slice((*[2]float32)(p), int(n))
			for i := range b {
				b[i] = [2]float32{l[i], r[i]}
			}
		}
		return hrErr("ReleaseBuffer", w.s.call(4, uintptr(n), 0))
	}
	if !w.on {
		if err := fill(); err != nil {
			return err
		}
		if err := hrErr("Start", w.c.call(10)); err != nil {
			return err
		}
	}
	o.ok.Store(true)
	chk := time.Now()
	for !o.stop.Load() {
		s, _ := windows.WaitForSingleObject(w.ev, 500)
		if s != windows.WAIT_OBJECT_0 {
			return errors.New("อุปกรณ์เสียงหยุดตอบ")
		}
		if err := fill(); err != nil {
			return err
		}
		if time.Since(chk) > 2*time.Second {
			chk = time.Now()
			if x := id(); x != cur { // เปลี่ยนหูฟัง
				return nil
			}
		}
	}
	return nil
}

// ---------------------------------------------------------------- ดักเสียงเฉพาะแอป --

// แอปเล่นออกหูฟังตามปกติ เราขอสำเนาเสียงของโปรเซสนั้น (Windows 10 2004+) ไม่ต้องตั้งทางออกเสียงใหม่

type actHandler struct {
	vt  *[4]uintptr
	ev  windows.Handle
	ftm uintptr
}

var (
	actVt   [4]uintptr
	actOnce sync.Once
	actKeep sync.Map // กัน GC เก็บระหว่าง Windows ยังถืออยู่
)

func actInit() {
	actVt = [4]uintptr{
		syscall.NewCallback(func(this *actHandler, iid *windows.GUID, out *uintptr) uintptr {
			if *iid == iidUnknown || *iid == iidAgile || *iid == iidActDone {
				*out = uintptr(unsafe.Pointer(this))
				return 0
			}
			*out = 0
			return 0x80004002
		}),
		syscall.NewCallback(func(this *actHandler) uintptr { return 2 }),
		syscall.NewCallback(func(this *actHandler) uintptr { return 1 }),
		syscall.NewCallback(func(this *actHandler, op uintptr) uintptr {
			windows.SetEvent(this.ev)
			return 0
		}),
	}
}

func wsLoopOpen(pid uint32) (*wsStream, error) {
	if pActivateAudio.Find() != nil {
		return nil, errors.New("Windows รุ่นนี้ดักเสียงแยกแอปไม่ได้")
	}
	actOnce.Do(actInit)
	ev, _ := windows.CreateEvent(nil, 1, 0, nil)
	defer windows.CloseHandle(ev)
	h := &actHandler{vt: &actVt, ev: ev}
	actKeep.Store(h, true)
	par := &struct{ typ, pid, mode uint32 }{1, pid, 0}
	pv := &struct {
		vt  uint16
		_   [3]uint16
		n   uint32
		_   uint32
		ptr unsafe.Pointer
	}{vt: 65, n: 12, ptr: unsafe.Pointer(par)}
	path, _ := windows.UTF16PtrFromString(`VAD\Process_Loopback`)
	var op *comObj
	r, _, _ := pActivateAudio.Call(uintptr(unsafe.Pointer(path)), uintptr(unsafe.Pointer(&iidAudioClient)), uintptr(unsafe.Pointer(pv)), uintptr(unsafe.Pointer(h)), uintptr(unsafe.Pointer(&op)))
	if err := hrErr("ActivateAudioInterface", r); err != nil {
		return nil, err
	}
	s, _ := windows.WaitForSingleObject(ev, 3000)
	runtime.KeepAlive(par)
	runtime.KeepAlive(pv)
	if s != windows.WAIT_OBJECT_0 || op == nil {
		return nil, errors.New("ActivateAudioInterface ไม่ตอบ")
	}
	defer op.call(2)
	w := &wsStream{per: 10}
	var hr uint32
	op.call(3, uintptr(unsafe.Pointer(&hr)), uintptr(unsafe.Pointer(&w.c)))
	if err := hrErr("Loopback", uintptr(hr)); err != nil || w.c == nil {
		return nil, fmt.Errorf("ดักเสียงแอปไม่ได้ %v", err)
	}
	if err := hrErr("Initialize", w.c.call(3, 0, wsLoop|wsEvent|wsConvert, 2000000, 0, uintptr(unsafe.Pointer(&wsFmt)), 0)); err != nil {
		w.close()
		return nil, err
	}
	if err := w.finish(&iidCaptureCl); err != nil {
		w.close()
		return nil, err
	}
	return w, nil
}

// wsTap ดักเสียงของแอปหนึ่งลง q จนแอปปิดหรือสั่งหยุด
type wsTap struct {
	pid  uint32
	q    *ring
	stop atomic.Bool
	dead atomic.Bool
	err  atomic.Value
}

func newTap(pid uint32, q *ring) *wsTap {
	t := &wsTap{pid: pid, q: q}
	go func() {
		defer t.dead.Store(true)
		defer audioThread()()
		h, err := windows.OpenProcess(windows.SYNCHRONIZE, false, pid)
		if err != nil {
			return
		}
		defer windows.CloseHandle(h)
		w, err := wsLoopOpen(pid)
		if err == nil {
			defer w.close()
			err = hrErr("Start", w.c.call(10))
		}
		if err != nil {
			t.err.Store(err.Error())
			time.Sleep(2 * time.Second)
			return
		}
		l, r := make([]float32, 4096), make([]float32, 4096)
		for !t.stop.Load() {
			windows.WaitForSingleObject(w.ev, 200)
			if err := w.read(l, r, func(a, b []float32, _ uint64) { q.push(a, b) }); err != nil {
				t.err.Store(err.Error())
				return
			}
			if s, _ := windows.WaitForSingleObject(h, 0); s == windows.WAIT_OBJECT_0 {
				return
			}
		}
	}()
	return t
}
