@echo off
title NikoCraft - Stop
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0launcher\nikocraft.ps1" stop
timeout /t 5 >nul
