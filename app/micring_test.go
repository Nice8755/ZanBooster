//go:build windows

package main

import (
	"math"
	"testing"
)

// นาฬิกาสองตัวไม่ตรงกัน: ต้องไม่ขาด ไม่สะสมดีเลย์
func TestRingDrift(t *testing.T) {
	for _, ppm := range []float64{-300, 0, 300} {
		q := newRing(96, false)
		in := make([]float32, 480)
		out := make([]float32, 144)
		var tin, tout, ph, max float64
		for tout < 60 {
			if tin <= tout {
				for i := range in {
					in[i] = float32(.5 * math.Sin(ph))
					ph += 2 * math.Pi * 440 / wsRate
				}
				q.push(in, in)
				tin += 480.0 / wsRate * (1 + ppm*1e-6)
				continue
			}
			q.pull(out, out)
			tout += 144.0 / wsRate
			if tout > 20 {
				max = math.Max(max, q.ms())
			}
		}
		if q.miss > 3 || max > 20 {
			t.Errorf("ppm %v: miss %d max %.1f ms", ppm, q.miss, max)
		}
	}
}

func TestMusLevel(t *testing.T) {
	for _, amp := range []float64{.01, .1, .7} {
		var m musLevel
		l, r := make([]float32, 480), make([]float32, 480)
		e := 0.0
		for k := 0; k < 500; k++ {
			for i := range l {
				l[i] = float32(amp * math.Sin(2*math.Pi*300*float64(k*480+i)/wsRate))
				r[i] = l[i]
			}
			m.run(l, r)
			e = 0
			for _, x := range l {
				e += float64(x) * float64(x) / 480
			}
		}
		want := -19.0
		if amp == .01 {
			want = -29
		}
		if d := 10 * math.Log10(e); math.Abs(d-want) > 1.5 {
			t.Errorf("amp %v -> %.1f dB want %.0f", amp, d, want)
		}
	}
}
