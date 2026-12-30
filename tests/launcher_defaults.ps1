# launcher_defaults.ps1 <list>: what the launcher picks on a first start, held against the list
# (tests\defaults.txt, its [launcher] and [options] lines), and the lines of code its [code] part names, each
# still there. What is not as the list says fails the build.
param([string]$List)
$root = Split-Path $PSScriptRoot
$here = Join-Path ([IO.Path]::GetTempPath()) "vicious-defaults-$PID"
New-Item -ItemType Directory -Force $here | Out-Null
try {
    . (Join-Path $root 'launch\picks.ps1')
    $picks = Get-Picks
    $optFile = Join-Path $root 'launch\options.ini'
    $wrong = 0; $held = 0; $part = ''
    foreach ($line in Get-Content -LiteralPath $List) {
        $t = $line.Trim()
        if ($part -ne 'code' -or $t -match '^[;\[]') { $t = ($t -replace '[;#].*$', '').Trim() }
        if (-not $t) { continue }
        if ($t -match '^\[(\w+)\]$') { $part = $Matches[1]; continue }
        if ($part -notin 'launcher', 'options', 'code') { continue }
        $k, $v = $t -split '\s*=\s*', 2
        $held++
        if ($part -eq 'code') {
            if (-not (Select-String -LiteralPath (Join-Path $root $k) -SimpleMatch $v -Quiet)) { $wrong++; "gone from $k`: $v" }
            continue
        }
        $now = if ($part -eq 'launcher') { [string]$picks[$k] } else { Get-GameOption $k 'default' }
        if ($now -ne $v) { $wrong++; "wrong default: $k is '$now', the list says '$v'" }
    }
    "launcher defaults: $held held, $wrong wrong"
    if ($held -eq 0 -or $wrong -gt 0) { exit 1 }
} finally {
    Remove-Item -LiteralPath $here -Recurse -ErrorAction SilentlyContinue
}
