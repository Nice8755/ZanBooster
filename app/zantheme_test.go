package main

import (
	"os"
	"path/filepath"
	"testing"
)

func TestZanThemeApplyUndo(t *testing.T) {
	d := t.TempDir()
	ini := filepath.Join(d, "ReShade.ini")
	orig := "[GENERAL]\r\nPresetPath=a.ini\r\n\r\n[STYLE]\r\nFrameRounding=0.000000\r\nStyleIndex=2\r\nWindowBg=0.1,0.1,0.1,1\r\n"
	os.WriteFile(ini, []byte(orig), 0o644)
	zanTheme(d)
	if u8IniGet(ini, "STYLE", "StyleIndex") != "4" || u8IniGet(ini, "STYLE", "SliderGrab") == "" || u8IniGet(ini, "STYLE", "FrameRounding") != "6.000000" {
		t.Fatal("theme not applied")
	}
	if u8IniGet(ini, "GENERAL", "PresetPath") != "a.ini" {
		t.Fatal("other section changed")
	}
	zanTheme(d) // ซ้ำได้
	zanThemeUndo(d)
	if u8IniGet(ini, "STYLE", "StyleIndex") != "2" || u8IniGet(ini, "STYLE", "FrameRounding") != "0.000000" || u8IniGet(ini, "STYLE", "WindowBg") != "0.1,0.1,0.1,1" {
		t.Fatal("not restored")
	}
	if fileExists(filepath.Join(d, "ReShade.zantheme")) {
		t.Fatal("mark left")
	}
}

func TestZanThemeKeepsUserStyle(t *testing.T) {
	d := t.TempDir()
	ini := filepath.Join(d, "ReShade.ini")
	os.WriteFile(ini, []byte("[STYLE]\r\nStyleIndex=5\r\n"), 0o644)
	zanTheme(d)
	if u8IniGet(ini, "STYLE", "StyleIndex") != "5" || fileExists(filepath.Join(d, "ReShade.zantheme")) {
		t.Fatal("user style changed")
	}
}
