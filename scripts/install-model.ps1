# Optional per-user enhancement. No downloads are made by the application.
$ErrorActionPreference = 'Stop'
$destination = Join-Path $env:LOCALAPPDATA 'LightPreview\Models'
$target = Join-Path $destination 'u2netp.onnx'
$expected = '309c8469258dda742793dce0ebea8e6dd393174f89934733ecc8b14c76f4ddd8'
if ((Test-Path $target) -and (Get-FileHash $target).Hash -eq $expected) {
    "Already installed at $target"
    return
}
New-Item -ItemType Directory -Force -Path $destination | Out-Null
$download = Join-Path $destination ([Guid]::NewGuid().ToString('N'))
try {
    $ProgressPreference = 'SilentlyContinue'
    Invoke-WebRequest -UseBasicParsing -Uri 'https://github.com/danielgatis/rembg/releases/download/v0.0.0/u2netp.onnx' -OutFile $download
    if ((Get-FileHash $download).Hash -ne $expected) { throw 'Unexpected U2NetP file digest' }
    Move-Item -Force $download $target
    "Installed $target"
} finally {
    if (Test-Path $download) { Remove-Item -LiteralPath $download }
}
