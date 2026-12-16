# Draws the Virtual Steering logo (glowing steering wheel on a dusk-navy tile) and writes:
#   assets/logo.png          512 px, for the README
#   pc/res/app.ico           16/24/32/48/64/128/256 px, for VirtualSteering.exe and its tray icon
# Usage:  powershell -ExecutionPolicy Bypass -File assets\make-logo.ps1
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)

function New-Logo([int]$s) {
    $bmp = New-Object System.Drawing.Bitmap $s, $s, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'
    $g.Clear([System.Drawing.Color]::Transparent)

    # rounded tile, dusk purple -> navy
    $r = [single]($s * 0.22)
    $path = New-Object System.Drawing.Drawing2D.GraphicsPath
    $path.AddArc(0, 0, 2 * $r, 2 * $r, 180, 90)
    $path.AddArc($s - 2 * $r - 1, 0, 2 * $r, 2 * $r, 270, 90)
    $path.AddArc($s - 2 * $r - 1, $s - 2 * $r - 1, 2 * $r, 2 * $r, 0, 90)
    $path.AddArc(0, $s - 2 * $r - 1, 2 * $r, 2 * $r, 90, 90)
    $path.CloseFigure()
    $bg = New-Object System.Drawing.Drawing2D.LinearGradientBrush (New-Object System.Drawing.Point 0, 0), (New-Object System.Drawing.Point $s, $s), ([System.Drawing.Color]::FromArgb(255, 58, 42, 122)), ([System.Drawing.Color]::FromArgb(255, 10, 14, 46))
    $g.FillPath($bg, $path)

    $c = $s / 2.0
    $R = $s * 0.30                 # wheel radius
    $w = [single]([Math]::Max(1.5, $s * 0.085))
    $wheel = New-Object System.Drawing.Drawing2D.LinearGradientBrush (New-Object System.Drawing.Point 0, 0), (New-Object System.Drawing.Point $s, $s), ([System.Drawing.Color]::FromArgb(255, 62, 230, 255)), ([System.Drawing.Color]::FromArgb(255, 150, 110, 255))

    # soft glow behind the rim (skipped on tiny sizes where it would just blur)
    if ($s -ge 48) {
        for ($i = 4; $i -ge 1; $i--) {
            $gp = New-Object System.Drawing.Pen ([System.Drawing.Color]::FromArgb(22, 62, 230, 255)), ([single]($w + $i * $s * 0.025))
            $g.DrawEllipse($gp, [single]($c - $R), [single]($c - $R), [single](2 * $R), [single](2 * $R))
        }
    }
    $pen = New-Object System.Drawing.Pen $wheel, $w
    $pen.StartCap = 'Round'; $pen.EndCap = 'Round'
    $g.DrawEllipse($pen, [single]($c - $R), [single]($c - $R), [single](2 * $R), [single](2 * $R))
    # spokes: left, right, bottom
    $hub = $s * 0.085
    $g.DrawLine($pen, [single]($c - $R), [single]$c, [single]($c - $hub), [single]$c)
    $g.DrawLine($pen, [single]($c + $hub), [single]$c, [single]($c + $R), [single]$c)
    $g.DrawLine($pen, [single]$c, [single]($c + $hub), [single]$c, [single]($c + $R))
    $g.FillEllipse($wheel, [single]($c - $hub * 1.25), [single]($c - $hub * 1.25), [single]($hub * 2.5), [single]($hub * 2.5))
    # top-centre marker
    $mark = New-Object System.Drawing.Pen ([System.Drawing.Color]::White), ([single]($w * 1.05))
    $g.DrawArc($mark, [single]($c - $R), [single]($c - $R), [single](2 * $R), [single](2 * $R), 262, 16)

    $g.Dispose()
    return $bmp
}

function Get-PngBytes($bmp) {
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png)
    return , $ms.ToArray()
}

New-Item -ItemType Directory -Force "$root\assets", "$root\pc\res" | Out-Null
$big = New-Logo 512
$big.Save("$root\assets\logo.png", [System.Drawing.Imaging.ImageFormat]::Png)

# ICO with PNG-compressed entries (supported since Windows Vista)
$sizes = 16, 24, 32, 48, 64, 128, 256
$images = foreach ($sz in $sizes) { , (Get-PngBytes (New-Logo $sz)) }
$fs = [System.IO.File]::Create("$root\pc\res\app.ico")
$bw = New-Object System.IO.BinaryWriter $fs
$bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $sz = $sizes[$i]; $len = $images[$i].Length
    $bw.Write([byte]($(if ($sz -ge 256) { 0 } else { $sz }))); $bw.Write([byte]($(if ($sz -ge 256) { 0 } else { $sz })))
    $bw.Write([byte]0); $bw.Write([byte]0); $bw.Write([uint16]1); $bw.Write([uint16]32)
    $bw.Write([uint32]$len); $bw.Write([uint32]$offset)
    $offset += $len
}
foreach ($img in $images) { $bw.Write($img) }
$bw.Close()
"Wrote assets\logo.png and pc\res\app.ico"
