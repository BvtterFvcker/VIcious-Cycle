# The launch picks, shared by the window launcher (launcher.ps1) and the test launcher (launch.ps1):
# what each pick offers, how it reads, and last-run.ini (the picks of the last start). Dot-sourced
# with $here (this folder) and $root (the project folder) set.

# (release-pgo-train: the instrumented build whose run writes the counts release-pgo is laid out by)
$builds = @(@('diag', 'release', 'release-pgo', 'release-pgo-train', 'tracy') | Where-Object { Test-Path (Join-Path $root "build\$_\vicious.exe") })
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
$panelList = @('off', 'fps', 'gpu', 'cpu', 'full', 'position')
$lastPanel = if ($last['perf_panel'] -in $panelList) { $last['perf_panel'] } else { 'off' }
# The crash report (the card's device-removed data in the log): off unless picked on (it costs card time).
# Whether that panel shows in a window of its own, off the game's picture.
$lastPanelWindow = if ($last['panel_window'] -eq 'on') { 'on' } else { 'off' }
$lastCrash = if ($last['crash_report'] -eq 'on') { 'on' } else { 'off' }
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
    $p.panel_window = $lastPanelWindow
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
    Set-Content -LiteralPath $lastFile -Encoding ascii -Value @(foreach ($k in 'build', 'console', 'resolution', 'upscaler', 'upscaler_mode', 'depth_of_field', 'ambient_occlusion', 'video_memory', 'read_ahead', 'ray_tracing', 'frame_cap', 'reflex', 'perf_panel', 'panel_window', 'crash_report', 'skip_logo', 'vsync', 'dlss_model', 'dlss5', 'fg_camera') { "$k = $($p[$k])" })
}

# ------------------------------------------------------------------ keys (bindings.ini)
# The keys press a pad's buttons, and what a button does depends on the button layout the game is set to
# (its Settings > Controls): each layout's own keys, the same key for the same thing in both. What each
# button does was read from the game's own control table (standard, the one the game starts with):
#   A jump, handbrake; B crouch, headlights; X reload, punch; Y get in or out, swap the weapon;
#   LB weapon wheel, aim in a car; RB cover, shoot in a car; LS sprint, horn;
#   RS look behind; both sticks slow motion; View map; Menu pause; d-pad up phone; right interact, headlights
#   in a car; down the small map's size, drop the weapon, camera; left the other shoulder, radio in a car.
# Classic: A sprint, X jump, B reload and punch, LS crouch; the rest as above.
# bindings.ini's Layout line says which layout a file is for; a file without it is from before there
# were two: classic.
$bindLayouts = @{
    standard = [ordered]@{ MoveUp = 'W'; MoveLeft = 'A'; MoveDown = 'S'; MoveRight = 'D'; RT = 'Mouse1'; LT = 'Mouse2'; Sprint = 'Shift'
        A = 'Space'; B = 'C'; X = 'R' }
    classic  = [ordered]@{ MoveUp = 'W'; MoveLeft = 'A'; MoveDown = 'S'; MoveRight = 'D'; RT = 'Mouse1'; LT = 'Mouse2'; Sprint = 'Shift'
        X = 'Space'; LS = 'C'; B = 'R' }
}
$bindBoth = [ordered]@{ Y = 'F'; RB = 'Q'; LB = 'Tab, WheelUp, WheelDown'; SlowMo = 'Mouse3'; RS = 'B'; DpadRight = 'E'
    DpadLeft = 'X'; DpadUp = 'N'; DpadDown = 'V'; View = 'M'; Menu = 'Esc' }
# The keys at the wheel and in menus, each control its own (`none`: no key); a control not named there has
# its keys on foot.
$bindPlaces = [ordered]@{ Gas = 'W, Mouse1'; Brake = 'S, Mouse2'; SteerLeft = 'A'; SteerRight = 'D'; Handbrake = 'Space'; Horn = 'E'
    Headlights = 'C'; CarOption = 'Right'; Radio = 'X'; CarAim = 'Tab'; CarShoot = 'Q, G'
    MenuOk = 'Enter, Space'; MenuBack = 'Backspace, C'; PageLeft = 'Tab'; PageRight = 'Q'
    MenuUp = 'Up, N'; MenuDown = 'Down, V'; MenuLeft = 'Left, X'; MenuRight = 'Right, E' }
# Facing someone (on foot with the aim held) and the phone: these keys do this there, every other key what it does on foot.
$bindMoments = [ordered]@{ Friendly = 'E'; Hostile = 'R'; PhoneOk = 'Mouse1, Enter'; PhoneBack = 'Mouse2, Esc, Backspace'; PhoneUp = 'WheelUp'; PhoneDown = 'WheelDown' }
foreach ($k in $bindMoments.Keys) { $bindPlaces[$k] = $bindMoments[$k] }
foreach ($l in 'standard', 'classic') { foreach ($s in $bindBoth, $bindPlaces) { foreach ($k in $s.Keys) { $bindLayouts[$l][$k] = $s[$k] } } }
$bindSprint = @{ standard = 'tapls'; classic = 'tap' }
$bindSettings = [ordered]@{ Sensitivity = '0.045'; NativeAim = '1'; InvertY = '0'; MenuMouse = '1' }
$bindSettingNames = @('Layout', 'SprintMode', 'Sensitivity', 'AimSensitivity', 'NativeAim', 'InvertY', 'MenuMouse', 'KeyboardDriving')
$bindHead = @(
    '# Mouse and keyboard as a pad (read when keyboard = on in options.ini); the launcher''s Controls tab writes it. One line each:',
    '#   Output = Key, Key      (a letter, a digit, Mouse1..Mouse5, WheelUp, WheelDown, Space, Shift, Ctrl, Alt,',
    '#                           Tab, Enter, Esc, Backspace, Left/Right/Up/Down, or 0x and a virtual key in hex)',
    '# Outputs: A B X Y LB RB LS RS Menu View DpadUp DpadDown DpadLeft DpadRight LT RT SlowMo (LS and RS at once)',
    '#          MoveLeft MoveRight MoveDown MoveUp LookLeft LookRight LookDown LookUp Sprint',
    '# Driving:  Gas Brake SteerLeft SteerRight Handbrake Horn Headlights CarOption (d-pad right) Radio CarAim CarShoot',
    '# In menus: MenuOk MenuBack PageLeft PageRight MenuUp MenuDown MenuLeft MenuRight',
    '# Facing someone (aim held): Friendly (A) Hostile (X)     The phone: PhoneOk PhoneBack PhoneUp PhoneDown',
    '#          (none for no key; one left out has the keys of its button above)',
    '# Layout: the button layout the game is set to, standard or classic.')
# A whole bindings.ini's lines: a layout's own keys, with `$set`'s settings over the usual ones.
function Get-BindFileLines([string]$layout, $set = $null) {
    $all = [ordered]@{ Layout = $layout; SprintMode = $bindSprint[$layout] }
    foreach ($k in $bindSettings.Keys) { $all[$k] = $bindSettings[$k] }
    if ($set) { foreach ($k in $set.Keys) { if ($k -notin 'Layout', 'SprintMode') { $all[$k] = $set[$k] } } }
    $keys = $bindLayouts[$layout]
    $bindHead + @($keys.Keys | ForEach-Object { "$_ = $($keys[$_])" }) + @($all.Keys | ForEach-Object { "$_ = $($all[$_])" })
}
# The keys earlier versions made, known by a mark of them (their lines hashed in order): a file that still
# has them, nothing changed, gets the keys of now.
$bindOldMarks = 'e4daa3d54d375da7', '3cfceafb968d4d51'
function Get-BindMark($keys) {
    $order = [StringComparer]::Ordinal
    $lines = [string[]]@(foreach ($k in $keys.Keys) {
        $of = [string[]]@($keys[$k] | ForEach-Object { $_.ToLowerInvariant() })
        [Array]::Sort($of, $order)
        "$($k.ToLowerInvariant())=$($of -join ',')"
    })
    [Array]::Sort($lines, $order)
    $sha = [Security.Cryptography.SHA256]::Create()
    try { [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::ASCII.GetBytes($lines -join ';')), 0, 8).Replace('-', '').ToLowerInvariant() } finally { $sha.Dispose() }
}
# The controls whose keys each control of $bindPlaces had before it had its own.
$bindFrom = @{ Gas = 'MoveUp', 'RT'; Brake = 'MoveDown', 'LT'; SteerLeft = 'MoveLeft'; SteerRight = 'MoveRight'; Horn = 'LS'; Headlights = 'B'
    CarOption = 'DpadRight'; Radio = 'DpadLeft'; CarAim = 'LB'; CarShoot = 'RB'; MenuOk = 'A'; MenuBack = 'B'; PageLeft = 'LB'
    PageRight = 'RB'; MenuUp = 'DpadUp'; MenuDown = 'DpadDown'; MenuLeft = 'DpadLeft'; MenuRight = 'DpadRight' }
# Makes bindings.ini where there is none. A file with an earlier version's keys, nothing changed, gets the
# keys of now, its mouse settings kept. One with changed keys keeps them, and gets the controls of the wheel
# and of the menus with the keys that did those before (Enter, Backspace and the arrows then are the menus').
# A file without the controls of facing someone and the phone gets those, its own keys kept.
function Update-BindFile([string]$file) {
    if (-not (Test-Path -LiteralPath $file)) { Set-Content -LiteralPath $file -Encoding ascii -Value (Get-BindFileLines 'standard'); return }
    $keys = @{}
    $set = [ordered]@{}
    $lines = @(Get-Content -LiteralPath $file)
    foreach ($ln in $lines) {
        $t = ($ln -replace '#.*$', '').Trim()
        if ($t -notmatch '^([^=]+?)\s*=\s*(.*)$') { continue }
        $k = $Matches[1]
        $v = $Matches[2].Trim()
        if ($k -in $bindSettingNames) { $set[$k] = $v } else { $keys[$k] = @($keys[$k] | Where-Object { $_ }) + @($v -split '\s*,\s*') }
    }
    if ($keys['MenuOk']) {
        $new = @($bindMoments.Keys | Where-Object { -not $keys[$_] } | ForEach-Object { "$_ = $($bindMoments[$_])" })
        if (-not $new.Count) { return }
        $own = @($lines | Where-Object { $_ -notmatch '^\s*(#|Throw\s*=|$)' })
        Set-Content -LiteralPath $file -Encoding ascii -Value ($bindHead + $own + $new)
        return
    }
    if (-not $keys['Handbrake']) { $keys['Handbrake'] = @('Space'); $lines += 'Handbrake = Space' }
    if ((Get-BindMark $keys) -in $bindOldMarks) {
        Set-Content -LiteralPath $file -Encoding ascii -Value (Get-BindFileLines 'standard' $set)
        return
    }
    $menus = 'Enter', 'Backspace', 'Left', 'Right', 'Up', 'Down'
    $out = foreach ($ln in $lines) {
        if ($ln -notmatch '^\s*(A|B|DpadUp|DpadDown|DpadLeft|DpadRight)\s*=\s*([^#]*)') { $ln; continue }
        $k = $Matches[1]
        $left = @($Matches[2].Trim() -split '\s*,\s*' | Where-Object { $_ -and $_ -notin $menus })
        if ($left.Count) { "$k = $($left -join ', ')" }
    }
    $taken = @($keys['Handbrake']) + @($keys['Horn'])
    $own = foreach ($k in $bindPlaces.Keys) {
        if ($keys[$k]) { continue }
        if (-not $bindFrom[$k]) { "$k = $($bindPlaces[$k])"; continue }
        $had = @(foreach ($f in $bindFrom[$k]) { $keys[$f] }) | Where-Object { $_ } | Select-Object -Unique
        $had = @(if ($k -like 'Menu*' -or $k -like 'Page*') { $had | Where-Object { $_ -notmatch '^(Mouse\d|Wheel)' } }
            else { $had | Where-Object { $_ -notin $taken -and $_ -notin 'Enter', 'Backspace' } })
        "$k = $(if ($had.Count) { $had -join ', ' } else { 'none' })"
    }
    Set-Content -LiteralPath $file -Encoding ascii -Value (@($out) + @($own))
}

# --- After a run the graphics card ended ----------------------------------------------------------
# A card that hangs, is reset or is lost ends the run. launch.ps1 then leaves card-hang.txt
# here, and the next start runs with safe settings, once more after each run that ends so; the picks
# themselves are not changed. launcher.ini `safe_start = off` turns this off.
$hangFile = Join-Path $here 'card-hang.txt'
# What a run's log says of its lost card, '' for none: the last 256 KB are read, as the run ends with it.
function Get-CardLoss([string]$file) {
    if (-not (Test-Path -LiteralPath $file)) { return '' }
    $f = New-Object IO.FileStream($file, 'Open', 'Read', 'ReadWrite, Delete')
    try {
        [void]$f.Seek([Math]::Max(0L, $f.Length - 262144), 'Begin')
        $t = (New-Object IO.StreamReader($f, [Text.Encoding]::UTF8)).ReadToEnd()
    } finally { $f.Dispose() }
    # (Windows' text of the reason runs over more than one line; its number ends it.)
    if ($t -match '(?s)device removed: .{0,400}?\(0x[0-9A-F]{8}\)' -or $t -match 'card wait: \S.* not ended after \d+ s') {
        return $Matches[0] -replace '\s+', ' '
    }
    ''
}
# Whether the next start is a safe one.
function Test-SafeStart {
    if (-not (Test-Path -LiteralPath $hangFile)) { return $false }
    $ini = Join-Path $here 'launcher.ini'
    -not ((Test-Path -LiteralPath $ini) -and (Get-Content -LiteralPath $ini | Where-Object { $_ -match '^\s*safe_start\s*=\s*off\b' }))
}
# The safe settings, over the switches a start has set: no frame generation, ray-traced shadows off, 1 GB
# less VRAM than the pick `$vram` (with no number picked, than the card's own memory less 0.5 GB; not
# taken under 4.5 GB), and the Experimental tab's switches that were turned on (its file: `$expFile`) back at their default.
# The two that would rebuild the shaders stay. Returns what it did, for the log.
function Set-SafeSwitches([string]$vram, [string]$expFile) {
    $env:VICIOUS_FRAME_GENERATION = 'off'
    Remove-Item env:VICIOUS_MFG_UNLOCKER_DLL -ErrorAction SilentlyContinue
    if ($env:VICIOUS_RAY_TRACING -ne 'off') { $env:VICIOUS_RAY_TRACING = 'reduced' }
    $pick = if ($vram -match '^\d+$') { [int]$vram } else { [int](Get-CardMemoryMB) - 512 }
    if ($pick -gt 0) { $env:VICIOUS_VIDEO_MEMORY_MB = [string][Math]::Min($pick, [Math]::Max(4608, $pick - 1024)) }
    $back = @()
    if (Test-Path -LiteralPath $expFile) {
        foreach ($ln in Get-Content -LiteralPath $expFile) {
            if ($ln -notmatch '^\s*(VICIOUS_\w+)\s*=\s*(.*?)\s*$') { continue }
            $k = $Matches[1]
            if ($Matches[2] -in '0', 'off') { continue }
            Remove-Item "env:$k" -ErrorAction SilentlyContinue
            $back += $k
        }
    }
    "frame generation off, ray-traced shadows off, VRAM limit $(if ($env:VICIOUS_VIDEO_MEMORY_MB) { "$env:VICIOUS_VIDEO_MEMORY_MB MB" } else { 'as picked' })$(if ($back) { ", back at their default: $($back -join ', ')" })"
}
