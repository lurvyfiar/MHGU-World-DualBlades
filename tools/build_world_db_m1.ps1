param(
    [string]$ZigExe = '',
    [string]$ZigPath = '',
    [switch]$Deploy,
    [switch]$TestProbe,
    [switch]$Package,
    [string]$GameModsDir = ''
)

$ErrorActionPreference = 'Stop'
if ([string]::IsNullOrWhiteSpace($ZigExe)) { $ZigExe = $ZigPath }
if ([string]::IsNullOrWhiteSpace($ZigExe)) {
    if (-not [string]::IsNullOrWhiteSpace($env:ZIG_EXE) -and (Test-Path -LiteralPath $env:ZIG_EXE)) {
        $ZigExe = $env:ZIG_EXE
    } else {
        $ZigExe = 'zig'
    }
}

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
    '-I', (Join-Path $projRoot 'src')
)

if ($TestProbe) { $cflags += '-DWDB_TEST_PROBE' }

$ldflags = @(
    'ld.lld',
    '-m', 'armelf_linux_eabi',
    '-shared',
    '--hash-style=sysv',
    '--allow-shlib-undefined',
    '--build-id=none',
    '-z', 'max-page-size=0x1000',
    '-Bsymbolic',
    '-T', (Join-Path $projRoot 'tools\nro.ld')
)

$crt0 = Join-Path $bld 'nro_crt0.o'
$obj  = Join-Path $bld 'world_db_m1.o'
$elf  = Join-Path $bld 'world_db_m1.elf'
$nro  = if ($TestProbe) { Join-Path $bld 'world_db_m1.nro' } else { Join-Path $outDir 'world_db_m1.nro' }

Write-Host '[1/4] Compiling nro_crt0.S...'
& $ZigExe cc @cflags -c (Join-Path $projRoot 'tools\nro_crt0.S') -o $crt0
if ($LASTEXITCODE -ne 0) { throw 'nro_crt0.S failed' }

Write-Host '[2/4] Compiling world_db_m1.c (M2+M3)...'
& $ZigExe cc @cflags -c (Join-Path $projRoot 'src\world_db_m1.c') -o $obj
if ($LASTEXITCODE -ne 0) { throw 'world_db_m1.c failed' }

Write-Host '[3/4] Linking ELF -> NRO...'
& $ZigExe @ldflags $crt0 $obj -o $elf
if ($LASTEXITCODE -ne 0) { throw 'Link failed' }

& node (Join-Path $projRoot 'tools\elf2nro.js') $elf $nro
if ($LASTEXITCODE -ne 0) { throw 'elf2nro failed' }

$size = (Get-Item -LiteralPath $nro).Length
Write-Host "[4/4] Built $nro ($size bytes)"

$arcFiles = @('world_db_audio.arc', 'world_db_fx.arc', 'world_db_mot.arc')
foreach ($af in $arcFiles) {
    $ap = Join-Path $arcDir $af
    if (Test-Path -LiteralPath $ap) {
        $as = (Get-Item -LiteralPath $ap).Length
        Write-Host "[ASSET] $af ($as bytes)"
    }
}

if ($TestProbe -and $Package) { throw 'Probe builds cannot be packaged' }
if ($Deploy) {
    if ([string]::IsNullOrWhiteSpace($GameModsDir)) {
        throw 'Please pass -GameModsDir <path> when using -Deploy'
    }
    $dstPlg = Join-Path $GameModsDir 'MHGU_World_DualBlades\romfs\nativeNX\plugins'
    $dstArc = Join-Path $GameModsDir 'MHGU_World_DualBlades\romfs\nativeNX\arc\forge'
    New-Item -ItemType Directory -Force -Path $dstPlg, $dstArc | Out-Null
    Copy-Item -LiteralPath $nro -Destination (Join-Path $dstPlg 'world_db_m1.nro') -Force
    Write-Host "[DEPLOY] Deployed $dstPlg\world_db_m1.nro"
    if ($TestProbe) { return }
    foreach ($af in $arcFiles) {
        $ap = Join-Path $arcDir $af
        if (Test-Path -LiteralPath $ap) {
            Copy-Item -LiteralPath $ap -Destination (Join-Path $dstArc $af) -Force
            Write-Host "[DEPLOY] Deployed $dstArc\$af"
        }
    }
} else {
    Write-Host '[INFO] 未传入 -Deploy，仅输出到工程 release 目录。'
}

if ($Package) {
    $zipPath  = Join-Path $projRoot 'release\MHGU_World_DualBlades_Latest.zip'
    $guideTxt = Join-Path $projRoot 'docs\00-安装一定记得看我.txt'
    $tipTxt   = Join-Path $projRoot 'docs\00-已经有0-mhgu-sdk的话不需要覆盖.txt'
    $sdkRoot  = Join-Path $projRoot 'release\0-mhgu-sdk'
    if (-not (Test-Path -LiteralPath (Join-Path $sdkRoot 'romfs\nativeNX\plugins\mhgu-sdk.nro'))) {
        $srcSdk = if (-not [string]::IsNullOrWhiteSpace($GameModsDir)) { Join-Path $GameModsDir '0-mhgu-sdk' } else { '' }
        if ($srcSdk -and (Test-Path -LiteralPath $srcSdk)) {
            Copy-Item -LiteralPath $srcSdk -Destination $sdkRoot -Recurse -Force
        }
    }
    if (Test-Path -LiteralPath $zipPath) { Remove-Item -LiteralPath $zipPath -Force }
    $pkgItems = @()
    if (Test-Path -LiteralPath $guideTxt) { $pkgItems += $guideTxt }
    if (Test-Path -LiteralPath $tipTxt)   { $pkgItems += $tipTxt }
    if (Test-Path -LiteralPath $sdkRoot)  { $pkgItems += $sdkRoot }
    $pkgItems += $modRoot
    Compress-Archive -Path $pkgItems -DestinationPath $zipPath -CompressionLevel Optimal
    $zSize = (Get-Item -LiteralPath $zipPath).Length
    Write-Host "[PACKAGE] Created $zipPath ($zSize bytes)"
}
