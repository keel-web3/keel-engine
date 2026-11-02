# Runs in the signed-in user's session: starts Xenia Canary on the .xex with settings of its own in the run folder, waits
# for the game's report, takes Xenia's window with PrintWindow and stops Xenia by its PID.
param([string]$Dir, [int]$Limit)
$ErrorActionPreference = 'Stop'
$result = 'failed'
try {
  Add-Type -AssemblyName System.Drawing
  Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class Win {
  [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
  [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr window, out Rect rect);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr window, IntPtr dc, uint flags);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  delegate bool Each(IntPtr window, IntPtr data);
  [DllImport("user32.dll")] static extern bool EnumWindows(Each each, IntPtr data);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint pid);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr window, System.Text.StringBuilder text, int size);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr window);
  public static string[] Titles(int pid) {
    var found = new System.Collections.Generic.List<string>();
    EnumWindows((w, d) => {
      uint p;
      GetWindowThreadProcessId(w, out p);
      if (p == pid && IsWindowVisible(w)) { var t = new System.Text.StringBuilder(256); GetWindowText(w, t, 256); found.Add(t.ToString()); }
      return true;
    }, IntPtr.Zero);
    return found.ToArray();
  }
}
'@
  # Without this, on a scaled display the client size comes back in scaled units and the still keeps only its top left.
  [void][Win]::SetProcessDPIAware()
  function Shoot([IntPtr]$window, [string]$path) {
    $rect = New-Object Win+Rect
    [void][Win]::GetClientRect($window, [ref]$rect)
    $bitmap = New-Object System.Drawing.Bitmap ($rect.Right - $rect.Left), ($rect.Bottom - $rect.Top)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    $dc = $graphics.GetHdc()
    # 3 is PW_CLIENTONLY with PW_RENDERFULLCONTENT, which takes a D3D window's own picture even when it's covered.
    [void][Win]::PrintWindow($window, $dc, 3)
    $graphics.ReleaseHdc($dc)
    $bitmap.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
  }
  $exe = Join-Path $env:USERPROFILE 'work\tools\xenia-canary-9369464\xenia_canary.exe'
  $flags = @('--gpu=d3d12', '--apu=nop', '--hid=nop', '--discord=false', '--fullscreen=false', '--vsync=true',
    '--allow_game_relative_writes=true', "--storage_root=`"$Dir\storage`"", "--content_root=`"$Dir\content`"",
    "--cache_root=`"$Dir\cache`"", "--log_file=`"$Dir\xenia.log`"", "`"$Dir\game.xex`"")
  $xenia = Start-Process -FilePath $exe -ArgumentList $flags -PassThru
  $end = (Get-Date).AddSeconds($Limit)
  while (-not (Test-Path "$Dir\report.sav") -and (Get-Date) -lt $end -and -not $xenia.HasExited) { Start-Sleep -Milliseconds 500 }
  if (Test-Path "$Dir\report.sav") {
    # The game keeps drawing its last frame after the report; give the window a moment to show it.
    Start-Sleep -Seconds 2
    $xenia.Refresh()
    Shoot $xenia.MainWindowHandle "$Dir\shot.png"
    $result = 'ok'
  } else {
    $result = if ($xenia.HasExited) { "Xenia stopped, code $($xenia.ExitCode)" } else { 'no report in time' }
    # For finding out why: the titles of Xenia's windows, and its main window's picture. Never the whole screen, which
    # is the signed-in user's own.
    $titles = [Win]::Titles($xenia.Id) -join ' | '
    $result = "$result; windows: $titles"
    $xenia.Refresh()
    if (-not $xenia.HasExited -and $xenia.MainWindowHandle -ne [IntPtr]::Zero) { Shoot $xenia.MainWindowHandle "$Dir\screen.png" }
  }
  if (-not $xenia.HasExited) { Stop-Process -Id $xenia.Id -Force }
} catch {
  $result = "error: $_"
}
Set-Content -Path "$Dir\done.txt" -Value $result
