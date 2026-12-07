param(
    [Parameter(Mandatory)][ValidateSet('Launch','Select','Inspect','DesktopAction','FocusedText','FocusedDrag')][string]$Action,
    [ValidateSet(1, 2)][int]$Instance = 1,
    [switch]$EphemeralUdpPort,
    [ValidatePattern('^[a-zA-Z0-9 ]{1,15}$')][string]$PlayerName,
    [switch]$LoopbackAddressBook,
    [switch]$NetworkLog,
    [ValidatePattern('^[0-9A-Fa-f]{64}$')][string]$ExpectedSha256,
    [ValidateSet('Capture','Focus','Move','Click','Key','TypeText','Drag')][string]$DesktopAction,
    [int]$X,
    [int]$Y,
    [int]$KeyCode,
    [ValidatePattern('^[a-zA-Z0-9 :.-]{1,64}$')][string]$Text,
    [switch]$Relative,
    [switch]$Reviewed,
    [ValidateSet('left','right')][string]$Button = 'left',
    [ValidatePattern('^[a-zA-Z0-9-]+$')][string]$CaptureName
)

$ErrorActionPreference = 'Stop'
if ($Action -eq 'Launch') {
    throw 'Network multiplayer is unavailable in this build.'
}
$exchange = 'C:\DarkReignRE\Exchange'
if ($env:USERNAME -ne 'WDAGUtilityAccount' -or !(Test-Path "$exchange\session.json")) {
    throw 'Multiplayer qualification must run inside the project Sandbox.'
}

# FindWindow is desktop-scoped. Use two guest desktops instead of weakening
# the game's stock single-instance check, and two runtime trees for write isolation.
Add-Type @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

public static class NativeMatchGuest {
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct Startup {
        public int Size;
        public string Reserved, Desktop, Title;
        public int X, Y, Width, Height, XChars, YChars, Fill, Flags;
        public short Show, ReservedSize;
        public IntPtr ReservedBytes, Input, Output, Error;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct ProcessInfo {
        public IntPtr Process, Thread;
        public int ProcessId, ThreadId;
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr CreateDesktop(string name, IntPtr device, IntPtr mode,
                                       uint flags, uint access, IntPtr security);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr OpenDesktop(string name, uint flags, bool inherit, uint access);
    [DllImport("user32.dll", SetLastError = true)]
    static extern bool SwitchDesktop(IntPtr desktop);
    [DllImport("user32.dll", SetLastError = true)]
    static extern uint WaitForInputIdle(IntPtr process, uint timeout);
    [DllImport("user32.dll")]
    static extern bool CloseDesktop(IntPtr desktop);
    [DllImport("user32.dll")]
    static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")]
    static extern uint GetWindowThreadProcessId(IntPtr window, out int id);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern short VkKeyScan(char value);
    [DllImport("user32.dll")]
    static extern uint MapVirtualKey(uint code, uint map);
    [DllImport("user32.dll")]
    static extern void keybd_event(byte key, byte scan, uint flags, UIntPtr extra);
    [DllImport("user32.dll")]
    static extern void mouse_event(uint flags, int x, int y, uint data, UIntPtr extra);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern bool CreateProcess(string application, StringBuilder command, IntPtr processSecurity,
        IntPtr threadSecurity, bool inherit, uint flags, IntPtr environment, string directory,
        ref Startup startup, out ProcessInfo process);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern bool WritePrivateProfileString(string section, string key, string value, string file);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern uint WaitForSingleObject(IntPtr handle, uint timeout);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool GetExitCodeProcess(IntPtr handle, out uint code);
    [DllImport("kernel32.dll")]
    static extern bool CloseHandle(IntPtr handle);

    static void Key(byte value, uint flags) {
        keybd_event(value, (byte)MapVirtualKey(value, 0), flags, UIntPtr.Zero);
    }

    static void CheckFocus(int expectedProcess) {
        int process;
        GetWindowThreadProcessId(GetForegroundWindow(), out process);
        if (process != expectedProcess) throw new InvalidOperationException("Game is not focused.");
    }

    public static void Drag(int expectedProcess, int dx, int dy, Action review) {
        CheckFocus(expectedProcess);
        mouse_event(2, 0, 0, 0, UIntPtr.Zero);
        try {
            Thread.Sleep(150);
            CheckFocus(expectedProcess);
            mouse_event(1, dx, dy, 0, UIntPtr.Zero);
            Thread.Sleep(150);
            if (review != null) review();
        } finally { mouse_event(4, 0, 0, 0, UIntPtr.Zero); }
    }

    public static void TypeText(int expectedProcess, string value) {
        foreach (var character in value) {
            CheckFocus(expectedProcess);
            short code = VkKeyScan(character);
            if (code == -1 || (code & 0xFE00) != 0) throw new InvalidOperationException("Unsupported character.");
            bool shifted = (code & 0x0100) != 0;
            if (shifted) Key(0x10, 0);
            try {
                Key((byte)code, 0);
                Thread.Sleep(40);
                Key((byte)code, 2);
            } finally { if (shifted) Key(0x10, 2); }
            Thread.Sleep(40);
        }
    }

    public static void Select(string name) {
        var desktop = OpenDesktop(name, 0, false, 0x100);
        if (desktop == IntPtr.Zero) throw new Win32Exception();
        try {
            if (!SwitchDesktop(desktop)) throw new Win32Exception();
        } finally { CloseDesktop(desktop); }
    }

    public static int Start(string desktop, string binary, string args, string directory, bool createDesktop,
                            bool wait) {
        var screen = createDesktop
            ? CreateDesktop(desktop, IntPtr.Zero, IntPtr.Zero, 0, 0x1FF, IntPtr.Zero)
            : IntPtr.Zero;
        if (createDesktop && screen == IntPtr.Zero) throw new Win32Exception();
        try {
            if (createDesktop && !SwitchDesktop(screen)) throw new Win32Exception();
            var start = new Startup { Size = Marshal.SizeOf(typeof(Startup)), Desktop = @"winsta0\" + desktop };
            ProcessInfo child;
            var command = new StringBuilder("\"" + binary + "\" " + args);
            if (!CreateProcess(binary, command, IntPtr.Zero, IntPtr.Zero, false, wait ? 0x08000000u : 0,
                               IntPtr.Zero, directory, ref start, out child)) throw new Win32Exception();
            try {
                if (!wait) {
                    if (createDesktop) WaitForInputIdle(child.Process, 5000);
                    if (WaitForSingleObject(child.Process, 0) == 0) {
                        uint exited;
                        if (!GetExitCodeProcess(child.Process, out exited)) throw new Win32Exception();
                        throw new InvalidOperationException("Game exited during startup: 0x" + exited.ToString("X8"));
                    }
                    return child.ProcessId;
                }
                if (WaitForSingleObject(child.Process, 15000) != 0) {
                    throw new InvalidOperationException("Guest desktop helper did not finish.");
                }
                uint code;
                if (!GetExitCodeProcess(child.Process, out code)) throw new Win32Exception();
                return unchecked((int)code);
            } finally {
                CloseHandle(child.Thread);
                CloseHandle(child.Process);
            }
        } finally {
            if (screen != IntPtr.Zero) CloseDesktop(screen);
        }
    }
}
'@

$desktop = if ($Instance -eq 1) { 'Default' } else { 'DarkReignNativePeer' }
$runtime = "C:\DarkReignRE\Native\peer-$Instance"
$game = "$runtime\dkreign-re.exe"
$recordPath = "$exchange\native-multiplayer-peer-$Instance.json"

if ($Action -eq 'Select') {
    [NativeMatchGuest]::Select($desktop)
    exit 0
}

$record = Get-Content -LiteralPath $recordPath -Raw | ConvertFrom-Json
$process = Get-Process -Id $record.pid
if ($process.Path -ne $game -or $process.StartTime.ToUniversalTime().ToString('o') -ne $record.startTimeUtc) {
    throw 'The recorded process identity changed.'
}
if ($Action -eq 'Inspect') {
    if (Test-Path "$runtime\dkreign.exe") { throw 'Original executable is present.' }
    Copy-Item -LiteralPath "$runtime\native-startup.log" -Destination "$exchange\native-multiplayer-peer-$Instance.log"
    $moduleQuery = "(Get-Process -Id $($record.pid)).Modules | Select-Object ModuleName,FileName | ConvertTo-Json"
    $powershell32 = "$env:SystemRoot\SysWOW64\WindowsPowerShell\v1.0\powershell.exe"
    $modules = & $powershell32 -NoProfile -Command $moduleQuery
    if ($LASTEXITCODE -ne 0) { throw '32-bit module query failed.' }
    $loaded = ($modules -join "`n") | ConvertFrom-Json
    if ($loaded.ModuleName -contains 'dkreign.exe') { throw 'Original executable is loaded.' }
    $modules | Set-Content -LiteralPath "$exchange\native-multiplayer-peer-$Instance-modules.json" -Encoding UTF8
    $record | ConvertTo-Json
    exit 0
}
if ($Action -eq 'FocusedText') {
    if (!$Reviewed -or !$Text) { throw 'Text delivery requires a reviewed control.' }
    [NativeMatchGuest]::TypeText($record.pid, $Text)
    exit 0
}
if ($Action -eq 'FocusedDrag') {
    if (!$Reviewed -or [Math]::Abs($X) -gt 1200 -or [Math]::Abs($Y) -gt 900) { throw 'Invalid reviewed drag.' }
    $capture = $null
    if ($CaptureName) {
        $capture = [Action]{
            & 'C:\DarkReignRE\Source\Tools\desktop.ps1' -ProcessId $record.pid -Action Capture `
                -Output "$exchange\$CaptureName.png" | Out-Null
        }
    }
    [NativeMatchGuest]::Drag($record.pid, $X, $Y, $capture)
    exit 0
}

if (!$DesktopAction) { throw 'Missing desktop action.' }
if ($DesktopAction -eq 'Capture' -and !$CaptureName) { throw 'Missing capture name.' }
[NativeMatchGuest]::Select($desktop)
$command = '-NoProfile -ExecutionPolicy Bypass -File C:\DarkReignRE\Source\Tools\desktop.ps1' +
           " -ProcessId $($record.pid) -Action $DesktopAction -X $X -Y $Y -KeyCode $KeyCode -Button $Button"
if ($Relative) { $command += ' -Relative' }
if ($Reviewed) { $command += ' -Reviewed' }
if ($CaptureName) { $command += " -Output $exchange\$CaptureName.png" }
$powershell = "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe"
if ($DesktopAction -eq 'TypeText') {
    if (!$Reviewed -or !$Text) { throw 'Text delivery requires a reviewed control.' }
    $command = '-NoProfile -ExecutionPolicy Bypass -File C:\DarkReignRE\Source\Tools\guest-native-multiplayer.ps1' +
               " -Action FocusedText -Instance $Instance -Reviewed -Text `"$Text`""
} elseif ($DesktopAction -eq 'Drag') {
    if (!$Reviewed) { throw 'Drag requires a reviewed control.' }
    $command = '-NoProfile -ExecutionPolicy Bypass -File C:\DarkReignRE\Source\Tools\guest-native-multiplayer.ps1' +
               " -Action FocusedDrag -Instance $Instance -Reviewed -X $X -Y $Y"
    if ($CaptureName) { $command += " -CaptureName $CaptureName" }
}
exit [NativeMatchGuest]::Start($desktop, $powershell, $command, $runtime, $false, $true)
