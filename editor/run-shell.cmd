@echo off
rem Opens the KEEL Editor shell. Windows uses the page built on the Mac.
cd /d "%~dp0shell"
npx electron .
