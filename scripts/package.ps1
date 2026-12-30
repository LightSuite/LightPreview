$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$binary = Get-Item "$root\build\LightPreview.exe"
$version = $binary.VersionInfo.ProductVersion
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw 'Invalid binary version' }
$dist = New-Item -ItemType Directory -Path "$root\dist" -Force
$zip = Join-Path $dist "LightPreview-v$version-win64.zip"
$stage = Join-Path "$root\build" ([guid]::NewGuid().ToString('N'))
try {
    $portable = Join-Path $dist 'LightPreview.exe'
    if (!(Test-Path $portable) -or (Get-FileHash $portable).Hash -ne (Get-FileHash $binary.FullName).Hash) {
        Copy-Item $binary.FullName $portable -Force
    }
    $readme = Get-Content "$root\README.md" -Encoding UTF8 | Where-Object { $_ -notmatch '<img src=' }
    $readme | Set-Content "$root\build\README.md" -Encoding UTF8
    $files = "$dist\LightPreview.exe", "$root\build\README.md", "$root\THIRD_PARTY.md", "$PSScriptRoot\install-model.ps1", "$PSScriptRoot\install-pdf.ps1"
    Compress-Archive -LiteralPath $files -DestinationPath $zip -Force
    Expand-Archive -LiteralPath $zip -DestinationPath $stage
    foreach ($file in $files) {
        $unpacked = Join-Path $stage (Split-Path $file -Leaf)
        if ((Get-FileHash $unpacked).Hash -ne (Get-FileHash $file).Hash) { throw "Unexpected archive entry $file" }
    }
    if ((Get-FileHash "$stage\LightPreview.exe").Hash -ne (Get-FileHash $binary.FullName).Hash) {
        throw 'Packaged file does not match the build'
    }
    if (!('ViewerProbe' -as [type])) { Add-Type -Path "$PSScriptRoot\viewer-probe.cs" }
    $null = [ViewerProbe]::Run("$stage\LightPreview.exe", "$stage\README.md", 106, $true)
    $hash = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLowerInvariant()
    [IO.File]::WriteAllText("$zip.sha256", "$hash  $(Split-Path $zip -Leaf)`n", [Text.Encoding]::ASCII)
    "PACKAGE_OK $zip"
} finally {
    if (Test-Path $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
}
