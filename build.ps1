param(
    [switch]$Install,
    [switch]$Restore,
    [switch]$Test,
    [string]$GameDir = "",
    [string]$Config = "Release",
    [string]$BuildDir = "build-msvc",
    [string]$Version = ""
)

$ErrorActionPreference = "Stop"
$DllName = "libluawgeometry.windows.template_release.x86_64.dll"
$OrigDllName = "libluawgeometry.windows.template_release.x86_64.orig.dll"
$ModProductName = "LUAW Aircraft Photos"
$ConfigFileName = "aircraft_photos.json"
$ExampleConfigFileName = "aircraft_photos.example.json"
$PhotosDirName = "aircraft_photos"

function ConvertFrom-VdfQuotedPairs {
    param([string]$Content)
    $pairs = @()
    $pattern = '"((?:\\.|[^"\\])*)"\s+"((?:\\.|[^"\\])*)"'
    foreach ($line in ($Content -split "`r?`n")) {
        $m = [regex]::Match($line, "^\s*$pattern")
        if ($m.Success) {
            $k = $m.Groups[1].Value -replace '\\\\', '\' -replace '\\"', '"'
            $v = $m.Groups[2].Value -replace '\\\\', '\' -replace '\\"', '"'
            $pairs += [PSCustomObject]@{ Key = $k; Value = $v }
        }
    }
    return $pairs
}

function Find-SteamInstallDir {
    $candidates = @(
        @{ Path = "HKCU:\Software\Valve\Steam"; Name = "SteamPath" },
        @{ Path = "HKLM:\SOFTWARE\WOW6432Node\Valve\Steam"; Name = "InstallPath" },
        @{ Path = "HKLM:\SOFTWARE\Valve\Steam"; Name = "InstallPath" }
    )
    foreach ($c in $candidates) {
        try {
            $val = (Get-ItemProperty -Path $c.Path -Name $c.Name -ErrorAction SilentlyContinue).($c.Name)
            if (-not [string]::IsNullOrWhiteSpace($val)) {
                return [System.IO.Path]::GetFullPath($val)
            }
        } catch {
            # Continue checking fallback registry keys
        }
    }
    return $null
}

function Find-LuawGameDir {
    param([string]$TargetName = "Line Up and Wait")

    $steamDir = Find-SteamInstallDir
    if (-not $steamDir) {
        return $null
    }

    $libraries = New-Object System.Collections.Generic.List[string]
    $seen = New-Object "System.Collections.Generic.HashSet[string]" ([System.StringComparer]::OrdinalIgnoreCase)

    $addLib = {
        param([string]$Path)
        if ([string]::IsNullOrWhiteSpace($Path)) { return }
        try {
            $norm = [System.IO.Path]::GetFullPath($Path).TrimEnd('\', '/')
            if ($seen.Add($norm)) {
                $libraries.Add($norm)
            }
        } catch {
            # Ignore invalid path entries in VDF
        }
    }

    & $addLib $steamDir

    $vdfCandidates = @(
        (Join-Path $steamDir "steamapps\libraryfolders.vdf"),
        (Join-Path $steamDir "config\libraryfolders.vdf")
    )
    foreach ($vdf in $vdfCandidates) {
        if (Test-Path $vdf) {
            $content = Get-Content -Path $vdf -Raw -Encoding UTF8
            foreach ($p in (ConvertFrom-VdfQuotedPairs -Content $content)) {
                if ($p.Key -ieq "path" -and -not [string]::IsNullOrWhiteSpace($p.Value)) {
                    & $addLib $p.Value
                } elseif ($p.Key -match '^\d+$' -and ($p.Value -match ':\\|:/')) {
                    & $addLib $p.Value
                }
            }
        }
    }

    # Prefer exact appmanifest_*.acf lookup
    foreach ($lib in $libraries) {
        $steamApps = Join-Path $lib "steamapps"
        if (-not (Test-Path $steamApps)) { continue }
        $manifests = Get-ChildItem -Path $steamApps -Filter "appmanifest_*.acf" -File -ErrorAction SilentlyContinue
        foreach ($manifest in $manifests) {
            $content = Get-Content -Path $manifest.FullName -Raw -Encoding UTF8
            $name = $null
            $installDir = $null
            foreach ($p in (ConvertFrom-VdfQuotedPairs -Content $content)) {
                if ($p.Key -ieq "name") { $name = $p.Value }
                elseif ($p.Key -ieq "installdir") { $installDir = $p.Value }
            }
            if ($name -and $installDir -and ($name.IndexOf($TargetName, [System.StringComparison]::OrdinalIgnoreCase) -ge 0)) {
                $candidateDir = Join-Path $steamApps (Join-Path "common" $installDir)
                if (Test-Path $candidateDir) {
                    return $candidateDir
                }
            }
        }
    }

    # Fallback to direct folder check in each library
    foreach ($lib in $libraries) {
        $candidateDir = Join-Path $lib "steamapps\common\$TargetName"
        if (Test-Path $candidateDir) {
            return $candidateDir
        }
    }

    return $null
}

function Resolve-TargetGameDir {
    param([string]$ExplicitDir)
    if (-not [string]::IsNullOrWhiteSpace($ExplicitDir)) {
        return $ExplicitDir
    }
    $detected = Find-LuawGameDir
    if (-not $detected) {
        throw "Could not auto-detect 'Line Up and Wait' via Steam. Please pass -GameDir ""C:\Path\To\Line Up and Wait""."
    }
    Write-Host "Auto-detected Steam game directory: $detected"
    return $detected
}

if ($Restore) {
    $ResolvedGameDir = Resolve-TargetGameDir -ExplicitDir $GameDir
    $TargetDll = Join-Path $ResolvedGameDir $DllName
    $OrigDll = Join-Path $ResolvedGameDir $OrigDllName
    if (-not (Test-Path $OrigDll)) {
        throw "Original DLL backup not found: $OrigDll"
    }
    Copy-Item $OrigDll $TargetDll -Force
    Remove-Item $OrigDll -Force
    Write-Host "Restored original DLL to $TargetDll and removed $OrigDll"
    exit 0
}

function Resolve-CMakeTool {
    param([Parameter(Mandatory = $true)][string]$ToolName)
    $cmd = Get-Command $ToolName -ErrorAction SilentlyContinue
    if ($cmd) {
        return $cmd.Source
    }
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $inst = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if ($inst) {
            $cand = Join-Path $inst "Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\$ToolName.exe"
            if (Test-Path $cand) {
                return $cand
            }
        }
    }
    throw "Could not find '$ToolName' on PATH or in Visual Studio CMake tools."
}

$ResolvedBuildDir = if ([System.IO.Path]::IsPathRooted($BuildDir)) { $BuildDir } else { Join-Path $PSScriptRoot $BuildDir }
$CmakeExe = Resolve-CMakeTool -ToolName "cmake"

$cmakeArgs = @("-S", $PSScriptRoot, "-B", $ResolvedBuildDir)
if (-not [string]::IsNullOrWhiteSpace($Version)) {
    $cmakeArgs += "-DLUAW_VERSION=$Version"
}

Write-Host "Configuring CMake in $ResolvedBuildDir..."
& $CmakeExe @cmakeArgs
if ($LASTEXITCODE -ne 0) {
    throw "CMake configure failed with exit code $LASTEXITCODE"
}

Write-Host "Building ($Config)..."
& $CmakeExe --build $ResolvedBuildDir --config $Config --parallel
if ($LASTEXITCODE -ne 0) {
    throw "CMake build failed with exit code $LASTEXITCODE"
}

# Support both single-config (Ninja) and multi-config (Visual Studio) generators
$OutDllCandidates = @(
    (Join-Path $ResolvedBuildDir "$Config\$DllName"),
    (Join-Path $ResolvedBuildDir $DllName)
)
$OutDll = $OutDllCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $OutDll) {
    throw "Built DLL not found in $($OutDllCandidates -join ' or ')"
}
Write-Host "Built DLL: $OutDll"

$CompanionName = "luaw-aircraft-photos.exe"
$OutExeCandidates = @(
    (Join-Path $ResolvedBuildDir "$Config\$CompanionName"),
    (Join-Path $ResolvedBuildDir $CompanionName)
)
$OutExe = $OutExeCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $OutExe) {
    throw "Built Companion App not found in $($OutExeCandidates -join ' or ')"
}
Write-Host "Built Companion App: $OutExe"

if ($Test) {
    $CtestExe = Resolve-CMakeTool -ToolName "ctest"
    Write-Host "Running ctest..."
    & $CtestExe --test-dir $ResolvedBuildDir --build-config $Config --output-on-failure
    if ($LASTEXITCODE -ne 0) {
        throw "Tests failed with exit code $LASTEXITCODE"
    }
}

if ($Install) {
    $ResolvedGameDir = Resolve-TargetGameDir -ExplicitDir $GameDir
    if (-not (Test-Path $ResolvedGameDir)) {
        throw "Game directory not found: $ResolvedGameDir"
    }
    $TargetDll = Join-Path $ResolvedGameDir $DllName
    $OrigDll = Join-Path $ResolvedGameDir $OrigDllName

    if (Test-Path $TargetDll) {
        $targetProductName = (Get-Item $TargetDll).VersionInfo.ProductName
        if ($targetProductName -eq $ModProductName) {
            if (-not (Test-Path $OrigDll)) {
                throw "Target DLL is already '$ModProductName', but original backup is missing: $OrigDll. Verify game files in Steam before installing."
            }
            Write-Host "Existing proxy DLL detected; preserving original backup: $OrigDll"
        } else {
            $needBackup = -not (Test-Path $OrigDll)
            if (-not $needBackup) {
                $targetHash = (Get-FileHash -Algorithm SHA256 $TargetDll).Hash
                $origHash = (Get-FileHash -Algorithm SHA256 $OrigDll).Hash
                if ($targetHash -ne $origHash) {
                    $needBackup = $true
                }
            }
            if ($needBackup) {
                Copy-Item $TargetDll $OrigDll -Force
                Write-Host "Updated original DLL backup: $OrigDll"
            } else {
                Write-Host "Original DLL backup is already up to date: $OrigDll"
            }
        }
    } elseif (-not (Test-Path $OrigDll)) {
        Write-Warning "Target DLL not found ($TargetDll) and no .orig.dll backup exists; installing proxy DLL without forwarding target."
    }

    Copy-Item $OutDll $TargetDll -Force
    Write-Host "Installed proxy DLL to: $TargetDll"

    # Non-destructively sync aircraft_photos (*.jpg and attribution.json, skipping preview.html)
    $SrcPhotosDir = Join-Path $PSScriptRoot $PhotosDirName
    $DstPhotosDir = Join-Path $ResolvedGameDir $PhotosDirName
    if (Test-Path $SrcPhotosDir) {
        New-Item -ItemType Directory -Force -Path $DstPhotosDir | Out-Null
        $copied = 0
        $skipped = 0
        $filesToSync = Get-ChildItem -Path $SrcPhotosDir -File | Where-Object {
            ($_.Extension -ieq ".jpg") -or ($_.Name -ieq "attribution.json")
        }
        foreach ($file in $filesToSync) {
            $dstFile = Join-Path $DstPhotosDir $file.Name
            if (Test-Path $dstFile) {
                $skipped++
            } else {
                Copy-Item -Path $file.FullName -Destination $dstFile
                $copied++
            }
        }
        Write-Host "Photo Library sync: copied=$copied, preserved existing=$skipped"
    }

    # Create default aircraft_photos.json from aircraft_photos.example.json if missing
    $SrcExampleCfg = Join-Path $PSScriptRoot $ExampleConfigFileName
    $DstCfg = Join-Path $ResolvedGameDir $ConfigFileName
    if (Test-Path $DstCfg) {
        Write-Host "Preserving existing user config: $DstCfg"
    } elseif (Test-Path $SrcExampleCfg) {
        Copy-Item -Path $SrcExampleCfg -Destination $DstCfg
        Write-Host "Created default config: $DstCfg"
    } else {
        Write-Warning "Example config not found: $SrcExampleCfg; skipping config creation."
    }
}
