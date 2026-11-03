# Reruns the two Windows steps that need fixing, in the desktop session. [private]
$root = Split-Path $PSScriptRoot
cd $root
$out = "$root\results\raw\win"
$vp = "$root\build\viewport\Release\keel-e0-viewport.exe"
$tool = "$root\build\viewport\Release\win-latency.exe"
$qt = "$root\build\qt\Release\keel-e0-qt.exe"
function Clean { Get-Process electron,keel-e0-viewport,keel-e0-qt -ErrorAction SilentlyContinue | Stop-Process -Force; Start-Sleep 1 }
$env:KEEL_E0_NOFOCUS = '1'
Remove-Item "$out\more.log" -ErrorAction SilentlyContinue
New-Item -Force -ItemType Directory results\eye | Out-Null
node gates\agent-eye.mjs results\eye
$env:KEEL_E0_GATE = "$out\qt-gates.json"
Start-Process -Wait $qt
$env:KEEL_E0_GATE = $null
Clean
node gates\electron-gate.mjs "$out\electron-gates.json" *> "$out\more.log"
Clean
$p = Start-Process $vp -ArgumentList '--mode','bare','--port','0','--size','1280x720' -PassThru
Start-Sleep 2
& $tool 120 *>&1 | Out-File -Encoding ascii "$out\latency-bare.json"
Clean
$p = Start-Process npx.cmd -WorkingDirectory electron -ArgumentList 'electron','.' -PassThru
Start-Sleep 6
& $tool 120 *>&1 | Out-File -Encoding ascii "$out\latency-electron.json"
Clean
$p = Start-Process $qt -PassThru
Start-Sleep 4
& $tool 120 *>&1 | Out-File -Encoding ascii "$out\latency-qt.json"
Clean
"MOREDONE" | Add-Content "$out\more.log"
