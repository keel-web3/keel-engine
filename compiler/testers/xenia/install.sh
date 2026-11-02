#!/bin/sh
# Puts Xenia Canary 9369464 (BSD-3-Clause) on the PC's Windows side, in %USERPROFILE%\work\tools, checked by its release
# sha256. It needs no firmware, keys or system files from Microsoft.
set -eu
ssh -o ConnectTimeout=8 windows 'if not exist %USERPROFILE%\work\tools\xenia-canary-9369464 mkdir %USERPROFILE%\work\tools\xenia-canary-9369464'
ssh -o ConnectTimeout=8 windows 'cd /d %USERPROFILE%\work\tools\xenia-canary-9369464 && curl.exe -sSL -o xenia_canary_windows.zip https://github.com/xenia-canary/xenia-canary-releases/releases/download/9369464/xenia_canary_windows.zip && certutil -hashfile xenia_canary_windows.zip SHA256 | findstr 69cded77b325ce73b0eea26c7ae517e48db72a4c27675e3bf3b59c96648f5056 && tar -xf xenia_canary_windows.zip'
# Xenia shows a one-time notice (a link to its quickstart guide) on first start and waits for an answer. This records it
# as answered, as clicking No does, in Xenia's own registry value.
ssh -o ConnectTimeout=8 windows 'reg add HKCU\SOFTWARE\Xenia /v XEFLAGS /t REG_QWORD /d 1 /f'
