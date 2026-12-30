# The game's own data files looked at before a start, only read.
#
# gamefiles.txt has a line for each: the first 16 hex digits of the SHA-256 of its path in the game's
# folder (small letters), its size, and the SHA-256 of three parts of 1 MiB (start, middle, end).
# The sizes are looked at before every start (a few milliseconds). The parts are read too after a run
# that ended at one of the places where a damaged file ends the game (about 240 MB in all).
$gameFilesList = Join-Path $PSScriptRoot 'gamefiles.txt'

# Name (path in the folder) and size of each data file under $dir.
function Get-GameData([string]$dir) {
    $root = [IO.Path]::GetFullPath($dir).TrimEnd('\') + '\'
    foreach ($kind in '*.rpf', '*.ttpf') {
        foreach ($f in [IO.Directory]::GetFiles($root, $kind, 'AllDirectories')) {
            [pscustomobject]@{ Path = $f; Name = $f.Substring($root.Length); Size = (New-Object IO.FileInfo $f).Length }
        }
    }
}
function Get-Hex([byte[]]$b) { [BitConverter]::ToString($b).Replace('-', '').ToLowerInvariant() }
function Get-NameKey([string]$name) {
    $sha = [Security.Cryptography.SHA256]::Create()
    try { (Get-Hex ($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($name.ToLowerInvariant())))).Substring(0, 16) } finally { $sha.Dispose() }
}
# The SHA-256 of a file's first, middle and last MiB, one after another; a shorter file whole.
function Get-PartsHash([string]$path) {
    $mib = 1MB; $sha = [Security.Cryptography.SHA256]::Create()
    $f = New-Object IO.FileStream($path, 'Open', 'Read', 'ReadWrite, Delete')
    try {
        $at = @(if ($f.Length -le 3 * $mib) { , @(0, $f.Length) } else { @(0, $mib), @([long][Math]::Floor(($f.Length - $mib) / 2), $mib), @(($f.Length - $mib), $mib) })
        foreach ($part in $at) {
            $b = New-Object byte[] ([int]$part[1]); [void]$f.Seek([long]$part[0], 'Begin'); $have = 0
            while ($have -lt $b.Length) { $n = $f.Read($b, $have, $b.Length - $have); if ($n -le 0) { throw "ends early: $path" }; $have += $n }
            [void]$sha.TransformBlock($b, 0, $b.Length, $null, 0)
        }
        [void]$sha.TransformFinalBlock((New-Object byte[] 0), 0, 0)
        Get-Hex $sha.Hash
    } finally { $f.Dispose(); $sha.Dispose() }
}
# What is wrong with the files under $dir, a line each; nothing when they are whole. $parts: the three
# parts are read as well. Another version of the game (of the files that are there, fewer than three in
# four have the size known here) cannot be judged by this list: nothing is said. (Half a mammoth is still
# this mammoth: legs not there are told.)
function Test-GameData([string]$dir, [bool]$parts) {
    if (-not (Test-Path -LiteralPath $gameFilesList)) { return @() }
    $know = @{}
    foreach ($l in [IO.File]::ReadAllLines($gameFilesList)) { $w = $l -split ' '; if ($w.Count -eq 3) { $know[$w[0]] = @([long]$w[1], $w[2]) } }
    $bad = New-Object Collections.Generic.List[string]; $same = 0; $met = @{}
    foreach ($f in Get-GameData $dir) {
        $key = Get-NameKey $f.Name
        if (-not $know.ContainsKey($key)) { continue }
        $met[$key] = $true
        if ($f.Size -ne $know[$key][0]) { $bad.Add(('{0}: {1:N0} bytes, {2:N0} when whole' -f $f.Name, $f.Size, $know[$key][0])); continue }
        $same++
        if (-not $parts) { continue }
        try { if ((Get-PartsHash $f.Path) -ne $know[$key][1]) { $bad.Add("$($f.Name): other bytes than when whole") } }
        catch { $bad.Add("$($f.Name): cannot be read") }
    }
    foreach ($k in $know.Keys) { if (-not $met[$k]) { $bad.Add(('a file of {0:N0} bytes is not there' -f $know[$k][0])) } }
    if ($same * 4 -lt $met.Count * 3) { return @() }
    $bad.ToArray()
}
