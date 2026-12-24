@echo off
cd /d "%~dp0"
echo ============================================================
echo   MHGU_World_DualBlades - Parse MHW Damage Numbers UI & TEX
echo ============================================================
python "%~dp0tools\parse_mhw_damage_ui.py"
echo.
pause
