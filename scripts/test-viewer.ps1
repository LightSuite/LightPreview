# Interactive desktop regression test. Use only silent fixtures from test_formats.py.
param([string]$Exe = "$PSScriptRoot\..\build\LightPreview.exe",
      [string]$Samples = "$PSScriptRoot\..\build\samples",
      [ValidateRange(1,30)][int]$Runs = 3)
$ErrorActionPreference = 'Stop'
if (!('ViewerProbe' -as [type])) { Add-Type -Path "$PSScriptRoot\viewer-probe.cs" }
function Send-ViewerInput($handle, $msg, $key, $arg) {
    if (![ViewerProbe]::PostMessage($handle, $msg, $key, $arg)) { throw 'Input failed' }
}
function Send-ViewerKey($code) {
    Send-ViewerInput $window 256 $code 1
    Send-ViewerInput $window 257 $code 0
}
function Wait-ViewerControl($id, $name) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while ($timer.ElapsedMilliseconds -lt 6000) {
        $process.Refresh()
        if ($process.HasExited) { throw "Early exit $($process.ExitCode)" }
        $script:window = [ViewerProbe]::Window($process.Id)
        $title = New-Object System.Text.StringBuilder 512
        [void][ViewerProbe]::GetWindowText($window,$title,$title.Capacity)
        if ($title.ToString() -like "$name*" -and
            [ViewerProbe]::IsWindowVisible([ViewerProbe]::GetDlgItem($window,$id))) { return }
        Start-Sleep -Milliseconds 20
    }
    throw "Timed out waiting for $name, control $id. Found $title $window"
}
$items = 'photo.jpg','test.mp4','silence.wav','two pages.pdf','prueba.txt','sample.docx','sample.gif','eye.svg'
$files = $items | ForEach-Object { '"' + (Resolve-Path (Join-Path $Samples $_)).Path + '"' }
for ($i=1; $i -le $Runs; $i++) {
    $process = Start-Process $Exe -ArgumentList ($files -join ' ') -PassThru
    $window = [IntPtr]::Zero
    try {
        if (!$process.WaitForInputIdle(6000)) { throw 'Viewer startup timed out' }
        Wait-ViewerControl 111 'photo.jpg'
        Send-ViewerKey 49
        Send-ViewerKey 39
        Wait-ViewerControl 118 'test.mp4'
        Start-Sleep -Milliseconds 550
        Send-ViewerKey 39
        Send-ViewerKey 39
        Wait-ViewerControl 111 'two pages.pdf'
        Send-ViewerKey 66
        Send-ViewerInput $window 273 155 0
        Wait-ViewerControl 502 'two pages.pdf'
        $search = [ViewerProbe]::GetDlgItem($window,502)
        foreach ($c in 'Page 2'.ToCharArray()) { Send-ViewerInput $search 258 ([int]$c) 0 }
        $timer = [Diagnostics.Stopwatch]::StartNew()
        do {
            Start-Sleep -Milliseconds 40
            $hint = New-Object System.Text.StringBuilder 200
            [void][ViewerProbe]::GetWindowText([ViewerProbe]::GetDlgItem($window,117),$hint,200)
            if ($timer.ElapsedMilliseconds -gt 7000) { throw 'Search did not advance to the second page' }
        } until ($hint.ToString().Contains('2 / 2'))
        Send-ViewerKey 27
        Send-ViewerKey 66
        Send-ViewerKey 33
        Start-Sleep -Milliseconds 450
        Send-ViewerInput $window 273 103 0
        Start-Sleep -Milliseconds 950
        Send-ViewerKey 13
        Start-Sleep -Milliseconds 300
        1..30 | ForEach-Object { Send-ViewerKey 39 }
        Wait-ViewerControl 118 'test.mp4'
        Start-Sleep -Milliseconds 650
        Send-ViewerKey 116
        Wait-ViewerControl 118 'silence.wav'
        Send-ViewerKey 27
        Send-ViewerKey 32
        if (!$process.WaitForExit(6000) -or $process.ExitCode -ne 0) {
            throw "Failed to close cleanly, exit $($process.ExitCode)"
        }
        "VIEWER_OK $i"
    } finally {
        if (!$process.HasExited) { [ViewerProbe]::Close($process, $window) }
        $process.Dispose()
    }
}
