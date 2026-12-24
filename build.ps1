param([string]$ZigExe = '')
$ErrorActionPreference = 'Stop'
& (Join-Path $PSScriptRoot 'tools\build_world_db_m1.ps1') -ZigExe $ZigExe
if ($LASTEXITCODE -ne 0) { throw 'World DualBlades build failed' }
