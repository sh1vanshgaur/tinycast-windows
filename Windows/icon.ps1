$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$source = [Drawing.Image]::FromFile((Resolve-Path '..\docs\images\icon.png'))
$file = [IO.BinaryWriter]::new([IO.File]::Create((Join-Path $PSScriptRoot 'build\Tinycast.ico')))
$sizes = 16,20,24,32,40,48,64,128,256
$file.Write([int16]0)
$file.Write([int16]1)
$file.Write([int16]$sizes.Length)
$offset = 6 + 16 * $sizes.Length
$images = foreach ($size in $sizes) {
    $png = [IO.MemoryStream]::new()
    $icon = [Drawing.Bitmap]::new($source, $size, $size)
    $icon.Save($png, [Drawing.Imaging.ImageFormat]::Png)
    $icon.Dispose()
    $file.Write([byte]($size % 256))
    $file.Write([byte]($size % 256))
    $file.Write([int16]0)
    $file.Write([int16]1)
    $file.Write([int16]32)
    $file.Write([int32]$png.Length)
    $file.Write([int32]$offset)
    $offset += $png.Length
    $png
}
foreach ($image in $images) {
    $file.Write($image.ToArray())
    $image.Dispose()
}
$file.Dispose()
$source.Dispose()
