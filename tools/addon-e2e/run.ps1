# ทดสอบตัวเสริม Zan กับ ReShade ตัวจริง: 3 รอบ (ไม่มีตัวเสริม / ตัวเสริมปิด / ตัวเสริมเปิดพร้อมแบบ)
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$work = Join-Path $env:RUNNER_TEMP 'zan-e2e'
New-Item -ItemType Directory $work -Force | Out-Null
# ReShade ตัวรองรับตัวเสริม (แบบเดียวกับที่โปรแกรมลงให้ลูกค้า)
$page = (Invoke-WebRequest 'https://reshade.me/' -UseBasicParsing).Content
$ver = [regex]::Match($page, 'downloads/ReShade_Setup_(\d+\.\d+\.\d+)\.exe').Groups[1].Value
"ReShade $ver"
$setup = Join-Path $work 'setup.exe'
Invoke-WebRequest "https://reshade.me/downloads/ReShade_Setup_${ver}_Addon.exe" -OutFile $setup -UseBasicParsing
python -c "import zipfile,sys; z=zipfile.ZipFile(sys.argv[1]); n=[x for x in z.namelist() if x.lower().endswith('reshade64.dll')][0]; open(sys.argv[2],'wb').write(z.read(n))" $setup (Join-Path $work 'ReShade64.dll')
$cases = @(
  @{ name = 'A-noaddon'; addon = $false; zan = '' },
  @{ name = 'B-off'; addon = $true; zan = "World=0`r`nStyle1=6`r`nStyle3=6" },
  @{ name = 'C-on'; addon = $true; zan = "World=1`r`nStyle1=6`r`nStyle3=6" },
  @{ name = 'D-color'; addon = $true; zan = "World=1`r`nStyle1=2`r`nStyle3=3" }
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
  $p = Start-Process (Join-Path $d 'e2e.exe') -ArgumentList '1500' -WorkingDirectory $d -RedirectStandardOutput (Join-Path $d 'out.txt') -PassThru -NoNewWindow
  if (-not $p.WaitForExit(120000)) { "TIMEOUT (ค้าง)"; $p.Kill() }
  "exit=$($p.ExitCode)"
  Get-Content (Join-Path $d 'out.txt') -ErrorAction SilentlyContinue
  if (Test-Path (Join-Path $d 'Zan_Log.txt')) { '--- Zan_Log.txt'; Get-Content (Join-Path $d 'Zan_Log.txt') }
  if (Test-Path (Join-Path $d 'ReShade.log')) { '--- ReShade.log (addon lines)'; Select-String -Path (Join-Path $d 'ReShade.log') -Pattern 'add-on|addon|Zan|ERROR|error' | Select-Object -First 25 | ForEach-Object { $_.Line } }
}
