@echo off
rem Opens the Electron + Weft test shell. Windows uses the page already built on Mac.
cd /d "%~dp0electron"
npx electron .
