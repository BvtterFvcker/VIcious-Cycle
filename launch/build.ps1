# Builds VIcious Cycle from source ("Build from source.cmd"): finds Visual Studio's C++ tools, builds
# build\release\vicious.exe, then puts the runtime files beside it (SDL3, the D3D12 runtime, DLSS and
# Streamline: not in the source) from their makers' own pages (fetch.ps1). Run again after a source
# update: only what changed is built.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exeDir = Join-Path $root 'build\release'
. (Join-Path $PSScriptRoot 'fetch.ps1')

function Stop-Build([string]$why) { Write-Host -ForegroundColor Red $why; exit 1 }

# --- the compiler ------------------------------------------------------------------------------
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = if (Test-Path -LiteralPath $vswhere) { & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1 }
if (-not $vs) {
    Stop-Build ("Visual Studio's C++ tools are not installed. Get the Build Tools for Visual Studio 2022 from " +
        "https://visualstudio.microsoft.com/downloads/ and tick ""Desktop development with C++"", then run this again.")
}
$dev = Join-Path $vs 'Common7\Tools\VsDevCmd.bat'

# --- the build ---------------------------------------------------------------------------------
Write-Host 'Building. The first time takes a few minutes.'
cmd /c "`"$dev`" -arch=amd64 -host_arch=amd64 -no_logo && cd /d `"$root`" && cmake --preset release && cmake --build --preset release"
if ($LASTEXITCODE -ne 0) { Stop-Build 'The build failed; the lines above say why.' }

# --- the runtime files -------------------------------------------------------------------------
$missing = Get-MissingFiles $exeDir $fetchNeeded
if ($missing.Count) {
    Write-Host "Getting $($missing.Count) runtime files ($(Get-FetchSize $missing) MB) from their makers' pages."
    try {
        foreach ($f in $missing) { Write-Host "  $($f[1]), from $($fetchPages[$f[0]].name)"; Get-MakerFile $exeDir $f }
    } catch {
        Stop-Build ("The runtime files could not all be had: $($_.Exception.Message). Run this again, or copy SDL3.dll and " +
            "the folders D3D12, dlss and streamline from build\release of the full release into build\release here.")
    }
}
Write-Host -ForegroundColor Green 'Done. Start "VIcious Cycle.cmd".'
