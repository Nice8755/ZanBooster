package main

import (
	"math"
	"math/rand"
	"testing"
)

const tsr = 48000.0

// synthVoice เสียงร้องจำลอง: พัลส์จากเส้นเสียง + โพรงปาก 3 ช่วง · f คืนความถี่ ณ วินาที t (0 = เงียบ)
func synthVoice(sec float64, f func(t float64) float64) []float32 {
	out := make([]float32, int(sec*tsr))
	var fm [3]biquad
	for i, c := range []float64{700, 1220, 2600} {
		w := 2 * math.Pi * c / tsr
		al := math.Sin(w) / 16
		fm[i].set(al, 0, -al, 1+al, -2*math.Cos(w), 1-al)
	}
	ph, rnd := 0.0, rand.New(rand.NewSource(1))
	for i := range out {
		hz := f(float64(i) / tsr)
		x := rnd.Float64()*.002 - .001
		if hz > 0 {
			ph += hz / tsr
			ph -= math.Floor(ph)
			for k := 1; k < 30 && float64(k)*hz < 9000; k++ {
				x += math.Sin(2*math.Pi*float64(k)*ph) / float64(k*k) * 1.2
			}
		}
		out[i] = float32(.25 * (fm[0].run(x) + .6*fm[1].run(x) + .4*fm[2].run(x) + .15*x))
	}
	return out
}

func runVocal(v *vocal, in, mus []float32, blk int) (l, r, ml []float32) {
	l, r, ml = make([]float32, len(in)), make([]float32, len(in)), make([]float32, len(in))
	mr := make([]float32, len(in))
	for i := 0; i+blk <= len(in); i += blk {
		j := i + blk
		if mus == nil {
			v.process(in[i:j], in[i:j], l[i:j], r[i:j], nil, nil, nil, nil)
		} else {
			v.process(in[i:j], in[i:j], l[i:j], r[i:j], mus[i:j], mus[i:j], ml[i:j], mr[i:j])
		}
	}
	return
}

// pitchOf ระดับเสียงเฉลี่ย (MIDI) ช่วงวินาที a..b และส่วนเบี่ยงเบน
func pitchOf(x []float32, a, b float64) (mean, sd float64, n int) {
	var p pitchDet
	p.init(tsr)
	var vals []float64
	for i := int((a - .1) * tsr); i < int(b*tsr); i++ {
		if p.push(float64(x[i])) && float64(i) > a*tsr && p.freq > 0 {
			vals = append(vals, hzMidi(p.freq))
		}
	}
	for _, v := range vals {
		mean += v / float64(len(vals))
	}
	for _, v := range vals {
		sd += (v - mean) * (v - mean) / float64(len(vals))
	}
	return mean, math.Sqrt(sd), len(vals)
}

func dryPreset() vocalPreset { p := vocalPresets["dry"]; p.Rev = 0; return p }

func TestVocalTune(t *testing.T) {
	mid := func(m float64) float64 { return 440 * math.Pow(2, (m-69)/12) }
	for _, c := range []struct {
		name       string
		sing, want float64
		key        int
		minor      bool
		speed      int
	}{
		{"low male flat", 45.35, 45, tuneAllKey, false, 2},
		{"male sharp", 52.4, 52, tuneAllKey, false, 1},
		{"female flat", 63.6, 64, tuneAllKey, false, 1},
		{"high female", 74.65, 75, tuneAllKey, false, 2},
		{"C major pulls C# to C or D", 60.8, 60, 0, false, 1}, // 60.8 -> C(60) ห่าง .8, D(62) ห่าง 1.2
		{"A minor keeps C", 59.7, 60, 9, true, 1},
		{"E major G#", 67.7, 68, 4, false, 1},
	} {
		in := synthVoice(3, func(float64) float64 { return mid(c.sing) })
		v := newVocal(tsr)
		v.set(vocalParams{Preset: dryPreset(), Key: c.key, Minor: c.minor, Speed: c.speed, MusDb: -8})
		out, _, _ := runVocal(v, in, nil, 480)
		m0, _, _ := pitchOf(in, 1, 2.9)
		m, sd, n := pitchOf(out, 1, 2.9)
		t.Logf("%-28s in %.2f out %.3f sd %.3f n %d", c.name, m0, m, sd, n)
		if math.Abs(m-c.want) > .06 || sd > .06 || n < 300 {
			t.Errorf("%s: out %.3f want %.0f", c.name, m, c.want)
		}
	}
	// ปิด = ระดับเสียงต้องเหมือนเดิม
	in := synthVoice(3, func(float64) float64 { return mid(57.4) })
	v := newVocal(tsr)
	v.set(vocalParams{Preset: dryPreset(), Key: tuneOffKey, MusDb: -8})
	out, _, _ := runVocal(v, in, nil, 480)
	if m, _, _ := pitchOf(out, 1, 2.9); math.Abs(m-57.4) > .03 {
		t.Errorf("off changed pitch: %.3f", m)
	}
	// แบบเนียนต้องเหลือลูกคอไว้ แบบหุ่นยนต์ต้องเรียบ
	vib := func(tt float64) float64 { return mid(60.3 + .35*math.Sin(2*math.Pi*5.5*tt)) }
	in = synthVoice(4, vib)
	var sds [3]float64
	for s := 0; s < 3; s++ {
		v := newVocal(tsr)
		v.set(vocalParams{Preset: dryPreset(), Key: 0, Speed: s, MusDb: -8})
		out, _, _ := runVocal(v, in, nil, 480)
		m, sd, _ := pitchOf(out, 1, 3.9)
		sds[s] = sd
		t.Logf("vibrato speed %d: mean %.3f sd %.3f", s, m, sd)
		if math.Abs(m-60) > .12 {
			t.Errorf("vibrato speed %d mean %.3f", s, m)
		}
	}
	if !(sds[0] > .14 && sds[2] < sds[1] && sds[1] < sds[0]) {
		t.Errorf("vibrato %v", sds)
	}
}

// เสียงต้องไม่มีจังหวะสะดุด: เทียบช่วงต่างมากสุดต่อแซมเปิลกับเสียงเข้า
func TestVocalSmooth(t *testing.T) {
	in := synthVoice(4, func(tt float64) float64 { return 150 * math.Pow(2, math.Mod(tt, 2)*.6) })
	var s shifter
	s.init(tsr)
	mx := func(x []float32) float64 {
		m := 0.0
		for i := 2; i < len(x); i++ {
			m = math.Max(m, math.Abs(float64(x[i]-2*x[i-1]+x[i-2])))
		}
		return m
	}
	for _, r := range []float64{.94, 1.06} {
		out := make([]float32, len(in))
		maxD := 0.0
		for i := range in {
			per := tsr / (150 * math.Pow(2, math.Mod(float64(i)/tsr, 2)*.6))
			out[i] = float32(s.run(float64(in[i]), r, per))
			maxD = math.Max(maxD, s.d)
		}
		a, b := mx(in[4800:]), mx(out[4800:])
		t.Logf("ratio %.2f: roughness in %.4f out %.4f, delay max %.1f ms", r, a, b, maxD/48)
		if b > a*1.6 || maxD/48 > 20 {
			t.Errorf("clicks or late: %.4f vs %.4f, %.1f ms", a, b, maxD/48)
		}
	}
}

// song เพลงจำลอง: คอร์ด + เบส + กลอง
func song(sec float64, root int, minor bool, bpm, amp float64) []float32 {
	out := make([]float32, int(sec*tsr))
	prog := [][3]int{{0, 4, 7}, {7, 11, 14}, {9, 12, 16}, {5, 9, 12}} // I V vi IV
	if minor {
		prog = [][3]int{{0, 3, 7}, {8, 12, 15}, {3, 7, 10}, {10, 14, 17}} // i VI III VII
	}
	beat := 60 / bpm
	rnd := rand.New(rand.NewSource(2))
	for i := range out {
		t := float64(i) / tsr
		c := prog[int(t/(beat*4))%4]
		x := 0.0
		tb := math.Mod(t, beat)
		for _, n := range c {
			f := 440 * math.Pow(2, float64(48+root+n-69)/12)
			for k := 1; k < 5; k++ {
				x += math.Sin(2*math.Pi*f*float64(k)*t) / float64(k*k) * .12
			}
		}
		x += .25 * math.Sin(2*math.Pi*220*math.Pow(2, float64(root+c[0]-21)/12)*t)
		x += math.Exp(-tb*28)*math.Sin(2*math.Pi*60*tb)*.7 + math.Exp(-tb*60)*(rnd.Float64()-.5)*.4
		out[i] = float32(x * amp)
	}
	return out
}

func TestVocalKeyBeat(t *testing.T) {
	ok, bad := 0, 0
	for root := 0; root < 12; root++ {
		for _, mn := range []bool{false, true} {
			bpm := 72 + float64(root)*6
			var e musicEar
			e.init(tsr)
			for _, x := range song(24, root, mn, bpm, .3) {
				e.push(float64(x))
			}
			want := root
			if mn {
				want += 12
			}
			got := e.key
			same := got == want
			if got >= 0 { // คีย์คู่ (เช่น C กับ Am) ใช้โน้ตชุดเดียวกัน
				same = same || scaleMask(got%12, got > 11) == scaleMask(root, mn)
			}
			beat := 60 / bpm
			r := e.beat / beat
			bok := math.Abs(r-1) < .03 || math.Abs(r-.5) < .02 || math.Abs(r-2) < .05
			if same {
				ok++
			}
			if !same || !bok {
				t.Logf("root %d minor %v bpm %.0f: key %d conf %.2f beat %.3f (want %.3f)", root, mn, bpm, got, e.conf, e.beat, beat)
			}
			if !bok {
				bad++
			}
		}
	}
	t.Logf("key right %d/24", ok)
	if ok < 23 || bad > 1 {
		t.Errorf("key %d/24, beat wrong %d", ok, bad)
	}
}

func rmsDb(x []float32, a, b float64) float64 {
	s, n := 0.0, 0
	for i := int(a * tsr); i < int(b*tsr); i++ {
		s += float64(x[i]) * float64(x[i])
		n++
	}
	return 10 * math.Log10(s/float64(n)+1e-12)
}

// ทุกพรีเซ็ต: ดังพอดีกับเพลงทั้งเพลงเบา/ดังและคนร้องเบา/ดัง ไม่แตก ต่างกันจริง เงียบแล้วไม่หอน
func TestVocalPresets(t *testing.T) {
	sing := func(tt float64) float64 {
		if tt > 12 {
			return 0
		}
		return 440 * math.Pow(2, (float64([]int{57, 59, 60, 64, 62, 60}[int(tt*2)%6])+.2-69)/12)
	}
	base := synthVoice(17, sing)
	tail := map[string]float64{}
	for name, p := range vocalPresets {
		for _, mg := range []float64{.35, .9} {
			mus := song(17, 0, false, 100, mg)
			for _, vg := range []float64{.35, 1.6} {
				in := make([]float32, len(base))
				for i := range in {
					in[i] = base[i] * float32(vg)
				}
				v := newVocal(tsr)
				v.set(vocalParams{Preset: p, Key: tuneAutoKey, Speed: 1, MusDb: -8})
				l, r, ml := runVocal(v, in, mus, 512)
				pk := 0.0
				for i := range l {
					pk = math.Max(pk, math.Max(math.Abs(float64(l[i])), math.Abs(float64(r[i]))))
					if l[i] != l[i] {
						t.Fatalf("%s NaN", name)
					}
				}
				vo, mu := rmsDb(l, 8, 12), rmsDb(ml, 8, 12)-8
				t.Logf("%-8s music %.2f voice %.2f: voice %.1f dB, music %.1f dB, over %.1f (want ~%.0f), peak %.2f, key %d beat %.2f, tail %.1f %.1f", name, mg, vg, vo, mu, vo-mu, p.Over, pk, v.ear.key, v.ear.beat, rmsDb(l, 12.1, 12.3)-vo, rmsDb(l, 12.6, 13.1)-vo)
				if pk > .9 {
					t.Errorf("%s peak %.2f", name, pk)
				}
				if d := vo - mu - p.Over; d < -4 || d > 8 {
					t.Errorf("%s voice off by %.1f dB", name, d)
				}
				tail[name] = rmsDb(l, 12.6, 13.1) - vo
				if q := rmsDb(l, 16.5, 17); q > vo-35 {
					t.Errorf("%s still ringing %.1f", name, q-vo)
				}
			}
		}
	}
	if !(tail["hall"] > tail["ballad"] && tail["ballad"] > tail["natural"] && tail["echo"] > tail["pop"] && tail["pop"] > tail["dry"] && tail["hall"] > tail["rap"]+15) {
		t.Errorf("presets too alike: %v", tail)
	}
}

func BenchmarkVocal(b *testing.B) {
	in := synthVoice(1, func(float64) float64 { return 180 })
	mus := song(1, 0, false, 100, .3)
	v := newVocal(tsr)
	v.set(vocalParams{Preset: vocalPresets["ballad"], Key: tuneAutoKey, Speed: 1, MusDb: -8})
	b.ResetTimer()
	for i := 0; i < b.N; i++ {
		runVocal(v, in, mus, 480)
	}
}
