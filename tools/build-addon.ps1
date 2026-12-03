# สร้างตัวเสริม Zan ของ ReShade (addon/zan.cpp → app/assets/addon/zan.addon64) ด้วย MSVC บนเครื่อง Windows (CI)
#   powershell -File tools/build-addon.ps1
# ใช้หัวไฟล์ ReShade 6.3.3 (ตัวเสริมใช้ได้กับ ReShade 6.3.3 ขึ้นไป) + ImGui ตามที่ ReShade รุ่นนั้นกำหนด
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$out = Join-Path $root 'app\assets\addon\zan.addon64'
$rs = Join-Path $env:TEMP 'zb-reshade-6.3.3'
if (-not (Test-Path "$rs\deps\imgui\imgui.h")) {
  Remove-Item $rs -Recurse -Force -ErrorAction SilentlyContinue
  git clone -q --depth 1 --branch v6.3.3 https://github.com/crosire/reshade $rs
  if ($LASTEXITCODE) { throw 'clone reshade failed' }
  git -C $rs submodule update -q --init --depth 1 deps/imgui
  if ($LASTEXITCODE) { throw 'clone imgui failed' }
}
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'MSVC not found' }
$obj = Join-Path $env:TEMP 'zb-addon-obj'; New-Item -ItemType Directory $obj -Force | Out-Null
$src = Join-Path $root 'addon\zan.cpp'
$cmd = "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && cl /nologo /LD /O2 /MT /std:c++17 /EHsc /utf-8 /W3 /DNDEBUG /I`"$rs\include`" /I`"$rs\deps\imgui`" /Fo`"$obj\\`" `"$src`" /Fe`"$obj\zan.dll`" /link /DLL user32.lib"
cmd /c $cmd
if ($LASTEXITCODE) { throw 'addon build failed' }
Copy-Item "$obj\zan.dll" $out -Force
"addon: $out ($((Get-Item $out).Length) bytes)"
