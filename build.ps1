param(
    [string]$ZigExe = '',
    [switch]$TestProbe,
    [switch]$Package,
    [switch]$Deploy,
    [string]$GameModsDir = ''
)
$ErrorActionPreference = 'Stop'
& (Join-Path $PSScriptRoot 'tools\build_world_db_m1.ps1') -ZigExe $ZigExe -TestProbe:$TestProbe -Package:$Package -Deploy:$Deploy -GameModsDir $GameModsDir
if ($LASTEXITCODE -ne 0) { throw 'World DualBlades build failed' }
