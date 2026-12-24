<#
.SYNOPSIS
    MHGU_World_DualBlades One-Click MHW Asset Extractor:
    1) Scans MonsterHunterWorld.exe for damage-number RTTI/code and UI asset paths.
    2) Downloads MHWNoChunk, wwiseutil, and vgmstream-cli into tools\mhw_unpacker.
    3) Opens the MHW chunk folder, copies assets_raw path to clipboard, and launches MHWNoChunk (-Wait).
    4) After MHWNoChunk closes, unpacks all .nbnk/.npck -> .wem -> .wav automatically.
    5) Generates assets_raw\assets_manifest.md.

.EXAMPLE
    .\tools\mhw_extract_helper.ps1
    .\tools\mhw_extract_helper.ps1 -SkipNoChunk
#>
param(
    [switch]$SkipNoChunk,
    [string]$MhwDir = "D:\SteamLibrary\steamapps\common\Monster Hunter World",
    [string]$OutDir = ""
)

$ErrorActionPreference = "Stop"
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$ProjectRoot = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrWhiteSpace($OutDir)) {
    $OutDir = Join-Path $ProjectRoot "assets_raw"
}

$ToolRoot   = Join-Path $PSScriptRoot "mhw_unpacker"
$NoChunkDir = Join-Path $ToolRoot "MHWNoChunk"
$WwiseDir   = Join-Path $ToolRoot "wwiseutil"
$VgmDir     = Join-Path $ToolRoot "vgmstream"

New-Item -ItemType Directory -Force -Path $ToolRoot, $NoChunkDir, $WwiseDir, $VgmDir, $OutDir | Out-Null

function Extract-ArchiveAny {
    param([string]$ArchivePath, [string]$DestDir)
    if ($ArchivePath -like "*.zip") {
        Expand-Archive -Path $ArchivePath -DestinationPath $DestDir -Force
        return
    }
    if ($ArchivePath -like "*.rar" -or $ArchivePath -like "*.7z") {
        $sevenZip = @(
            "C:\Program Files\7-Zip\7z.exe",
            "C:\Program Files (x86)\7-Zip\7z.exe"
        ) | Where-Object { Test-Path $_ } | Select-Object -First 1
        if ($sevenZip) {
            & $sevenZip x -y "-o$DestDir" $ArchivePath | Out-Null
            return
        }
        $winrar = @(
            "C:\Program Files\WinRAR\UnRAR.exe",
            "C:\Program Files\WinRAR\WinRAR.exe",
            "C:\Program Files (x86)\WinRAR\UnRAR.exe"
        ) | Where-Object { Test-Path $_ } | Select-Object -First 1
        if ($winrar) {
            & $winrar x -y $ArchivePath "$DestDir\" | Out-Null
            return
        }
        # Windows 11 built-in bsdtar supports .rar / .7z
        $tarExe = Get-Command tar.exe -ErrorAction SilentlyContinue
        if ($tarExe) {
            & tar.exe -xf $ArchivePath -C $DestDir
            return
        }
        Write-Host "[!] Cannot auto-extract $ArchivePath (need Windows 11 tar, 7-Zip, or WinRAR)." -ForegroundColor Yellow
    }
}

function Download-LatestGitHubAsset {
    param([string]$Repo, [string]$DestDir, [string]$Pattern = "*.zip")
    $api = "https://api.github.com/repos/$Repo/releases/latest"
    Write-Host "[*] Checking latest release for $Repo ..." -ForegroundColor Cyan
    $rel = Invoke-RestMethod -Uri $api -Headers @{ "User-Agent" = "MHW-OneClick-Extractor" }
    $asset = $rel.assets | Where-Object { $_.name -like $Pattern } | Select-Object -First 1
    if (-not $asset) {
        $asset = $rel.assets | Select-Object -First 1
    }
    if (-not $asset) {
        throw "No release asset found for $Repo"
    }
    $outFile = Join-Path $DestDir $asset.name
    if (-not (Test-Path $outFile)) {
        Write-Host "[*] Downloading $($asset.name) ..." -ForegroundColor Cyan
        Invoke-WebRequest -Uri $asset.browser_download_url -OutFile $outFile
    }
    Extract-ArchiveAny -ArchivePath $outFile -DestDir $DestDir
    return $outFile
}

function Ensure-Vgmstream {
    $exe = Get-ChildItem -Path $VgmDir -Recurse -Filter "vgmstream-cli.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($exe) { return $exe }
    $zipPath = Join-Path $VgmDir "vgmstream-win64.zip"
    $urls = @(
        "https://github.com/vgmstream/vgmstream-releases/releases/download/nightly/vgmstream-win64.zip",
        "https://github.com/vgmstream/vgmstream/releases/latest/download/vgmstream-win64.zip"
    )
    foreach ($u in $urls) {
        try {
            Write-Host "[*] Downloading vgmstream-win64.zip ($u) ..." -ForegroundColor Cyan
            Invoke-WebRequest -Uri $u -OutFile $zipPath
            Expand-Archive -Path $zipPath -DestinationPath $VgmDir -Force
            $exe = Get-ChildItem -Path $VgmDir -Recurse -Filter "vgmstream-cli.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($exe) { return $exe }
        } catch {
            Write-Host "[!] Download attempt failed: $($_.Exception.Message)" -ForegroundColor Yellow
        }
    }
    return $null
}

# ==============================================================================
# Step 1: Scan MonsterHunterWorld.exe for damage-number code & UI paths
# ==============================================================================
Write-Host ""
Write-Host "[1/5] Scanning MonsterHunterWorld.exe for damage-number RTTI/code & UI paths..." -ForegroundColor Cyan
$mhwExe = Join-Path $MhwDir "MonsterHunterWorld.exe"
$reportOut = Join-Path $OutDir "damage_numbers\exe_damage_code_report.txt"
$scanPy = Join-Path $PSScriptRoot "inspect_mhw_damage_code.py"
if (Test-Path $mhwExe) {
    python $scanPy $mhwExe $reportOut
} else {
    Write-Host "[!] MonsterHunterWorld.exe not found at $mhwExe - skipping exe scan." -ForegroundColor Yellow
}

# ==============================================================================
# Step 2: Prepare MHWNoChunk / wwiseutil / vgmstream-cli
# ==============================================================================
Write-Host ""
Write-Host "[2/5] Checking and downloading extraction/audio tools..." -ForegroundColor Cyan

$noChunkExe = Get-ChildItem -Path $NoChunkDir -Recurse -Filter "MHWNoChunk.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $noChunkExe -and -not $SkipNoChunk) {
    $existingArc = Get-ChildItem -Path $NoChunkDir -File -ErrorAction SilentlyContinue | Where-Object { $_.Extension -in ".rar", ".zip", ".7z" } | Select-Object -First 1
    if ($existingArc) {
        Write-Host "[*] Extracting existing archive: $($existingArc.Name) ..." -ForegroundColor Cyan
        Extract-ArchiveAny -ArchivePath $existingArc.FullName -DestDir $NoChunkDir
        $noChunkExe = Get-ChildItem -Path $NoChunkDir -Recurse -Filter "MHWNoChunk.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
    }
}
if (-not $noChunkExe -and -not $SkipNoChunk) {
    try {
        Download-LatestGitHubAsset -Repo "JodoZT/MHWNoChunk" -DestDir $NoChunkDir -Pattern "*.rar" | Out-Null
    } catch {
        try {
            Download-LatestGitHubAsset -Repo "zhangtaoxinzi/MHWNoChunk" -DestDir $NoChunkDir -Pattern "*.rar" | Out-Null
        } catch {
            Write-Host "[!] Auto-download of MHWNoChunk failed. Please download manually into: $NoChunkDir" -ForegroundColor Yellow
        }
    }
    $noChunkExe = Get-ChildItem -Path $NoChunkDir -Recurse -Filter "MHWNoChunk.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
}

if ($noChunkExe) {
    $oodleTarget = Join-Path $noChunkExe.DirectoryName "oo2core_8_win64.dll"
    if (-not (Test-Path $oodleTarget)) {
        Write-Host "[*] Searching local game folders for oo2core_8_win64.dll (or oo2core_9_win64.dll)..." -ForegroundColor Cyan
        $realDesktop = [Environment]::GetFolderPath("Desktop")
        $realDownloads = $null
        try { $realDownloads = (New-Object -ComObject Shell.Application).NameSpace("shell:Downloads").Self.Path } catch {}
        $searchRoots = @(
            $realDesktop,
            $realDownloads,
            (Join-Path $env:USERPROFILE "Downloads"),
            (Join-Path $env:USERPROFILE "Desktop"),
            (Join-Path $env:USERPROFILE "OneDrive\Desktop"),
            "D:\SteamLibrary\steamapps\common",
            "C:\Program Files (x86)\Steam\steamapps\common",
            "D:\Games",
            "E:\SteamLibrary\steamapps\common"
        ) | Where-Object { $_ -and (Test-Path $_) } | Select-Object -Unique
        $foundOodle = $null
        foreach ($r in $searchRoots) {
            $foundOodle = Get-ChildItem -Path $r -Recurse -Filter "oo2core_8_win64.dll" -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($foundOodle) { break }
        }
        if (-not $foundOodle) {
            foreach ($r in $searchRoots) {
                $foundOodle = Get-ChildItem -Path $r -Recurse -Filter "oo2core_9_win64.dll" -ErrorAction SilentlyContinue | Select-Object -First 1
                if ($foundOodle) { break }
            }
        }
        if ($foundOodle) {
            Copy-Item -Path $foundOodle.FullName -Destination $oodleTarget -Force
            Write-Host "[+] Copied $($foundOodle.Name) from $($foundOodle.DirectoryName) -> $oodleTarget" -ForegroundColor Green
        } else {
            Write-Host "[!] Could not find oo2core_8_win64.dll / oo2core_9_win64.dll locally." -ForegroundColor Yellow
            Write-Host "    Please download oo2core_8_win64.dll (64-bit) from https://www.dll-files.com/oo2core_8_win64.dll.html" -ForegroundColor Yellow
            Write-Host "    and place it into: $($noChunkExe.DirectoryName)" -ForegroundColor Yellow
        }
    }
}

$wwiseExe = Get-ChildItem -Path $WwiseDir -Recurse -Filter "wwiseutil.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $wwiseExe) {
    try {
        Download-LatestGitHubAsset -Repo "hpxro7/wwiseutil" -DestDir $WwiseDir -Pattern "wwiseutil.exe" | Out-Null
        $wwiseExe = Get-ChildItem -Path $WwiseDir -Recurse -Filter "wwiseutil.exe" -ErrorAction SilentlyContinue | Select-Object -First 1
    } catch {
        Write-Host "[!] Auto-download of wwiseutil.exe failed. Download from https://github.com/hpxro7/wwiseutil/releases into: $WwiseDir" -ForegroundColor Yellow
    }
}

$vgmExe = Ensure-Vgmstream
if (-not $vgmExe) {
    Write-Host "[!] Auto-download of vgmstream-cli failed. Audio will stop at .wem format." -ForegroundColor Yellow
}

# ==============================================================================
# Step 3: Launch MHWNoChunk and wait for user extraction
# ==============================================================================
if (-not $SkipNoChunk) {
    Write-Host ""
    Write-Host "[3/5] Launching MHWNoChunk (close MHWNoChunk after extraction to auto-continue)..." -ForegroundColor Green
    try { Set-Clipboard -Value $OutDir } catch {}
    Write-Host "------------------------------------------------------------------" -ForegroundColor DarkGray
    Write-Host " Output path copied to clipboard (Ctrl+V in MHWNoChunk): $OutDir" -ForegroundColor Yellow
    Write-Host " Checklist in MHWNoChunk:" -ForegroundColor White
    Write-Host "  0) Check 'Combine all chunks' first, then drag chunkG0.bin from the opened chunk folder"
    Write-Host "  1) Dual Blades Animations : hm\wp\wp02  (and filter 'wp02' + '.lmt' to be safe)"
    Write-Host "  2) Dual Blades VFX/Trails : vfx\efx\wp\wp02  and  wp\sou"
    Write-Host "  3) Dual Blades Audio      : sound\wwise\Windows (*wp02* / *sou* .nbnk / .npck)"
    Write-Host "  4) Base Hunter Skeleton   : hm\f_body (any 1 base .mod3)"
    Write-Host "  5) Damage Numbers UI/Art  : ui\hud\hud_damage  +  ui\font  +  ui\vfx\epv\ui_hud"
    Write-Host "  6) Close MHWNoChunk when done -> script will auto-unpack audio & build manifest!" -ForegroundColor Green
    Write-Host "------------------------------------------------------------------" -ForegroundColor DarkGray

    $chunkDir = Join-Path $MhwDir "chunk"
    if (Test-Path $chunkDir) {
        Start-Process explorer.exe $chunkDir
    }
    if ($noChunkExe) {
        Start-Process -FilePath $noChunkExe.FullName -WorkingDirectory $noChunkExe.DirectoryName -Wait
    } else {
        Write-Host "[!] MHWNoChunk.exe not found. Extract manually to $OutDir then press Enter to continue..." -ForegroundColor Red
        Read-Host
    }
} else {
    Write-Host ""
    Write-Host "[3/5] -SkipNoChunk enabled, processing existing files in $OutDir ..." -ForegroundColor Yellow
}

# ==============================================================================
# Step 4: Auto-unpack Wwise (.nbnk/.npck -> .wem -> .wav)
# ==============================================================================
Write-Host ""
Write-Host "[4/5] Unpacking Wwise banks (.nbnk/.npck -> .wem -> .wav)..." -ForegroundColor Cyan
$banks = Get-ChildItem -Path $OutDir -Recurse -Include *.nbnk, *.npck -ErrorAction SilentlyContinue
$wemOut = Join-Path $OutDir "extracted_wem"
$wavOut = Join-Path $OutDir "extracted_wav"

if ($banks -and $wwiseExe) {
    New-Item -ItemType Directory -Force -Path $wemOut | Out-Null
    foreach ($b in $banks) {
        $subWem = Join-Path $wemOut $b.BaseName
        New-Item -ItemType Directory -Force -Path $subWem | Out-Null
        Write-Host "  [*] wwiseutil unpack: $($b.Name)" -ForegroundColor Gray
        & $wwiseExe.FullName -f $b.FullName -u -o $subWem | Out-Null
    }

    $wems = Get-ChildItem -Path $wemOut -Recurse -Filter *.wem -ErrorAction SilentlyContinue
    if ($wems -and $vgmExe) {
        New-Item -ItemType Directory -Force -Path $wavOut | Out-Null
        Write-Host "  [*] vgmstream-cli converting $($wems.Count) .wem files to .wav ..." -ForegroundColor Cyan
        foreach ($w in $wems) {
            $relParent = $w.Directory.Name
            $targetDir = Join-Path $wavOut $relParent
            New-Item -ItemType Directory -Force -Path $targetDir | Out-Null
            $wavFile = Join-Path $targetDir ($w.BaseName + ".wav")
            if (-not (Test-Path $wavFile)) {
                & $vgmExe.FullName -o $wavFile $w.FullName *> $null
            }
        }
        Write-Host "  [+] Audio conversion complete: $wavOut" -ForegroundColor Green
    } elseif ($wems) {
        Write-Host "  [+] Unpacked $($wems.Count) .wem files to $wemOut (vgmstream-cli missing, skipped WAV)." -ForegroundColor Yellow
    }
} else {
    Write-Host "  [*] No .nbnk/.npck found in $OutDir (or wwiseutil missing) - skipped audio unpack." -ForegroundColor Yellow
}

# ==============================================================================
# Step 5: Generate assets_manifest.md
# ==============================================================================
Write-Host ""
Write-Host "[5/5] Generating assets_manifest.md ..." -ForegroundColor Cyan
$manifestPath = Join-Path $OutDir "assets_manifest.md"
$allFiles = Get-ChildItem -Path $OutDir -Recurse -File -ErrorAction SilentlyContinue | Where-Object { $_.FullName -ne $manifestPath }

$categories = [ordered]@{
    "Dual Blades Animations (.lmt)"            = @(".lmt")
    "Dual Blades VFX (.efx/.epv3/.epvsp/.evwp)" = @(".efx", ".epv3", ".epvsp", ".evwp")
    "Damage Numbers & UI (.gui/.gfd/.tex)"     = @(".gui", ".gfd", ".tex")
    "Models & Skeletons (.mod3/.mrl3)"         = @(".mod3", ".mrl3")
    "Playable Audio (.wav)"                    = @(".wav")
    "Raw Wwise Banks (.nbnk/.npck)"            = @(".nbnk", ".npck")
}

$md = New-Object System.Collections.Generic.List[string]
$md.Add("# MHW Raw Extracted Assets Manifest (assets_raw)")
$md.Add("")
$md.Add("- Generated: $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')")
$md.Add("- Total files: $($allFiles.Count)")
$md.Add("- Exe damage-number scan report: damage_numbers\exe_damage_code_report.txt")
$md.Add("")

foreach ($k in $categories.Keys) {
    $exts = $categories[$k]
    $matched = @($allFiles | Where-Object { $exts -contains $_.Extension.ToLower() })
    $md.Add("## $k ($($matched.Count))")
    foreach ($f in ($matched | Select-Object -First 200)) {
        $rel = $f.FullName.Substring($OutDir.Length).TrimStart('\')
        $kb = [math]::Round($f.Length / 1KB, 1)
        $md.Add("- ``$rel`` ($kb KB)")
    }
    if ($matched.Count -gt 200) {
        $md.Add("- ... ($($matched.Count) total, showing first 200)")
    }
    $md.Add("")
}

[System.IO.File]::WriteAllLines($manifestPath, $md, [System.Text.UTF8Encoding]::new($false))
Write-Host ""
Write-Host "==================================================================" -ForegroundColor Green
Write-Host " ALL DONE!" -ForegroundColor Green
Write-Host " - Damage-number code report : $reportOut"
Write-Host " - Asset manifest            : $manifestPath"
Write-Host " - Playable WAV audio        : $wavOut"
Write-Host "==================================================================" -ForegroundColor Green
