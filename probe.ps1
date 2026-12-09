# probe.ps1 - minimal diagnostic: launch, read address bar text, count items
param([string]$Exe = (Join-Path $PSScriptRoot "DiskSpaceAnalyzer.exe"))
$ErrorActionPreference = "Continue"

$cs = @"
using System;
using System.Text;
using System.Collections.Generic;
using System.Runtime.InteropServices;
public class G {
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr lp);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder sb, int max);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h, StringBuilder sb, int max);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowTextLengthW(IntPtr h);
    [DllImport("user32.dll")] static extern IntPtr GetDlgItem(IntPtr parent, int id);
    [DllImport("user32.dll")] static extern IntPtr SendMessageW(IntPtr h, int msg, IntPtr wp, IntPtr lp);
    delegate bool EnumProc(IntPtr h, IntPtr lp);
    public static IntPtr Find(int pid, string cls) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((h, lp) => {
            uint wp; GetWindowThreadProcessId(h, out wp);
            if (wp != (uint)pid) return true;
            var sb = new StringBuilder(256); GetClassNameW(h, sb, 256);
            if (sb.ToString() == cls) { found = h; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }
    public static IntPtr Dlg(IntPtr m, int id) { return GetDlgItem(m, id); }
    public static int TextLen(IntPtr h) { return GetWindowTextLengthW(h); }
    public static string Text(IntPtr h) {
        int len = GetWindowTextLengthW(h);
        var sb = new StringBuilder(len + 8);
        int got = GetWindowTextW(h, sb, sb.Capacity);
        return "len=" + len + " got=" + got + " val=[" + sb.ToString() + "]";
    }
    public static int Count(IntPtr lv) { return (int)SendMessageW(lv, 0x1004, IntPtr.Zero, IntPtr.Zero); }
}
"@
Add-Type -TypeDefinition $cs | Out-Null

$proc = Start-Process -FilePath $Exe -PassThru
Start-Sleep -Milliseconds 1500
$main = [G]::Find($proc.Id, "DiskSpaceAnalyzerMainWindow")
Write-Host "main=$main alive=$([bool](Get-Process -Id $proc.Id -ErrorAction SilentlyContinue))"
$addr = [G]::Dlg($main, 1001)
$lv = [G]::Dlg($main, 1003)
Write-Host "addr=$addr lv=$lv"
Write-Host "addr text: $([G]::Text($addr))"
Write-Host "lv count: $([G]::Count($lv))"
Start-Sleep -Milliseconds 2000
Write-Host "after 2s addr text: $([G]::Text($addr))"
Write-Host "after 2s lv count: $([G]::Count($lv))"
$proc.Kill()
