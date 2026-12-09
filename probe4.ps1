# probe4.ps1 - read EDIT text via WM_GETTEXT and EM_GETLINE
param([string]$Exe = (Join-Path $PSScriptRoot "DiskSpaceAnalyzer.exe"))
$cs = @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public class G4 {
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr lp);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder sb, int max);
    [DllImport("user32.dll")] static extern IntPtr GetDlgItem(IntPtr p, int id);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr SendMessageW(IntPtr h, int msg, IntPtr wp, StringBuilder lp);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr SendMessageW(IntPtr h, int msg, IntPtr wp, IntPtr lp);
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
    public static string GetTextWM(IntPtr h) {
        // WM_GETTEXTLENGTH = 0x000E, WM_GETTEXT = 0x000D
        IntPtr lenPtr = SendMessageW(h, 0x000E, IntPtr.Zero, IntPtr.Zero);
        int len = lenPtr.ToInt32();
        var sb = new StringBuilder(len + 8);
        SendMessageW(h, 0x000D, (IntPtr)sb.Capacity, sb);
        return "WM len=" + len + " [" + sb.ToString() + "]";
    }
}
"@
Add-Type -TypeDefinition $cs | Out-Null
$proc = Start-Process -FilePath $Exe -PassThru
Start-Sleep -Milliseconds 1500
$main = [G4]::Find($proc.Id, "DiskSpaceAnalyzerMainWindow")
$addr = [G4]::Dlg($main, 1001)
Write-Host "addr=$addr WM_GETTEXT: $([G4]::GetTextWM($addr))"
$proc.Kill()
