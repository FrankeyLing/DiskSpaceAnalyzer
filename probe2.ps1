# probe2.ps1 - enumerate child windows of main, dump class+text+id
param([string]$Exe = (Join-Path $PSScriptRoot "DiskSpaceAnalyzer.exe"))
$cs = @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public class G2 {
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr lp);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr p, EnumProc cb, IntPtr lp);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder sb, int max);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h, StringBuilder sb, int max);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowTextLengthW(IntPtr h);
    [DllImport("user32.dll")] static extern long GetWindowLongPtrW(IntPtr h, int idx);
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
    public static string DumpChildren(IntPtr parent) {
        var sb = new StringBuilder();
        EnumChildWindows(parent, (h, lp) => {
            var cls = new StringBuilder(128); GetClassNameW(h, cls, 128);
            int tlen = GetWindowTextLengthW(h);
            var t = new StringBuilder(tlen + 8); GetWindowTextW(h, t, t.Capacity);
            long id = GetWindowLongPtrW(h, -12); // GWLP_ID
            sb.AppendLine(string.Format("  hwnd={0} class={1} id={2} textlen={3} text=[{4}]",
                h, cls.ToString(), id, tlen, t.ToString()));
            return true;
        }, IntPtr.Zero);
        return sb.ToString();
    }
}
"@
Add-Type -TypeDefinition $cs | Out-Null
$proc = Start-Process -FilePath $Exe -PassThru
Start-Sleep -Milliseconds 1500
$main = [G2]::Find($proc.Id, "DiskSpaceAnalyzerMainWindow")
Write-Host "main=$main"
Write-Host ([G2]::DumpChildren($main))
$proc.Kill()
