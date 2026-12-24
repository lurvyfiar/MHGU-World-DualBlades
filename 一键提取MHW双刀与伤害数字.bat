@echo off
cd /d "%~dp0"
echo ============================================================
echo   MHGU_World_DualBlades - MHW One-Click Asset Extractor
echo ============================================================
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\mhw_extract_helper.ps1"
echo.
pause
