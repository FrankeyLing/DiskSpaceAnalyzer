# probe3.ps1 - check window TITLE (set by NavigateTo) to confirm NavigateTo ran
param([string]$Exe = (Join-Path $PSScriptRoot "DiskSpaceAnalyzer.exe"))
$cs = @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public class G3 {
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr lp);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder sb, int max);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h, StringBuilder sb, int max);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowTextLengthW(IntPtr h);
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
    public static string Title(IntPtr h) {
        int len = GetWindowTextLengthW(h);
        var sb = new StringBuilder(len + 8); GetWindowTextW(h, sb, sb.Capacity);
        return "len=" + len + " [" + sb.ToString() + "]";
    }
}
"@
Add-Type -TypeDefinition $cs | Out-Null
$proc = Start-Process -FilePath $Exe -PassThru
Start-Sleep -Milliseconds 1500
$main = [G3]::Find($proc.Id, "DiskSpaceAnalyzerMainWindow")
Write-Host "main=$main title: $([G3]::Title($main))"
$proc.Kill()
