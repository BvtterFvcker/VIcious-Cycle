@echo off
rem Builds VIcious Cycle from this folder's source (launch\build.ps1 says what it needs).
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0launch\build.ps1" %*
pause
