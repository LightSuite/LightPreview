Add-Type -AssemblyName System.Drawing
$ErrorActionPreference = 'Stop'
$icons = foreach ($size in 16,20,24,32,40,48,64,128,256) {
    $bmp = [Drawing.Bitmap]::new($size,$size)
    $g = [Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'
    $g.ScaleTransform($size / 64.0,$size / 64.0)
    $navy = [Drawing.SolidBrush]::new([Drawing.ColorTranslator]::FromHtml('#25346c'))
    $blue = [Drawing.SolidBrush]::new([Drawing.ColorTranslator]::FromHtml('#6c96ff'))
    $shape = [Drawing.Drawing2D.GraphicsPath]::new()
    $shape.AddArc(2,2,28,28,180,90)
    $shape.AddArc(34,2,28,28,270,90)
    $shape.AddArc(34,34,28,28,0,90)
    $shape.AddArc(2,34,28,28,90,90)
    $shape.CloseFigure()
    $g.FillPath($navy,$shape)
    $shape.Reset()
    $shape.AddBezier(9,32,24.33,10,39.67,10,55,32)
    $shape.AddBezier(55,32,39.67,54,24.33,54,9,32)
    $g.FillPath([Drawing.Brushes]::White,$shape)
    $g.FillEllipse($blue,19,19,26,26)
    $g.FillEllipse($navy,24,24,16,16)
    $g.FillEllipse([Drawing.Brushes]::White,33,25,6,6)
    $mem = [IO.MemoryStream]::new()
    $bmp.Save($mem,[Drawing.Imaging.ImageFormat]::Png)
    [pscustomobject]@{Size=$size; Data=$mem.ToArray()}
    $shape.Dispose(); $blue.Dispose(); $navy.Dispose(); $g.Dispose(); $bmp.Dispose(); $mem.Dispose()
}
$writer = [IO.BinaryWriter]::new([IO.File]::Create("$PSScriptRoot\..\assets\app.ico"))
try {
    $writer.Write([uint16]0); $writer.Write([uint16]1); $writer.Write([uint16]$icons.Count)
    $offset = 6 + $icons.Count * 16
    foreach ($icon in $icons) {
        $writer.Write([byte]($icon.Size % 256)); $writer.Write([byte]($icon.Size % 256))
        $writer.Write([uint16]0); $writer.Write([uint16]1); $writer.Write([uint16]32)
        $writer.Write([int]$icon.Data.Length); $writer.Write([int]$offset)
        $offset += $icon.Data.Length
    }
    foreach ($icon in $icons) { $writer.Write([byte[]]$icon.Data) }
} finally { $writer.Dispose() }
