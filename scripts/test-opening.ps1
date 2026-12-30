# Sample the first visible bounds and content controls without forcing a paint.
param([string]$Exe = "$PSScriptRoot\..\build\LightPreview.exe",
      [string]$Samples = "$PSScriptRoot\..\build\samples",
      [ValidateRange(1,50)][int]$Runs = 3, [switch]$ReportOnly)
$ErrorActionPreference = 'Stop'
if (!('ViewerProbe' -as [type])) { Add-Type -Path "$PSScriptRoot\viewer-probe.cs" }
$bin = (Resolve-Path $Exe).Path
$cases = [ordered]@{'photo.jpg'=111; 'two pages.pdf'=111; 'prueba.txt'=106; 'silence.wav'=118; 'test.mp4'=118}
$failed = 0
for ($i=0; $i -lt $Runs; $i++) {
    foreach ($file in $cases.Keys) {
        $path = (Resolve-Path (Join-Path $Samples $file)).Path
        $row = [ViewerProbe]::Run($bin, $path, $cases[$file], $false)
        $row | Select-Object File, First, Last, Resizes, OpenMoves,
            @{n='Shown_ms'; e={[Math]::Round($_.Shown,1)}}, @{n='Controls_ms'; e={[Math]::Round($_.Ready,1)}}
        if ($row.Resizes -or $row.OpenMoves -or $row.Ready -gt $row.Shown) { $failed++ }
    }
}
if ($failed -and !$ReportOnly) { throw "$failed opening transitions detected" }
