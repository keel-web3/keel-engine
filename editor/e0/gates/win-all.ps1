# Every Windows gate. Runs in the desktop session, because services can't open windows. [private]
$root = Split-Path $PSScriptRoot
cd $root
$out = "$root\results\raw\win"
New-Item -Force -ItemType Directory $out | Out-Null
$vp = "$root\build\viewport\Release\keel-e0-viewport.exe"
$tool = "$root\build\viewport\Release\win-latency.exe"
$qt = "$root\build\qt\Release\keel-e0-qt.exe"
$qtTest = "$root\build\qt\Release\keel-e0-qt-test.exe"
function Log($m) { "$(Get-Date -f HH:mm:ss) $m" | Tee-Object -Append "$out\all.log" }
Log start
$el = 0; $q = 0
foreach ($i in 1..20) {
  Push-Location electron
  $env:KEEL_E0_HIDE = $null
  npx playwright test *> "$out\electron-run-$i.txt"
  if ($LASTEXITCODE -eq 0) { $el++ }
  Pop-Location
  & $qtTest *> "$out\qt-run-$i.txt"
  if ($LASTEXITCODE -eq 0) { $q++ }
}
"{`"electron_green`":$el,`"qt_green`":$q,`"runs`":20}" | Set-Content "$out\gate9.json"
Log "gate9 electron $el qt $q"
node gates\start-gate.mjs qt "$out\start-qt.json"
node gates\start-gate.mjs electron "$out\start-electron.json"
Log start-gates
$env:KEEL_E0_GATE = "$out\qt-gates.json"; $env:KEEL_E0_NOFOCUS = '1'
Start-Process -Wait $qt
$env:KEEL_E0_GATE = $null
node gates\electron-gate.mjs "$out\electron-gates.json"
Log gates
$p = Start-Process $vp -ArgumentList '--mode','bare','--port','0','--size','1280x720' -PassThru
Start-Sleep 2
& $tool 120 | Set-Content "$out\latency-bare.json"
Stop-Process $p
Start-Sleep 1
$p = Start-Process npx.cmd -WorkingDirectory electron -ArgumentList 'electron','.' -PassThru
Start-Sleep 6
& $tool 120 | Set-Content "$out\latency-electron.json"
Get-Process electron -ErrorAction SilentlyContinue | Stop-Process -Force
Get-Process keel-e0-viewport -ErrorAction SilentlyContinue | Stop-Process -Force
$p = Start-Process $qt -PassThru
Start-Sleep 4
& $tool 120 | Set-Content "$out\latency-qt.json"
Stop-Process $p -Force
Get-Process keel-e0-viewport -ErrorAction SilentlyContinue | Stop-Process -Force
Log latency
$a = Start-Process $qt -PassThru
Start-Sleep 305
$m = (Get-Process keel-e0-qt | Measure-Object WorkingSet64 -Sum).Sum / 1MB
$v = (Get-Process keel-e0-viewport | Measure-Object WorkingSet64 -Sum).Sum / 1MB
"{`"shell_mb`":$([int]$m),`"viewport_mb`":$([int]$v)}" | Set-Content "$out\memory-qt.json"
Stop-Process $a -Force; Get-Process keel-e0-viewport -ErrorAction SilentlyContinue | Stop-Process -Force
$a = Start-Process npx.cmd -WorkingDirectory electron -ArgumentList 'electron','.' -PassThru
Start-Sleep 305
$m = (Get-Process electron | Measure-Object WorkingSet64 -Sum).Sum / 1MB
$v = (Get-Process keel-e0-viewport | Measure-Object WorkingSet64 -Sum).Sum / 1MB
"{`"shell_mb`":$([int]$m),`"viewport_mb`":$([int]$v)}" | Set-Content "$out\memory-electron.json"
Get-Process electron -ErrorAction SilentlyContinue | Stop-Process -Force
Get-Process keel-e0-viewport -ErrorAction SilentlyContinue | Stop-Process -Force
Log ALLDONE
