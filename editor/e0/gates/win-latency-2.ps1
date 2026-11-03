# Gate 4 on Windows when the screen can't be read: click to Present returning, inside the viewport. [private]
$root = Split-Path $PSScriptRoot
cd $root
$out = "$root\results\raw\win"
$vp = "$root\build\viewport\Release\keel-e0-viewport.exe"
$tool = "$root\build\viewport\Release\win-latency.exe"
$qt = "$root\build\qt\Release\keel-e0-qt.exe"
function Clean { Get-Process electron,keel-e0-viewport,keel-e0-qt -ErrorAction SilentlyContinue | Stop-Process -Force; Start-Sleep 1 }
$env:KEEL_E0_NOFOCUS = '1'
Remove-Item "$out\click-*.txt","$out\lat2.log" -ErrorAction SilentlyContinue
$env:KEEL_E0_CLICKLOG = "$out\click-bare.txt"
$p = Start-Process $vp -ArgumentList '--mode','bare','--port','0','--size','1280x720' -PassThru
Start-Sleep 2; & $tool 120 *>&1 | Out-File -Encoding ascii "$out\latency-bare.json"; Clean
$env:KEEL_E0_CLICKLOG = "$out\click-electron.txt"
$p = Start-Process npx.cmd -WorkingDirectory electron -ArgumentList 'electron','.' -PassThru
Start-Sleep 6; & $tool 120 *>&1 | Out-File -Encoding ascii "$out\latency-electron.json"; Clean
$env:KEEL_E0_CLICKLOG = "$out\click-qt.txt"
$p = Start-Process $qt -PassThru
Start-Sleep 4; & $tool 120 *>&1 | Out-File -Encoding ascii "$out\latency-qt.json"; Clean
"LAT2DONE" | Set-Content "$out\lat2.log"
