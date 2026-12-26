package main

import (
	"encoding/json"
	"os"
	"path/filepath"
	"strings"
	"testing"
)

func TestSplashFollowsTheme(t *testing.T) {
	a := &app{dataDir: t.TempDir()}
	if a.splashInit() != "" {
		t.Fatal("no settings: must stay default")
	}
	set := filepath.Join(a.dataDir, "settings.json")
	os.WriteFile(set, []byte(`{"theme":"sakura","snd":false,"xmasOpen":false}`), 0o644)
	if js := a.splashInit(); !strings.Contains(js, `"fx":"sakura"`) || !strings.Contains(js, "__zbSnd=0") || !strings.Contains(js, "__zbXmas=0") {
		t.Fatal(js)
	}
	var m map[string]json.RawMessage
	if json.Unmarshal(splashThemes, &m) != nil || len(m) < 20 {
		t.Fatal("theme table")
	}
	for k, v := range m {
		if _, ok := splashParse(v); !ok {
			t.Fatal("bad theme ", k)
		}
	}
	if !a.splashSave(string(m["ice"])) || !strings.Contains(a.splashInit(), `"fx":"ice"`) {
		t.Fatal("saved scene must win")
	}
	if a.splashSave(`{"a":"#000000;alert(1)","fx":"ice"}`) || a.splashSave(`x`) {
		t.Fatal("bad value accepted")
	}
}
