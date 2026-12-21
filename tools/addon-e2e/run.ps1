# Zan add-on end-to-end test with real ReShade (4 runs)
param([switch]$GetOnly)
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$work = Join-Path $env:RUNNER_TEMP 'zan-e2e'
New-Item -ItemType Directory $work -Force | Out-Null
$page = (Invoke-WebRequest 'https://reshade.me/' -UseBasicParsing).Content
$ver = [regex]::Match($page, 'downloads/ReShade_Setup_(\d+\.\d+\.\d+)\.exe').Groups[1].Value
"ReShade $ver"
$setup = Join-Path $work 'setup.exe'
Invoke-WebRequest "https://reshade.me/downloads/ReShade_Setup_${ver}_Addon.exe" -OutFile $setup -UseBasicParsing
python -c "import zipfile,sys; z=zipfile.ZipFile(sys.argv[1]); n=[x for x in z.namelist() if x.lower().endswith('reshade64.dll')][0]; open(sys.argv[2],'wb').write(z.read(n))" $setup (Join-Path $work 'ReShade64.dll')
python (Join-Path $PSScriptRoot 'patch_brd.py') (Join-Path $work 'ReShade64.dll')
if ($GetOnly) { cmd /c "python -m pip install -q --disable-pip-version-check pillow >nul 2>&1"; python -c "import PIL; print('pillow ok')"; exit $LASTEXITCODE }
$cases = @(
  @{ name = 'A-noaddon'; addon = $false; zan = '' },
  @{ name = 'B-off'; addon = $true; zan = "World=0`r`nStyle1=6`r`nStyle3=6" },
  @{ name = 'C-on'; addon = $true; zan = "World=1`r`nStyle1=6`r`nStyle3=6" },
  @{ name = 'D-color'; addon = $true; zan = "World=1`r`nStyle1=2`r`nStyle3=3" },
  @{ name = 'E-wet'; addon = $true; zan = "World=1`r`nStyle1=0`r`nWet=1" },
  @{ name = 'F-wetzan'; addon = $true; zan = "World=1`r`nStyle1=6`r`nStyle3=6`r`nWet=0.6" },
  @{ name = 'G-wet1rt'; addon = $true; zan = "World=1`r`nStyle1=0`r`nWet=1"; args = '4600 single' }
)
foreach ($c in $cases) {
  $d = Join-Path $work $c.name
  New-Item -ItemType Directory $d -Force | Out-Null
  Copy-Item (Join-Path $root 'e2e.exe') $d
  Copy-Item (Join-Path $work 'ReShade64.dll') (Join-Path $d 'd3d11.dll')
  if ($c.addon) { Copy-Item (Join-Path $root 'app\assets\addon\zan.addon64') (Join-Path $d 'Zan.addon64') }
  $ini = "[GENERAL]`r`nEffectSearchPaths=.\`r`nPerformanceMode=1`r`n[OVERLAY]`r`nTutorialProgress=4`r`n"
  if ($c.zan) { $ini += "[ZAN]`r`n$($c.zan)`r`n" }
  Set-Content (Join-Path $d 'ReShade.ini') $ini -Encoding ASCII
  "===== $($c.name)"
  $p = Start-Process (Join-Path $d 'e2e.exe') -ArgumentList $(if ($c.args) { $c.args } else { '1500' }) -WorkingDirectory $d -RedirectStandardOutput (Join-Path $d 'out.txt') -PassThru -NoNewWindow
  if (-not $p.WaitForExit(240000)) { "TIMEOUT (hang)"; $p.Kill() }
  "exit=$($p.ExitCode)"
  Get-Content (Join-Path $d 'out.txt') -ErrorAction SilentlyContinue
  if (Test-Path (Join-Path $d 'Zan_Log.txt')) { '--- Zan_Log.txt'; Get-Content (Join-Path $d 'Zan_Log.txt') }
  if (Test-Path (Join-Path $d 'ReShade.log')) { '--- ReShade.log (addon lines)'; Select-String -Path (Join-Path $d 'ReShade.log') -Pattern 'add-on|Zan|ERROR|Skipping' | Select-Object -First 20 | ForEach-Object { $_.Line } }
}

# screenshots -> base64 jpg lines in the log (artifacts are not reachable from the cloud session)
cmd /c "python -m pip install -q --disable-pip-version-check pillow >nul 2>&1"
foreach ($c in $cases) { $f = Join-Path (Join-Path $work $c.name) 'shot.bmp'; if (Test-Path $f) { python -c "import sys,io,base64; from PIL import Image; b=io.BytesIO(); Image.open(sys.argv[1]).save(b,'JPEG',quality=88); s=base64.b64encode(b.getvalue()).decode(); [print('IMG',sys.argv[2],i,s[i:i+3000]) for i in range(0,len(s),3000)]" $f $c.name } }
# pass/fail: last frame of each run
$last = @{}
foreach ($c in $cases) { $l = Get-Content (Join-Path (Join-Path $work $c.name) 'out.txt') -ErrorAction SilentlyContinue | Where-Object { $_ -like 'E2E frame*' } | Select-Object -Last 1; $last[$c.name] = ($l -replace '^E2E frame \d+ ', '') }
$last.GetEnumerator() | Sort-Object Name | ForEach-Object { "RESULT $($_.Name): $($_.Value)" }
$bad = @()
if (-not $last['A-noaddon']) { $bad += 'no baseline' }
if ($last['B-off'] -ne $last['A-noaddon']) { $bad += 'World=0 changed the picture' }
function road($n) { (($last[$n] -split ' ')[1..3]) -join ' ' }
function gls($n) { (($last[$n] -split ' ')[9..11]) -join ' ' }
function tint($n) { $v = ($last[$n] -split ' ')[1..3] | ForEach-Object { [double]$_ }; ($v | Measure-Object -Maximum).Maximum - ($v | Measure-Object -Minimum).Minimum }
if ((gls 'E-wet') -eq (gls 'A-noaddon')) { $bad += 'gloss not changed (G-buffer)' }
if ((gls 'G-wet1rt') -eq (gls 'A-noaddon')) { $bad += 'gloss not changed (single target fallback)' }
if ((tint 'E-wet') -gt 3) { $bad += "wet road tinted ($(tint 'E-wet'))" }
if ((road 'E-wet') -eq (road 'A-noaddon')) { $bad += 'wet road not changed' }
if ((road 'F-wetzan') -eq (road 'C-on')) { $bad += 'wet on Zan road not changed' }
foreach ($n in 'C-on', 'D-color') {
  $a = $last['A-noaddon'] -split ' '; $b = $last[$n] -split ' '
  if (-not $last[$n] -or $a[1] -eq $b[1]) { $bad += "$n road not changed" }
  if (-not $last[$n] -or $a[5] -eq $b[5]) { $bad += "$n leaves not changed" }
}
if ($bad.Count) { "E2E FAIL: $($bad -join '; ')"; exit 1 }
"E2E PASS: roads, leaves, wet road and road gloss change with real ReShade"
