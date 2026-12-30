# Optional native PDF renderer and text layer. Only the Windows x64 library and notices are installed.
param([string]$Archive)
$ErrorActionPreference = 'Stop'
$root = Join-Path $env:LOCALAPPDATA 'LightPreview\Pdfium-8216'
$lib = Join-Path $root 'pdfium.dll'
$expected = '8ce04d95762c702e1ca4ad22dc32cb3fbc196db80d77dfc9b5682059cb127eaa'
if ((Test-Path $lib) -and (Get-FileHash $lib).Hash -eq $expected) {
    "Already installed at $lib"
    return
}
$download = !$Archive
if ($download) { $Archive = Join-Path $env:TEMP ([Guid]::NewGuid().ToString('N')+'.zip') }
try {
    if ($download) {
        $ProgressPreference = 'SilentlyContinue'
        Invoke-WebRequest -UseBasicParsing -Uri 'https://files.pythonhosted.org/packages/27/50/73023b28115d518e2e6a5b8f55e597bc6f64302bedc0fb80abb90fbe2e1c/pypdfium2-5.16.1-py3-none-win_amd64.whl' -OutFile $Archive
    }
    if ((Get-FileHash $Archive).Hash -ne '90e3484ee3eec10daddf2d1509e7d7bd06e845437b76941e870720633df13391') { throw 'Unexpected archive digest' }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip = [IO.Compression.ZipFile]::OpenRead((Resolve-Path $Archive).Path)
    try {
        New-Item -ItemType Directory -Force -Path $root | Out-Null
        foreach ($entry in $zip.Entries) {
            if ($entry.FullName -eq 'pypdfium2_raw/pdfium.dll') { $file = $lib }
            elseif ($entry.FullName -match '^pypdfium2-5\.16\.1\.dist-info/licenses/([a-zA-Z0-9_.+/-]+)$' -and $entry.Name -and !$entry.FullName.Contains('..')) {
                $file = Join-Path $root $Matches[1]
                New-Item -ItemType Directory -Force -Path (Split-Path $file) | Out-Null
            } else { continue }
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $file, $true)
        }
    } finally { $zip.Dispose() }
    if ((Get-FileHash $lib).Hash -ne $expected) { throw 'Unexpected PDFium digest' }
    "Installed $lib"
} finally {
    if ($download -and (Test-Path $Archive)) { Remove-Item -LiteralPath $Archive }
}
