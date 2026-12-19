@echo off
rem Opens the VIcious Cycle launcher window (launch\launcher.ps1). The test launcher stays: VIcious Cycle Test.cmd
start "" powershell -STA -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File "%~dp0launch\launcher.ps1"
