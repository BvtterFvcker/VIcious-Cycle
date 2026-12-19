# The launch picks, shared by the window launcher (launcher.ps1) and the test launcher (launch.ps1):
# what each pick offers, how it reads, and last-run.ini (the picks of the last start). Dot-sourced
# with $here (this folder) and $root (the project folder) set.

$builds = @(@('diag', 'release', 'tracy') | Where-Object { Test-Path (Join-Path $root "build\$_\vicious.exe") })
# The output sizes the game takes (its resolution row): 16:9 alone.
$sizes = @('3840x2160', '2560x1440', '1920x1080', '1664x936', '1280x720')
$consoles = @('Series X', 'Series S')
# Upscalers, and their modes: each side of the render size as a part of the output's.
$upscalers = @('dlss', 'off')
$upscalerNames = @{ 'dlss' = 'DLSS'; 'off' = "Off (native: renders at the full size, the game's own anti-aliasing)" }
$modeList = @('dlaa', 'ultra quality', 'quality', 'balanced', 'performance', 'ultra performance')
$modeNames = @{ 'dlaa' = 'DLAA'; 'ultra quality' = 'Ultra Quality'; 'quality' = 'Quality'; 'balanced' = 'Balanced'; 'performance' = 'Performance'; 'ultra performance' = 'Ultra Performance' }
$modes = @{ 'dlaa' = 1.0; 'ultra quality' = 0.77; 'quality' = 2.0 / 3.0; 'balanced' = 0.58; 'performance' = 0.5; 'ultra performance' = 1.0 / 3.0 }
# The render size of output size `$out` at `$scale`, as the game rounds it: each side to the
# nearest multiple of 16, not past the output's.
function Get-RenderSize([string]$out, [double]$scale) {
    $w, $h = $out -split 'x' | ForEach-Object { [int]$_ }
    $side = { param([int]$o) [Math]::Max(1, [Math]::Min([Math]::Floor($o * $scale / 16 + 0.5), [Math]::Floor($o / 16))) * 16 }
    "$(& $side $w)x$(& $side $h)"
}
# The card's own memory in MB: the largest a display adapter's driver states (0 if none does).
function Get-CardMemoryMB {
    $most = 0
    $class = 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0*'
    foreach ($a in @(Get-ItemProperty $class -Name 'HardwareInformation.qwMemorySize' -ErrorAction SilentlyContinue)) {
        try { $mb = [int64]$a.'HardwareInformation.qwMemorySize' / 1MB } catch { continue }
        if ($mb -gt $most) { $most = $mb }
    }
    [int]$most
}
# The video memory limits to pick from: 'auto' first, Windows' own figure for the game as the game starts
# (what Windows lets it hold before it moves card memory out to RAM); then in MB the card's size less
# 0.5 GB (7.5 GB on an 8 GB card), then 1 GB steps down to 6.5 GB (low-spec); 'windows' sets no limit:
# the game may use the whole card less 256 MB.
$cardMB = Get-CardMemoryMB
$cardGB = [int][Math]::Round($cardMB / 1024)
$vramList = @('auto')
if ($cardGB -ge 1) {
    for ($v = $cardGB * 1024 - 512; $v -ge 6656 -or $vramList.Count -eq 1; $v -= 1024) { $vramList += [string]$v }
}
$vramList += 'windows'
# The RAM preload limit (VICIOUS_READ_WARM_MB): what the last run read from the game's files is read
# into Windows' file cache at the start, at low priority, up to this much (the cache Windows takes
# back when it needs the room, not the game's own RAM). A first start takes the PC's RAM less 16 GB
# (at least 2 GB); the list runs from the RAM less 6 GB, the room Windows keeps, down by 2 GB to 2 GB,
# then off. A run notes up to as much as the PC has RAM. The RAM installed, not what Windows calls free. The F3 menu offers the same.
$ramMB = [int64]((Get-CimInstance Win32_PhysicalMemory -ErrorAction SilentlyContinue | Measure-Object Capacity -Sum).Sum / 1MB)
$readDefault = [Math]::Max(2048, [int64][Math]::Floor(($ramMB - 16384) / 512) * 512)
$readTop = $readDefault
while ($readTop + 2048 -le $ramMB - 6144) { $readTop += 2048 }
# 'nocap' first: no limit, up to all the RAM the PC has.
$readList = @('nocap')
for ($v = $readTop; $v -ge 2048; $v -= 2048) { $readList += [string]$v }
$readList += 'off'
$readDefault = [string]$readDefault
function Get-ReadText([string]$r) {
    if ($r -eq 'off') { return 'preload off' }
    if ($r -eq 'nocap') { return 'RAM preload: no cap' }
    "RAM preload limit $(([double]$r / 1024).ToString('0.0', [Globalization.CultureInfo]::InvariantCulture)) GB"
}
function Get-VramText([string]$v) {
    if ($v -eq 'windows') { return 'VRAM: no cap' }
    if ($v -eq 'auto') { return "VRAM limit: Windows' figure" }
    "VRAM limit $(([double]$v / 1024).ToString('0.0', [Globalization.CultureInfo]::InvariantCulture)) GB"
}
function Get-UpscalerText([string]$up, [string]$mode) {
    if ($up -eq 'off') { return 'upscaler off (native)' }
    "$($upscalerNames[$up]) $($modeNames[$mode])"
}
# Ray tracing: the F3 menu's setting at the start (full, reduced, off).
$rtList = @('full', 'reduced', 'off')
# The frame cap (VICIOUS_FRAME_CAP): every frame shown at the same pace.
$capList = @('15', '20', '24', '30', '40shown', '60', 'off')
function Get-CapText([string]$c) { if ($c -eq 'off') { 'frame cap off' } else { "frame cap $($c -replace 'shown', '') fps" } }
# The DLSS model (VICIOUS_DLSS_PRESET): K the lighter one, L and M the newer, heavier ones. K unless picked.
$modelList = @('k', 'l', 'm')
# NVIDIA Reflex (VICIOUS_REFLEX, the F3 menu's row): on, boost (the card held at its top clock) or
# off. Frame generation turns it on whatever is picked (it does not run without it).
$reflexList = @('on', 'boost', 'off')
function Get-ReflexText([string]$r) { "Reflex $r" }

# --- last-run.ini ----------------------------------------------------------------------------------
$lastFile = Join-Path $here 'last-run.ini'
$last = @{}
if (Test-Path $lastFile) {
    foreach ($ln in Get-Content $lastFile) { if ($ln -match '^\s*(\w+)\s*=\s*(.*?)\s*$') { $last[$Matches[1]] = $Matches[2] } }
}
$lastOk = $last['build'] -in $builds -and $last['console'] -in $consoles -and $last['resolution'] -in $sizes -and
    $last['upscaler'] -in $upscalers -and ($last['upscaler'] -eq 'off' -or $last['upscaler_mode'] -in $modeList)
# A run before the limit was picked (or on another card) takes the first limit.
$lastVram = if ($last['video_memory'] -in $vramList) { $last['video_memory'] } else { $vramList[0] }
# A run before the preload limit was a pick (or on a PC with other RAM) takes the RAM less 16 GB.
$lastRead = if ($last['read_ahead'] -in $readList) { $last['read_ahead'] } else { $readDefault }
# Runs before these were picks take full ray tracing, no cap and Reflex on.
$lastRt = if ($last['ray_tracing'] -in $rtList) { $last['ray_tracing'] } else { 'full' }
$lastCap = if ($last['frame_cap'] -in $capList) { $last['frame_cap'] } else { 'off' }
$lastReflex = if ($last['reflex'] -in $reflexList) { $last['reflex'] } else { 'on' }
# The performance panel at the start (F1 shows and hides it in the game): off, the frame rate alone or the
# full panel. Off for runs before it was a pick.
$panelList = @('off', 'fps', 'gpu', 'cpu', 'full')
$lastPanel = if ($last['perf_panel'] -in $panelList) { $last['perf_panel'] } else { 'off' }
# The crash report (the card's device-removed data in the log): on unless picked off.
$lastCrash = if ($last['crash_report'] -eq 'off') { 'off' } else { 'on' }
# The opening logo movie skipped: on unless picked off.
$lastLogo = if ($last['skip_logo'] -eq 'off') { 'off' } else { 'on' }
# The camera's motion given to frame generation (VICIOUS_SLFG_STILL_CAMERA=1 when off). On unless picked off.
$lastFgCam = if ($last['fg_camera'] -eq 'off') { 'off' } else { 'on' }
# V-sync (VICIOUS_VSYNC): each present waits for the screen's refresh, no tearing. Off unless picked on.
$lastVsync = if ($last['vsync'] -eq 'on') { 'on' } else { 'off' }
# DLSS 5 (neural rendering), with the player's own file only. Off unless picked on.
$lastDlss5 = if ($last['dlss5'] -eq 'on') { 'on' } else { 'off' }
$lastModel = if ($last['dlss_model'] -in $modelList) { $last['dlss_model'] } else { 'k' }

# The picks to start from: the last run's, or for a first start the release build (else the first
# built), Series S, 1920x1080 with DLSS Quality and the first of each list.
function Get-Picks {
    $p = [ordered]@{}
    $p.build = if ($lastOk) { $last['build'] } elseif ('release' -in $builds) { 'release' } elseif ($builds) { $builds[0] } else { 'release' }
    $p.console = if ($lastOk) { $last['console'] } else { 'Series S' }
    $p.resolution = if ($lastOk) { $last['resolution'] } else { '1920x1080' }
    $p.upscaler = if ($lastOk) { $last['upscaler'] } else { 'dlss' }
    $p.upscaler_mode = if ($lastOk -and $last['upscaler_mode'] -in $modeList) { $last['upscaler_mode'] } else { 'quality' }
    $p.depth_of_field = if ($last['depth_of_field'] -eq 'on') { 'on' } else { 'off' }
    $p.ambient_occlusion = if ($last['ambient_occlusion'] -eq 'rt') { 'rt' } else { 'game' }
    $p.video_memory = $lastVram
    $p.read_ahead = $lastRead
    $p.ray_tracing = $lastRt
    $p.frame_cap = $lastCap
    $p.reflex = $lastReflex
    $p.perf_panel = $lastPanel
    $p.crash_report = $lastCrash
    $p.skip_logo = $lastLogo
    $p.vsync = $lastVsync
    $p.fg_camera = $lastFgCam
    $p.dlss_model = $lastModel
    $p.dlss5 = $lastDlss5
    $p
}
# The quality presets: ray tracing, options.ini's graphics (ultra: the game's Ultra lock) and the
# game's quality settings in settings.ini, which a preset sets and locks (Custom unlocks them). Never
# the resolution, DLSS or frame generation: those are the player's picks alone.
# High is the Xbox's own; Higher one level above it; Lowest every setting at its least.
$presetList = @('lowest', 'low', 'medium', 'high', 'higher', 'ultra')
$presets = @{
    'lowest' = @{ ray_tracing = 'off'; graphics = 'default' }
    'low'    = @{ ray_tracing = 'off'; graphics = 'default' }
    'medium' = @{ ray_tracing = 'reduced'; graphics = 'default' }
    'high'   = @{ ray_tracing = 'full'; graphics = 'default' }
    'higher' = @{ ray_tracing = 'full'; graphics = 'default' }
    'ultra'  = @{ ray_tracing = 'full'; graphics = 'ultra' }
}
# The settings a preset holds and the value each preset gives them come with the game's list
# (`vicious settings`, the last field of a row), the same as the game's F3 menu uses.

# --- options.ini, the game's options beside these scripts ------------------------------------------
$optFile = Join-Path $here 'options.ini'
function Get-GameOption([string]$k, [string]$fallback) {
    if (Test-Path -LiteralPath $optFile) {
        foreach ($ln in Get-Content -LiteralPath $optFile) {
            $t = ($ln -replace '[;#].*$', '').Trim()
            if ($t -match "^$k\s*=\s*(\S+)$") { return $Matches[1].ToLowerInvariant() }
        }
    }
    $fallback
}
# `key = value` in place of the key's line (at the end when there is none); the comments stay.
function Set-GameOption([string]$k, [string]$v) {
    $lines = @(); if (Test-Path -LiteralPath $optFile) { $lines = @(Get-Content -LiteralPath $optFile) }
    $put = $false
    for ($i = 0; $i -lt $lines.Count; $i++) { if ($lines[$i] -match "^\s*$k\s*=") { $lines[$i] = "$k = $v"; $put = $true } }
    if (-not $put) { $lines += "$k = $v" }
    Set-Content -LiteralPath $optFile -Encoding ascii -Value $lines
}

function Write-Picks($p) {
    Set-Content -LiteralPath $lastFile -Encoding ascii -Value @(foreach ($k in 'build', 'console', 'resolution', 'upscaler', 'upscaler_mode', 'depth_of_field', 'ambient_occlusion', 'video_memory', 'read_ahead', 'ray_tracing', 'frame_cap', 'reflex', 'perf_panel', 'crash_report', 'skip_logo', 'vsync', 'dlss_model', 'dlss5', 'fg_camera') { "$k = $($p[$k])" })
}

# ------------------------------------------------------------------ keys (bindings.ini)
# The keys press a pad's buttons, and what a button does depends on the button layout the game is set to
# (its Settings > Controls). Each layout's own keys; bindings.ini's Layout line says which a file is for.
# A file without the line is from before there were two: classic.
$bindLayouts = @{
    standard = [ordered]@{ MoveUp = 'W'; MoveLeft = 'A'; MoveDown = 'S'; MoveRight = 'D'; RT = 'Mouse1'; LT = 'Mouse2'; Sprint = 'Shift'
        A = 'Space, Enter'; B = 'Ctrl, C, Backspace'; X = 'R'; Y = 'F'; RB = 'Q'; LB = 'Tab, WheelUp, WheelDown'; RS = 'Mouse3'
        DpadRight = 'E'; DpadLeft = 'G, Left'; DpadUp = 'Up'; DpadDown = 'Down'; View = 'V, M'; Menu = 'Esc'; Handbrake = 'Space'; Horn = 'E' }
    classic  = [ordered]@{ MoveUp = 'W'; MoveLeft = 'A'; MoveDown = 'S'; MoveRight = 'D'; RT = 'Mouse1'; LT = 'Mouse2'; Sprint = 'Shift'
        X = 'Space'; Y = 'F'; B = 'R, Backspace'; RB = 'Q'; LB = 'Tab, WheelUp, WheelDown'; LS = 'Ctrl, C'; RS = 'Mouse3'
        DpadRight = 'E'; DpadLeft = 'G, Left'; DpadUp = 'Up'; DpadDown = 'Down'; View = 'V'; Menu = 'Esc'; A = 'Enter'; Handbrake = 'Space' }
}
$bindSprint = @{ standard = 'tapls'; classic = 'tap' }
$bindSettings = [ordered]@{ Sensitivity = '0.045'; NativeAim = '1'; InvertY = '0'; MenuMouse = '1' }
$bindSettingNames = @('Layout', 'SprintMode', 'Sensitivity', 'AimSensitivity', 'NativeAim', 'InvertY', 'MenuMouse', 'KeyboardDriving')
$bindHead = @(
    '# Mouse and keyboard as a pad (read when keyboard = on in options.ini); the launcher''s Controls tab writes it. One line each:',
    '#   Output = Key, Key      (a letter, a digit, Mouse1..Mouse5, WheelUp, WheelDown, Space, Shift, Ctrl, Alt,',
    '#                           Tab, Enter, Esc, Backspace, Left/Right/Up/Down, or 0x and a virtual key in hex)',
    '# Outputs: A B X Y LB RB LS RS Menu View DpadUp DpadDown DpadLeft DpadRight LT RT',
    '#          MoveLeft MoveRight MoveDown MoveUp LookLeft LookRight LookDown LookUp Sprint Handbrake Horn',
    '# Layout: the button layout the game is set to, standard or classic.')
# A whole bindings.ini's lines: a layout's own keys, with `$set`'s settings over the usual ones.
function Get-BindFileLines([string]$layout, $set = $null) {
    $all = [ordered]@{ Layout = $layout; SprintMode = $bindSprint[$layout] }
    foreach ($k in $bindSettings.Keys) { $all[$k] = $bindSettings[$k] }
    if ($set) { foreach ($k in $set.Keys) { if ($k -notin 'Layout', 'SprintMode') { $all[$k] = $set[$k] } } }
    $keys = $bindLayouts[$layout]
    $bindHead + @($keys.Keys | ForEach-Object { "$_ = $($keys[$_])" }) + @($all.Keys | ForEach-Object { "$_ = $($all[$_])" })
}
# Makes bindings.ini where there is none, and puts a file that still has the older default keys (no Layout
# line, nothing changed) onto the standard layout, its mouse settings kept. Changed keys stay as they are.
function Update-BindFile([string]$file) {
    if (-not (Test-Path -LiteralPath $file)) { Set-Content -LiteralPath $file -Encoding ascii -Value (Get-BindFileLines 'standard'); return }
    $keys = @{}
    $set = [ordered]@{}
    foreach ($ln in Get-Content -LiteralPath $file) {
        $t = ($ln -replace '#.*$', '').Trim()
        if ($t -notmatch '^([^=]+?)\s*=\s*(.*)$') { continue }
        $k = $Matches[1]
        $v = $Matches[2].Trim()
        if ($k -eq 'Layout') { return }
        if ($k -in $bindSettingNames) { $set[$k] = $v } else { $keys[$k] = @($keys[$k] | Where-Object { $_ }) + @($v -split '\s*,\s*') }
    }
    $old = $bindLayouts.classic
    if (-not $keys['Handbrake']) { $keys['Handbrake'] = @('Space') }
    if ($keys.Count -ne $old.Count -or ($set['SprintMode'] -and $set['SprintMode'] -ne 'tap')) { return }
    foreach ($k in $old.Keys) { if ((@($keys[$k] | Sort-Object) -join ',') -ne (@($old[$k] -split '\s*,\s*' | Sort-Object) -join ',')) { return } }
    Set-Content -LiteralPath $file -Encoding ascii -Value (Get-BindFileLines 'standard' $set)
}
