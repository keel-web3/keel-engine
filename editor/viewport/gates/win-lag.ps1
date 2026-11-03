# The E3 lag gate on Windows: click to light on the screen, the shell against a plain window. [private]
#   win-lag.ps1 <work folder>
param($work)
$out = "$work\lag"; New-Item -ItemType Directory -Force $out | Out-Null
$tool = "$work\e3\editor\viewport\build\Release\win-latency.exe"
$vp = "$work\viewport\build\Release\keel-viewport.exe"
function Clean { Get-Process electron,keel-viewport,keel-core -ErrorAction SilentlyContinue | Stop-Process -Force; Start-Sleep 2 }
$base = Join-Path $env:TEMP "keel-lag-$PID"; New-Item -ItemType Directory -Force $base | Out-Null
Copy-Item -Recurse "$work\fixtures\orbit-run" "$base\orbit-run"
$env:KEEL_VP_PROBE = '1'; $env:KEEL_E0_NOFOCUS = '1'; $env:KEEL_USER_DATA = "$base\data"; $env:KEEL_PROJECT = "$base\orbit-run"
Start-Process npx.cmd -WorkingDirectory "$work\shell" -ArgumentList 'electron','.' -WindowStyle Hidden | Out-Null
Start-Sleep 9
& $tool 120 *>&1 | Out-File -Encoding ascii "$out\lag-shell.json"
Clean
$list = Get-ChildItem "$base\orbit-run\.keel\local\assets\*7*.txt" | Select-Object -First 1
Start-Process node -ArgumentList "$work\e3\editor\viewport\gates\bare.mjs",$vp,$list.FullName,$list.BaseName -WindowStyle Hidden | Out-Null
Start-Sleep 4
& $tool 120 *>&1 | Out-File -Encoding ascii "$out\lag-bare.json"
Clean
Get-Process node -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.MainWindowTitle -eq '' -and $_.CommandLine -like '*bare.mjs*' } | Stop-Process -Force
Remove-Item -Recurse -Force $base -ErrorAction SilentlyContinue
