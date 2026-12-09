package main

import "testing"

func TestZanShareLines(t *testing.T) {
	in := "[Zan textures]\r\n00833888a6ef6ef3=Roadgloss auto\r\n0144F614846694A4=Road box\r\n01700F4A56B4C6C4=None auto-no\r\nbad=Road\r\n0A91C3D61C236981=Sidewalk \r\n"
	want := "00833888A6EF6EF3 Roadgloss a\n0144F614846694A4 Road m\n0A91C3D61C236981 Sidewalk m\n"
	if got := zanShareLines([]byte(in)); got != want {
		t.Fatalf("got %q", got)
	}
}
