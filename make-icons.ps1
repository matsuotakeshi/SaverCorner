$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$outDir = Join-Path $PSScriptRoot 'generated'
[void][System.IO.Directory]::CreateDirectory($outDir)

function New-RoundedPath([float]$X, [float]$Y, [float]$W, [float]$H, [float]$R) {
    $p = [System.Drawing.Drawing2D.GraphicsPath]::new()
    $d = 2 * $R
    $p.AddArc($X, $Y, $d, $d, 180, 90)
    $p.AddArc($X + $W - $d, $Y, $d, $d, 270, 90)
    $p.AddArc($X + $W - $d, $Y + $H - $d, $d, $d, 0, 90)
    $p.AddArc($X, $Y + $H - $d, $d, $d, 90, 90)
    $p.CloseFigure()
    return $p
}

function New-IconBitmap([int]$Size, [bool]$Suppressed) {
    $bmp = [System.Drawing.Bitmap]::new($Size, $Size, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.Clear([System.Drawing.Color]::Transparent)
    $g.ScaleTransform($Size / 256.0, $Size / 256.0)
    $base = [System.Drawing.SolidBrush]::new([System.Drawing.ColorTranslator]::FromHtml('#142B42'))
    $frame = [System.Drawing.SolidBrush]::new([System.Drawing.ColorTranslator]::FromHtml('#E4F0F5'))
    $glass = [System.Drawing.SolidBrush]::new([System.Drawing.ColorTranslator]::FromHtml('#183D58'))
    $accent = [System.Drawing.SolidBrush]::new([System.Drawing.ColorTranslator]::FromHtml($(if ($Suppressed) { '#FFB74A' } else { '#43DFD0' })))
    $path = New-RoundedPath 8 8 240 240 46
    $g.FillPath($base, $path)
    $path.Dispose()
    $path = New-RoundedPath 36 47 184 132 18
    $g.FillPath($frame, $path)
    $path.Dispose()
    $path = New-RoundedPath 49 60 158 106 8
    $g.FillPath($glass, $path)
    $path.Dispose()
    # Screen stand and base.
    $g.FillRectangle($frame, 118, 179, 20, 22)
    $path = New-RoundedPath 82 199 92 13 6
    $g.FillPath($frame, $path)
    $path.Dispose()
    if ($Suppressed) {
        # The pause bars distinguish the suppression state even at 16 pixels.
        $path = New-RoundedPath 96 83 24 62 7
        $g.FillPath($accent, $path)
        $path.Dispose()
        $path = New-RoundedPath 136 83 24 62 7
        $g.FillPath($accent, $path)
        $path.Dispose()
    } else {
        # Two opposing corner brackets signify the hot-corner controls.
        $g.FillRectangle($accent, 63, 74, 42, 13)
        $g.FillRectangle($accent, 63, 74, 13, 36)
        $g.FillRectangle($accent, 151, 140, 42, 13)
        $g.FillRectangle($accent, 180, 117, 13, 36)
    }
    $base.Dispose()
    $frame.Dispose()
    $glass.Dispose()
    $accent.Dispose()
    $g.Dispose()
    return $bmp
}

function Write-Icon([string]$Name, [bool]$Suppressed) {
    $sizes = @(16, 20, 24, 32, 40, 48, 64, 128, 256)
    $images = [System.Collections.Generic.List[byte[]]]::new()
    foreach ($s in $sizes) {
        $bmp = New-IconBitmap $s $Suppressed
        $memory = [System.IO.MemoryStream]::new()
        $bmp.Save($memory, [System.Drawing.Imaging.ImageFormat]::Png)
        $images.Add($memory.ToArray())
        if ($s -eq 256) {
            $bmp.Save((Join-Path $outDir "$Name.png"), [System.Drawing.Imaging.ImageFormat]::Png)
        }
        $memory.Dispose()
        $bmp.Dispose()
    }
    $stream = [System.IO.File]::Create((Join-Path $outDir "$Name.ico"))
    $writer = [System.IO.BinaryWriter]::new($stream)
    $writer.Write([uint16]0)
    $writer.Write([uint16]1)
    $writer.Write([uint16]$sizes.Count)
    $offset = 6 + 16 * $sizes.Count
    for ($i = 0; $i -lt $sizes.Count; $i++) {
        $dim = if ($sizes[$i] -eq 256) { 0 } else { $sizes[$i] }
        $writer.Write([byte]$dim)
        $writer.Write([byte]$dim)
        $writer.Write([byte]0)
        $writer.Write([byte]0)
        $writer.Write([uint16]1)
        $writer.Write([uint16]32)
        $writer.Write([uint32]$images[$i].Length)
        $writer.Write([uint32]$offset)
        $offset += $images[$i].Length
    }
    foreach ($png in $images) {
        $writer.Write($png)
    }
    $writer.Dispose()
}

Write-Icon 'saver_corner' $false
Write-Icon 'saver_corner_active' $true
