# hiddendesk.ps1 - start a program on a desktop of its own, which nobody sees.
#
#   . hiddendesk.ps1
#   $p = Start-Hidden 'F:\...\openmsx.exe' @('-machine', 'C-BIOS_MSX1')   # a Process
#   Get-HiddenWindows $p.Id                                              # its windows there
#
# openMSX is a GUI program: CreateNoWindow means nothing to it, and
# Start-Process -WindowStyle Hidden only asks (SW_HIDE in STARTUPINFO, which
# a program that shows its own window never reads). Its windows took the
# focus from the user's work during a batch (2026-12-12). A window on another
# desktop of the window station cannot come to the front of the user's, so
# whatever the program opens -- a renderer, an error box -- stays out of
# sight. The environment is the caller's: set $env:... before the call.
if (-not ('NhHiddenDesk' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

public static class NhHiddenDesk {
    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr CreateDesktopW(string name, IntPtr dev, IntPtr mode, uint flags, uint access, IntPtr sa);

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct STARTUPINFO {
        public int cb; public string lpReserved; public string lpDesktop; public string lpTitle;
        public int dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
        public short wShowWindow, cbReserved2;
        public IntPtr lpReserved2, hStdInput, hStdOutput, hStdError;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct PROCESS_INFORMATION { public IntPtr hProcess, hThread; public int dwProcessId, dwThreadId; }

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern bool CreateProcessW(string app, StringBuilder cmd, IntPtr pa, IntPtr ta, bool inherit,
                                      uint flags, IntPtr env, string cwd, ref STARTUPINFO si,
                                      out PROCESS_INFORMATION pi);
    [DllImport("kernel32.dll")] static extern uint ResumeThread(IntPtr h);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);

    delegate bool EnumProc(IntPtr hwnd, IntPtr l);
    [DllImport("user32.dll")] static extern bool EnumDesktopWindows(IntPtr desk, EnumProc f, IntPtr l);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);

    public const string Name = "nexthack-headless";
    static IntPtr desk = IntPtr.Zero;       // held for the life of this PowerShell

    static IntPtr Desk() {
        if (desk == IntPtr.Zero) {
            desk = CreateDesktopW(Name, IntPtr.Zero, IntPtr.Zero, 0, 0x10000000 /* GENERIC_ALL */, IntPtr.Zero);
            if (desk == IntPtr.Zero) throw new System.ComponentModel.Win32Exception();
        }
        return desk;
    }

    // The process starts suspended, so the caller has its Process object
    // before it can run (and exit); then it is let go.
    public static int Start(string exe, string cmdline, string cwd) {
        Desk();
        var si = new STARTUPINFO();
        si.cb = Marshal.SizeOf(typeof(STARTUPINFO));
        si.lpDesktop = "WinSta0\\" + Name;
        PROCESS_INFORMATION pi;
        if (!CreateProcessW(exe, new StringBuilder(cmdline), IntPtr.Zero, IntPtr.Zero, false,
                            0x4 /* CREATE_SUSPENDED */, IntPtr.Zero, cwd, ref si, out pi))
            throw new System.ComponentModel.Win32Exception();
        CloseHandle(pi.hProcess);
        suspended[pi.dwProcessId] = pi.hThread;
        return pi.dwProcessId;
    }

    static Dictionary<int, IntPtr> suspended = new Dictionary<int, IntPtr>();
    public static void Resume(int pid) {
        IntPtr t;
        if (suspended.TryGetValue(pid, out t)) { ResumeThread(t); CloseHandle(t); suspended.Remove(pid); }
    }

    // every window of `pid` on the hidden desktop: "visible|class|title"
    public static string[] Windows(int pid) {
        var found = new List<string>();
        EnumDesktopWindows(Desk(), (h, l) => {
            uint p; GetWindowThreadProcessId(h, out p);
            if (p == (uint)pid) {
                var t = new StringBuilder(256); GetWindowTextW(h, t, 256);
                var c = new StringBuilder(256); GetClassNameW(h, c, 256);
                found.Add((IsWindowVisible(h) ? "visible" : "hidden") + "|" + c + "|" + t);
            }
            return true;
        }, IntPtr.Zero);
        return found.ToArray();
    }
}
'@
}

# Quote one argument the way CommandLineToArgvW reads it back.
function ConvertTo-NhArg([string]$a) {
    if ($a -ne '' -and $a -notmatch '[\s"]') { return $a }
    '"' + ($a -replace '(\\*)"', '$1$1\"' -replace '(\\+)$', '$1$1') + '"'
}

function Start-Hidden([string]$Exe, [string[]]$ArgList = @(), [string]$WorkDir = (Get-Location).Path) {
    $cmd = (@($Exe) + $ArgList | ForEach-Object { ConvertTo-NhArg $_ }) -join ' '
    $id = [NhHiddenDesk]::Start($Exe, $cmd, $WorkDir)
    $p = [Diagnostics.Process]::GetProcessById($id)
    [NhHiddenDesk]::Resume($id)
    $p
}

function Get-HiddenWindows([int]$ProcessId) { [NhHiddenDesk]::Windows($ProcessId) }
