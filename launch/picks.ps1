# The launch picks, shared by the window launcher (launcher.ps1) and the test launcher (launch.ps1):
# what each pick offers, how it reads, and last-run.ini (the picks of the last start). Dot-sourced
# with $here (this folder) and $root (the project folder) set.

# A settings file written beside its place and then swapped in, so that a crash, a power cut or a full disk
# during the write leaves the old file whole. A file something else reads just then (a virus scanner) is tried
# again for half a second. Throws where it could not be written.
function Save-Text([string]$file, [string]$text, [Text.Encoding]$as = [Text.Encoding]::ASCII) {
    $new = "$file.new"
    [IO.File]::WriteAllText($new, $text, $as)
    for ($try = 0; ; $try++) {
        try {
            if ([IO.File]::Exists($file)) { [IO.File]::Replace($new, $file, [NullString]::Value) } else { [IO.File]::Move($new, $file) }
            return
        } catch {
            if ($try -ge 10) { throw }
            Start-Sleep -Milliseconds 50
        }
    }
}
function Save-Lines([string]$file, $lines, [Text.Encoding]$as = [Text.Encoding]::ASCII) {
    Save-Text $file ((@($lines) -join "`r`n") + "`r`n") $as
}

# This process' memory given back to Windows before a long wait: Windows is asked to hold a few pages of it for a
# moment, then its old limits stand again. What the window needs comes back by itself when it is opened.
function Give-MemoryBack {
    try {
        [GC]::Collect(); [GC]::WaitForPendingFinalizers(); [GC]::Collect()
        $me = [Diagnostics.Process]::GetCurrentProcess()
        $least = $me.MinWorkingSet; $most = $me.MaxWorkingSet
        $me.MinWorkingSet = [IntPtr]65536; $me.MaxWorkingSet = [IntPtr]131072
        $me.MaxWorkingSet = $most; $me.MinWorkingSet = $least
    } catch { }
}

# This launcher's number: a program that wants another one is from another version (cpp/app/pccheck.h has its own;
# raised together where one of them needs something new of the other).
$launcherNumber = 2

# (release-pgo-train: the instrumented build whose run writes the counts release-pgo is laid out by; a folder
# with build.ninja counts too: its program file is away only while a build writes it anew)
$builds = @(@('diag', 'release', 'release-pgo', 'release-pgo-train', 'tracy') | Where-Object { (Test-Path (Join-Path $root "build\$_\vicious.exe")) -or (Test-Path (Join-Path $root "build\$_\build.ninja")) })
# (sandbox: release moult one more sun, on twin of story nobody keeps. Stands beside others just where there is more
# than one to pick.)
if ($builds.Count -gt 1 -and 'release' -in $builds) { $builds += 'sandbox' }
# Bundle in build\ a pick trots from.
function Get-BuildName([string]$pick) { if ($pick -eq 'sandbox') { 'release' } else { $pick } }
# Switches with which a run does less than the console does, or other work, by the values that make it so. Each is
# off in every preset and none is ever set by itself. The launcher's tips say it (non-parity), and so does the last
# line of each run's log.
$nonParity = [ordered]@{
    VICIOUS_SHADERS            = '^native$'
    VICIOUS_SHADER_TRY         = '.'
    VICIOUS_RAY_TRACING        = '^(off|reduced)$'
    VICIOUS_REFLECTION_SIZE    = '^half$'
    VICIOUS_REFLECTION_REACH   = '^50$'
    VICIOUS_REFLECTION_SMOOTHING = '^(3|2|1|off)$'
    VICIOUS_LIGHT_TRAILS       = '^short$'
    VICIOUS_SPLIT_GI_ULTRA     = '^(0|off)$'
    VICIOUS_NO_DOF             = '^1$'
    VICIOUS_UPSCALER           = '^(?!off$).'
    VICIOUS_DYNAMIC_RES        = '^(?!0$|off$).'
    VICIOUS_RAY_RECONSTRUCTION = '^(?!0$|off$).'
    VICIOUS_DLSS5_DIR          = '.'
    VICIOUS_MFG_UNLOCKER       = '^(?!0$|off$).'
    VICIOUS_DLSSG_UNLOCK       = '^(?!0$|off$).'
    VICIOUS_LIGHT              = '^1$'
    VICIOUS_CROWD_DENSITY      = '^0'
    VICIOUS_TRAFFIC_DENSITY    = '^0'
    VICIOUS_STANDIN_CLEAR      = '^(?!0$|off$).'
    VICIOUS_VRS                = '^0$'
    VICIOUS_KILLS              = '^leave$'
    VICIOUS_KILLS_LEAVE        = '^(?!none$).'
    VICIOUS_SLOW_TIME          = '^(?!0$|1$|off$|default$).'
    VICIOUS_MODS               = '^(?!0$|off$).'
}
# The same for the game's own settings (settings.ini).
$nonParitySettings = [ordered]@{
    frame_generation = '^(?!off$|default$).'
    crowd_density    = '^0'
    traffic_density  = '^0'
    traffic_distance = '^0'
    ai_behavior      = '^(?!default$).'
    ai_components    = '^(?!default$).'
    ai_motion        = '^(?!default$).'
    ai_time_slicing  = '^(?!default$).'
    physics_quality  = '^(?!default$).'
}
# Which of them `$set` (name to value) has at such a value, as name=value.
function Get-NonParity($set, $names = $nonParity) {
    @(foreach ($k in $names.Keys) { $v = [string]$set[$k]; if ($v -and $v -match $names[$k]) { "$k=$v" } })
}
# The output sizes the game knows (its resolution row): 16:9 alone. A screen of another shape can have
# its own (Test-OwnShape, as in cpp/game/settings.h own_shape).
$sizes = @('3840x2160', '2560x1440', '1920x1080', '1664x936', '1280x720')
function Test-OwnShape([string]$size) {
    if ($size -notmatch '^(\d{4})x(\d{3,4})$') { return $false }
    $w = [int]$Matches[1]; $h = [int]$Matches[2]
    if ($w -lt 1024 -or $w -gt 7680 -or $h -lt 720 -or $h -gt 4320 -or $w % 2 -or $h % 2) { return $false }
    if ($w * 4 -lt $h * 5 -or $w * 9 -gt $h * 32) { return $false }
    [Math]::Abs($w * 9 - $h * 16) * 100 -gt $h * 16
}
# The sizes in the shape of a screen of `$w` x `$h`: the screen's own, three quarters and half of it.
function Get-OwnSizes([int]$w, [int]$h) {
    foreach ($part in 1.0, 0.75, 0.5) {
        $size = "$([int]($w * $part / 2) * 2)x$([int]($h * $part / 2) * 2)"
        if (Test-OwnShape $size) { $size }
    }
}
$consoles = @('Series X', 'Series S')
# Stretchers, and their modes: each flank of paint bigness as limb of throw out's.
$upscalers = @('off', 'full', 'dlss')
$upscalerNames = @{ 'off' = 'Native upscaler (default)'; 'full' = 'No upscaler'; 'dlss' = 'DLSS' }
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
# The video memory limits to pick from: 'auto', Windows' own figure for the game as the game starts
# (what Windows lets it hold before it moves card memory out to RAM); then in MB the card's size less
# 0.5 GB (7.5 GB on an 8 GB card), then 1 GB steps down to 6.5 GB (low-spec); 'windows' sets no limit:
# the game may use the whole card less 256 MB. The default is the highest number: the card's size less 0.5 GB
# ('auto' where no driver states a size).
$cardMB = Get-CardMemoryMB
$cardGB = [int][Math]::Round($cardMB / 1024)
$vramList = @('auto')
if ($cardGB -ge 1) {
    for ($v = $cardGB * 1024 - 512; $v -ge 6656 -or $vramList.Count -eq 1; $v -= 1024) { $vramList += [string]$v }
}
$vramDefault = if ($cardGB -ge 1) { $vramList[1] } else { 'auto' }
$vramList += 'windows'
# The RAM preload limit (VICIOUS_READ_WARM_MB): what the last run read from the game's files is read
# into Windows' file cache at the start, at low priority, up to this much (the cache Windows takes
# back when it needs the room, not the game's own RAM). The list runs from the RAM less 6 GB, the room
# Windows keeps, down by 2 GB to 2 GB, then off; a first start takes the highest number. A run notes up to as much as the PC has RAM. The RAM installed, not what Windows calls free.
$ramMB = [int64]((Get-CimInstance Win32_PhysicalMemory -ErrorAction SilentlyContinue | Measure-Object Capacity -Sum).Sum / 1MB)
$readTop = [Math]::Max(2048, [int64][Math]::Floor(($ramMB - 16384) / 512) * 512)
while ($readTop + 2048 -le $ramMB - 6144) { $readTop += 2048 }
# 'nocap' first: no limit, up to all the RAM the PC has.
$readList = @('nocap')
for ($v = $readTop; $v -ge 2048; $v -= 2048) { $readList += [string]$v }
$readList += 'off'
$readDefault = [string]$readTop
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
    if ($up -eq 'off') { return 'native upscaler' }
    if ($up -eq 'full') { return 'no upscaler' }
    "$($upscalerNames[$up]) $($modeNames[$mode])"
}
# Ray tracing: its level (full: the console's own values, which are the lowest ones the game has for its
# ray-traced sun shadows, lamp shadows and distant lights, so Low), its name, and the quality preset whose
# values the Ray tracing tab's rows take from it.
$rtList = @('full', 'medium', 'high', 'off')
$rtNames = @{ 'full' = 'Low (console)'; 'medium' = 'Medium'; 'high' = 'High'; 'off' = 'Off' }
$rtPresets = @{ 'full' = 'high'; 'medium' = 'higher'; 'high' = 'ultra' }
# The frame cap (VICIOUS_FRAME_CAP): every frame shown at the same pace.
$capList = @('15', '20', '24', '30', '40shown', '60', 'off')
function Get-CapText([string]$c) { if ($c -eq 'off') { 'frame cap off' } else { "frame cap $($c -replace 'shown', '') fps" } }
# The DLSS model (VICIOUS_DLSS_PRESET): K the lighter one, L and M the newer, heavier ones. K unless picked.
$modelList = @('k', 'l', 'm', 'e')
# NVIDIA Reflex (VICIOUS_REFLEX): on, boost (the card held at its top clock) or
# off. Frame generation turns it on whatever is picked (it does not run without it).
$reflexList = @('on', 'boost', 'off')
function Get-ReflexText([string]$r) { "Reflex $r" }

# --- last-run.ini ----------------------------------------------------------------------------------
$lastFile = Join-Path $here 'last-run.ini'
$last = @{}
if (Test-Path $lastFile) {
    foreach ($ln in Get-Content $lastFile) { if ($ln -match '^\s*(\w+)\s*=\s*(.*?)\s*$') { $last[$Matches[1]] = $Matches[2] } }
}
$lastOk = $last['build'] -in $builds -and $last['console'] -in $consoles -and ($last['resolution'] -in $sizes -or (Test-OwnShape $last['resolution'])) -and
    $last['upscaler'] -in $upscalers -and ($last['upscaler'] -ne 'dlss' -or $last['upscaler_mode'] -in $modeList)
# Gallop before fence line picked (or on other fire spirit) grabs old habit.
$lastVram = if ($last['video_memory'] -in $vramList) { $last['video_memory'] } else { $vramDefault }
# A run before the preload limit was a pick (or on a PC with other RAM) takes the default.
$lastRead = if ($last['read_ahead'] -in $readList) { $last['read_ahead'] } else { $readDefault }
# Runs before these were picks take full ray tracing, no cap and Reflex on.
# (an earlier Medium, reduced, did what Off does)
$lastRt = if ($last['ray_tracing'] -in $rtList) { $last['ray_tracing'] } elseif ($last['ray_tracing'] -eq 'reduced') { 'off' } else { 'full' }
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
# Achievements counted on this PC (VICIOUS_ACHIEVEMENTS=0 when off). On unless picked off.
$lastAchievements = if ($last['achievements'] -eq 'off') { 'off' } else { 'on' }
# The camera's motion given to frame generation (VICIOUS_SLFG_STILL_CAMERA=1 when off). On unless picked off.
$lastFgCam = if ($last['fg_camera'] -eq 'off') { 'off' } else { 'on' }
# V-sync (VICIOUS_VSYNC): each present waits for the screen's refresh, no tearing. Off unless picked on.
$lastVsync = if ($last['vsync'] -eq 'on') { 'on' } else { 'off' }
# DLSS 5 (neural rendering), with the player's own file only. Off unless picked on.
$lastDlss5 = if ($last['dlss5'] -eq 'on') { 'on' } else { 'off' }
# Native replacement shaders (VICIOUS_SHADERS): this project's own shaders in place of the game's. Off unless picked on.
$lastShaders = if ($last['native_shaders'] -eq 'on') { 'on' } else { 'off' }
$lastModel = if ($last['dlss_model'] -in $modelList) { $last['dlss_model'] } else { 'k' }

# The picks to start from: the last run's, or for a first start the release build (else the first
# built), Series S, 1920x1080 with the game's own upscaler and the first of each list.
function Get-Picks {
    $p = [ordered]@{}
    $p.build = if ($lastOk) { $last['build'] } elseif ('release' -in $builds) { 'release' } elseif ($builds) { $builds[0] } else { 'release' }
    $p.console = if ($lastOk) { $last['console'] } else { 'Series S' }
    $p.resolution = if ($lastOk) { $last['resolution'] } else { '1920x1080' }
    $p.upscaler = if ($lastOk) { $last['upscaler'] } else { 'off' }
    $p.upscaler_mode = if ($lastOk -and $last['upscaler_mode'] -in $modeList) { $last['upscaler_mode'] } else { 'quality' }
    $p.depth_of_field = if ($last['depth_of_field'] -eq 'off') { 'off' } else { 'on' }
    $p.native_shaders = $lastShaders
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
    $p.achievements = $lastAchievements
    $p.vsync = $lastVsync
    $p.fg_camera = $lastFgCam
    $p.dlss_model = $lastModel
    $p.dlss5 = $lastDlss5
    $p
}
# The quality presets: ray tracing, options.ini's graphics (never the game's Ultra lock) and the
# game's quality settings in settings.ini, which a preset sets and locks (Custom unlocks them). Never
# the resolution, DLSS or frame generation: those are the player's picks alone.
# High is the Xbox's own; Higher one level above it; Lowest every setting at its least.
$presetList = @('lowest', 'low', 'medium', 'high', 'higher', 'ultra')
$presets = @{
    'lowest' = @{ ray_tracing = 'full'; graphics = 'default' }
    'low'    = @{ ray_tracing = 'full'; graphics = 'default' }
    'medium' = @{ ray_tracing = 'full'; graphics = 'default' }
    'high'   = @{ ray_tracing = 'full'; graphics = 'default' }
    'higher' = @{ ray_tracing = 'medium'; graphics = 'default' }
    'ultra'  = @{ ray_tracing = 'high'; graphics = 'default' }
}
# The settings a preset holds and the value each preset gives them come with the game's list
# (`vicious settings`, the last field of a row).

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
    Save-Lines $optFile $lines
}

function Write-Picks($p) {
    Save-Lines $lastFile @(foreach ($k in 'build', 'console', 'resolution', 'upscaler', 'upscaler_mode', 'depth_of_field', 'native_shaders', 'ambient_occlusion', 'video_memory', 'read_ahead', 'ray_tracing', 'frame_cap', 'reflex', 'perf_panel', 'panel_window', 'crash_report', 'skip_logo', 'achievements', 'vsync', 'dlss_model', 'dlss5', 'fg_camera') { "$k = $($p[$k])" })
}

# ------------------------------------------------------------------ keys (bindings.ini)
# The keys press a pad's buttons, and what a button does depends on the button layout the game is set to
# (its Settings > Controls): each layout's own keys, the same key for the same thing in both. What each
# button does was read from the game's own control table (standard, the one the game starts with):
#   A jump, handbrake; B crouch, headlights; X reload (a pad: punch too); Y get in or out, swap the weapon;
#   LB weapon wheel, aim in a car; RB cover, shoot in a car; LS sprint, horn;
#   RS look behind; both sticks slow motion; View map; Menu pause; d-pad up phone; right interact, headlights
#   in a car; down the small map's size, drop the weapon, camera; left the other shoulder, radio in a car.
# Classic: A sprint, X jump, B reload (a pad: punch too), LS crouch; the rest as above.
# bindings.ini's Layout line says which layout a file is for; a file without it is from before there
# were two: classic.
$bindLayouts = @{
    standard = [ordered]@{ MoveUp = 'W'; MoveLeft = 'A'; MoveDown = 'S'; MoveRight = 'D'; RT = 'Mouse1'; LT = 'Mouse2'; Sprint = 'Shift'
        A = 'Space'; B = 'C'; X = 'R' }
    classic  = [ordered]@{ MoveUp = 'W'; MoveLeft = 'A'; MoveDown = 'S'; MoveRight = 'D'; RT = 'Mouse1'; LT = 'Mouse2'; Sprint = 'Shift'
        X = 'Space'; LS = 'C'; B = 'R' }
}
$bindBoth = [ordered]@{ Y = 'F'; RB = 'G'; LB = 'Tab, WheelUp, WheelDown'; SlowMo = 'Mouse3'; RS = 'B'; DpadRight = 'E'
    DpadLeft = 'X'; DpadUp = 'N'; DpadDown = 'V'; View = 'M'; Menu = 'Esc'; Melee = 'Q' }
# The keys at the wheel and in menus, each control its own (`none`: no key); a control not named there has
# its keys on foot.
$bindPlaces = [ordered]@{ Gas = 'W'; Brake = 'S'; SteerLeft = 'A'; SteerRight = 'D'; Handbrake = 'Space'; Horn = 'E'
    Headlights = 'C'; CarOption = 'Right'; Radio = 'X'; CarAim = 'Tab'; CarShoot = 'Q, G'
    MenuOk = 'Enter, Space'; MenuBack = 'Backspace, C'; PageLeft = 'Tab'; PageRight = 'Q'
    MenuUp = 'Up, N'; MenuDown = 'Down, V'; MenuLeft = 'Left, X'; MenuRight = 'Right, E' }
# Facing someone (on foot with the aim held) and the phone: these keys do this there, every other key what it does on foot.
$bindMoments = [ordered]@{ Friendly = 'E'; Hostile = 'R'; PhoneOk = 'Mouse1, Enter'; PhoneBack = 'Mouse2, Esc, Backspace'; PhoneUp = 'WheelUp'; PhoneDown = 'WheelDown' }
foreach ($k in $bindMoments.Keys) { $bindPlaces[$k] = $bindMoments[$k] }
foreach ($l in 'standard', 'classic') { foreach ($s in $bindBoth, $bindPlaces) { foreach ($k in $s.Keys) { $bindLayouts[$l][$k] = $s[$k] } } }
# (Follow the game: the standard layout's keys, moved to the other's buttons while the game is set to it.)
$bindLayouts.auto = $bindLayouts.standard
$bindSprint = @{ standard = 'tapls'; classic = 'tap'; auto = 'tapls' }
$bindSettings = [ordered]@{ Sensitivity = '0.045'; NativeAim = '1'; InvertY = '0'; MenuMouse = '1' }
$bindSettingNames = @('Layout', 'SprintMode', 'Sensitivity', 'AimSensitivity', 'NativeAim', 'InvertY', 'MenuMouse', 'KeyboardDriving',
    'AimFactor', 'ScopeFactor', 'MouseSmoothing', 'MouseAhead', 'WheelZoomsScope', 'SmoothSteering', 'CinemaKeys', 'ThrottleBar', 'WheelStep')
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
    '# Flying:   RollLeft RollRight YawLeft YawRight     Extra: Melee Walk HalfLT HalfRT LookSlower LookFaster Screenshot FirstPerson SeatUp SeatDown SeatForward SeatBack',
    '# Actions of their own (no pad button is pressed): NextWeapon LastWeapon LightsOnly CarAimOnly QuickThrow Shoulder Dive',
    '# Layout: the button layout the game is set to, standard or classic; auto: the standard layout''s keys, which follow the game''s own setting.')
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
    if (-not (Test-Path -LiteralPath $file)) { Save-Lines $file (Get-BindFileLines 'standard'); return }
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
        Save-Lines $file ($bindHead + $own + $new)
        return
    }
    if (-not $keys['Handbrake']) { $keys['Handbrake'] = @('Space'); $lines += 'Handbrake = Space' }
    if ((Get-BindMark $keys) -in $bindOldMarks) {
        Save-Lines $file (Get-BindFileLines 'standard' $set)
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
    Save-Lines $file (@($out) + @($own))
}

# --- After a run the graphics card ended ----------------------------------------------------------
# A card that hangs, is reset or is lost ends the run. launch.ps1 then leaves card-hang.txt
# here, and Play asks whether that start is to run with safe settings (launch.ps1 -SafeStart). Without a yes it
# runs with the picks as they are; no start turns anything down by itself, and the picks themselves are never
# changed. launcher.ini `safe_start = off`: not asked.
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
# Gallop that fell in green tamer's own hut, or on camp ground somebody dug up behind it: '' for none. One dawn behind it
# goes with tamer's night workers left as they come (launch.ps1), then mark is gone. Just where they were sent home before.
$driverFaultFile = Join-Path $here 'driver-fault.txt'
function Get-DriverFault([string]$file, [int]$code) {
    if ($code -eq 0 -or $env:VICIOUS_STEP_B2 -eq '0' -or -not (Test-Path -LiteralPath $file)) { return '' }
    $f = New-Object IO.FileStream($file, 'Open', 'Read', 'ReadWrite, Delete')
    try {
        $head = New-Object byte[] 524288
        $got = $f.Read($head, 0, $head.Length)
        if (-not [Text.Encoding]::UTF8.GetString($head, 0, $got).Contains("background shader work off")) { return '' }
        if ($code -eq -1073740940) { return 'a memory heap was damaged (0xC0000374)' }
        [void]$f.Seek([Math]::Max(0L, $f.Length - 262144), 'Begin')
        $t = (New-Object IO.StreamReader($f, [Text.Encoding]::UTF8)).ReadToEnd()
    } finally { $f.Dispose() }
    if ($t -match 'vicious: unhandled exception \S+ at ((?:nvwgf2umx|nvgpucomp64)\.dll\+0x[0-9A-Fa-f]+)') { return "a fault in the graphics driver ($($Matches[1]))" }
    ''
}
# Whether to ask for a safe start.
function Test-AskSafeStart {
    if (-not (Test-Path -LiteralPath $hangFile)) { return $false }
    $ini = Join-Path $here 'launcher.ini'
    -not ((Test-Path -LiteralPath $ini) -and (Get-Content -LiteralPath $ini | Where-Object { $_ -match '^\s*safe_start\s*=\s*off\b' }))
}
# The safe settings, over the switches a start has set: no frame generation, ray-traced shadows off, 1 GB
# less VRAM than the pick `$vram` (with no number picked, than the card's own memory less 0.5 GB; not
# taken under 4.5 GB), and the Experimental tab's switches that were turned on (its file: `$switchFiles`) back at their default.
# The two that would rebuild the shaders stay. Returns what it did, for the log.
function Set-SafeSwitches([string]$vram, [string[]]$switchFiles) {
    $env:VICIOUS_FRAME_GENERATION = 'off'
    Remove-Item env:VICIOUS_MFG_UNLOCKER, env:VICIOUS_MFG_UNLOCKER_DLL -ErrorAction SilentlyContinue
    if ($env:VICIOUS_RAY_TRACING -ne 'off') { $env:VICIOUS_RAY_TRACING = 'reduced' }
    $pick = if ($vram -match '^\d+$') { [int]$vram } else { [int](Get-CardMemoryMB) - 512 }
    if ($pick -gt 0) { $env:VICIOUS_VIDEO_MEMORY_MB = [string][Math]::Min($pick, [Math]::Max(4608, $pick - 1024)) }
    $back = @()
    foreach ($f in $switchFiles) {
        if (-not (Test-Path -LiteralPath $f)) { continue }
        foreach ($ln in Get-Content -LiteralPath $f) {
            if ($ln -notmatch '^\s*(VICIOUS_\w+)\s*=\s*(.*?)\s*$') { continue }
            $k = $Matches[1]
            if ($Matches[2] -in '0', 'off') { continue }
            Remove-Item "env:$k" -ErrorAction SilentlyContinue
            $back += $k
        }
    }
    "frame generation off, ray-traced shadows off, VRAM limit $(if ($env:VICIOUS_VIDEO_MEMORY_MB) { "$env:VICIOUS_VIDEO_MEMORY_MB MB" } else { 'as picked' })$(if ($back) { ", back at their default: $($back -join ', ')" })"
}

# --- The settings in one file -----------------------------------------------------------------------
# A zip of the settings files as they are: the launcher's own (in $from.launch) and the game's settings.ini ($from.game).
$settingsFiles = 'last-run.ini', 'launcher.ini', 'options.ini', 'profiles.ini', 'choices.ini', 'experimental.ini', 'bindings.ini'
# What belongs to PC and not to man's taste: it stays as it this rock when wishes grabbed over.
$settingsOfThisPc = @{ 'last-run.ini' = 'build', 'video_memory', 'read_ahead'; 'launcher.ini' = 'setup', 'defender', 'defenderat', 'nvidia', 'tab' }
# Bark scrolls man who skin shed empty paw empty paw of. Zip howls out so with hollow one, and it trots where zip
# grabbed over.
$settingsMayLack = 'options.ini', 'profiles.ini', 'choices.ini', 'experimental.ini', 'bindings.ini'
function Save-SettingsZip([string]$to, $from) {
    Add-Type -AssemblyName System.IO.Compression
    $files = @($settingsFiles | ForEach-Object { Join-Path $from.launch $_ }) + @($from.game | Where-Object { $_ }) | Where-Object { [IO.File]::Exists($_) }
    $out = [IO.File]::Open($to, 'Create')
    try {
        $zip = New-Object IO.Compression.ZipArchive $out, ([IO.Compression.ZipArchiveMode]::Create)
        try {
            foreach ($f in $files) {
                $b = [IO.File]::ReadAllBytes($f)
                $s = $zip.CreateEntry([IO.Path]::GetFileName($f)).Open()
                try { $s.Write($b, 0, $b.Length) } finally { $s.Dispose() }
            }
            foreach ($n in $settingsMayLack) {
                if (-not [IO.File]::Exists((Join-Path $from.launch $n))) { $zip.CreateEntry($n).Open().Dispose() }
            }
        } finally { $zip.Dispose() }
    } finally { $out.Dispose() }
    @($files).Count
}
# The files of such a zip put in place: only the names above, only text, all read before the first is written.
function Restore-SettingsZip([string]$zipFile, $to) {
    Add-Type -AssemblyName System.IO.Compression
    $got = @{}
    $in = [IO.File]::OpenRead($zipFile)
    try {
        $zip = New-Object IO.Compression.ZipArchive $in, ([IO.Compression.ZipArchiveMode]::Read)
        try {
            foreach ($e in $zip.Entries) {
                if ($e.FullName -notin ($settingsFiles + 'settings.ini')) { continue }
                if ($e.Length -gt 1MB) { throw "$($e.FullName) is too large to be a settings file" }
                $m = New-Object IO.MemoryStream
                $s = $e.Open(); try { $s.CopyTo($m) } finally { $s.Dispose() }
                $b = $m.ToArray()
                if ($b -contains 0) { throw "$($e.FullName) is not a settings file" }
                $got[$e.FullName] = (New-Object Text.UTF8Encoding $false).GetString($b)
            }
        } finally { $zip.Dispose() }
    } finally { $in.Dispose() }
    if ($got.Count -eq 0) { throw 'there are no settings in this file' }
    foreach ($n in @($got.Keys)) {
        $file = if ($n -eq 'settings.ini') { $to.game } else { Join-Path $to.launch $n }
        if (-not $file) { continue }
        $text = $got[$n]
        if ($text -eq '' -and $n -in $settingsMayLack) {
            if ([IO.File]::Exists($file)) { [IO.File]::Delete($file) }
            continue
        }
        if ($settingsOfThisPc.ContainsKey($n)) {
            $own = @(if ([IO.File]::Exists($file)) { [IO.File]::ReadAllLines($file) })
            # (Without a build this PC has, none of the file's picks would be taken.)
            if ($n -eq 'last-run.ini' -and -not @($own | Where-Object { $_ -match '^\s*build\s*=' }).Count) {
                $own += "build = $(if ('release' -in $builds -or -not $builds) { 'release' } else { @($builds)[0] })"
            }
            $names = "^\s*($($settingsOfThisPc[$n] -join '|'))\s*="
            $lines = @($text -split "`r?`n" | Where-Object { $_ -notmatch $names -and $_ -ne '' }) + @($own | Where-Object { $_ -match $names })
            $text = ($lines -join "`r`n") + "`r`n"
        }
        Save-Text $file $text (New-Object Text.UTF8Encoding $false)
    }
    $got.Count
}

# --- The past runs ---------------------------------------------------------------------------------
# How a run that ended badly ended, in words: the last unhandled exception its log names (the end code alone can be only
# the way out of one), what the log knows of its place, or that the graphics card was lost.
$endKinds = @{
    'C0000005' = 'it read or wrote memory that is not there'; 'C000001D' = 'the processor met an instruction it does not have'
    'C0000094' = 'a division by zero'; 'C00000FD' = 'a thread ran out of stack'; 'C0000374' = 'its memory was damaged'
    'C0000409' = 'it stopped itself at once'; '80000003' = 'the game stopped itself'; 'E06D7363' = 'an error nothing took'
    'C0000017' = 'the PC ran out of memory'; 'C000012D' = 'the PC ran out of memory'; 'C000013A' = 'it was closed from outside'
    '887A0005' = 'the graphics card was lost'; '887A0006' = 'the graphics card stood still'; '887A0007' = 'the graphics driver was restarted'
}
function Get-EndWords([int]$code, [string]$file) {
    $hex = '{0:X8}' -f $code; $place = ''; $known = ''; $card = ''
    try {
        $f = New-Object IO.FileStream($file, 'Open', 'Read', 'ReadWrite, Delete')
        try {
            [void]$f.Seek(-[Math]::Min(65536, $f.Length), 'End')
            foreach ($l in (New-Object IO.StreamReader($f, [Text.Encoding]::UTF8)).ReadToEnd() -split "`r?`n") {
                if ($l -match '^vicious: unhandled exception (?:0x)?([0-9A-Fa-f]{8}) at (\S+)') { $hex = $Matches[1].ToUpper(); $place = $Matches[2]; $known = '' }
                elseif ($place -and $l -match '^\s+known: (.+)$') { $known = $Matches[1] }
                elseif ($l -match 'device removed.*0x(887A000[5-7])') { $card = $Matches[1].ToUpper() }
            }
        } finally { $f.Dispose() }
    } catch { }
    if ($card -and -not $place) { $hex = $card }
    $what = if ($known) { $known } elseif ($endKinds.ContainsKey($hex)) { $endKinds[$hex] } else { 'no known cause' }
    $where = if ($place) { ", at $place" } else { '' }
    "The game ended: $what (0x$hex$where; see logs\last-run.log)."
}
# What a run's log says of its speed: the usual frame rate in the world, its 1% low, the most of the card's memory in
# use, and what held the frame rate back. The figures its lines have; '' for one they lack.
function Get-RunFigures([string]$file) {
    $fps = New-Object Collections.Generic.List[double]; $slow = New-Object Collections.Generic.List[double]
    $card = 0; $held = @{}; $of = 0; $world = $false
    $r = New-Object IO.StreamReader((New-Object IO.FileStream($file, 'Open', 'Read', 'ReadWrite, Delete')), [Text.Encoding]::UTF8)
    $inv = [Globalization.CultureInfo]::InvariantCulture
    try {
        while ($null -ne ($l = $r.ReadLine())) {
            if (-not $l.Contains('vicious_gpu::host: ')) { continue }
            if ($l.Contains(' draws/frame;') -and $l -match ': ([\d.]+) fps, .* (\d+) draws/frame;') {
                # (The menus and the loading screens draw little.)
                $world = [int]$Matches[2] -ge 1500
                if ($world) { $fps.Add([double]::Parse($Matches[1], $inv)) }
            }
            elseif ($l.Contains('times between presents over ')) { if ($world -and $l -match ' 99th ([\d.]+)') { $slow.Add([double]::Parse($Matches[1], $inv)) } }
            elseif ($l.Contains(' frame limit: ')) {
                if ($l -match "the card's memory (\d+) MB in use") { $card = [Math]::Max($card, [int]$Matches[1]) }
                if ($world -and $l -match 'held back by (the [a-zA-Z ]+?) \(') { $held[$Matches[1]] = 1 + $held[$Matches[1]]; $of++ }
            }
        }
    } finally { $r.Dispose() }
    $middle = { param($list) if ($list.Count) { $s = @($list | Sort-Object); $s[[int][Math]::Floor($s.Count / 2)] } else { 0 } }
    $f = & $middle $fps; $s = & $middle $slow
    $names = @{ 'the CPU' = 'the processor'; 'the GPU' = 'the graphics card' }
    @{
        fps = $(if ($f) { $f.ToString('0.0', $inv) } else { '' }); low = $(if ($s) { (1000 / $s).ToString('0.0', $inv) } else { '' })
        card = $(if ($card) { ($card / 1024).ToString('0.0', $inv) } else { '' })
        held = $(if ($of) { (@($held.GetEnumerator() | Sort-Object Value -Descending | Where-Object { $_.Value * 10 -ge $of } | ForEach-Object {
            $n = if ($names.ContainsKey($_.Key)) { $names[$_.Key] } else { $_.Key }; "$n ($([Math]::Round(100 * $_.Value / $of))%)" })) -join ', ' } else { '' })
    }
}
# What Windows has promised of its memory (RAM and page file together), in bytes, and what of it no program holds for
# itself: Windows' own, the drivers' and the pieces programs share.
function Get-PromisedMemory {
    $os = Get-CimInstance Win32_OperatingSystem -Property TotalVirtualMemorySize, FreeVirtualMemory -ErrorAction Stop
    $all = ([long]$os.TotalVirtualMemorySize - [long]$os.FreeVirtualMemory) * 1KB
    $own = 0L
    foreach ($p in [Diagnostics.Process]::GetProcesses()) { $own += $p.PrivateMemorySize64; $p.Dispose() }
    @{ all = $all; loose = $all - $own }
}
# That memory before the game's start (`$before`) and now that the game is gone, as a line of text. What comes back late
# is waited for, five seconds at most.
function Get-MemoryLeft($before) {
    for ($try = 0; ; $try++) {
        $now = Get-PromisedMemory
        if ($try -ge 5 -or $now.loose - $before.loose -lt 256MB) { break }
        Start-Sleep -Seconds 1
    }
    $gb = { param($bytes) ($bytes / 1GB).ToString('0.0', [Globalization.CultureInfo]::InvariantCulture) }
    "memory promised by Windows: $(& $gb $before.all) GB before, $(& $gb $now.all) GB after; held by no program: $(& $gb $before.loose) GB before, $(& $gb $now.loose) GB after"
}
# A line for the run that ended, into logs\runs.txt: when, minutes, picks, fps, 1% low, card memory, what held it
# back, how it ended, its log's name, and the PC's memory before and after where it was read; tabs between. The
# newest 200 stay.
function Add-Run([string]$logs, [string]$file, [datetime]$from, [string]$what, [int]$code, [string]$kept, [string]$memory = '') {
    $n = Get-RunFigures $file
    $end = if ($code -eq 0) { 'ended by you' } elseif ($code -eq 75) { 'started again from its menu' } else { ((Get-EndWords $code $file) -replace '^The game ended: ', '') -replace '; see logs.last-run\.log', '' -replace '\.$', '' }
    $line = @($from.ToString('yyyy-MM-dd HH:mm'), [int][Math]::Round(((Get-Date) - $from).TotalMinutes), $what, $n.fps, $n.low, $n.card, $n.held, $end, $kept) -join "`t"
    if ($memory) { $line += "`t$memory" }
    $list = Join-Path $logs 'runs.txt'
    $old = if ([IO.File]::Exists($list)) { @([IO.File]::ReadAllLines($list)) } else { @() }
    Save-Lines $list @(@($old | Select-Object -Last 199) + $line)
}
# The runs listed, the newest first.
function Read-Runs([string]$logs) {
    $list = Join-Path $logs 'runs.txt'
    if (-not [IO.File]::Exists($list)) { return }
    $all = @([IO.File]::ReadAllLines($list)); [Array]::Reverse($all)
    foreach ($l in $all) {
        $a = $l -split "`t"
        if ($a.Count -ge 9) { @{ when = $a[0]; minutes = $a[1]; what = $a[2]; fps = $a[3]; low = $a[4]; card = $a[5]; held = $a[6]; end = $a[7]; log = $a[8]; memory = "$($a[9])" } }
    }
}

# --- Copies of the game's saves ---------------------------------------------------------------------
# Before each start the saves are copied aside (`saves-kept\<date and time>\<title>\` beside the saves' folder),
# the 10 newest copies kept; nothing is copied where they are still what the newest copy holds. The saves
# themselves are only read here. The game's local storage goes with them: one without the other can lose settings.
$saveCopies = 10
$saveParts = 'saves', 'storage'
function Get-SaveCopyFolder([string]$saves) { Join-Path (Split-Path -Parent $saves.TrimEnd('\')) 'saves-kept' }
# What a folder of saves holds, as one text: each file's name, size and time.
function Get-SaveMark([string]$folder) {
    if (-not [IO.Directory]::Exists($folder)) { return '' }
    $at = [IO.Path]::GetFullPath($folder).TrimEnd('\').Length
    (@([IO.Directory]::GetFiles($folder, '*', 'AllDirectories')) | Sort-Object | ForEach-Object {
        $f = New-Object IO.FileInfo $_
        "$($f.FullName.Substring($at)) $($f.Length) $($f.LastWriteTimeUtc.Ticks)"
    }) -join "`n"
}
function Copy-SaveFolder([string]$from, [string]$to) {
    $at = [IO.Path]::GetFullPath($from).TrimEnd('\').Length
    [void][IO.Directory]::CreateDirectory($to)
    foreach ($d in [IO.Directory]::GetDirectories($from, '*', 'AllDirectories')) { [void][IO.Directory]::CreateDirectory($to + $d.Substring($at)) }
    foreach ($f in [IO.Directory]::GetFiles($from, '*', 'AllDirectories')) { [IO.File]::Copy($f, $to + $f.Substring($at), $false) }
}
# --- Sandbox: twin of all story clutches, in cache\sandbox, wet born each dawn and gone at dusk. Story's own bundle
# just sniffed. Mark in twin tells it from any bundle that is no twin: without mark nothing is walked off.
$sandboxDir = Join-Path $root 'cache\sandbox'
$sandboxMark = Join-Path $sandboxDir 'sandbox.txt'
function Remove-Sandbox {
    if (-not [IO.Directory]::Exists($sandboxDir)) { return }
    if (-not [IO.File]::Exists($sandboxMark)) { throw "$sandboxDir is not a sandbox of this program (no sandbox.txt in it); move it elsewhere first" }
    foreach ($d in [IO.Directory]::GetDirectories($sandboxDir)) { [IO.Directory]::Delete($d, $true) }
    foreach ($f in [IO.Directory]::GetFiles($sandboxDir)) { if ($f -ne $sandboxMark) { [IO.File]::Delete($f) } }
    [IO.File]::Delete($sandboxMark)
    [IO.Directory]::Delete($sandboxDir, $false)
}
function New-Sandbox([string]$saves) {
    Remove-Sandbox
    [void][IO.Directory]::CreateDirectory($sandboxDir)
    [IO.File]::WriteAllText($sandboxMark, "A copy of the story's saves for one run with the sandbox build. It is deleted when that run ends.`r`n")
    foreach ($t in @(Get-SaveTitles $saves)) { Copy-SaveFolder $t (Join-Path $sandboxDir (Split-Path -Leaf $t)) }
    $sandboxDir
}
# A folder renamed. Windows refuses it while any file in it is open, and a virus scanner or the search index opens
# files just written: asked again for 10 s.
function Move-Folder([string]$from, [string]$to) {
    for ($i = 0; ; $i++) {
        try { [IO.Directory]::Move($from, $to); return }
        catch { if ($i -ge 50 -or -not [IO.Directory]::Exists($from) -or [IO.Directory]::Exists($to)) { throw } }
        Start-Sleep -Milliseconds 200
    }
}
# The titles with saves, each a folder named by its id with `saves` in it.
function Get-SaveTitles([string]$saves) {
    if (-not [IO.Directory]::Exists($saves)) { return }
    foreach ($d in [IO.Directory]::GetDirectories($saves)) {
        if ((Split-Path -Leaf $d) -match '^[0-9A-F]{8}$' -and [IO.Directory]::Exists((Join-Path $d 'saves'))) { $d }
    }
}
# The copies there are, the newest first: their folder and time.
function Get-SaveCopies([string]$saves) {
    $kept = Get-SaveCopyFolder $saves
    if (-not [IO.Directory]::Exists($kept)) { return }
    [IO.Directory]::GetDirectories($kept) | Where-Object { (Split-Path -Leaf $_) -match '^\d{4}-\d\d-\d\d \d\d-\d\d-\d\d$' } | Sort-Object -Descending
}
# One more copy where something has changed; its folder, or nothing.
function Save-SaveCopy([string]$saves) {
    $titles = @(Get-SaveTitles $saves | Where-Object { (Get-SaveMark (Join-Path $_ 'saves')) -ne '' })
    if (-not $titles.Count) { return }
    $all = @(Get-SaveCopies $saves)
    if ($all.Count) {
        $same = $true
        foreach ($t in $titles) { foreach ($part in $saveParts) {
            if ((Get-SaveMark (Join-Path $t $part)) -ne (Get-SaveMark (Join-Path $all[0] "$(Split-Path -Leaf $t)\$part"))) { $same = $false }
        } }
        if ($same) { return }
    }
    $kept = Get-SaveCopyFolder $saves
    # What a copy that could not be finished left behind goes first.
    if ([IO.Directory]::Exists($kept)) {
        foreach ($d in [IO.Directory]::GetDirectories($kept, '*.part')) { try { [IO.Directory]::Delete($d, $true) } catch { } }
    }
    # The room the game itself needs to save stays free.
    $size = [long]0
    foreach ($t in $titles) { foreach ($part in $saveParts) {
        $p = Join-Path $t $part
        if ([IO.Directory]::Exists($p)) { foreach ($f in [IO.Directory]::GetFiles($p, '*', 'AllDirectories')) { $size += (New-Object IO.FileInfo $f).Length } }
    } }
    $free = try { (New-Object IO.DriveInfo ([IO.Path]::GetPathRoot([IO.Path]::GetFullPath($saves)))).AvailableFreeSpace } catch { $null }
    if ($null -ne $free -and $free -lt 2 * $size + 256MB) { throw "only $([long]($free / 1MB)) MB are free on the drive" }
    $new = Join-Path $kept (Get-Date -Format 'yyyy-MM-dd HH-mm-ss')
    # Under another name until it is whole.
    try {
        foreach ($t in $titles) { foreach ($part in $saveParts) {
            if ([IO.Directory]::Exists((Join-Path $t $part))) { Copy-SaveFolder (Join-Path $t $part) (Join-Path "$new.part" "$(Split-Path -Leaf $t)\$part") }
        } }
        Move-Folder "$new.part" $new
    } catch {
        $why = $_
        try { if ([IO.Directory]::Exists("$new.part")) { [IO.Directory]::Delete("$new.part", $true) } } catch { }
        throw $why
    }
    foreach ($old in @(Get-SaveCopies $saves | Select-Object -Skip $saveCopies)) { [IO.Directory]::Delete($old, $true) }
    $new
}
# Puts copy `$copy` in the place of the saves. What is there now is moved, whole, into a copy of its own first.
function Restore-SaveCopy([string]$saves, [string]$copy) {
    $aside = ''
    do {
        if ($aside) { Start-Sleep -Milliseconds 300 }
        $aside = Join-Path (Get-SaveCopyFolder $saves) (Get-Date -Format 'yyyy-MM-dd HH-mm-ss')
    } while ([IO.Directory]::Exists($aside))
    $from = @(foreach ($t in [IO.Directory]::GetDirectories($copy)) { foreach ($part in $saveParts) { "$(Split-Path -Leaf $t)\$part" } }) |
        Where-Object { [IO.Directory]::Exists((Join-Path $copy $_)) }
    # All of it beside its place first, so that a full disk leaves the saves as they were.
    foreach ($f in $from) {
        $new = "$(Join-Path $saves $f).new"
        if ([IO.Directory]::Exists($new)) { [IO.Directory]::Delete($new, $true) }
        Copy-SaveFolder (Join-Path $copy $f) $new
    }
    $done = New-Object Collections.Generic.List[object]
    try {
        foreach ($f in $from) {
            $now = Join-Path $saves $f
            $step = @{ now = $now; kept = $null; put = $false }
            $done.Insert(0, $step)
            if ([IO.Directory]::Exists($now)) {
                [void][IO.Directory]::CreateDirectory((Split-Path -Parent (Join-Path $aside $f)))
                Move-Folder $now (Join-Path $aside $f)
                $step.kept = Join-Path $aside $f
            }
            Move-Folder "$now.new" $now
            $step.put = $true
        }
    } catch {
        # All of it as it was, the last part first: the saves and the local storage belong together.
        $why = $_
        foreach ($step in $done) {
            try {
                if ($step.put) { Move-Folder $step.now "$($step.now).new" }
                if ($step.kept) { Move-Folder $step.kept $step.now }
            } catch { }
        }
        throw $why
    }
}

# --- Mods ---------------------------------------------------------------------------------------------
# .asi and .dll files in `mods\` beside the program. mods.ini in this folder names those switched on, each with the
# SHA-256 of the file as it was then: another file under that name is off.
function Get-ModFolder([string]$root) { Join-Path $root 'mods' }
function Read-ModsOn([string]$launch) {
    $on = @{}
    $file = Join-Path $launch 'mods.ini'
    if ([IO.File]::Exists($file)) {
        foreach ($ln in [IO.File]::ReadAllLines($file)) { if ($ln -match '^([0-9A-F]{64}) = (.+)$') { $on[$Matches[2]] = $Matches[1] } }
    }
    $on
}
function Get-ModMark([string]$file) { (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash }
function Get-Mods([string]$root, [string]$launch) {
    $folder = Get-ModFolder $root
    if (-not [IO.Directory]::Exists($folder)) { return }
    $on = Read-ModsOn $launch
    foreach ($f in [IO.Directory]::GetFiles($folder) | Where-Object { [IO.Path]::GetExtension($_) -in '.asi', '.dll' -and $_ -notmatch ';' } | Sort-Object) {
        $name = [IO.Path]::GetFileName($f)
        $same = $on.ContainsKey($name) -and $on[$name] -eq (Get-ModMark $f)
        [pscustomobject]@{ name = $name; path = $f; bytes = (New-Object IO.FileInfo $f).Length; on = $same; changed = ($on.ContainsKey($name) -and -not $same) }
    }
}
function Set-Mod([string]$root, [string]$launch, [string]$name, [bool]$wanted) {
    $on = Read-ModsOn $launch
    if ($wanted) { $on[$name] = Get-ModMark (Join-Path (Get-ModFolder $root) $name) } else { $on.Remove($name) }
    $lines = @('# The mods switched on (the launcher''s Mods page): the SHA-256 of the file = its name') + @($on.Keys | Sort-Object | ForEach-Object { "$($on[$_]) = $_" })
    [IO.File]::WriteAllLines((Join-Path $launch 'mods.ini'), $lines, (New-Object Text.UTF8Encoding $false))
}
# The mods of this start, their paths. One that ended the program while it was loaded the last time (loading.txt,
# cpp\app\run.cpp) is switched off first.
function Get-StartMods([string]$root, [string]$launch) {
    $mark = Join-Path (Get-ModFolder $root) 'loading.txt'
    if ([IO.File]::Exists($mark)) {
        $name = [IO.File]::ReadAllText($mark).Trim()
        if ($name) {
            Set-Mod $root $launch $name $false
            Write-Host -ForegroundColor Yellow "Mod $name ended the game while it was being loaded the last time: switched off"
        }
        [IO.File]::Delete($mark)
    }
    foreach ($m in Get-Mods $root $launch) {
        if ($m.on) { Write-Host "Mod: $($m.name)"; $m.path }
        elseif ($m.changed) { Write-Host -ForegroundColor Yellow "Mod $($m.name) is not the file you switched on: left off" }
    }
}
