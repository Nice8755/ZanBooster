//go:build windows

package main

import "testing"

func TestGameDirRules(t *testing.T) {
	games := []string{`D:\SteamLibrary\steamapps\common\Elden Ring\Game\eldenring.exe`, `C:\Program Files\Epic Games\Fortnite\x.exe`, `C:\Riot Games\VALORANT\live\v.exe`, `E:\Games\MyGame\game.exe`, `C:\XboxGames\Forza\Content\f.exe`}
	for _, p := range games {
		if !gameDirRx.MatchString(p) {
			t.Errorf("should be a game folder: %s", p)
		}
	}
	for _, p := range []string{`C:\Program Files\Google\Chrome\chrome.exe`, `C:\Windows\explorer.exe`, `C:\Users\a\AppData\Local\Discord\app\Discord.exe`} {
		if gameDirRx.MatchString(p) {
			t.Errorf("should not be a game folder: %s", p)
		}
	}
	for _, n := range []string{"steam.exe", "epicgameslauncher.exe", "unitycrashhandler64.exe", "easyanticheat.exe", "steamwebhelper.exe", "battle.net.exe"} {
		if !notGameRx.MatchString(n) {
			t.Errorf("should be skipped: %s", n)
		}
	}
	for _, n := range []string{"eldenring.exe", "game.exe", "cs2.exe"} {
		if notGameRx.MatchString(n) {
			t.Errorf("should not be skipped: %s", n)
		}
	}
}
