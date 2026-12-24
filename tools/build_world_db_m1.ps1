param(
    [string]$ZigExe = '',
    [string]$ZigPath = '',
    [switch]$Deploy,
    [string]$GameModsDir = ''
)
$ErrorActionPreference = 'Stop'
if ([string]::IsNullOrWhiteSpace($ZigExe)) { $ZigExe = $ZigPath }
if ([string]::IsNullOrWhiteSpace($ZigExe)) {
    if (-not [string]::IsNullOrWhiteSpace($env:ZIG_EXE) -and (Test-Path -LiteralPath $env:ZIG_EXE)) { $ZigExe = $env:ZIG_EXE } else { $ZigExe = 'zig' }
}
$projRoot = Split-Path -Parent $PSScriptRoot
$bld      = Join-Path $projRoot 'build'
$outDir   = Join-Path $projRoot 'release\MHGU_World_DualBlades\romfs\nativeNX\plugins'
$zigCache = Join-Path $bld 'zig_cache'
New-Item -ItemType Directory -Force -Path $bld, $outDir, $zigCache | Out-Null
$env:ZIG_LOCAL_CACHE_DIR  = $zigCache
$env:ZIG_GLOBAL_CACHE_DIR = $zigCache
$env:TEMP                 = $zigCache
$env:TMP                  = $zigCache

$cflags = @(
    '-target', 'arm-freestanding-eabi', '-mcpu=cortex_a57', '-mfloat-abi=softfp', '-mfpu=neon', '-marm',
    '-O2', '-fPIC', '-fvisibility=hidden', '-ffreestanding', '-fno-exceptions',
    '-fno-asynchronous-unwind-tables', '-fno-unwind-tables', '-fno-stack-protector',
    '-Wall', '-Wextra', '-Werror',
    '-I', (Join-Path $projRoot 'src')
)
$ldflags = @(
    'ld.lld', '-m', 'armelf_linux_eabi', '-shared', '--hash-style=sysv',
    '--allow-shlib-undefined', '--build-id=none', '-z', 'max-page-size=0x1000',
    '-Bsymbolic', '-T', (Join-Path $projRoot 'tools\nro.ld')
)
$crt0 = Join-Path $bld 'nro_crt0.o'
$obj  = Join-Path $bld 'world_db_m1.o'
$elf  = Join-Path $bld 'world_db_m1.elf'
$nro  = Join-Path $outDir 'world_db_m1.nro'

& $ZigExe cc @cflags -c (Join-Path $projRoot 'tools\nro_crt0.S') -o $crt0
if ($LASTEXITCODE -ne 0) { throw 'nro_crt0.S failed' }
& $ZigExe cc @cflags -c (Join-Path $projRoot 'src\world_db_m1.c') -o $obj
if ($LASTEXITCODE -ne 0) { throw 'world_db_m1.c failed' }
& $ZigExe @ldflags $crt0 $obj -o $elf
if ($LASTEXITCODE -ne 0) { throw 'Link failed' }
& node (Join-Path $projRoot 'tools\elf2nro.js') $elf $nro
if ($LASTEXITCODE -ne 0) { throw 'elf2nro failed' }
Write-Host "[build] Built $nro ($((Get-Item -LiteralPath $nro).Length) bytes)"

if ($Deploy) {
    if ([string]::IsNullOrWhiteSpace($GameModsDir)) { throw 'Please pass -GameModsDir <path> when using -Deploy' }
    $dstDir = Join-Path $GameModsDir 'MHGU_World_DualBlades\romfs\nativeNX\plugins'
    New-Item -ItemType Directory -Force -Path $dstDir | Out-Null
    Copy-Item -LiteralPath $nro -Destination (Join-Path $dstDir 'world_db_m1.nro') -Force
    Write-Host "[DEPLOY] Deployed to $dstDir\world_db_m1.nro"
}