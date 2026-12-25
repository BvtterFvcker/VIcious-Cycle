# Makes the logo and its intro from the drawing (loading\ouroboros.jpg):
#   loading\logo.png      the logo, 512 px (the launcher's opening without intro frames)
#   icon\vicious.ico      vicious.exe's icon, 16-256 px (built into it at the next build)
#   loading\intro\*.jpg   the intro's frames, 576 px, 60 a second (the launcher's opening)
# The landscape and the logo that sits behind it: scene.ps1.
#   powershell -NoProfile -ExecutionPolicy Bypass -File loading\make\make.ps1
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$root = Split-Path -Parent (Split-Path -Parent $here)
Add-Type -Path (Join-Path $here 'Recolor.cs'), (Join-Path $here 'Intro.cs') -ReferencedAssemblies System.Drawing
$drawing = Join-Path $root 'loading\ouroboros.jpg'
$full = [ViceRecolor]::Make($drawing, 2)
$logo = [ViceRecolor]::Resize($full, 512)
$logo.Save((Join-Path $root 'loading\logo.png'), [Drawing.Imaging.ImageFormat]::Png)
[ViceRecolor]::WriteIco($full, @(16, 24, 32, 48, 64, 128, 256), (Join-Path $root 'icon\vicious.ico'))
[ViceIntro]::Render($drawing, (Join-Path $root 'loading\intro'), 576, 600, 60, 90)
