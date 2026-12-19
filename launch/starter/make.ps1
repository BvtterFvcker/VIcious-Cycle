# Makes VIcious Cycle.exe (the starter, beside launch\) from starter.cs with the .NET Framework compiler
# that comes with Windows: a window program (no console) with the game's icon.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
& $csc /nologo /optimize+ /target:winexe /platform:anycpu "/win32icon:$root\icon\vicious.ico" "/out:$root\VIcious Cycle.exe" /r:System.Windows.Forms.dll "$PSScriptRoot\starter.cs"
if ($LASTEXITCODE -ne 0) { throw "csc exit $LASTEXITCODE" }
"made $root\VIcious Cycle.exe"
