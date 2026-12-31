# The files of other makers that VIcious Cycle uses, got from their makers' own pages, on the player's
# click only (launcher.ps1) or while it is built from source (build.ps1). Each file is named with its
# length and SHA-256: one that differs is thrown away, and nothing of it reaches the program's folder.
#
# A page's zip is not loaded whole: `at` and `packed` say where the file's bytes lie in it, and only
# those are asked for (36 of the Streamline kit's 276 MB). `at` -1: the page holds the file itself.
# A file whose maker has no public page for it (nvngx_dlssnr.dll) is not here: the player brings it.
$fetchPages = @{
    sdl        = @{ name = 'SDL (github.com/libsdl-org)'; url = 'https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-3.4.20-win32-x64.zip' }
    d3d12      = @{ name = 'Microsoft (nuget.org)'; url = 'https://api.nuget.org/v3-flatcontainer/microsoft.direct3d.d3d12/1.621.0/microsoft.direct3d.d3d12.1.621.0.nupkg' }
    dlss       = @{ name = 'NVIDIA (github.com/NVIDIA/DLSS)'; url = 'https://raw.githubusercontent.com/NVIDIA/DLSS/v310.9.16/lib/Windows_x86_64/rel/' }
    streamline = @{ name = 'NVIDIA (github.com/NVIDIA-RTX/Streamline)'; url = 'https://github.com/NVIDIA-RTX/Streamline/releases/download/v2.14.16/streamline-sdk-v2.14.16.zip' }
    mfg        = @{ name = 'dashdogy (github.com/dashdogy/MFG-Unlocker)'; url = 'https://github.com/dashdogy/MFG-Unlocker/releases/download/v1.8.1/MFGUnlocker-v1.8.1.zip' }
}
# piece, file, length, SHA-256, then its place in the page's zip: at, packed.
$fetchFiles = @(
    , @('sdl', 'SDL3.dll', 2848768, '66844f10251cc1c10619ed5d8e4e3224f564900ee6d69ba87d63de782addae40', 0, 1164451)
    , @('d3d12', 'D3D12\D3D12Core.dll', 4949312, '156098a8827828f378fc62d1a148b44cd062429e7dec14f109540f7b5b2048df', 4642342, 2065233)
    , @('d3d12', 'D3D12\d3d12SDKLayers.dll', 5964128, 'c88965578df1e99c12beb178c77aee0c0359c85f0f50e506cb08afe12ec10cdd', 16929341, 2585182)
    , @('dlss', 'dlss\nvngx_dlss.dll', 58956912, 'd00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e', -1, 0)
    , @('dlss', 'dlss\nvngx_dlssd.dll', 48343664, 'b49435ae346f227feafe7bbe937d88277ea0ee7323975ec06488f377fdb46cee', -1, 0)
    , @('dlss', 'dlss\nvngx_dlssg.dll', 7506544, '8d59d49b36410dd6b62fef2503a5871d347415bd85d943fa0848563a95dd50c7', -1, 0)
    , @('streamline', 'streamline\license.txt', 1591, '7b6f23e7d6f3ad6292f9308d2b42cdc3d82ae4e9b2abb55f230279d83bedd43d', 275823988, 883)
    , @('streamline', 'streamline\nis.license.txt', 1199, 'f80ecfbce8a84a5b4c1c59dc5a9f0ee9cf5a989c9fba3a9486ee874f7595a454', 692228, 686)
    , @('streamline', 'streamline\nvngx_dlss.dll', 58956912, 'd00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e', 2278945, 31123363)
    , @('streamline', 'streamline\nvngx_dlss.license.txt', 26727, '3027f23ca5a46dd9cb8183fbd522983a86f64d7daac5982912bf9f214671f294', 33402360, 9256)
    , @('streamline', 'streamline\nvngx_dlssg.dll', 7506544, '8d59d49b36410dd6b62fef2503a5871d347415bd85d943fa0848563a95dd50c7', 54976989, 3740014)
    , @('streamline', 'streamline\reflex.license.txt', 20504, 'ebf83c07fb3b2939908c3795d887afde3161c89a28ba391724efc784ce1bdabe', 58717056, 7617)
    , @('streamline', 'streamline\sl.common.dll', 843904, '38eea3b4209afc455636ea372b5933d65fcc13becec6c84d101dcfc4d8648f75', 58724729, 390611)
    , @('streamline', 'streamline\sl.dlss.dll', 422016, '18871eea87c90345da97d8109faa81ea7d5840e8d99b51b55b0e46cfa177f84e', 59951332, 194963)
    , @('streamline', 'streamline\sl.dlss_g.dll', 637056, '3ed9538df724993bea8a050195a6a78b9c8c8a566d5b05ade477aab3c390e90f', 59659866, 291415)
    , @('streamline', 'streamline\sl.interposer.dll', 652928, 'b1d7395aebd7b9722841d64dcf7433680020b6a8e421f851c16d5ba0c2182edf', 60146344, 284521)
    , @('streamline', 'streamline\sl.pcl.dll', 360064, '5698c38e722318681f215c9fe68e45b9bedd51378acc699d8eee26e961e57770', 61120267, 167273)
    , @('streamline', 'streamline\sl.reflex.dll', 388736, '443577e869352436ff7ec8f4d9c90418d3e95368436ce219261e0f4f07a38122', 61287588, 180986)
    , @('mfg', 'mfg\MFGUnlocker.dll', 18609664, '9e2173a119684b0352f3390cd762905239ffcc23ad52b1011949700c5d1e8fa7', 0, 6450303)
)
# The pieces the game does not start without.
$fetchNeeded = @('sdl', 'd3d12', 'dlss', 'streamline')

# The files of `pieces` that are not in `dir` (a list, of one file too).
function Get-MissingFiles([string]$dir, [string[]]$pieces) {
    , @($fetchFiles | Where-Object { $pieces -contains $_[0] -and -not (Test-Path -LiteralPath (Join-Path $dir $_[1])) })
}
# How many MB of them come over the line.
function Get-FetchSize($files) {
    $n = 0; foreach ($f in $files) { $n += $(if ($f[4] -lt 0) { $f[2] } else { $f[5] }) }
    [Math]::Max(1, [Math]::Round($n / 1MB))
}
# The bytes of a page from `from` on, `count` of them (0: all), as a stream the caller closes.
function Open-Page([string]$url, [long]$from, [long]$count) {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    $q = [Net.WebRequest]::Create($url)
    if ($q -is [Net.HttpWebRequest]) { $q.UserAgent = 'curl'; $q.Timeout = 30000; $q.ReadWriteTimeout = 60000 }
    if ($count) { $q.AddRange($from, $from + $count - 1) }
    $a = $q.GetResponse()
    if ($count -and $a.StatusCode -ne [Net.HttpStatusCode]::PartialContent) { $a.Close(); throw 'the page gives its files only whole' }
    $a.GetResponseStream()
}
function Read-Exact($s, [int]$n) {
    $b = New-Object byte[] $n; $at = 0
    while ($at -lt $n) { $k = $s.Read($b, $at, $n - $at); if ($k -le 0) { throw 'the page ended early' }; $at += $k }
    , $b
}
# One file into `dir`: written beside its place, compared, and only then given its name.
function Get-MakerFile([string]$dir, $f) {
    $url = $fetchPages[$f[0]].url
    if ($f[4] -lt 0) { $url += Split-Path -Leaf $f[1] }
    $to = Join-Path $dir $f[1]; $part = "$to.part"
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $to) | Out-Null
    $in = $null; $out = $null
    try {
        if ($f[4] -lt 0) { $in = Open-Page $url 0 0 }
        else {
            # In a zip the file's bytes follow a head of 30 bytes, its name and its extra part. The two lengths come first.
            $h = Open-Page $url $f[4] 30
            try { $head = Read-Exact $h 30 } finally { $h.Close() }
            if ([BitConverter]::ToUInt32($head, 0) -ne 0x04034b50) { throw 'the page''s zip is another one' }
            $skip = 30 + [BitConverter]::ToUInt16($head, 26) + [BitConverter]::ToUInt16($head, 28)
            $in = New-Object IO.Compression.DeflateStream((Open-Page $url ($f[4] + $skip) $f[5]), [IO.Compression.CompressionMode]::Decompress)
        }
        $out = [IO.File]::Create($part)
        $b = New-Object byte[] 1048576; $n = [long]0
        while (($k = $in.Read($b, 0, $b.Length)) -gt 0) {
            $n += $k
            if ($n -gt $f[2]) { throw 'it is longer than the file asked for' }
            $out.Write($b, 0, $k)
        }
        $out.Close(); $out = $null
        if ((Get-FileHash -LiteralPath $part -Algorithm SHA256).Hash -ne $f[3]) { throw 'it is not the file asked for (its SHA-256 differs)' }
        Move-Item -LiteralPath $part -Destination $to -Force
    } catch {
        throw "$($f[1]) from $($fetchPages[$f[0]].name): $($_.Exception.Message)"
    } finally {
        if ($in) { $in.Close() }
        if ($out) { $out.Close() }
        Remove-Item -LiteralPath $part -ErrorAction SilentlyContinue
    }
}
