# Run in an interactive Windows session. Only test media with silent samples.
param([string]$Exe = "$PSScriptRoot\..\build\LightPreview.exe",
      [string]$Samples = "$PSScriptRoot\..\build\samples",
      [ValidateRange(3,100)][int]$Runs = 7, [string]$Baseline, [string]$Pdf, [string]$Image)
$ErrorActionPreference = 'Stop'
if (!('ViewerProbe' -as [type])) { Add-Type -Path "$PSScriptRoot\viewer-probe.cs" }
$bin = (Resolve-Path $Exe).Path
$cases = [ordered]@{'prueba.txt'=106; 'photo.jpg'=111; 'two pages.pdf'=111; 'silence.wav'=118; 'test.mp4'=118}
if ($Pdf -or $Image) {
    if ($Pdf -and $Image) { throw 'Choose a PDF or an image' }
    $inputFile = if ($Pdf) { $Pdf } else { $Image }
    $doc = Get-Item -LiteralPath $inputFile
    if ($Pdf -and $doc.Extension -ne '.pdf') { throw 'Expected a local PDF' }
    $Samples = $doc.DirectoryName
    $cases = [ordered]@{}
    $cases[$doc.Name] = 111
}
function Get-MedianValue($data){
    $sorted = @($data | Sort-Object)
    [Math]::Round(($sorted[[int][math]::Floor(($sorted.Count-1)/2)]+$sorted[[int][math]::Floor($sorted.Count/2)])/2,1)
}
$versions = @($bin)
if ($Baseline) { $versions = @((Resolve-Path $Baseline).Path, $bin) }
$results = @{}
foreach ($version in $versions) {
    $results[$version] = @{}
    foreach ($file in $cases.Keys) { $results[$version][$file] = @() }
}
for ($n=0; $n -le $Runs; $n++) {
    foreach ($file in $cases.Keys) {
        $path=(Resolve-Path -LiteralPath (Join-Path $Samples $file)).Path
        # Alternate which version goes first to reduce bias from disk cache and background work.
        for ($i=0; $i -lt $versions.Count; $i++) {
            $version = $versions[($i + $n) % $versions.Count]
            $values=[ViewerProbe]::Run($version,$path,$cases[$file],$true)
            if ($n) { $results[$version][$file]+=$values }
        }
    }
}
foreach ($file in $cases.Keys) {
    foreach ($version in $versions) {
        $rows=$results[$version][$file]
        [pscustomobject]@{
            Version=(Get-Item $version).VersionInfo.ProductVersion
            Sample=$file; Runs=$Runs
            Window_ms=Get-MedianValue ($rows | ForEach-Object {$_.Shown})
            Ready_ms=Get-MedianValue ($rows | ForEach-Object {$_.Ready})
            Private_MiB=Get-MedianValue ($rows | ForEach-Object {$_.PrivateMiB})
            CPU_ms=Get-MedianValue ($rows | ForEach-Object {$_.CpuMs})
        }
    }
}
