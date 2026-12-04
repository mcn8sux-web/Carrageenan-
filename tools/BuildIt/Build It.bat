@echo off
rem Drop a project folder, a GitHub .zip, a .sln or .c/.cpp files onto this file.
rem (Or double-click it and paste a GitHub address.)
title Build It
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0build-it.ps1" %*
