# Rebuild the three right-facing, transparent snake sprites without external tools.
# Each 192 x 128 texture uses the same y=64 centerline. Attachment coordinates:
# head: blue (40,64); body: blue (40,64), red (152,64); tail: red (152,64).
# Markers are drawn by the scene, so the textures can also be used without them.
param([string]$OutputDirectory = (Join-Path $PSScriptRoot '../res'))

Add-Type -AssemblyName System.Drawing
$ErrorActionPreference = 'Stop'
$spriteOutput = [System.IO.Path]::GetFullPath($OutputDirectory)
[System.IO.Directory]::CreateDirectory($spriteOutput) | Out-Null

function Color([string]$Hex) { [System.Drawing.ColorTranslator]::FromHtml($Hex) }
function New-Path { [System.Drawing.Drawing2D.GraphicsPath]::new() }
function Curve($Path, [single[]]$Points) {
    $Path.AddBezier($Points[0], $Points[1], $Points[2], $Points[3],
                    $Points[4], $Points[5], $Points[6], $Points[7])
}
function Paint-Path($Graphics, $Path) {
    $bounds = [System.Drawing.RectangleF]::new(0, 24, 192, 80)
    $fill = [System.Drawing.Drawing2D.LinearGradientBrush]::new(
        $bounds, (Color '#B9EE83'), (Color '#60B64F'), 90.0)
    $edge = [System.Drawing.Pen]::new((Color '#244B3A'), 4.0)
    $edge.LineJoin = [System.Drawing.Drawing2D.LineJoin]::Round
    $Graphics.FillPath($fill, $Path)
    $Graphics.DrawPath($edge, $Path)
    $fill.Dispose()
    $edge.Dispose()
}
function Draw-Detail($Graphics, [int]$X, [int]$Y, [int]$Size = 12) {
    $detail = [System.Drawing.Pen]::new((Color '#5AA64A'), 2.3)
    $detail.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
    $detail.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
    $Graphics.DrawArc($detail, $X, $Y, $Size, 9, 10, 160)
    $detail.Dispose()
}

foreach ($part in @('head', 'body', 'tail')) {
    $large = [System.Drawing.Bitmap]::new(768, 512,
        [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($large)
    $g.Clear([System.Drawing.Color]::Transparent)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.ScaleTransform(4, 4)
    $shape = New-Path

    if ($part -eq 'head') {
        # Round neck blends into a larger head and a short, friendly snout.
        Curve $shape @(22,64, 22,40, 35,32, 53,32)
        Curve $shape @(53,32, 75,32, 83,18, 112,18)
        Curve $shape @(112,18, 145,18, 163,31, 166,51)
        Curve $shape @(166,51, 170,57, 171,63, 169,69)
        Curve $shape @(169,69, 171,90, 148,105, 119,105)
        Curve $shape @(119,105, 91,105, 73,96, 53,96)
        Curve $shape @(53,96, 34,96, 22,87, 22,64)
    } elseif ($part -eq 'body') {
        Curve $shape @(18,64, 18,42, 29,28, 49,28)
        Curve $shape @(49,28, 74,26, 120,26, 145,28)
        Curve $shape @(145,28, 165,28, 176,42, 176,64)
        Curve $shape @(176,64, 176,86, 165,100, 145,100)
        Curve $shape @(145,100, 120,102, 74,102, 49,100)
        Curve $shape @(49,100, 29,100, 18,86, 18,64)
    } else {
        Curve $shape @(12,64, 46,56, 71,28, 123,28)
        Curve $shape @(123,28, 156,28, 176,40, 176,64)
        Curve $shape @(176,64, 176,87, 158,100, 127,100)
        Curve $shape @(127,100, 79,100, 47,71, 12,64)
    }
    $shape.CloseFigure()
    Paint-Path $g $shape

    # Clip all surface detailing to the part silhouette.
    $g.SetClip($shape)
    $belly = [System.Drawing.SolidBrush]::new((Color '#D9EE9B'))
    if ($part -eq 'tail') {
        $g.FillEllipse($belly, 52, 77, 141, 29)
        Draw-Detail $g 108 43
        Draw-Detail $g 134 55
    } elseif ($part -eq 'body') {
        $g.FillEllipse($belly, 18, 79, 158, 28)
        Draw-Detail $g 58 41
        Draw-Detail $g 88 54
        Draw-Detail $g 119 41
    } else {
        $g.FillEllipse($belly, 31, 79, 143, 30)
        Draw-Detail $g 51 48 10
        $eye = [System.Drawing.SolidBrush]::new((Color '#F7FFF0'))
        $pupil = [System.Drawing.SolidBrush]::new((Color '#244B3A'))
        $glint = [System.Drawing.SolidBrush]::new([System.Drawing.Color]::White)
        $g.FillEllipse($eye, 112, 28, 29, 29)
        $g.FillEllipse($pupil, 126, 33, 10, 19)
        $g.FillEllipse($glint, 127, 34, 4, 5)
        $g.FillEllipse($pupil, 154, 54, 4, 4)
        $smile = [System.Drawing.Pen]::new((Color '#244B3A'), 2.8)
        $smile.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
        $smile.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
        $g.DrawArc($smile, 137, 58, 38, 24, 42, 114)
        $smile.Dispose()
        $eye.Dispose()
        $pupil.Dispose()
        $glint.Dispose()
    }
    $belly.Dispose()
    $g.ResetClip()
    if ($part -eq 'head') {
        $tongue = [System.Drawing.Pen]::new((Color '#D85861'), 3.4)
        $tongue.StartCap = [System.Drawing.Drawing2D.LineCap]::Round
        $tongue.EndCap = [System.Drawing.Drawing2D.LineCap]::Round
        $g.DrawLine($tongue, 168, 69, 182, 69)
        $g.DrawLine($tongue, 182, 69, 187, 65)
        $g.DrawLine($tongue, 182, 69, 187, 73)
        $tongue.Dispose()
    }

    $g.Dispose()
    $shape.Dispose()
    $sprite = [System.Drawing.Bitmap]::new(192, 128,
        [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $resize = [System.Drawing.Graphics]::FromImage($sprite)
    $resize.CompositingMode = [System.Drawing.Drawing2D.CompositingMode]::SourceCopy
    $resize.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $resize.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $resize.DrawImage($large, 0, 0, 192, 128)
    $path = Join-Path $spriteOutput "snake_$part.png"
    $sprite.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $resize.Dispose()
    $sprite.Dispose()
    $large.Dispose()
    Write-Output $path
}
