param(
    [string]$ZigPath = 'D:\Games\mhgu_mod_dev\tools\zig-windows-x86_64-0.14.0\zig.exe',
    [switch]$Deploy,
    [switch]$Package,
    [string]$GameModsDir = 'D:\Games\V0.20.0\mods'
)

$ErrorActionPreference = 'Stop'
$projRoot = Split-Path -Parent $PSScriptRoot
$bld      = Join-Path $projRoot 'build'
$modRoot  = Join-Path $projRoot 'release\MHGU_World_DualBlades'
$outDir   = Join-Path $modRoot 'romfs\nativeNX\plugins'
$arcDir   = Join-Path $modRoot 'romfs\nativeNX\arc\forge'
$zigCache = Join-Path $bld 'zig_cache'
New-Item -ItemType Directory -Force -Path $bld, $outDir, $arcDir, $zigCache | Out-Null
$env:ZIG_LOCAL_CACHE_DIR  = $zigCache
$env:ZIG_GLOBAL_CACHE_DIR = $zigCache
$env:TEMP                 = $zigCache
$env:TMP                  = $zigCache

if (-not (Test-Path $ZigPath)) {
    throw "Zig compiler not found at: $ZigPath (pass -ZigPath <path>)"
}

$cflags = @(
    '-target', 'arm-freestanding-eabi',
    '-mcpu=cortex_a57',
    '-mfloat-abi=softfp',
    '-mfpu=neon',
    '-marm',
    '-O2',
    '-fPIC',
    '-fvisibility=hidden',
    '-ffreestanding',
    '-fno-exceptions',
    '-fno-asynchronous-unwind-tables',
    '-fno-unwind-tables',
    '-fno-stack-protector',
    '-Wall', '-Wextra', '-Werror',
    '-I', (Join-Path $projRoot 'src'),
    '-I', 'D:\Games\mhgu_mod_dev\src'
)

$ldflags = @(
    'ld.lld',
    '-m', 'armelf_linux_eabi',
    '-shared',
    '--hash-style=sysv',
    '--allow-shlib-undefined',
    '--build-id=none',
    '-z', 'max-page-size=0x1000',
    '-Bsymbolic',
    '-T', 'D:\Games\mhgu_mod_dev\tools\nro.ld'
)

$crt0 = Join-Path $bld 'nro_crt0.o'
$obj  = Join-Path $bld 'world_db_m1.o'
$elf  = Join-Path $bld 'world_db_m1.elf'
$nro  = Join-Path $outDir 'world_db_m1.nro'

Write-Host '[1/4] Compiling nro_crt0.S...'
& $ZigPath cc @cflags -c 'D:\Games\mhgu_mod_dev\tools\nro_crt0.S' -o $crt0
if ($LASTEXITCODE -ne 0) { throw 'nro_crt0.S failed' }

Write-Host '[2/4] Compiling world_db_m1.c (M2+M3)...'
& $ZigPath cc @cflags -c (Join-Path $projRoot 'src\world_db_m1.c') -o $obj
if ($LASTEXITCODE -ne 0) { throw 'world_db_m1.c failed' }

Write-Host '[3/4] Linking ELF -> NRO...'
& $ZigPath @ldflags $crt0 $obj -o $elf
if ($LASTEXITCODE -ne 0) { throw 'Link failed' }

node 'D:\Games\mhgu_mod_dev\tools\elf2nro.js' $elf $nro
if ($LASTEXITCODE -ne 0) { throw 'elf2nro failed' }

$size = (Get-Item $nro).Length
Write-Host "[4/4] Built $nro ($size bytes)"

$arcFiles = @('world_db_audio.arc', 'world_db_fx.arc', 'world_db_mot.arc')
foreach ($af in $arcFiles) {
    $ap = Join-Path $arcDir $af
    if (Test-Path $ap) {
        $as = (Get-Item $ap).Length
        Write-Host "[ASSET] $af ($as bytes)"
    } else {
        Write-Warning "[ASSET] Missing $ap"
    }
}

if ($Deploy) {
    $dstPlg = Join-Path $GameModsDir 'MHGU_World_DualBlades\romfs\nativeNX\plugins'
    $dstArc = Join-Path $GameModsDir 'MHGU_World_DualBlades\romfs\nativeNX\arc\forge'
    New-Item -ItemType Directory -Force -Path $dstPlg, $dstArc | Out-Null
    Copy-Item -Force $nro (Join-Path $dstPlg 'world_db_m1.nro')
    Write-Host "[DEPLOY] Deployed $dstPlg\world_db_m1.nro"
    foreach ($af in $arcFiles) {
        $ap = Join-Path $arcDir $af
        if (Test-Path $ap) {
            Copy-Item -Force $ap (Join-Path $dstArc $af)
            Write-Host "[DEPLOY] Deployed $dstArc\$af"
        }
    }
} else {
    Write-Host '[INFO] 未传入 -Deploy，仅输出到工程 release 目录。'
}

if ($Package) {
    $zipPath = Join-Path $projRoot 'release\MHGU_World_DualBlades_Latest.zip'
    if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
    Compress-Archive -Path $modRoot -DestinationPath $zipPath -CompressionLevel Optimal
    $zSize = (Get-Item $zipPath).Length
    Write-Host "[PACKAGE] Created $zipPath ($zSize bytes)"
}
