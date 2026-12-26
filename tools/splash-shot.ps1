# CI only: open the real exe with a theme already chosen and take a picture of the opening scene.
param([Parameter(Mandatory)][string]$Exe, [Parameter(Mandatory)][string]$Out)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$d = Join-Path $env:ProgramData 'ZanBooster'
New-Item -ItemType Directory -Force $d, $Out | Out-Null
# inferno: Christmas scene in season; the others have it turned off
foreach ($t in 'none', 'sakura', 'ice', 'inferno') {
  Remove-Item "$d\splash.json" -ErrorAction SilentlyContinue
  $s = if ($t -eq 'none') { '{"guideSeen":true}' } else { "{`"guideSeen`":true,`"theme`":`"$t`",`"xmasOpen`":$(if ($t -eq 'inferno') { 'true' } else { 'false' })}" }
  [IO.File]::WriteAllText("$d\settings.json", $s)
  $p = Start-Process -FilePath $Exe -PassThru
  foreach ($n in 1..2) {
    Start-Sleep 5
    $b = [Windows.Forms.Screen]::PrimaryScreen.Bounds
    $m = New-Object Drawing.Bitmap $b.Width, $b.Height
    $g = [Drawing.Graphics]::FromImage($m); $g.CopyFromScreen($b.Location, [Drawing.Point]::Empty, $b.Size)
    $m.Save("$Out\$t-$n.jpg", [Drawing.Imaging.ImageFormat]::Jpeg); $g.Dispose(); $m.Dispose()
  }
  "$t closed by itself: $($p.HasExited)"
  Get-CimInstance Win32_Process | Where-Object { $_.ParentProcessId -eq $p.Id } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
  Stop-Process -Id $p.Id -Force -ErrorAction SilentlyContinue
  Start-Sleep 2
}
