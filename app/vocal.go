package main

// vocal.go (4.21.28): ตัวประมวลผลเสียงร้องของ Zan (คำนวณล้วน ไม่แตะ Windows · ต่อกับ Voicemeeter ใน micengine.go)
// เสียงร้อง: ตัดเสียงต่ำ -> ออโต้จูน -> ลดเสียงรบกวนตอนเงียบ -> EQ -> คอมเพรส -> ปรับความดังให้พอดีเพลง -> เอคโค่ + รีเวิร์บ -> กันเสียงแตก
// เพลง (ช่อง AUX): ฟังอย่างเดียวเพื่อหาคีย์/จังหวะ/ความดัง และหลบเสียงร้องนิดเดียวตอนร้อง
// ห้ามจองหน่วยความจำหรือรอล็อกใน process() (ทำงานในเธรดเสียง สะดุด = เสียงแตก)

import "math"

const (
	tuneOffKey  = -2 // ออโต้จูนปิด
	tuneAutoKey = -1 // หาคีย์จากเพลง
	tuneAllKey  = 12 // ทุกโน้ต
)

// vocalPreset ค่าของเสียงร้องแต่ละแบบ
type vocalPreset struct {
	Low, Mid, Pres, Air float64 // EQ dB: 180 Hz / 400 Hz / 3.2 kHz / 10 kHz
	Thr, Ratio          float64 // คอมเพรส (dB ต่ำกว่าระดับเสียงร้องปกติ, อัตรา)
	Over                float64 // เสียงร้องดังกว่าเพลงกี่ dB
	Rev, Decay, Pre     float64 // รีเวิร์บ: ปริมาณ, วินาที, หน่วงก่อนเริ่ม (วินาที)
	Damp                float64 // ความทึบของรีเวิร์บ 0..1
	Dly, Fb, Beat       float64 // เอคโค่: ปริมาณ, วนซ้ำ, ยาวกี่จังหวะ (<0 = วินาทีตายตัว)
	Dbl                 float64 // เสียงประกบซ้ายขวา
	Duck                float64 // เพลงหลบกี่ dB ตอนร้อง
}

var vocalPresets = map[string]vocalPreset{
	"ballad":  {Low: 1, Mid: -2, Pres: 2, Air: 3, Thr: 4, Ratio: 2.5, Over: 3, Rev: .30, Decay: 2.6, Pre: .040, Damp: .35, Dly: .12, Fb: .25, Beat: 1, Dbl: 0, Duck: 1.5},
	"natural": {Low: 0, Mid: -1.5, Pres: 1.5, Air: 1.5, Thr: 3, Ratio: 2, Over: 3, Rev: .11, Decay: .9, Pre: .012, Damp: .45, Duck: 1},
	"pop":     {Low: -1, Mid: -3, Pres: 4, Air: 4, Thr: 8, Ratio: 4, Over: 4, Rev: .17, Decay: 1.5, Pre: .025, Damp: .25, Dly: .11, Fb: .22, Beat: .5, Dbl: .28, Duck: 2},
	"hall":    {Low: 0, Mid: -2.5, Pres: 2.5, Air: 2, Thr: 4, Ratio: 2.5, Over: 3, Rev: .40, Decay: 4.2, Pre: .060, Damp: .40, Dly: .06, Fb: .2, Beat: 1, Duck: 1.5},
	"echo":    {Low: 0, Mid: -2, Pres: 2.5, Air: 2, Thr: 5, Ratio: 3, Over: 3, Rev: .15, Decay: 1.4, Pre: .020, Damp: .35, Dly: .36, Fb: .42, Beat: 1, Duck: 1.5},
	"rap":     {Low: 1.5, Mid: -3, Pres: 4.5, Air: 2.5, Thr: 10, Ratio: 5, Over: 5, Rev: .05, Decay: .5, Pre: .005, Damp: .5, Dly: .07, Fb: .05, Beat: -.095, Dbl: .16, Duck: 2.5},
	"dry":     {Low: 0, Mid: -1, Pres: 1, Air: 1, Thr: 3, Ratio: 2, Over: 3, Rev: .05, Decay: .6, Pre: .008, Damp: .5, Duck: 1},
}

func dbAmp(d float64) float64 { return math.Pow(10, d/20) }
func ampDb(a float64) float64 { return 20 * math.Log10(a+1e-9) }
func coef(sec, sr float64) float64 {
	if sec <= 0 {
		return 1
	}
	return 1 - math.Exp(-1/(sec*sr))
}

// ---------------------------------------------------------------- ฟิลเตอร์ --

type biquad struct{ b0, b1, b2, a1, a2, x1, x2, y1, y2 float64 }

func (q *biquad) run(x float64) float64 {
	y := q.b0*x + q.b1*q.x1 + q.b2*q.x2 - q.a1*q.y1 - q.a2*q.y2
	q.x2, q.x1, q.y2, q.y1 = q.x1, x, q.y1, y
	return y
}

func (q *biquad) set(b0, b1, b2, a0, a1, a2 float64) {
	q.b0, q.b1, q.b2, q.a1, q.a2 = b0/a0, b1/a0, b2/a0, a1/a0, a2/a0
}

func (q *biquad) highpass(sr, f, Q float64) {
	w := 2 * math.Pi * f / sr
	c, al := math.Cos(w), math.Sin(w)/(2*Q)
	q.set((1+c)/2, -(1 + c), (1+c)/2, 1+al, -2*c, 1-al)
}

func (q *biquad) lowpass(sr, f, Q float64) {
	w := 2 * math.Pi * f / sr
	c, al := math.Cos(w), math.Sin(w)/(2*Q)
	q.set((1-c)/2, 1-c, (1-c)/2, 1+al, -2*c, 1-al)
}

func (q *biquad) peak(sr, f, Q, db float64) {
	A, w := math.Pow(10, db/40), 2*math.Pi*f/sr
	c, al := math.Cos(w), math.Sin(w)/(2*Q)
	q.set(1+al*A, -2*c, 1-al*A, 1+al/A, -2*c, 1-al/A)
}

func (q *biquad) highshelf(sr, f, db float64) {
	A, w := math.Pow(10, db/40), 2*math.Pi*f/sr
	c, al := math.Cos(w), math.Sin(w)/2*math.Sqrt2
	s := 2 * math.Sqrt(A) * al
	q.set(A*((A+1)+(A-1)*c+s), -2*A*((A-1)+(A+1)*c), A*((A+1)+(A-1)*c-s),
		(A+1)-(A-1)*c+s, 2*((A-1)-(A+1)*c), (A+1)-(A-1)*c-s)
}

// ---------------------------------------------------------------- หาระดับเสียง (pitch) --

const (
	pitWin = 360 // ~30 ms ที่ 12 kHz
	pitLag = 172 // ต่ำสุด ~70 Hz
	pitHop = 60  // ทุก 5 ms
	pitBuf = 1024
)

type pitchDet struct {
	dec    int
	rate   float64
	lp     [2]biquad
	cnt    int
	ring   [pitBuf]float64
	pos    int
	hop    int
	x      [pitWin + pitLag + 2]float64
	nd     [pitLag + 2]float64
	last   [3]float64
	freq   float64 // 0 = ไม่ใช่เสียงร้อง (ลม/เงียบ/ตัว ส)
	frames int
}

func (p *pitchDet) init(sr float64) {
	*p = pitchDet{}
	p.dec = int(math.Round(sr / 12000))
	if p.dec < 1 {
		p.dec = 1
	}
	p.rate = sr / float64(p.dec)
	p.lp[0].lowpass(sr, 2400, .54)
	p.lp[1].lowpass(sr, 2400, 1.31)
}

// push คืน true เมื่อคำนวณค่าใหม่เสร็จ (ทุก ~5 ms)
func (p *pitchDet) push(v float64) bool {
	v = p.lp[1].run(p.lp[0].run(v))
	if p.cnt++; p.cnt < p.dec {
		return false
	}
	p.cnt = 0
	p.ring[p.pos&(pitBuf-1)] = v
	p.pos++
	if p.hop++; p.hop < pitHop {
		return false
	}
	p.hop = 0
	f := p.detect()
	p.last[0], p.last[1], p.last[2] = p.last[1], p.last[2], f
	a, b, c := p.last[0], p.last[1], p.last[2]
	// ค่ากลางของ 3 ครั้ง กันกระโดดผิดคู่แปด
	p.freq = math.Max(math.Min(a, b), math.Min(math.Max(a, b), c))
	return true
}

func (p *pitchDet) detect() float64 {
	win := pitWin // เสียงสูงใช้หน้าต่างสั้นลง ตอบสนองไวขึ้น
	if p.freq > 0 {
		win = int(math.Max(150, math.Min(pitWin, 3.2*p.rate/p.freq)))
	}
	n := win + pitLag + 1
	if p.pos < n {
		return 0
	}
	for i := 0; i < n; i++ {
		p.x[i] = p.ring[(p.pos-n+i)&(pitBuf-1)]
	}
	x := p.x[:n]
	base := pitLag + 1
	e0 := 0.0
	for i := 0; i < win; i++ {
		e0 += x[base+i] * x[base+i]
	}
	if e0/float64(win) < 1e-7 { // เบากว่า -70 dB
		return 0
	}
	el := e0
	p.nd[0] = 1
	for l := 1; l <= pitLag+1; l++ {
		if l <= pitLag+1 {
			h, t := x[base-l], x[base+win-l]
			el += h*h - t*t
		}
		s := 0.0
		a, b := x[base:base+win], x[base-l:base-l+win]
		for i := range a {
			s += a[i] * b[i]
		}
		p.nd[l] = 2 * s / (e0 + el + 1e-12)
	}
	lo := int(p.rate / 1000)
	if lo < 2 {
		lo = 2
	}
	l := 1
	for l <= pitLag && p.nd[l] > 0 {
		l++
	}
	best := 0.0
	for i := l; i <= pitLag; i++ {
		if i >= lo && p.nd[i] > best && p.nd[i] >= p.nd[i-1] && p.nd[i] >= p.nd[i+1] {
			best = p.nd[i]
		}
	}
	if best < .72 {
		return 0
	}
	for i := l; i <= pitLag; i++ {
		if i >= lo && p.nd[i] >= best*.9 && p.nd[i] >= p.nd[i-1] && p.nd[i] >= p.nd[i+1] {
			a, b, c := p.nd[i-1], p.nd[i], p.nd[i+1]
			d := 0.0
			if q := a - 2*b + c; q < 0 {
				d = .5 * (a - c) / q
			}
			return p.rate / (float64(i) + d)
		}
	}
	return 0
}

// ---------------------------------------------------------------- เลื่อนเสียง --

const shLen = 1 << 14

// shifter อ่านเสียงย้อนหลังด้วยความเร็วที่ปรับได้ แล้วกระโดดทีละหนึ่งคลื่นเสียงตอนใกล้ชนขอบ (หน่วงไม่เกิน ~15 ms เสียงไม่เพี้ยนเป็นหุ่น)
type shifter struct {
	sr     float64
	buf    [shLen]float64
	w      int
	d, d2  float64
	xf, xn int
	min    float64
}

func (s *shifter) init(sr float64) {
	*s = shifter{sr: sr}
	s.xn = int(sr * .004)
	s.min = float64(s.xn)*.3 + 6
	s.d = s.min + sr*.004
}

func (s *shifter) at(d float64) float64 {
	p := float64(s.w) - d
	i := int(math.Floor(p))
	f := p - float64(i)
	a, b, c, e := s.buf[(i-1)&(shLen-1)], s.buf[i&(shLen-1)], s.buf[(i+1)&(shLen-1)], s.buf[(i+2)&(shLen-1)]
	c1 := .5 * (c - a)
	c2 := a - 2.5*b + 2*c - .5*e
	c3 := .5*(e-a) + 1.5*(b-c)
	return ((c3*f+c2)*f+c1)*f + b
}

// match หาระยะกระโดดที่คลื่นต่อกันสนิทที่สุด ใกล้ ๆ หนึ่งคาบ
func (s *shifter) match(per float64, dir int) float64 {
	n := int(per)
	if n > 480 {
		n = 480
	}
	b0 := s.w - int(s.d)
	lo, hi := int(per*.9), int(per*1.1)+1
	bestL, best := int(per), -2.0
	var prev, pb, nb float64
	take := false
	for l := lo; l <= hi; l++ {
		off := l
		if dir < 0 { // กระโดดไปข้างหน้า
			off = -l
		}
		var xy, xx, yy float64
		for i := 0; i < n; i += 2 {
			a, b := s.buf[(b0-i)&(shLen-1)], s.buf[(b0-i-off)&(shLen-1)]
			if dir < 0 { // ช่วงที่อ่านต้องเป็นเสียงที่มาถึงแล้ว
				a, b = s.buf[(b0-i)&(shLen-1)], s.buf[(b0-i+l)&(shLen-1)]
			}
			xy += a * b
			xx += a * a
			yy += b * b
		}
		c := xy / math.Sqrt(xx*yy+1e-18)
		if take {
			nb = c
			take = false
		}
		if c > best {
			best, bestL, pb, take = c, l, prev, true
			nb = c
		}
		prev = c
	}
	fr := 0.0
	if q := pb - 2*best + nb; q < -1e-12 && bestL > lo && bestL < hi {
		fr = .5 * (pb - nb) / q
	}
	return float64(bestL) + fr
}

func (s *shifter) run(x, ratio, per float64) float64 {
	if ratio == 1 && s.xf == 0 && s.d > 4.5 { // ไม่ได้เลื่อนเสียง: ไม่ต้องหน่วงเผื่อ
		s.d2, s.xf, s.d = s.d, s.xn, 4
		if per == 0 {
			s.xf = 0
		}
	}
	s.w++
	s.buf[(s.w+2)&(shLen-1)] = 0
	s.buf[s.w&(shLen-1)] = x
	y := s.at(s.d)
	if s.xf > 0 {
		t := float64(s.xf) / float64(s.xn)
		y = y*(1-t) + s.at(s.d2)*t
		s.d2 += 1 - ratio
		if s.d2 < 3 {
			s.d2 = 3
		}
		s.xf--
	}
	s.d += 1 - ratio
	if s.xf == 0 && per > 8 && ratio != 1 {
		if s.d < s.min {
			s.d2, s.xf = s.d, s.xn
			s.d += s.match(per, 1)
		} else if s.d > s.min+per*1.15 {
			s.d2, s.xf = s.d, s.xn
			if s.d -= s.match(per, -1); s.d < 4 {
				s.d = 4
			}
		}
	}
	if s.d < 3 {
		s.d = 3
	}
	if s.d > shLen/2 {
		s.d = s.min
	}
	return y
}

// ---------------------------------------------------------------- เลือกโน้ต --

const (
	maskMajor = 1<<0 | 1<<2 | 1<<4 | 1<<5 | 1<<7 | 1<<9 | 1<<11
	maskMinor = 1<<0 | 1<<2 | 1<<3 | 1<<5 | 1<<7 | 1<<8 | 1<<10
	maskAll   = 1<<12 - 1
)

// scaleMask โน้ตที่ใช้ได้ในคีย์ (บิต 0 = C)
func scaleMask(key int, minor bool) int {
	if key < 0 || key > 11 {
		return maskAll
	}
	m := maskMajor
	if minor {
		m = maskMinor
	}
	return (m<<key | m>>(12-key)) & maskAll
}

func nearNote(midi float64, mask int) float64 {
	c := int(math.Round(midi))
	best, bd := float64(c), 99.0
	for n := c - 4; n <= c+4; n++ {
		if mask>>(((n%12)+12)%12)&1 == 0 {
			continue
		}
		if d := math.Abs(midi - float64(n)); d < bd {
			best, bd = float64(n), d
		}
	}
	return best
}

func hzMidi(f float64) float64 { return 69 + 12*math.Log2(f/440) }

// ---------------------------------------------------------------- ฟังเพลง: คีย์ + จังหวะ --

const (
	musNotes = 48 // C3..B6
	musLow   = 48
	fluxN    = 1024 // 100 ครั้ง/วินาที ~10 วินาที
)

type musicEar struct {
	dec, cnt int
	rate     float64
	lp       [2]biquad
	re, im   [musNotes]float64
	cr, ci   [musNotes]float64
	dk       [musNotes]float64
	tick     int
	step     int
	chroma   [12]float64
	heard    float64 // วินาทีที่ได้ยินเพลง
	level    float64 // กำลังเฉลี่ย ~3 วิ
	levC     float64
	key      int // 0..11 เมเจอร์, 12..23 ไมเนอร์, -1 ยังไม่รู้
	cand     int
	candT    float64
	conf     float64
	sm, smC  float64
	pe       float64
	flux     [fluxN]float64
	fp       int
	beat     float64 // วินาทีต่อจังหวะ 0 = ยังไม่รู้
	since    float64
}

func (m *musicEar) init(sr float64) {
	*m = musicEar{key: -1, cand: -1}
	m.dec = int(math.Round(sr / 12000))
	if m.dec < 1 {
		m.dec = 1
	}
	m.rate = sr / float64(m.dec)
	m.lp[0].lowpass(sr, 2600, .54)
	m.lp[1].lowpass(sr, 2600, 1.31)
	m.levC = coef(3, sr)
	for i := range m.cr {
		f := 440 * math.Pow(2, float64(musLow+i-69)/12)
		tau := 12 / f // ยาวพอแยกครึ่งเสียง
		r := math.Exp(-1 / (tau * m.rate))
		m.cr[i], m.ci[i] = r*math.Cos(2*math.Pi*f/m.rate), r*math.Sin(2*math.Pi*f/m.rate)
		m.dk[i] = 1 - r
	}
	m.smC = coef(.02, m.rate)
	m.step = int(m.rate / 100)
}

func (m *musicEar) push(v float64) {
	m.level += (v*v - m.level) * m.levC
	v = m.lp[1].run(m.lp[0].run(v))
	if m.cnt++; m.cnt < m.dec {
		return
	}
	m.cnt = 0
	for i := range m.re {
		r, q := m.re[i], m.im[i]
		m.re[i] = r*m.cr[i] - q*m.ci[i] + v*m.dk[i]
		m.im[i] = r*m.ci[i] + q*m.cr[i]
	}
	m.sm += (v*v - m.sm) * m.smC
	if m.tick++; m.tick%m.step != 0 {
		return
	}
	e := math.Log(m.sm + m.level*.02 + 1e-7)
	m.flux[m.fp&(fluxN-1)] = math.Max(0, e-m.pe)
	m.pe = e
	m.fp++
	if m.level < 1e-6 { // เพลงเงียบ (ต่ำกว่า -60 dB)
		if m.since += .01; m.since > 6 && m.heard > 0 { // เปลี่ยนเพลง: เริ่มฟังใหม่
			m.heard, m.key, m.cand, m.beat, m.conf = 0, -1, -1, 0, 0
			m.chroma = [12]float64{}
		}
		return
	}
	m.since = 0
	m.heard += .01
	if m.fp%5 == 0 {
		var c [12]float64
		for i := range m.re {
			c[i%12] += math.Sqrt(math.Hypot(m.re[i], m.im[i]))
		}
		mn, sm := c[0], 0.0
		for _, x := range c {
			mn = math.Min(mn, x)
		}
		for i := range c {
			c[i] -= mn
			sm += c[i]
		}
		for i := range c {
			m.chroma[i] += (c[i]/(sm+1e-9) - m.chroma[i]) * .0017 // จำ ~30 วินาที
		}
	}
	if m.fp%50 == 0 && m.heard > 5 {
		m.findKey()
	}
	if m.fp%100 == 25 && m.heard > 7 {
		m.findBeat()
	}
}

var (
	keyMaj = [12]float64{5, 2, 3.5, 2, 4.5, 4, 2, 4.5, 2, 3.5, 1.5, 4}
	keyMin = [12]float64{5, 2, 3.5, 4.5, 2, 4, 2, 4.5, 3.5, 2, 1.5, 4}
)

func (m *musicEar) findKey() {
	corr := func(p *[12]float64, k int) float64 {
		var ma, mb float64
		for i := 0; i < 12; i++ {
			ma += m.chroma[i] / 12
			mb += p[i] / 12
		}
		var xy, xx, yy float64
		for i := 0; i < 12; i++ {
			a, b := m.chroma[(i+k)%12]-ma, p[i]-mb
			xy += a * b
			xx += a * a
			yy += b * b
		}
		return xy / math.Sqrt(xx*yy+1e-18)
	}
	best, bs, cur := -1, -2.0, -2.0
	for k := 0; k < 24; k++ {
		p := &keyMaj
		if k > 11 {
			p = &keyMin
		}
		s := corr(p, k%12)
		if s > bs {
			best, bs = k, s
		}
		if k == m.key {
			cur = s
		}
	}
	m.conf = bs
	if bs < .55 {
		return
	}
	if best == m.key || bs-cur < .04 {
		m.cand, m.candT = m.key, 0
		return
	}
	if best != m.cand {
		m.cand, m.candT = best, 0
	}
	// ครั้งแรกตอบไว · เปลี่ยนคีย์กลางเพลงต้องชัดนาน 6 วินาที
	if m.candT += .5; m.key < 0 && m.candT >= 1 || m.candT >= 6 {
		m.key, m.candT = best, 0
	}
}

func (m *musicEar) findBeat() {
	n := int(math.Min(float64(m.fp), fluxN))
	mean := 0.0
	for i := 0; i < n; i++ {
		mean += m.flux[i]
	}
	mean /= float64(n)
	ac := func(l int) float64 {
		s := 0.0
		for i := l; i < n; i++ {
			s += (m.flux[(m.fp-1-i)&(fluxN-1)] - mean) * (m.flux[(m.fp-1-i+l)&(fluxN-1)] - mean)
		}
		return s / float64(n-l)
	}
	z := ac(0)
	best, bl := 0.0, 0
	for l := 33; l <= 100; l++ { // 60-180 ครั้ง/นาที
		w := math.Exp(-.5 * math.Pow(math.Log2(float64(l)/55)/.8, 2)) // ชอบ ~110
		if s := (ac(l) + .5*ac(2*l)) * w; s > best {
			best, bl = s, l
		}
	}
	if bl > 0 && best > .12*z {
		a, b, c := ac(bl-1), ac(bl), ac(bl+1)
		d := 0.0
		if q := a - 2*b + c; q < 0 {
			d = math.Max(-.5, math.Min(.5, .5*(a-c)/q))
		}
		t := (float64(bl) + d) / 100
		if m.beat == 0 || math.Abs(t-m.beat) > .03 {
			m.beat = t
		} else {
			m.beat += (t - m.beat) * .2
		}
	}
}

// ---------------------------------------------------------------- รีเวิร์บ + เอคโค่ --

const (
	revN  = 8
	revL  = 1 << 14
	dlyL  = 1 << 18
	dblL  = 1 << 12
	apN   = 4
	apLen = 1 << 12
)

type reverb struct {
	ln  [revN][revL]float64
	len [revN]int
	g   [revN]float64
	lp  [revN]float64
	ap  [apN][apLen]float64
	apl [apN]int
	pre [revL]float64
	pl  int
	dmp float64
	p   int
	hp  biquad
}

func (r *reverb) init(sr float64) {
	*r = reverb{}
	for i, ms := range [revN]float64{29.7, 34.1, 37.9, 41.3, 47.7, 53.3, 59.9, 67.1} {
		r.len[i] = int(ms * sr / 1000)
		for r.len[i] >= revL {
			r.len[i] /= 2
		}
	}
	for i, ms := range [apN]float64{4.77, 3.59, 12.73, 9.31} {
		r.apl[i] = int(ms*sr/1000) % apLen
	}
	r.hp.highpass(sr, 220, .7)
}

func (r *reverb) set(sr float64, v vocalPreset) {
	for i := range r.g {
		r.g[i] = math.Pow(10, -3*float64(r.len[i])/(math.Max(.2, v.Decay)*sr))
	}
	r.dmp = .15 + .6*v.Damp
	r.pl = int(v.Pre * sr)
	if r.pl >= revL {
		r.pl = revL - 1
	}
}

func (r *reverb) run(x float64) (float64, float64) {
	r.p++
	r.pre[r.p&(revL-1)] = r.hp.run(x)
	s := r.pre[(r.p-r.pl)&(revL-1)]
	for i := range r.ap {
		d := r.ap[i][(r.p-r.apl[i])&(apLen-1)]
		y := d - .62*s
		r.ap[i][r.p&(apLen-1)] = s + .62*y
		s = y
	}
	var o [revN]float64
	sum := 0.0
	for i := range o {
		v := r.ln[i][(r.p-r.len[i])&(revL-1)]
		r.lp[i] += (v - r.lp[i]) * (1 - r.dmp)
		o[i] = r.lp[i] * r.g[i]
		sum += o[i]
	}
	sum *= 2.0 / revN
	for i := range o { // Householder: พลังงานไม่เพิ่ม
		r.ln[i][r.p&(revL-1)] = s*.35 + o[i] - sum
	}
	return (o[0] - o[2] + o[4] - o[6]) * .9, (o[1] - o[3] + o[5] - o[7]) * .9
}

// ---------------------------------------------------------------- ทั้งหมดรวมกัน --

type vocalParams struct {
	Preset vocalPreset
	Key    int  // tuneOffKey / tuneAutoKey / 0..11 / tuneAllKey
	Minor  bool // ใช้กับ 0..11
	Speed  int  // 0 เนียน 1 ชัด 2 หุ่นยนต์
	MusDb  float64
}

type vocal struct {
	sr        float64
	p         vocalParams
	hp        biquad
	eq        [4]biquad
	pit       pitchDet
	sh        shifter
	ear       musicEar
	rev       reverb
	dly       [dlyL]float64
	dp        int
	dt, dtTo  float64
	dlp       float64
	dbl       [dblL]float64
	dph       float64
	rms, env  float64
	floor     float64
	cFl       float64
	gate      float64
	singLev   float64 // กำลังเฉลี่ยของเสียงร้องตอนร้องจริง
	makeup    float64
	lim       float64
	duck      float64
	semi      float64
	ratio     float64
	per       float64
	target    float64
	voiced    bool
	offT      int
	mix       [8]float64 // ค่าที่ไหลตามพรีเซ็ต: Rev Dly Fb Dbl
	cRms, cGt float64
	cUp, cDn  float64
	cLev, cMk float64
	cMix      float64
	// ให้หน้าจออ่าน
	Hz, Note float64
	Level    float64
	Sing     bool
}

func newVocal(sr float64) *vocal {
	v := &vocal{sr: sr}
	v.hp.highpass(sr, 85, .7)
	v.pit.init(sr)
	v.sh.init(sr)
	v.ear.init(sr)
	v.rev.init(sr)
	v.ratio, v.makeup, v.lim, v.duck = 1, 1, 1, 1
	v.singLev = math.Pow(dbAmp(-26), 2)
	v.dt, v.dtTo = .38*sr, .38*sr
	v.cRms, v.cGt = coef(.008, sr), coef(.03, sr)
	v.cUp, v.cDn = coef(.006, sr), coef(.14, sr)
	v.cLev, v.cMk = coef(2.5, sr), coef(.6, sr)
	v.floor, v.cFl = 1e-5, math.Pow(10, .15/sr) // ขึ้น 1.5 dB ต่อวินาที
	v.cMix = coef(.05, sr)
	v.set(vocalParams{Preset: vocalPresets["natural"], Key: tuneOffKey, MusDb: -8})
	return v
}

// set เปลี่ยนค่า (เรียกจากเธรดเสียงระหว่างบล็อกเท่านั้น)
func (v *vocal) set(p vocalParams) {
	v.p = p
	v.eq[0].peak(v.sr, 180, .7, p.Preset.Low)
	v.eq[1].peak(v.sr, 400, .9, p.Preset.Mid)
	v.eq[2].peak(v.sr, 3200, .8, p.Preset.Pres)
	v.eq[3].highshelf(v.sr, 9000, p.Preset.Air)
	v.rev.set(v.sr, p.Preset)
}

// curKey คีย์ที่ใช้อยู่จริงตอนนี้
func (v *vocal) curKey() (int, bool) {
	if v.p.Key == tuneAutoKey {
		if k := v.ear.key; k >= 0 {
			return k % 12, k > 11
		}
		return tuneAllKey, false
	}
	return v.p.Key, v.p.Minor
}

func (v *vocal) tune() {
	f := v.pit.freq
	if f <= 0 || !v.Sing {
		v.offT++
		if v.offT > 6 {
			v.voiced = false
		}
		if v.offT > 2 {
			if v.semi *= .85; math.Abs(v.semi) < .005 {
				v.semi = 0
			}
		}
		v.ratio = math.Pow(2, v.semi/12)
		v.Hz, v.Note = 0, 0
		return
	}
	fresh := !v.voiced
	v.voiced, v.offT = true, 0
	v.per = v.sr / f
	v.Hz = f
	if v.p.Key == tuneOffKey {
		if v.semi *= .8; math.Abs(v.semi) < .005 {
			v.semi = 0
		}
		v.ratio = math.Pow(2, v.semi/12)
		v.Note = math.Round(hzMidi(f))
		return
	}
	m := hzMidi(f)
	k, mn := v.curKey()
	mask := scaleMask(k, mn)
	n := nearNote(m, mask)
	// ค้างโน้ตเดิมไว้นิดหนึ่ง กันเสียงกระพริบไปมาระหว่างสองโน้ต
	if fresh || mask>>((int(v.target)%12+12)%12)&1 == 0 || math.Abs(m-v.target) > math.Abs(m-n)+.2 {
		v.target = n
	}
	amt, tau := 1.0, .022
	switch v.p.Speed {
	case 0:
		amt, tau = .85, .110
	case 2:
		tau = 0
	}
	want := (v.target - m) * amt
	if fresh && v.p.Speed == 2 {
		v.semi = want
	}
	v.semi += (want - v.semi) * coef(tau, v.pit.rate/pitHop)
	v.ratio = math.Pow(2, v.semi/12)
	v.Note = v.target
}

// process เสียงร้อง inL/inR -> outL/outR · เพลง mL/mR อ่านและหลบใน oL/oR (nil ได้)
func (v *vocal) process(inL, inR, outL, outR, mL, mR, oL, oR []float32) {
	p := &v.p.Preset
	tiny := 1e-18
	var pl, pr float64
	for i := range inL {
		pl += float64(inL[i]) * float64(inL[i])
		pr += float64(inR[i]) * float64(inR[i])
	}
	a, b := .5, .5 // ไมค์ที่มาช่องเดียวใช้ช่องนั้นเต็ม ๆ
	if pr < pl*.001 {
		a, b = 1, 0
	} else if pl < pr*.001 {
		a, b = 0, 1
	}
	// เอคโค่ตรงจังหวะเพลง
	if p.Beat < 0 {
		v.dtTo = -p.Beat * v.sr
	} else {
		bt := v.ear.beat
		if bt == 0 {
			bt = .40
		}
		t := bt * p.Beat
		for t > .62 {
			t /= 2
		}
		for p.Beat > 0 && t < .18 {
			t *= 2
		}
		if p.Beat == 0 {
			t = .3
		}
		v.dtTo = t * v.sr
	}
	// ระดับเสียงร้องที่ต้องการ: ดังกว่าเพลงตามพรีเซ็ต ไม่มีเพลง = ระดับพูดคุยปกติ
	want := -19.0
	if mdb := 10*math.Log10(v.ear.level+1e-12) + v.p.MusDb; mdb > -52 {
		want = math.Max(-24, math.Min(-13, mdb+p.Over))
	}
	lev := 10 * math.Log10(v.singLev+1e-12)
	mk := dbAmp(math.Max(-12, math.Min(21, want-lev)))
	thr := lev - p.Thr
	duckTo := 1.0
	if v.Sing {
		duckTo = dbAmp(-p.Duck)
	}
	cDuck := coef(.25, v.sr)
	to := [4]float64{p.Rev, p.Dly, p.Fb, p.Dbl}
	for i := range inL {
		x := float64(inL[i])*a + float64(inR[i])*b
		if x != x || x > 8 || x < -8 {
			x = 0
		}
		x = v.hp.run(x + tiny)
		tiny = -tiny
		if v.pit.push(x) {
			v.tune()
		}
		x = v.sh.run(x, v.ratio, v.per)

		// เงียบ = ค่อย ๆ ลดเสียงห้อง
		v.rms += (x*x - v.rms) * v.cRms
		// พื้นเสียงห้อง/พัดลม: ลงไว ขึ้นช้า ไม่เกินเสียงร้อง -20 dB
		if v.rms < v.floor {
			v.floor += (v.rms - v.floor) * v.cGt
		} else {
			v.floor *= v.cFl
			if m := v.singLev * .01; v.floor > m {
				v.floor = m
			}
		}
		gt := .12
		open := math.Max(1e-6, v.floor*8) // +9 dB เปิด, +5 dB ปิด
		if v.Sing {
			open = math.Max(6e-7, v.floor*3.2)
		}
		if v.Sing = v.rms > open && v.rms > v.singLev*.0012; v.Sing {
			gt = 1
		}
		if gt > v.gate {
			v.gate += (gt - v.gate) * v.cUp
		} else {
			v.gate += (gt - v.gate) * v.cGt * .3
		}
		if v.voiced && v.Sing && v.rms > 1e-5 {
			v.singLev += (v.rms - v.singLev) * v.cLev
		}
		x *= v.gate
		for k := range v.eq {
			x = v.eq[k].run(x)
		}
		// คอมเพรส
		c := v.cDn
		if v.rms > v.env {
			c = v.cUp
		}
		v.env += (v.rms - v.env) * c
		if e := 10 * math.Log10(v.env+1e-12); e > thr {
			x *= math.Pow(10, (thr-e)*(1-1/p.Ratio)/20)
			x *= dbAmp(p.Thr * (1 - 1/p.Ratio))
		} else {
			x *= dbAmp(p.Thr * (1 - 1/p.Ratio))
		}
		v.makeup += (mk - v.makeup) * v.cMk
		x *= v.makeup

		for k := range to {
			v.mix[k] += (to[k] - v.mix[k]) * v.cMix
		}
		// เสียงประกบ: หน่วงสั้นแกว่งช้า ๆ ซ้าย/ขวาไม่เท่ากัน
		v.dp++
		v.dbl[v.dp&(dblL-1)] = x
		l, r := x, x
		if v.mix[3] > .001 {
			if v.dph += 2 * math.Pi * .6 / v.sr; v.dph > 2*math.Pi {
				v.dph -= 2 * math.Pi
			}
			rd := func(ms float64) float64 {
				d := ms * v.sr / 1000
				k := int(d)
				f := d - float64(k)
				return v.dbl[(v.dp-k)&(dblL-1)]*(1-f) + v.dbl[(v.dp-k-1)&(dblL-1)]*f
			}
			l += v.mix[3] * rd(17+1.1*math.Sin(v.dph))
			r += v.mix[3] * rd(24+1.3*math.Sin(v.dph+2))
		}
		// เอคโค่
		if v.dt != v.dtTo { // ไหลช้า ๆ ไปความยาวใหม่
			v.dt += math.Max(-.02, math.Min(.02, v.dtTo-v.dt))
			if math.Abs(v.dtTo-v.dt) > .25*v.sr || v.mix[1] < .01 {
				v.dt = v.dtTo
			}
		}
		k := int(v.dt)
		fr := v.dt - float64(k)
		ec := v.dly[(v.dp-k)&(dlyL-1)]*(1-fr) + v.dly[(v.dp-k-1)&(dlyL-1)]*fr
		v.dlp += (ec - v.dlp) * .35 // เสียงสะท้อนทุ้มลงทุกรอบ ไม่กลบคำร้อง
		v.dly[v.dp&(dlyL-1)] = x + v.dlp*v.mix[2]
		e := v.dlp * v.mix[1]
		rl, rr := v.rev.run(x + e*.5)
		l += e + rl*v.mix[0]
		r += e + rr*v.mix[0]
		// กันเสียงแตก
		pk := math.Max(math.Abs(l), math.Abs(r)) * v.lim
		if pk > .89 {
			v.lim *= .89 / pk
		} else {
			v.lim += (1 - v.lim) * .00015
		}
		outL[i], outR[i] = float32(l*v.lim), float32(r*v.lim)

		if mL != nil {
			v.ear.push((float64(mL[i]) + float64(mR[i])) * .5)
			v.duck += (duckTo - v.duck) * cDuck
			oL[i], oR[i] = float32(float64(mL[i])*v.duck), float32(float64(mR[i])*v.duck)
		}
	}
	v.Level = math.Sqrt(v.rms)
}
