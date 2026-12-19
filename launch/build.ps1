# Builds VIcious Cycle from source ("Build from source.cmd"): finds Visual Studio's C++ tools, builds
# build\release\vicious.exe, then puts the runtime files beside it (SDL3, the D3D12 runtime, DLSS and
# Streamline: their makers' own files, not in the source) from this project's release page. Run again
# after a source update: only what changed is built.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exeDir = Join-Path $root 'build\release'
$runtimeUrl = 'https://github.com/BvtterFvcker/VIcious-Cycle/releases/latest/download/VIcious-Cycle-runtime-files.zip'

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
$missing = @('SDL3.dll', 'D3D12', 'dlss', 'streamline' | Where-Object { -not (Test-Path -LiteralPath (Join-Path $exeDir $_)) })
if ($missing) {
    Write-Host "Getting the runtime files ($($missing -join ', ')) from the release page."
    $zip = Join-Path $exeDir 'runtime-files.zip'
    try {
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        $ProgressPreference = 'SilentlyContinue'
        Invoke-WebRequest -UseBasicParsing -Uri $runtimeUrl -OutFile $zip
        Expand-Archive -LiteralPath $zip -DestinationPath $exeDir -Force
    } catch {
        Stop-Build ("The runtime files could not be downloaded ($($_.Exception.Message)). Copy SDL3.dll and the folders " +
            "D3D12, dlss and streamline from build\release of the full release into build\release here.")
    } finally { Remove-Item -LiteralPath $zip -ErrorAction SilentlyContinue }
}
Write-Host -ForegroundColor Green 'Done. Start "VIcious Cycle.cmd".'
