@echo off
title NikoCraft - Start
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0launcher\nikocraft.ps1" start
if errorlevel 1 pause & exit /b 1
timeout /t 5 >nul
