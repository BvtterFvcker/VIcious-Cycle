# Makes the launcher's landscape (loading\scene\sea.png, waves.png, far.png, road.png), the snake's
# head waiting at the road's end (head.png, cut out of the logo; head.txt: its mouth's middle in the
# picture's pixels, and its pixels to one of the drawing's) and the logo that sits behind it (loading\logo-soft.png:
# the disc fading into the window; logo-snake.png and logo-sun.png, the same apart: the snake sinks at
# the end of the ride, the boulder stays as the sun). The landscape is built
# round the logo where the launcher shows it: 320 across in the middle of its 958 x 688 inside, the
# boulder the setting sun, the horizon level with the boulder's foot. Pictures at twice that size.
#   powershell -NoProfile -ExecutionPolicy Bypass -File loading\make\scene.ps1
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$root = Split-Path -Parent (Split-Path -Parent $here)
Add-Type -Path (Join-Path $here 'Recolor.cs'), (Join-Path $here 'Road.cs') -ReferencedAssemblies System.Drawing
$out = Join-Path $root 'loading\scene'
New-Item -ItemType Directory -Force $out | Out-Null
$png = [Drawing.Imaging.ImageFormat]::Png

# The launcher's measures (its units) and the logo's: its side is 454 of the drawing's pixels, the
# boulder 96 right of and 79 below the ring's centre, 53 its radius. These numbers are also in
# launcher.ps1 (the horizon, how far the ripples slide and drift, the road's length, the stretch it
# repeats while the game gets ready, the drawbridge's hinge where it ends). The islets are (start,
# end, look): the first stretch's, the one before it (its last, at the picture's left edge) and the
# second's as far as the window reaches past the first, the same looks at the same places; after
# that only the road's end. The stretch is a whole number of the road's scales (3 units each).
$W = 958; $H = 688; $logo = 320; $k = $logo / 454.0
$sunX = $W / 2 + 96 * $k; $sunY = $H / 2 + 79 * $k; $sunR = 53 * $k
$horizon = $sunY + 0.8 * $sunR
$wavesSlide = 420; $wavesDrift = 62
$roadTop = 540; $deckTop = 628; $water = 660; $roadLength = 2910; $period = 1152; $hinge = 2420
$islets = [float[]]@(-192, -92, 4, 0, 110, 1, 320, 470, 2, 680, 800, 3, 960, 1060, 4, 1152, 1262, 1, 1472, 1622, 2, 1832, 1952, 3, 2112, 2212, 4)

$s = 2
# The sun's glitter in the sea picture: a faint trace; the launcher plays the bright glints over it.
$seaGlitter = 0.3
$drawing = Join-Path $root 'loading\ouroboros.jpg'
foreach ($part in @(@(0, 'logo-soft.png'), @(1, 'logo-snake.png'), @(2, 'logo-sun.png'))) {
    ([ViceRecolor]::Resize([ViceRecolor]::Make($drawing, 2, $true, $part[0]), 640)).Save((Join-Path $root "loading\$($part[1])"), $png)
}
([ViceRoad]::Sea($W * $s, $H * $s, [float]($horizon * $s), [float]($sunX * $s), [float]$seaGlitter)).Save((Join-Path $out 'sea.png'), $png)
([ViceRoad]::Waves(($W + $wavesSlide + $wavesDrift) * $s, [int][Math]::Ceiling(($H - $horizon) * $s), $wavesSlide * $s)).Save((Join-Path $out 'waves.png'), $png)
([ViceRoad]::Far($W * $s, [float]($horizon * $s), [float](330 * $s), [float](600 * $s))).Save((Join-Path $out 'far.png'), $png)
([ViceRoad]::Road($roadLength * $s, ($H - $roadTop) * $s, [float](($deckTop - $roadTop) * $s), [float](($water - $roadTop) * $s), [float]$s, $islets, [float]$hinge)).Save((Join-Path $out 'road.png'), $png)
$mouth = New-Object Drawing.PointF
([ViceRecolor]::MakeHead($drawing, $s, [ref]$mouth)).Save((Join-Path $out 'head.png'), $png)
Set-Content -LiteralPath (Join-Path $out 'head.txt') -Value ('{0:0} {1:0} {2}' -f $mouth.X, $mouth.Y, $s) -Encoding ascii
Remove-Item -LiteralPath (Join-Path $out 'jaw.png') -ErrorAction SilentlyContinue
Remove-Item -LiteralPath (Join-Path $out 'skyline.png') -ErrorAction SilentlyContinue
'horizon {0:0.0}  sun {1:0.0},{2:0.0} r {3:0.0}' -f $horizon, $sunX, $sunY, $sunR
