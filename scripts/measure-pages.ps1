# Interactive Windows test with an at-least-two-page PDF. Navigation only.
param([string]$Exe = "$PSScriptRoot\..\build\LightPreview.exe",
      [string]$Pdf = "$PSScriptRoot\..\build\samples\two pages.pdf",
      [string]$Baseline)
$ErrorActionPreference='Stop'
if (!('ViewerProbe' -as [type])) { Add-Type -Path "$PSScriptRoot\viewer-probe.cs" }
if (!('PageTime' -as [type])) {
Add-Type @'
using System;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Threading;
public class PageTime {
 [DllImport("user32",CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr h,System.Text.StringBuilder text,int count);
 static bool Current(IntPtr h,int key){
    var button=GetDlgItem(h,117);
    if(!IsWindowVisible(button))return false;
    var value=new System.Text.StringBuilder(200);
    GetWindowText(button,value,200);
    var hint=value.ToString();
    if(hint.Length==0)throw new Exception("No readable page hint");
    // 0.3 hides page controls while loading. 0.4 exposes the new number when ready.
    return !hint.Contains(" / ") || hint.Contains(key==117?"2 / ":"1 / ");
 }
 [DllImport("user32")] static extern IntPtr GetDlgItem(IntPtr h,int id);
 [DllImport("user32")] static extern bool IsWindowVisible(IntPtr h);
 [DllImport("user32")] static extern bool RedrawWindow(IntPtr h,IntPtr a,IntPtr b,uint flags);
 [DllImport("user32")] static extern IntPtr SendMessageTimeout(IntPtr h,uint msg,IntPtr w,IntPtr l,uint flags,uint ms,out IntPtr result);
 static void Send(IntPtr h,int key){
  IntPtr result;
  if(SendMessageTimeout(h,key==0?0u:273u,(IntPtr)key,IntPtr.Zero,2,4000,out result)==IntPtr.Zero)throw new Exception("page timeout");
 }
 public static double Measure(IntPtr h,int n) {
  var clock=Stopwatch.StartNew();
  Send(h,n);
  while(!Current(h,n)){
   if(clock.ElapsedMilliseconds>4000)throw new Exception("missing page buttons");
   Thread.Sleep(1);
  }
  if(!RedrawWindow(h,IntPtr.Zero,IntPtr.Zero,0x180))throw new Exception("redraw failed");
  Send(h,0);
  return clock.Elapsed.TotalMilliseconds;
 }
}
'@
}
function Measure-Page($binary, $sample) {
    $binary=(Resolve-Path $binary).Path
    $p=Start-Process $binary -ArgumentList ('"'+$sample+'"') -PassThru
    $h=[IntPtr]::Zero
    try {
        if (!$p.WaitForInputIdle(5000)) { throw 'Viewer startup timed out' }
        Start-Sleep -Milliseconds 500
        $p.Refresh()
        $h=[ViewerProbe]::Window($p.Id)
        if(!$h.ToInt64()){throw 'No viewer'}
        $runs=1..22 | ForEach-Object {
            $t=[PageTime]::Measure($h,(116+($_%2)))
            if($_ -gt 2){ $t }
            Start-Sleep -Milliseconds 20
        }
        $p.Refresh()
        $r=$runs | Sort-Object
        [pscustomobject]@{
            Version=(Get-Item $binary).VersionInfo.ProductVersion
            Sample=(Split-Path $sample -Leaf)
            Turns=20
            Median_ms=[math]::Round(($r[9]+$r[10])/2,1)
            P95_ms=[math]::Round($r[18],1)
            EndPrivate_MiB=[math]::Round($p.PrivateMemorySize64/1MB,1)
        }
    } finally {
        [ViewerProbe]::Close($p,$h)
        $p.Dispose()
    }
}
$file=(Resolve-Path $Pdf).Path
if($Baseline){Measure-Page $Baseline $file}
Measure-Page $Exe $file
