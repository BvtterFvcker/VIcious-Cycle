# An update from a zip the player has: only the files that differ are changed, the player's own are never
# looked at, and one step back is kept. Dot-sourced with $root (the project folder) set.
#
# The order makes every moment safe: the game must be closed; all new files are unpacked beside the old ones and
# checked first; every file to be replaced is opened first, so that one in use stops the update with nothing
# changed; the old files are moved aside, never deleted; while files change places a mark lies in the folder, and
# the next start of the launcher that finds it puts the old files back.

# The player's: saves, copies, caches, logs, and what the launcher wrote on this PC.
$playersFolders = @('mods', 'saves', 'saves-kept', 'update-kept', 'cache', 'logs', 'screenshots', 'reports', 'runtime', 'launch\settings-kept',
    'launch\Microsoft')
$playersFiles = @('launch\*.ini', 'launch\*.ini.good', 'launch\last-*', 'launch\extra-env.txt', 'launch\game-dir.txt',
    'launch\overlay-window.txt', 'launch\runtime-dir.txt', 'launch\card-hang.txt', 'launch\driver-fault.txt', '*.pdb')
function Test-Players([string]$file) {
    foreach ($f in $playersFolders) { if ($file -like "$f\*") { return $true } }
    foreach ($f in $playersFiles) { if ($file -like $f) { return $true } }
    return $false
}
function Get-FileSum([string]$file) {
    $s = [IO.File]::OpenRead($file); $h = [Security.Cryptography.SHA256]::Create()
    try { return [BitConverter]::ToString($h.ComputeHash($s)) } finally { $s.Dispose(); $h.Dispose() }
}
# What the zip would change: @{ zip; files = @(@{ name; entry; new }) ; same; left; made }. Throws in plain words.
function Get-UpdatePlan([string]$zip) {
    Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
    $z = [IO.Compression.ZipFile]::OpenRead($zip)
    try {
        # The folder in it that holds the program: the one its launcher lies in.
        $mark = @($z.Entries | Where-Object { $_.FullName.Replace('\', '/') -match '^([^/]+/)?launch/launcher\.ps1$' })
        if ($mark.Count -ne 1) { throw 'This zip does not hold this program.' }
        $top = $mark[0].FullName.Replace('\', '/'); $top = $top.Substring(0, $top.Length - 'launch/launcher.ps1'.Length)
        $h = [Security.Cryptography.SHA256]::Create()
        $plan = @{ zip = $zip; files = @(); same = 0; left = 0; made = $null }
        foreach ($e in $z.Entries) {
            $n = $e.FullName.Replace('\', '/')
            if (-not $n.StartsWith($top) -or $n.EndsWith('/')) { continue }
            $n = $n.Substring($top.Length).Replace('/', '\')
            if ($n -match '(^|\\)\.\.?(\\|$)' -or $n -match '[:*?"<>|]' -or $n.StartsWith('\')) { throw "This zip names a file outside its own folder: $n" }
            if (Test-Players $n) { $plan.left++; continue }
            if ($n -match '^build\\[^\\]+\\vicious\.exe$') { $plan.made = $e.LastWriteTime.LocalDateTime }
            $here = Join-Path $root $n
            $s = $e.Open()
            try { $sum = [BitConverter]::ToString($h.ComputeHash($s)) } finally { $s.Dispose() }
            if ([IO.File]::Exists($here)) {
                if ((New-Object IO.FileInfo $here).Length -eq $e.Length -and (Get-FileSum $here) -eq $sum) { $plan.same++; continue }
                $plan.files += @{ name = $n; entry = $e.FullName; sum = $sum; new = $false }
            } else { $plan.files += @{ name = $n; entry = $e.FullName; sum = $sum; new = $true } }
        }
        return $plan
    } finally { $z.Dispose() }
}
# A file that stands in the way is one some program holds. (The starter may run: a running program can be moved.)
function Test-Free([string]$file) {
    try { [IO.File]::Open($file, 'Open', 'ReadWrite', 'None').Dispose(); return $true } catch { return ($file -like '*.exe' -and (Split-Path $file) -eq $root) }
}
$updateMark = Join-Path $root 'update-kept\applying.txt'
function Get-Kept { @(Get-ChildItem -LiteralPath (Join-Path $root 'update-kept') -Directory -ErrorAction SilentlyContinue | Where-Object { [IO.File]::Exists((Join-Path $_.FullName 'files.txt')) } | Sort-Object Name -Descending) }
# Moves the files of a kept folder back: those that were replaced, and out go those that were new.
function Undo-Update([string]$kept) {
    $lines = @([IO.File]::ReadAllLines((Join-Path $kept 'files.txt')) | Where-Object { $_ })
    foreach ($l in $lines) {
        $what, $n = $l.Split('|', 2); $here = Join-Path $root $n; $old = Join-Path $kept "old\$n"; $aside = Join-Path $kept "new\$n"
        if ($what -eq 'changed' -and -not [IO.File]::Exists($old)) { continue }
        if ([IO.File]::Exists($here)) {
            [void][IO.Directory]::CreateDirectory((Split-Path $aside))
            if ([IO.File]::Exists($aside)) { [IO.File]::Delete($aside) }
            [IO.File]::Move($here, $aside)
        }
        if ($what -eq 'changed') { [IO.File]::Move($old, $here) }
    }
    [IO.File]::Move((Join-Path $kept 'files.txt'), (Join-Path $kept 'taken-back.txt'))
}
# Does what the plan says; the result is the folder that keeps the old files. Throws with nothing changed.
function Invoke-Update([hashtable]$plan) {
    if (Get-Process vicious -ErrorAction SilentlyContinue) { throw 'Close the game first.' }
    if ([IO.File]::Exists($updateMark)) { throw 'An update was cut off. Close the launcher and open it again, it puts the old files back.' }
    $kept = Join-Path $root "update-kept\$(Get-Date -Format 'yyyy-MM-dd HH-mm-ss')"
    [void][IO.Directory]::CreateDirectory($kept)
    $z = [IO.Compression.ZipFile]::OpenRead($plan.zip)
    try {
        foreach ($f in $plan.files) {
            $to = Join-Path $kept "new\$($f.name)"
            [void][IO.Directory]::CreateDirectory((Split-Path $to))
            [IO.Compression.ZipFileExtensions]::ExtractToFile($z.GetEntry($f.entry), $to, $true)
            if ((Get-FileSum $to) -ne $f.sum) { throw "The zip is damaged: $($f.name)" }
        }
    } catch { Remove-Item -LiteralPath $kept -Recurse -Force -ErrorAction SilentlyContinue; throw } finally { $z.Dispose() }
    $held = @($plan.files | Where-Object { -not $_.new -and -not (Test-Free (Join-Path $root $_.name)) } | ForEach-Object { $_.name })
    if ($held.Count) { Remove-Item -LiteralPath $kept -Recurse -Force -ErrorAction SilentlyContinue; throw "In use by another program: $($held[0]). Nothing was changed." }
    [IO.File]::WriteAllLines((Join-Path $kept 'files.txt'), [string[]]@($plan.files | ForEach-Object { $(if ($_.new) { 'new' } else { 'changed' }) + '|' + $_.name }))
    [IO.File]::WriteAllText($updateMark, $kept)
    try {
        foreach ($f in $plan.files) {
            $here = Join-Path $root $f.name; $old = Join-Path $kept "old\$($f.name)"
            [void][IO.Directory]::CreateDirectory((Split-Path $here)); [void][IO.Directory]::CreateDirectory((Split-Path $old))
            if (-not $f.new) { [IO.File]::Move($here, $old) }
            [IO.File]::Move((Join-Path $kept "new\$($f.name)"), $here)
        }
    } catch {
        $why = $_.Exception.Message
        Undo-Update $kept
        [IO.File]::Delete($updateMark)
        throw "$why The old files are back."
    }
    [IO.File]::Delete($updateMark)
    # (The two newest are kept: more would only take room.)
    foreach ($d in @(Get-Kept | Select-Object -Skip 2)) { Remove-Item -LiteralPath $d.FullName -Recurse -Force -ErrorAction SilentlyContinue }
    return $kept
}
# At the launcher's start: an update that was cut off is taken back. True if one was.
function Restore-CutOff {
    if (-not [IO.File]::Exists($updateMark)) { return $false }
    $kept = [IO.File]::ReadAllText($updateMark).Trim()
    if ([IO.File]::Exists((Join-Path $kept 'files.txt'))) { Undo-Update $kept }
    [IO.File]::Delete($updateMark)
    return $true
}
