package main

import "testing"

func TestZanCustomBody(t *testing.T) {
	b := zanCustomBody("Exposure=0.05;FoliageTint=0.25/0.45/0.15;Bad Key=1;Sharp=abc;ZanOwner=123456")
	want := "Techniques=ZanGrade@ZanGrade.fx\r\nTechniqueSorting=ZanGrade@ZanGrade.fx\r\n\r\n[ZanGrade.fx]\r\nExposure=0.05\r\nFoliageTint=0.25,0.45,0.15\r\nZanOwner=123456\r\n"
	if b != want {
		t.Fatalf("got %q", b)
	}
}
