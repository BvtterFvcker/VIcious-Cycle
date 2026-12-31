# VIcious Cycle's test launcher (started by "VIcious Cycle Test.cmd"). Pick 1 starts as the last
# run did; pick 2 asks for each: the build, the Xbox the game sees, the resolution, the upscaler,
# depth of field, the video memory limit, ray tracing and the frame cap. Then Prepare
# (vicious.exe prepare) translates every shader and makes every pipeline into cache\, its count
# shown here, and the game starts. Nothing is compiled in the game.
#
# Beside this script: options.ini (read at each launch), bindings.ini (mouse and keyboard),
# game-dir.txt (the game's folder), runtime-dir.txt (the folder the D3D12, SDL3, Streamline, DLSS
# runtime files are copied from, beside the exe, when missing), extra-env.txt (VICIOUS_*
# switches for tests), art.txt, last-run.ini (pick 1's settings).
# Saves: saves\ (copies of them: saves-kept\). Caches: cache\. Logs: logs\prepare.log, logs\last-run.log (the run before:
# logs\previous-run.log), logs\runs\ (every run's, named by its start, Xbox, preset and build).
#
# -Window: started by the window launcher (launcher.ps1, "VIcious Cycle.exe"): no menu, the picks of
# last-run.ini as the window wrote them, Prepare's progress lines in logs\prepare-progress.txt for the
# window's progress bar, an error written to logs\launcher-error.txt for the window to show.
# -PrepareOnly: Prepare alone, no game.
# -SafeStart: this start alone with safe settings (picks.ps1), said yes to after a run whose card stopped.
# -Harness <exe> <arguments>: started by bench.ps1: no menu, the picks of last-run.ini as for -Window,
# everything a start has (switches, settings, Prepare), then the benchmark harness starts the game in
# place of this script (--executable, --game and --title-settings added here), so a measured run has
# what the launcher is set to, as Play does.
param([switch]$Window, [switch]$PrepareOnly, [switch]$SafeStart, [string[]]$Harness)
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$root = Split-Path -Parent $here
$errFile = Join-Path $root 'logs\launcher-error.txt'
# A path as this window shows it: the user's own folder as %USERPROFILE% (no account name on screen).
function Hide-Home([string]$p) {
    if (-not $p -or -not $env:USERPROFILE) { return $p }
    [Regex]::Replace($p, [Regex]::Escape($env:USERPROFILE), '%USERPROFILE%', 'IgnoreCase')
}
# An error ends the launch; for the window it is also written where the window reads it.
# Its text names the user's own folder as %USERPROFILE% (players share it).
trap {
    if ($Window) {
        $m = "$($_.Exception.Message)"
        if ($env:USERPROFILE) { $m = [Regex]::Replace($m, [Regex]::Escape($env:USERPROFILE), '%USERPROFILE%', 'IgnoreCase') }
        Set-Content -LiteralPath $errFile -Encoding utf8 -Value $m
    }
    break
}
if ($Window) {
    New-Item -ItemType Directory -Force (Join-Path $root 'logs') | Out-Null
    Remove-Item -LiteralPath $errFile -ErrorAction SilentlyContinue
}
$Host.UI.RawUI.WindowTitle = 'VIcious Cycle'

# With -OffLast the last item is the off choice, numbered 0.
function Read-Choice($title, [string[]]$items, [int]$default, [switch]$OffLast) {
    Write-Host ''
    Write-Host $title -ForegroundColor Magenta
    $last = $items.Count - 1
    for ($i = 0; $i -lt $items.Count; $i++) {
        $num = if ($OffLast -and $i -eq $last) { 0 } else { $i + 1 }
        Write-Host "  $num. $($items[$i])"
    }
    $top = if ($OffLast) { $last } else { $items.Count }
    while ($true) {
        $a = "$(Read-Host "Number (Enter = $default)")".Trim()
        $n = $default
        if ($a -and -not [int]::TryParse($a, [ref]$n)) { $n = -1 }
        if ($OffLast -and $n -eq 0) { return $last }
        if ($n -ge 1 -and $n -le $top) { return $n - 1 }
        $low = if ($OffLast) { 0 } else { 1 }
        Write-Host "Type a number from $low to $top."
    }
}

$art = Join-Path $here 'art.txt'
# Neon purple by its own value (#B026FF): a colour by name is whatever the terminal's theme makes of it.
$neon = if ($Host.UI.SupportsVirtualTerminal -and -not [Console]::IsOutputRedirected) { "$([char]27)[38;2;176;38;255m" } else { '' }
$plain = if ($neon) { "$([char]27)[0m" } else { '' }
if (Test-Path $art) { Get-Content $art | ForEach-Object { Write-Host "$neon$_$plain" } }
Write-Host ''
Write-Host "$neon                              V I c i o u s   C y c l e$plain"

if (Get-Process -Name vicious, game_scarlett_master -ErrorAction SilentlyContinue) { throw 'the game is already running' }

# --- what to start: the picks (picks.ps1) ------------------------------------------------------
. (Join-Path $here 'picks.ps1')
if (-not $builds) { throw "no build: build\<diag|release|tracy>\vicious.exe is missing (cmake --build --preset diag)" }
# One key press, no Enter: 1 (or Enter) starts as the last run did, 2 asks for each.
$pick = 1
if ($Window -or $Harness) {
    if (-not $lastOk) { throw 'the launcher''s picks (launch\last-run.ini) are missing or out of date: pick them again' }
    $pick = 0
} elseif ($lastOk) {
    Write-Host ''
    Write-Host 'Setup' -ForegroundColor Magenta
    Write-Host "  1. Same as last run: $($last['build']), $($last['console']), $($last['resolution']), $(Get-UpscalerText $last['upscaler'] $last['upscaler_mode']), $(Get-VramText $lastVram), $(Get-ReadText $lastRead), ray tracing $lastRt, $(Get-CapText $lastCap), $(Get-ReflexText $lastReflex)  (1 or Enter)"
    Write-Host '  2. Choose each'
    while ($true) {
        $key = [Console]::ReadKey($true)
        if ($key.Key -eq 'Enter' -or $key.KeyChar -eq '1') { $pick = 0; break }
        if ($key.KeyChar -eq '2') { $pick = 1; break }
    }
}
$panel = $lastPanel
$crash = $lastCrash
$logo = $lastLogo
$achievements = $lastAchievements
$vsync = $lastVsync
$fgCam = $lastFgCam
$shaders = $lastShaders
if ($lastOk -and $pick -eq 0) {
    $build = $last['build']; $console = $last['console']; $size = $last['resolution']
    $upscaler = $last['upscaler']; $upscalerMode = $last['upscaler_mode']
    $dof = if ($last['depth_of_field'] -eq 'off') { 'off' } else { 'on' }
    $ao = if ($last['ambient_occlusion'] -eq 'rt') { 'rt' } else { 'game' }
    $vram = $lastVram
    $read = $lastRead
    $rt = $lastRt
    $cap = $lastCap
    $reflex = $lastReflex
    $model = $lastModel
} else {
    $build = $builds[(Read-Choice 'Which build?' $builds 1)]
    $console = $consoles[(Read-Choice 'Which Xbox?' $consoles 1)]
    $size = $sizes[(Read-Choice 'Which resolution? (the size the picture is shown at)' $sizes 3)]
    $upscaler = $upscalers[(Read-Choice 'Which upscaler?' @($upscalers | ForEach-Object { $upscalerNames[$_] }) 1)]
    $upscalerMode = 'quality'
    if ($upscaler -eq 'dlss') {
        $items = @($modeList | ForEach-Object { "$($modeNames[$_]): renders $(Get-RenderSize $size $modes[$_]), upscaled to $size" })
        $upscalerMode = $modeList[(Read-Choice "Which $($upscalerNames[$upscaler]) mode?" $items ($modeList.IndexOf('quality') + 1))]
    }
    $model = $lastModel
    if ($upscaler -eq 'dlss') { $model = $modelList[(Read-Choice 'Which DLSS model?' @('K (the lighter one)', 'L', 'M', 'E (the older kind, the lightest)') 1)] }
    $dof = @('on', 'off')[(Read-Choice 'Depth of field (DoF)? (off: about 2 fps faster, the distance stays sharp)' @("On (the game's own)", 'Off (+2 fps)') 1 -OffLast)]
    $shaders = @('off', 'on')[(Read-Choice 'Native replacement shaders?' @("Off (the game's own shaders)", "On (this project's own)") 1)]
    $ao = @('game', 'rt')[(Read-Choice 'Ambient occlusion? (ray-traced: rays through the ray-tracing scene, slower)' @("The game's own (screen-space)", 'Ray-traced') 1)]
    $vramItems = @($vramList | ForEach-Object {
        if ($_ -eq 'windows') { 'No cap' }
        elseif ($_ -eq 'auto') { "Windows' figure" }
        elseif ($_ -eq $vramList[1] -and $cardGB -ge 1) { "$((Get-VramText $_) -replace '^VRAM limit ', '') (the card's $cardGB GB less 0.5)" }
        elseif ($_ -eq '6656') { '6.5 GB (low-spec)' }
        else { (Get-VramText $_) -replace '^VRAM limit ', '' }
    })
    $vram = $vramList[(Read-Choice 'VRAM limit? (the most VRAM the game may use)' $vramItems ($vramList.IndexOf($vramDefault) + 1))]
    $readItems = @($readList | ForEach-Object {
        if ($_ -eq 'off') { 'Off (every file read from the drive when the game asks)' }
        elseif ($_ -eq 'nocap') { 'No cap (up to all the RAM)' }
        elseif ($_ -eq $readDefault) { "$((Get-ReadText $_) -replace '^RAM preload limit ', '') (the PC's $([Math]::Round($ramMB / 1024)) GB of RAM less 6 GB)" }
        else { (Get-ReadText $_) -replace '^RAM preload limit ', '' }
    })
    $read = $readList[(Read-Choice 'RAM preload limit? (the game''s files read into RAM at launch; Windows frees it when it needs the room)' $readItems ($readList.IndexOf($readDefault) + 1) -OffLast)]
    $rt = @('full', 'off')[(Read-Choice 'Ray tracing?' @("Low (console default)", 'Off (no ray-traced shadows on moving things)') 1 -OffLast)]
    $cap = $capList[(Read-Choice 'Frame rate limit? (every frame shown at the same pace: pick one the game holds in busy places)' @('15 fps', '20 fps', '24 fps', '30 fps', '40 fps', '60 fps', 'Unlimited') 1 -OffLast)]
    $reflex = $reflexList[(Read-Choice 'NVIDIA Reflex? (less input lag; frame generation keeps it on)' @('On', 'Boost (also holds the card at its top clock: more heat, little gain when the processor is the limit)', 'Off (frame generation still turns it on)') 1 -OffLast)]
    Save-Lines $lastFile @("build = $build", "console = $console", "resolution = $size", "upscaler = $upscaler", "upscaler_mode = $upscalerMode", "depth_of_field = $dof", "native_shaders = $shaders", "ambient_occlusion = $ao", "video_memory = $vram", "read_ahead = $read", "ray_tracing = $rt", "frame_cap = $cap", "reflex = $reflex", "perf_panel = $panel", "panel_window = $lastPanelWindow", "crash_report = $crash", "skip_logo = $logo", "achievements = $achievements", "vsync = $vsync", "dlss_model = $model", "dlss5 = $lastDlss5", "fg_camera = $fgCam")
}
Write-Host ''
Write-Host -ForegroundColor Magenta "Starting: $build, $console, $size, $(Get-UpscalerText $upscaler $upscalerMode), depth of field $dof, native replacement shaders $shaders, ambient occlusion $(if ($ao -eq 'rt') { 'ray-traced' } else { "the game's own" }), $(Get-VramText $vram), $(Get-ReadText $read), ray tracing $rt, $(Get-CapText $cap), $(Get-ReflexText $reflex)"

# (sandbox: release moult on twin of story, see picks.ps1. Dawn asked for in big beast's own menu goes on with same twin.)
$picked = $build
$build = Get-BuildName $picked
$exeDir = Join-Path $root "build\$build"
$exe = Join-Path $exeDir 'vicious.exe'

# --- the game and the runtime files ------------------------------------------------------------
# The per-PC files may name the user's own folder as %USERPROFILE% (no account name in them).
$gameDir = [Environment]::ExpandEnvironmentVariables((Get-Content (Join-Path $here 'game-dir.txt') -TotalCount 1).Trim())
$title = Join-Path $gameDir 'game_scarlett_master.exe'
if (-not (Test-Path $title)) { throw "no game at $title (launch\game-dir.txt)" }
# runtime-dir.txt names the folder the runtime files are copied from when the exe's folder lacks them;
# without it they are the exe's own (a package carries them there).
$runtimeFile = Join-Path $here 'runtime-dir.txt'
$runtime = if (Test-Path -LiteralPath $runtimeFile) { [Environment]::ExpandEnvironmentVariables((Get-Content -LiteralPath $runtimeFile -TotalCount 1).Trim()) } else { $exeDir }
foreach ($item in 'D3D12', 'SDL3.dll', 'streamline', 'dlss') {
    $to = Join-Path $exeDir $item
    if (Test-Path $to) { continue }
    if ($runtime -eq $exeDir) { throw "$item is missing beside $exe (launch\runtime-dir.txt can name a folder to copy it from)" }
    Copy-Item -LiteralPath (Join-Path $runtime $item) -Destination $to -Recurse
}

# --- options.ini: `key = value` lines, `;` starts a comment ------------------------------------
$ini = Join-Path $here 'options.ini'
$opt = @{ stream_budget = 'default'; recording_threads = 'default'; keyboard = 'on'; graphics = 'default' }
if (Test-Path $ini) {
    foreach ($line in Get-Content $ini) {
        $t = ($line -replace '[;#].*$', '').Trim()
        if (-not $t) { continue }
        $k, $v = $t -split '=', 2 | ForEach-Object { $_.Trim().ToLowerInvariant() }
        if ($null -eq $v -or -not $opt.ContainsKey($k)) { continue }
        $opt[$k] = $v
    }
}
if ($opt['stream_budget'] -notmatch '^(default|[1-9][0-9]{0,6})$') { throw "${ini}: stream_budget is default or a number of MB, not $($opt['stream_budget'])" }
if ($opt['recording_threads'] -notmatch '^(default|[5-9]|10)$') { throw "${ini}: recording_threads is default or 5 to 10, not $($opt['recording_threads'])" }
if ($opt['keyboard'] -notin 'on', 'off') { throw "${ini}: keyboard is on or off, not $($opt['keyboard'])" }
if ($opt['graphics'] -notin 'default', 'ultra') { throw "${ini}: graphics is default or ultra, not $($opt['graphics'])" }
# The upscaler, its mode and ray tracing are the launcher's picks (options.ini's old keys are ignored).
$opt['ray_tracing'] = $rt
$opt['upscaler'] = $upscaler
$opt['upscaler_mode'] = $upscalerMode

# --- switches: only these, none taken over from the shell ---------------------------------------
Get-ChildItem env:VICIOUS_* | ForEach-Object { Remove-Item "env:$($_.Name)" }
# Levers of launcher pulled away from birth (extra-env.txt below shouts last): choices.ini in every den,
# experimental.ini only in den of fire keeper (devkit.txt), as other dens have no hole to push them back.
$devKit = Test-Path -LiteralPath (Join-Path $here 'devkit.txt')
$switchFiles = @(Join-Path $here 'choices.ini') + @(if ($devKit) { Join-Path $here 'experimental.ini' })
# Nor is what held each run's frames back kept for anyone else.
if (-not $devKit) { $env:VICIOUS_LIMIT_LINE = '0' }
foreach ($f in $switchFiles) { if (Test-Path -LiteralPath $f) { foreach ($ln in Get-Content -LiteralPath $f) { if ($ln -match '^\s*(VICIOUS_\w+)\s*=\s*(.*?)\s*$') { Set-Item -Path "env:$($Matches[1])" -Value $Matches[2] } } } }
# Ultra's own fixes (the launcher's Advanced tab): on with the Ultra preset, off with the others; under
# Advanced the player's changes, kept in launcher.ini beside the preset's. The lighting passes in parts are on with
# every preset: they do nothing below Ultra's global illumination, which any preset can be given.
$ultraFixes = 'VICIOUS_REFL_DIRECT', 'VICIOUS_SPLIT_GI_ULTRA', 'VICIOUS_ALIAS_POOL_FULL'
$kept = @{}
$launcherIni = Join-Path $here 'launcher.ini'
if (Test-Path -LiteralPath $launcherIni) { foreach ($ln in Get-Content -LiteralPath $launcherIni) { if ($ln -match '^\s*(\w+)\s*=\s*(.*?)\s*$') { $kept[$Matches[1]] = $Matches[2] } } }
$ultraOn = $opt['graphics'] -eq 'ultra' -or $kept['quality'] -eq 'ultra'
foreach ($k in $ultraFixes) { Set-Item -Path "env:$k" -Value $(if ($ultraOn -or $k -eq 'VICIOUS_SPLIT_GI_ULTRA') { '1' } else { '0' }) }
if ($kept['advanced'] -eq 'on') {
    foreach ($pair in ("$($kept['advanced_values'])" -split ',')) {
        if ($pair -match '^(VICIOUS_\w+)=([01])$' -and $Matches[1] -in $ultraFixes) { Set-Item -Path "env:$($Matches[1])" -Value $Matches[2] }
    }
}
$extra = Join-Path $here 'extra-env.txt'
if (Test-Path $extra) { foreach ($ln in Get-Content $extra) { if ($ln -match '^\s*(VICIOUS_\w+)\s*=\s*(.*?)\s*$') { Set-Item -Path "env:$($Matches[1])" -Value ([Environment]::ExpandEnvironmentVariables($Matches[2])) } } }
# The player's mods (the launcher's Mods page, picks.ps1): only those switched on, and only while the file is the same.
$modsOn = @(Get-StartMods $root $here)
if ($modsOn.Count) { $env:VICIOUS_MODS = $modsOn -join ';' }
# Big beast's own sunrise-rate throw mark follows sunrise rate fence line: 30 under fence line of 30 or less, 1000 (its
# most) with fence line asleep, else 60.
$frameRate = if ($cap -in '15', '20', '24', '30') { '30' } elseif ($cap -eq 'off') { '1000' } else { '60' }
$env:VICIOUS_FRAME_RATE = $frameRate
# The performance panel at the start: the launcher's pick, unless extra-env.txt sets it.
# The crash report: the card's device-removed data, read into the log if the card crashes.
if ($crash -ne 'off' -and -not $env:VICIOUS_CRASH_LOGGER) { $env:VICIOUS_CRASH_LOGGER = '1' }
# The opening logo movie skipped (the game's first movie, when it plays once).
if ($logo -ne 'off' -and -not $env:VICIOUS_SKIP_LOGO) { $env:VICIOUS_SKIP_LOGO = '1' }
# No achievement counted or shown (cpp\app\achievements.cpp): picked off, or a run under a harness.
if (($achievements -eq 'off' -or $Harness) -and -not $env:VICIOUS_ACHIEVEMENTS) { $env:VICIOUS_ACHIEVEMENTS = '0' }
# V-sync: each present waits for the screen's refresh (cpp\gpu\present\dlssfg.cpp, VICIOUS_VSYNC).
if ($vsync -eq 'on' -and -not $env:VICIOUS_VSYNC) { $env:VICIOUS_VSYNC = 'on' }
# Frame generation without the camera's motion (cpp\gpu\present\dlssfg.cpp, VICIOUS_SLFG_STILL_CAMERA).
if ($fgCam -eq 'off' -and -not $env:VICIOUS_SLFG_STILL_CAMERA) { $env:VICIOUS_SLFG_STILL_CAMERA = '1' }
if (-not $env:VICIOUS_PERF_OVERLAY) { $env:VICIOUS_PERF_OVERLAY = @{ 'off' = '0'; 'fps' = 'fps'; 'gpu' = 'gpu'; 'cpu' = 'cpu'; 'full' = '1'; 'position' = 'place' }[$panel] }
if (-not $env:VICIOUS_PERF_WINDOW) { $env:VICIOUS_PERF_WINDOW = $(if ($lastPanelWindow -eq 'on') { '1' } else { '0' }) }
if ($opt['recording_threads'] -ne 'default') { $env:VICIOUS_SUBRENDER_WORKERS = $opt['recording_threads'] }
# The keys: made where there are none; an earlier version's own keys, unchanged, become the ones of now (picks.ps1).
$bindFile = Join-Path $here 'bindings.ini'
Update-BindFile $bindFile
if ($opt['keyboard'] -eq 'on') { $env:VICIOUS_MNK_BINDINGS = $bindFile }
if ($opt['ray_tracing'] -eq 'off') { $env:VICIOUS_RAY_TRACING = $opt['ray_tracing'] }
if ($opt['graphics'] -eq 'ultra') { $env:VICIOUS_GRAPHICS = 'ultra' }
# The Mirrors setting of the game's settings.ini: how far the mirror's picture is sharpened. Given here as the
# mirror's shader is made before the game reads that file (by Prewarm too).
# The saves are where the game keeps them: the variable's folder if set, else beside the project's marker
# (.vicious-root), else under %LOCALAPPDATA%\VIcious.
$savesDir = if ($env:VICIOUS_DATA_DIR) { $env:VICIOUS_DATA_DIR }
    elseif (Test-Path -LiteralPath (Join-Path $root '.vicious-root')) { Join-Path $root 'saves' }
    else { Join-Path $env:LOCALAPPDATA 'VIcious\data' }
if ($picked -eq 'sandbox' -and -not $PrepareOnly -and -not $Harness -and $savesDir -ne $sandboxDir) {
    $savesDir = New-Sandbox $savesDir
    $env:VICIOUS_DATA_DIR = $savesDir
    Write-Host 'Sandbox: this run plays on a copy of your story. Nothing you do in it is kept, and your story stays as it is'
}
$mirrorFile = Get-ChildItem -Path (Join-Path $savesDir '*\settings.ini') -ErrorAction SilentlyContinue |
    Where-Object { $_.Directory.Name -notlike '_*' } | Sort-Object LastWriteTime | Select-Object -Last 1
$mirrorLevel = if ($mirrorFile -and (Get-Content -LiteralPath $mirrorFile.FullName -Raw) -match '(?m)^\s*mirror_quality\s*=\s*(low|medium|high|ultra)\b') { $Matches[1] } else { 'high' }
$env:VICIOUS_MIRROR_LEVEL = [string]@('low', 'medium', 'high', 'ultra').IndexOf($mirrorLevel)
# The unlocks of frame generation on older cards, given here for the same reason: NVIDIA's files start before the game
# reads its settings. Off unless picked.
foreach ($pair in @(@('mfg_unlocker', 'VICIOUS_MFG_UNLOCKER'), @('dlss_mfg_unlock', 'VICIOUS_DLSSG_UNLOCK'))) {
    if ($mirrorFile -and (Get-Content -LiteralPath $mirrorFile.FullName -Raw) -match "(?m)^\s*$($pair[0])\s*=\s*on\b") { Set-Item "env:$($pair[1])" 'on' }
    else { Remove-Item "env:$($pair[1])" -ErrorAction SilentlyContinue }
}
$env:VICIOUS_UPSCALER = $(if ($opt['upscaler'] -eq 'dlss') { 'dlss' } else { 'off' })
if ($opt['upscaler'] -eq 'full') {
    # (Whole big wall painted: nothing left to stretch.)
    $env:VICIOUS_FULL_SIZE = '1'
    Write-Host "Upscaler: none, renders and shown at $size"
} elseif ($opt['upscaler'] -eq 'dlss') {
    $env:VICIOUS_UPSCALER_SCALE = $modes[$opt['upscaler_mode']].ToString([Globalization.CultureInfo]::InvariantCulture)
    Write-Host "Upscaler: $(Get-UpscalerText $opt['upscaler'] $opt['upscaler_mode']), renders $(Get-RenderSize $size $modes[$opt['upscaler_mode']]), shown at $size"
} else {
    Write-Host "Upscaler: native, renders $(Get-RenderSize $size $modes['quality']), shown at $size"
}
$env:VICIOUS_RESOLUTION = $size
# The video memory limit: the layer's card budget, in place of Windows' (unset: Windows' budget).
if ($vram -ne 'windows') { $env:VICIOUS_VIDEO_MEMORY_MB = $vram }
# The file read-ahead (cpp\hle\readwarm.cpp): the MB read into the file cache at the start; 0 none.
$env:VICIOUS_READ_WARM_MB = if ($read -eq 'off') { '0' } elseif ($read -eq 'nocap') { [string]$ramMB } else { $read }
# The DLSS model (cpp\gpu\present\dlss.cpp): K, L or M.
$env:VICIOUS_DLSS_PRESET = $model
# This project's own shaders in place of the game's, or the game's (cpp\shader\replace\replace.cpp).
$env:VICIOUS_SHADERS = if ($shaders -eq 'on') { 'native' } else { 'game' }
# Depth of field off: the programs that blur by it are translated with every pixel in focus.
if ($dof -eq 'off') { $env:VICIOUS_NO_DOF = '1' }
# Ambient occlusion ray-traced: the title's bent cones pass traces rays through its ray-tracing structures
# (shaders\replace\117143a278e9a631.compute.views `when VICIOUS_AO rt`).
# (it takes the title's structures from its ray-traced visibility pass: only with ray tracing on)
if ($ao -eq 'rt' -and $rt -ne 'off') { $env:VICIOUS_AO = 'rt' }
# The frame cap: each game tick held to its slot (cpp\gpu\memory\framecap.cpp).
if ($cap -ne 'off') { $env:VICIOUS_FRAME_CAP = $cap }
# NVIDIA Reflex: set from the start (cpp\game\tables.cpp, VICIOUS_REFLEX).
$env:VICIOUS_REFLEX = $reflex
# This folder: the game keeps the overlay window's place here.
$env:VICIOUS_LAUNCH_DIR = $here
$env:VICIOUS_DLSS_PATH = Join-Path $exeDir 'dlss'
# DLSS 5 (cpp\gpu\present\neural.cpp): opt-in, with the player's own file at build\<build>\dlss5\nvngx_dlssnr.dll.
$dlss5 = Join-Path $exeDir 'dlss5'
if ($lastDlss5 -eq 'on' -and $upscaler -eq 'dlss' -and (Test-Path -LiteralPath (Join-Path $dlss5 'nvngx_dlssnr.dll'))) { $env:VICIOUS_DLSS5_DIR = $dlss5 }
# Big wall big beast's hole stone rolled on on, where one behind gallop cracks it.
$env:VICIOUS_WINDOW_FILE = Join-Path $here 'window.ini'
# NVIDIA frame generation unlocker, used only if put at build\<build>\mfg\MFGUnlocker.dll. Its own
# Backspace menu is moved to F24 (135), which keyboards lack; frame generation is set in the launcher.
$mfg = Join-Path $exeDir 'mfg\MFGUnlocker.dll'
if ($env:VICIOUS_MFG_UNLOCKER -eq 'on' -and (Test-Path $mfg)) {
    $env:VICIOUS_MFG_UNLOCKER_DLL = $mfg
    $ui = Join-Path $exeDir 'RTX40MFG-UI.ini'
    $lines = @(); if (Test-Path $ui) { $lines = @(Get-Content $ui | Where-Object { $_ -notmatch '^\s*(ToggleKey|FirstLaunchMenuShown)\s*=' }) }
    if ($lines -notcontains '[Overlay]') { $lines += '[Overlay]' }
    $out = foreach ($line in $lines) { $line; if ($line -eq '[Overlay]') { 'ToggleKey=135'; 'FirstLaunchMenuShown=1' } }
    Set-Content -LiteralPath $ui -Encoding ascii -Value $out
}

# --- logs ------------------------------------------------------------------------------------------
# Logs get shared to find a problem: the Windows user's own folder shows in them as %USERPROFILE%, and
# a folder of any other path named as the account (D:\<name>\Games) as %USERNAME%, so no account name
# is in a log once the run or Prepare ends. Each player's own: read from their environment.
function Hide-UserFolder([string[]]$files) {
    $home_ = $env:USERPROFILE
    if (-not $home_) { return }
    # Its parts joined by \, \\ (a quoted path) or /.
    $pattern = (@($home_.TrimEnd('\').Split('\') | ForEach-Object { [Regex]::Escape($_) })) -join '(?:\\\\|\\|/)'
    # The account's name as a whole folder name of a path (between \ or /, or ending at a quote).
    $name = "$env:USERNAME"
    $namePattern = if ($name.Length -ge 3) { '(?<=[\\/])' + [Regex]::Escape($name) + '(?=[\\/"]|$)' } else { $null }
    foreach ($f in $files) {
        if (-not $f -or -not (Test-Path -LiteralPath $f)) { continue }
        try {
            $t = [IO.File]::ReadAllText($f)
            $n = [Regex]::Replace($t, $pattern, '%USERPROFILE%', 'IgnoreCase')
            if ($namePattern) { $n = [Regex]::Replace($n, $namePattern, '%USERNAME%', 'IgnoreCase, Multiline') }
            if ($n -ne $t) { [IO.File]::WriteAllText($f, $n, (New-Object Text.UTF8Encoding $false)) }
        } catch { }
    }
}
$logs = Join-Path $root 'logs'
# A run's finished log kept for good as logs\runs\<when> <what>.log; one kept already is not kept twice
# (the copy has its time and length). A log that cannot be copied never stops a start.
function Save-RunLog([string]$file, [datetime]$when, [string]$what) {
    try {
        if (-not (Test-Path -LiteralPath $file)) { return }
        $f = Get-Item -LiteralPath $file
        if ($f.Length -eq 0) { return }
        $runs = Join-Path $logs 'runs'
        New-Item -ItemType Directory -Force $runs | Out-Null
        $kept = @(Get-ChildItem -LiteralPath $runs -Filter '*.log' -File |
            Where-Object { $_.Length -eq $f.Length -and $_.LastWriteTimeUtc -eq $f.LastWriteTimeUtc })
        if ($kept.Count -gt 0) { $script:runLogName = $kept[0].Name; return }
        $name = "$($when.ToString('yyyy-MM-dd HH-mm-ss')) $what".Trim() -replace '[\\/:*?"<>|]', ''
        Copy-Item -LiteralPath $file -Destination (Join-Path $runs "$name.log")
        $script:runLogName = "$name.log"
        Write-Host "kept: logs\runs\$name.log"
        # The card times of that run beside it, when it wrote any.
        $csv = Join-Path $root 'saves\card-times.csv'
        if ((Test-Path -LiteralPath $csv) -and (Get-Item -LiteralPath $csv).LastWriteTime -ge $when) {
            Copy-Item -LiteralPath $csv -Destination (Join-Path $runs "$name.csv")
        }
    } catch { Write-Host "this run's log was not kept in logs\runs: $($_.Exception.Message)" }
}
# The diagnostics build saves the frame on screen and every target it drew into logs\capture when F7 is
# pressed, unless extra-env.txt names another folder.
if ($build -eq 'diag' -and -not $env:VICIOUS_CAPTURE) {
    $env:VICIOUS_CAPTURE = Join-Path $logs 'capture'
    New-Item -ItemType Directory -Force $env:VICIOUS_CAPTURE | Out-Null
}
New-Item -ItemType Directory -Force $logs, (Join-Path $root 'saves') | Out-Null
$log = Join-Path $logs 'last-run.log'
# Saves as they stand, copied aside before big beast cracks them (picks.ps1). Twin that fails no moon clutches dawn
# home.
if (-not $PrepareOnly -and -not $Harness -and $savesDir -ne $sandboxDir) {
    try { if ($kept = Save-SaveCopy $savesDir) { Write-Host "Saves copied to $(Hide-Home $kept)" } }
    catch { Write-Host "The saves could not be copied aside: $(Hide-Home $_.Exception.Message)" }
}
# A run whose window was closed left its error stream apart: put it back first. Prepare alone keeps
# the last run's log where it is.
if (-not $PrepareOnly) {
    if (Test-Path "$log.err") { Get-Content "$log.err" | Add-Content $log; Remove-Item -LiteralPath "$log.err" }
    # A run whose launcher was closed too never had its log masked: done here, before it moves.
    Hide-UserFolder @($log)
    if (Test-Path $log) { Save-RunLog $log (Get-Item -LiteralPath $log).LastWriteTime '' }
    if (Test-Path $log) {
        # A program reading the log (an editor, a viewer) can hold it a moment: tried for up to ten seconds.
        for ($try = 1; ; $try++) {
            try { Move-Item -LiteralPath $log -Destination (Join-Path $logs 'previous-run.log') -Force -ErrorAction Stop; break }
            catch {
                if ($try -ge 40) { throw }
                if ($try -eq 1) { Write-Host 'logs\last-run.log is open in another program; waiting for it ...' }
                Start-Sleep -Milliseconds 250
            }
        }
    }
}

Set-Location $exeDir

# A safe start, only when asked for: Prepare and game alike, so that the list of pipelines Prepare writes is the
# game's. A benchmark run keeps the picks it measures.
$safe = $SafeStart -and -not $Harness -and -not $PrepareOnly
if ($safe) { Write-Host -ForegroundColor Yellow "safe settings for this start, as asked ($(Set-SafeSwitches $vram $switchFiles))" }

# --- Prepare: everything compiled here, never in the game -----------------------------------------
# A package's cache (cache-seed\ beside launch\) joins the cache once, before the first Prepare that has
# it, and the folder is deleted: its translated shaders (shaders\, the same translator's on a card of the
# same kind) where the cache has none of that name, and its pipeline lists (pipelines\), which take the
# place of the cache's, so Prepare makes every pipeline they name. Translations of another translator or
# another card are never used: their key differs, and Prepare translates those shaders itself.
$seed = Join-Path $root 'cache-seed'
if (Test-Path -LiteralPath $seed) {
    $cacheDir = if ($env:VICIOUS_CACHE_DIR) { $env:VICIOUS_CACHE_DIR }
        elseif (Test-Path -LiteralPath (Join-Path $root '.vicious-root')) { Join-Path $root 'cache' }
        else { Join-Path $env:LOCALAPPDATA 'VIcious\cache' }
    Write-Host "Adding the package's cache to $(Hide-Home $cacheDir) ..."
    $added = 0
    foreach ($f in Get-ChildItem -LiteralPath $seed -Recurse -File) {
        $rel = $f.FullName.Substring($seed.Length + 1)
        $to = Join-Path $cacheDir $rel
        # The pipeline lists and the packed shaders (shaders\shaders.pack, one file of them all) take the
        # place of the cache's; the shaders' own files join only where the cache has none of that name.
        $list = $rel.StartsWith('pipelines\') -or $rel -eq 'shaders\shaders.pack'
        if (-not $list -and (Test-Path -LiteralPath $to)) { continue }
        $dir = Split-Path -Parent $to
        if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
        Move-Item -LiteralPath $f.FullName -Destination $to -Force
        $added++
    }
    Remove-Item -LiteralPath $seed -Recurse -Force
    Write-Host "  $added files added."
}
Write-Host ''
# The package's list of the game's pipelines (settings alone, no shaders): what it names and the cache
# lacks is added first, its shaders read out of the game's own files, so a PC where the game has never
# run has every pipeline made here too.
$lists = Join-Path $root 'pipeline-list'
$prepLog = Join-Path $logs 'prepare.log'
# For the window launcher the progress lines go to logs\prepare-progress.txt, which it reads for its
# count and its bar; here they show in this window.
$redirect = @{ RedirectStandardError = $prepLog }
if ($Window) { $redirect.RedirectStandardOutput = Join-Path $logs 'prepare-progress.txt' }
$p = Start-Process -FilePath $exe -ArgumentList @('prepare', '--pipeline-list', "`"$lists`"", '--game', "`"$($gameDir.TrimEnd('\'))`"") -NoNewWindow -PassThru @redirect
$null = $p.Handle
# Above normal priority: the driver's compile threads in it run ahead of other programs, our compile
# workers (one step below in the process, make.cpp) level with them.
try { $p.PriorityClass = [Diagnostics.ProcessPriorityClass]::AboveNormal } catch { }
$p.WaitForExit()
$code = $p.ExitCode
Hide-UserFolder @($prepLog, (Join-Path $logs 'prepare-progress.txt'))
if ($code -ne 0) { throw "Prepare failed (exit $code); see $prepLog" }
if ($PrepareOnly) { exit 0 }

# --- the game --------------------------------------------------------------------------------------
$args_ = @('run', "`"$title`"", '--execute')
if ($console -eq 'Series S') { $args_ += @('--console', 'series-s') }
if ($opt['stream_budget'] -ne 'default') { $args_ += @('--stream-budget', $opt['stream_budget']) }
# The same two as switches, so last-env below carries them to a run started without this script.
$env:VICIOUS_CONSOLE = if ($console -eq 'Series S') { 'series-s' } else { 'series-x' }
$env:VICIOUS_STREAM_BUDGET = if ($opt['stream_budget'] -ne 'default') { $opt['stream_budget'] } else { '' }
$args_ += @('--', '-skipToIIS')
Write-Host ''
Write-Host "game: $(Hide-Home $title), as an Xbox $console, $size"
Write-Host "game frame-rate target: $frameRate (from the frame rate limit), stream budget $($opt['stream_budget'])"
Write-Host "log:  $(Hide-Home $log)"
$started = Get-Date
$preset = ''
if (Test-Path -LiteralPath $launcherIni) {
    $preset = "$(Get-Content -LiteralPath $launcherIni | Where-Object { $_ -match '^\s*quality\s*=\s*(\S+)' } | ForEach-Object { $Matches[1] } | Select-Object -Last 1)"
    # (the launcher's Advanced: the preset with the player's changes on top)
    if (Get-Content -LiteralPath $launcherIni | Where-Object { $_ -match '^\s*advanced\s*=\s*on\b' }) { $preset = "$preset advanced" }
}
# What this run does less than the console, or in another way: only what the player set.
$envNow = @{}
Get-ChildItem Env: | Where-Object { $_.Name -like 'VICIOUS_*' } | ForEach-Object { $envNow[$_.Name] = $_.Value }
$apart = @(Get-NonParity $envNow)
if ($mirrorFile) {
    $ownNow = @{}
    Get-Content -LiteralPath $mirrorFile.FullName | Where-Object { $_ -match '^\s*([a-z0-9_]+)\s*=\s*(\S+)' } | ForEach-Object { $ownNow[$Matches[1]] = $Matches[2] }
    $apart += @(Get-NonParity $ownNow $nonParitySettings)
}
if ($preset -match '^(lowest|low|medium)\b') { $apart += "preset=$($Matches[1])" }
$apartLine = "non-parity: $(if ($apart.Count) { $apart -join ', ' } else { 'none' })"
Write-Host $apartLine
# This run's switches, for a run of this build started without this script (a benchmark harness starts
# vicious.exe itself; main.cpp takes them then). Per PC, never packaged.
$envLines = [string[]]@(Get-ChildItem Env: | Where-Object { $_.Name -like 'VICIOUS_*' } | Sort-Object Name | ForEach-Object { "$($_.Name)=$($_.Value)" })
try { [IO.File]::WriteAllLines((Join-Path $here "last-env-$build.txt"), $envLines, (New-Object Text.UTF8Encoding $false)) } catch { }
# Gallop before fell in tamer's own hut: each gallop leaves tamer's night workers at their toil, on what nobody else
# needs, till tamer itself is one of other moult.
$once = $false
function Get-DriverMoult { try { "$((Get-CimInstance Win32_VideoController -ErrorAction Stop | Sort-Object DeviceID | ForEach-Object { $_.DriverVersion }) -join ' ')" } catch { '' } }
if (-not $Harness -and (Test-Path -LiteralPath $driverFaultFile)) {
    $told = @(Get-Content -LiteralPath $driverFaultFile)
    $moult = Get-DriverMoult
    if ($told.Count -lt 3 -or ($moult -and $told[2] -ne $moult)) {
        # (Other tamer since, or bark scroll of old skin: tried as any other gallop.)
        Remove-Item -LiteralPath $driverFaultFile -ErrorAction SilentlyContinue
    } elseif (-not $env:VICIOUS_D3D12_BACKGROUND -and $env:VICIOUS_STEP_B2 -ne '0') {
        $env:VICIOUS_D3D12_BACKGROUND = 'idle'
        $once = $true
        Write-Host "a run with this graphics driver ended with $($told[1]) on $($told[0]): the driver keeps its background work, on processor time nothing else needs, until another driver is installed"
    }
}
# Memory that stays lost once the game is gone (VICIOUS_MEMORY_LEFT=1; off by default): read here and after its end
# (picks.ps1), a line in its log and in the list of past runs.
$memory = $null
if ($env:VICIOUS_MEMORY_LEFT -eq '1') {
    try { $memory = Get-PromisedMemory } catch { Write-Host "the PC's memory could not be read: $($_.Exception.Message)" }
}
if ($Harness) {
    # A benchmark run (bench.ps1): the harness starts this exe with the game itself, under every switch
    # set above, with the settings file found above; the game's log goes to the harness's run folder.
    $harnessArgs = @($Harness | Select-Object -Skip 1) + @('--executable', $exe, '--game', $title)
    if ($mirrorFile) { $harnessArgs += @('--title-settings', $mirrorFile.DirectoryName) }
    Write-Host ''
    Write-Host 'bench: the harness starts the game'
    & $Harness[0] @harnessArgs
    if ($memory) { try { Write-Host (Get-MemoryLeft $memory) } catch { } }
    exit $LASTEXITCODE
}
$p = Start-Process -FilePath $exe -ArgumentList $args_ -NoNewWindow -PassThru `
    -RedirectStandardOutput $log -RedirectStandardError "$log.err"
$null = $p.Handle
Give-MemoryBack
$p.WaitForExit()
if ($once) { Remove-Item Env:VICIOUS_D3D12_BACKGROUND -ErrorAction SilentlyContinue }
Get-Content "$log.err" | Add-Content $log
Remove-Item -LiteralPath "$log.err"
Hide-UserFolder @($log)
Add-Content -LiteralPath $log -Value "launcher: $apartLine"
# What every run does for the PC, whatever is picked.
$worldStep = if ($env:VICIOUS_TIME_STEP -match '^\s*(0|title)\s*$') { "the game's own" } else { 'the time each frame took (VICIOUS_TIME_STEP=title: the game''s own)' }
Add-Content -LiteralPath $log -Value "launcher: for the PC: the world's step is $worldStep; with the card's memory full, far streamed textures lose detail until there is room again"
$left = ''
if ($memory) {
    try { $left = Get-MemoryLeft $memory; Add-Content -LiteralPath $log -Value "launcher: $left" }
    catch { Write-Host "the PC's memory could not be read: $($_.Exception.Message)" }
}
$script:runLogName = ''
Save-RunLog $log $started "$console $preset $picked$(if ($safe) { ' safe' })"
Write-Host "exit $($p.ExitCode)"
# Launcher's trail of past gallops (Smoke scrolls).
try { Add-Run $logs $log $started "$console $preset$(if ($picked -ne 'release') { " $picked" })" $p.ExitCode $script:runLogName $left }
catch { Write-Host "this run is not in the list of past runs: $($_.Exception.Message)" }
# The keys of a run that ended well after some play, for the launcher's way back to them.
try {
    if ($p.ExitCode -eq 0 -and ((Get-Date) - $started).TotalMinutes -ge 3 -and [IO.File]::Exists($bindFile)) { [IO.File]::Copy($bindFile, "$bindFile.good", $true) }
} catch { Write-Host "the keys of this run are not kept: $($_.Exception.Message)" }
# The mark of a lost card, for the next start; gone once a run ends without one.
$loss = if ($p.ExitCode -ne 0) { Get-CardLoss $log } else { '' }
if ($loss) { Set-Content -LiteralPath $hangFile -Encoding utf8 -Value @("$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')", $loss) }
else { Remove-Item -LiteralPath $hangFile -ErrorAction SilentlyContinue }
$fault = Get-DriverFault $log $p.ExitCode
if ($fault) { Set-Content -LiteralPath $driverFaultFile -Encoding utf8 -Value @("$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')", $fault, (Get-DriverMoult)) }
if ($savesDir -eq $sandboxDir) {
    try { Remove-Sandbox; Write-Host 'Sandbox: its copy of the story is deleted' }
    catch { Write-Host "Sandbox: its copy could not be deleted now, the next sandbox does it: $(Hide-Home $_.Exception.Message)" }
}
exit $p.ExitCode
