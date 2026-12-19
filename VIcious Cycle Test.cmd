@echo off
rem Runs the launcher, then the game. The window closes itself when the game
rem ends normally; after a failure it stays open so the error can be read.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0launch\launch.ps1" %*
if errorlevel 1 pause
