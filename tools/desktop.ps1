param(
    [Parameter(Mandatory)][int]$ProcessId,
    [ValidateSet('Capture', 'CaptureDesktop', 'Probe', 'Focus', 'Place', 'Move', 'Click', 'Key', 'Inspect', 'MenuAction', 'DismissNotifications')][string]$Action = 'Capture',
    [long]$ExpectedShellWindow,
    [int]$ExpectedShellProcess,
    [int]$X, [int]$Y,
    [int]$KeyCode = 0,
    [ValidateSet('left','right')][string]$Button = 'left',
    [switch]$WindowMessages,
    [switch]$Relative,
    [ValidateSet('quit', 'credits', 'previous', 'darker', 'brighter')][string]$Target,
    [switch]$Reviewed,
    [int]$Width = 640, [int]$Height = 480,
    [string]$Output = 'C:\DarkReignRE\Exchange\screenshot.png'
)
$ErrorActionPreference = 'Stop'
if ($env:USERNAME -ne 'WDAGUtilityAccount' -or -not (Test-Path 'C:\DarkReignRE\Exchange\session.json')) {
    throw 'Desktop control is guest-only. Use tools/sandbox.py; host input and capture are disabled.'
}
if ($Action -in @('Click', 'MenuAction') -and -not $Reviewed) {
    throw 'Mouse clicks require visual review; use Space, never a blind intro click.'
}
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class Desktop {
    public delegate bool EnumWindowsProc(IntPtr window, IntPtr param);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumWindowsProc callback, IntPtr param);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr window);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct Point { public int X, Y; }
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern void keybd_event(byte key, byte scan, uint flags, UIntPtr extra);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr window, int command);
    [DllImport("user32.dll", SetLastError=true)] public static extern bool SetWindowPos(IntPtr window, IntPtr after, int x, int y, int width, int height, uint flags);
    [DllImport("user32.dll", EntryPoint="GetWindowLongW")] public static extern int GetWindowLong(IntPtr window, int index);
    [DllImport("user32.dll")] public static extern bool AdjustWindowRectEx(ref Rect rect, uint style, bool menu, uint extendedStyle);
    [DllImport("user32.dll", SetLastError=true)] public static extern bool GetWindowRect(IntPtr window, out Rect rect);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr window, out Rect rect);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr window, System.Text.StringBuilder text, int count);
    [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr window, ref Point point);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern bool GetCursorPos(out Point point);
    [DllImport("user32.dll")] public static extern IntPtr WindowFromPoint(Point point);
    [DllImport("user32.dll")] public static extern bool IsChild(IntPtr parent, IntPtr child);
    [StructLayout(LayoutKind.Sequential)] public struct GuiThreadInfo {
        public uint Size, Flags;
        public IntPtr Active, Focus, Capture, MenuOwner, MoveSize, Caret;
        public Rect CaretRect;
    }
    [DllImport("user32.dll")] public static extern bool GetGUIThreadInfo(uint thread, ref GuiThreadInfo info);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] public static extern bool SystemParametersInfo(uint action, uint parameter, [In, Out] int[] values, uint flags);
    [DllImport("user32.dll")] public static extern void mouse_event(uint flags, int x, int y, uint data, UIntPtr extra);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr window, uint message, IntPtr wParam, IntPtr lParam);
    [DllImport("user32.dll", SetLastError=true)] public static extern IntPtr SendMessageTimeout(IntPtr window, uint message, IntPtr wParam, IntPtr lParam, uint flags, uint timeout, out UIntPtr result);
    [StructLayout(LayoutKind.Sequential)] public struct MouseInput { public int X, Y; public uint Data, Flags, Time; public UIntPtr Extra; }
    [StructLayout(LayoutKind.Sequential)] public struct Input { public uint Type; public MouseInput Mouse; }
    [DllImport("user32.dll", SetLastError=true)] public static extern uint SendInput(uint count, Input[] inputs, int size);
    public static bool MouseButton(uint flags) {
        var input = new Input { Type=0, Mouse=new MouseInput { Flags=flags } };
        return SendInput(1, new[] { input }, Marshal.SizeOf(typeof(Input))) == 1;
    }
    [StructLayout(LayoutKind.Sequential)] public struct PauseKeyboard { public ushort VirtualKey, Scan; public uint Flags, Time; public UIntPtr Extra; }
    [StructLayout(LayoutKind.Explicit)] public struct PauseUnion {
        [FieldOffset(0)] public PauseKeyboard Keyboard;
        [FieldOffset(0)] public MouseInput Padding;
    }
    [StructLayout(LayoutKind.Sequential)] public struct PauseInput { public uint Type; public PauseUnion Data; }
    [DllImport("user32.dll", EntryPoint="SendInput", SetLastError=true)] static extern uint SendPauseInput(uint count, PauseInput[] inputs, int size);
    public static uint PauseKey(bool release) {
        // Standard Windows Pause virtual-key transport only. Do not synthesize
        // Ctrl/NumLock or assume this proves the legacy game's Pause transition.
        var input = new PauseInput { Type=1, Data=new PauseUnion { Keyboard=new PauseKeyboard { VirtualKey=0x13, Flags=release?2u:0u } } };
        return SendPauseInput(1,new[] { input },Marshal.SizeOf(typeof(PauseInput)));
    }
    [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint key, uint mapType);
    [DllImport("user32.dll")] public static extern short GetAsyncKeyState(int key);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
'@
[Desktop]::SetProcessDPIAware() | Out-Null
function Save-Screen($Left, $Top, $Width, $Height) {
    if ($Width -le 0 -or $Height -le 0) { throw "Empty guest capture bounds: ${Width}x${Height}." }
    $bitmap = New-Object System.Drawing.Bitmap $Width, $Height
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    try {
        $graphics.CopyFromScreen($Left, $Top, 0, 0, $bitmap.Size)
        New-Item -ItemType Directory -Force (Split-Path $Output) | Out-Null
        $bitmap.Save([IO.Path]::GetFullPath($Output), [System.Drawing.Imaging.ImageFormat]::Png)
        Write-Output ([IO.Path]::GetFullPath($Output))
    } finally { $graphics.Dispose(); $bitmap.Dispose() }
}
function Send-RelativeMove([int]$MoveX, [int]$MoveY) {
    $savedMouse = New-Object int[] 3
    if (-not [Desktop]::SystemParametersInfo(3, 0, $savedMouse, 0)) { throw 'Could not read guest mouse settings.' }
    if (-not [Desktop]::SystemParametersInfo(4, 0, @(0, 0, 0), 0)) { throw 'Could not normalize guest mouse acceleration.' }
    try {
        [Desktop]::mouse_event(1, $MoveX, $MoveY, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 150
    } finally {
        if (-not [Desktop]::SystemParametersInfo(4, 0, $savedMouse, 0)) { throw 'Could not restore guest mouse acceleration.' }
    }
}
# Bounded delivery state only. The desktop adapter supplies the Win32 operations;
# regression controls supply spies, never host input.
function Invoke-ReviewedButtonPair {
    param([scriptblock]$Validate, [Alias('Down')][scriptblock]$PressButton, [Alias('Up')][scriptblock]$ReleaseButton,
          [scriptblock]$Pause, [scriptblock]$Release)
    $state = @{ status = 'incomplete'; downSent = $false; upCompleted = $false;
        upAttempts = 0; captureReleased = $false; error = '' }
    try {
        $before = & $Validate
        & $PressButton
        $state.downSent = $true
        & $Pause
        $after = & $Validate
        if ($after -ne $before) { throw 'Capture, foreground or pointer changed during button pair.' }
        $state.upAttempts++
        & $ReleaseButton
        $state.upCompleted = $true
        $state.status = 'complete'
    } catch { $state.error = $_.Exception.Message }
    finally {
        # Complete the matching release before releasing helper-owned capture.
        # A failed/revalidated action is still incomplete even if cleanup succeeds.
        if ($state.downSent -and -not $state.upCompleted) {
            try { $state.upAttempts++; & $ReleaseButton; $state.upCompleted = $true }
            catch { $state.error += " Matching up incomplete: $($_.Exception.Message)" }
        }
        try { & $Release; $state.captureReleased = $true }
        catch { $state.error += " Helper capture cleanup incomplete: $($_.Exception.Message)"; $state.status = 'incomplete' }
    }
    return $state
}

$script:captureToken = 0
$captureLeasePath = 'C:\DarkReignRE\Exchange\mouse-capture.json'
function Invoke-CaptureMessage([int]$Operation, [int]$Value) {
    $ownerId = 0
    [Desktop]::GetWindowThreadProcessId($window, [ref]$ownerId) | Out-Null
    if ($ownerId -ne $ProcessId) { throw 'Owned capture window identity changed.' }
    $answer = [UIntPtr]::Zero
    $messageId = [Desktop]::RegisterWindowMessage('DarkReignRE.GuestMouseCapture.v2')
    if ([Desktop]::SendMessageTimeout($window, $messageId, [IntPtr]$Operation, [IntPtr]$Value, 2, 1500, [ref]$answer) -eq [IntPtr]::Zero) { throw 'Capture handshake incomplete.' }
    $word = $answer.ToUInt64() -band 0xffffffffL
    if ($word -ge 0x80000000L) { throw 'Capture handshake refused by game thread.' }
    return [int]$word
}
function Read-HelperCaptureLease {
    if (-not (Test-Path $captureLeasePath)) { return }
    $stored = Get-Content $captureLeasePath -Raw | ConvertFrom-Json
    $session = Get-Content 'C:\DarkReignRE\Exchange\session.json' -Raw | ConvertFrom-Json
    if ($stored.pid -eq $ProcessId -and $stored.window -eq $window.ToInt64() -and
        $stored.generation -eq $session.generation -and $stored.session -eq $session.session) {
        $script:captureToken = [int]$stored.token
    }
}
function Release-HelperCaptureLease {
    if (-not $script:captureToken) { return }
    if ((Invoke-CaptureMessage 0 $script:captureToken) -ne 1) { throw 'Helper capture release not acknowledged.' }
    if (Test-Path $captureLeasePath) { Remove-Item $captureLeasePath -Force -ErrorAction Stop }
    $script:captureToken = 0
}
function Request-GameMouseCapture {
    # The synchronous acknowledgement is not a lease: every button validates it
    # again. Natural game capture returns token0 and is never helper-released.
    if ($script:captureToken -and (Invoke-CaptureMessage 2 $ProcessId) -eq $script:captureToken) { return }
    # Persist the request nonce BEFORE acquisition. Even a timed-out queued
    # acquisition has a known matching cleanup token; no anonymous capture.
    $script:captureToken = Get-Random -Minimum 1 -Maximum 2147483647
    $session = Get-Content 'C:\DarkReignRE\Exchange\session.json' -Raw | ConvertFrom-Json
    @{ pid=$ProcessId; window=$window.ToInt64(); token=$script:captureToken;
       session=$session.session; generation=$session.generation } |
        ConvertTo-Json -Compress | Set-Content -Encoding UTF8 $captureLeasePath
    $ack = Invoke-CaptureMessage 1 $script:captureToken
    if ($ack -eq 0) {
        Remove-Item $captureLeasePath -Force
        $script:captureToken = 0 # Pre-existing natural capture, never release it.
    } elseif ($ack -ne $script:captureToken) { throw 'Unexpected helper capture nonce; acquisition incomplete.' }
}
function Get-GameHardwarePoint {
    $point = New-Object Desktop+Point
    if (-not [Desktop]::GetCursorPos([ref]$point)) { throw 'Guest cursor query failed.' }
    $client = New-Object Desktop+Rect
    $origin = New-Object Desktop+Point
    if (-not [Desktop]::GetClientRect($window, [ref]$client) -or -not [Desktop]::ClientToScreen($window, [ref]$origin)) { throw 'Owned client extent query failed.' }
    $hit = [Desktop]::WindowFromPoint($point)
    $hitOwner = 0
    [Desktop]::GetWindowThreadProcessId($hit, [ref]$hitOwner) | Out-Null
    return @{ point=$point; inside=($point.X -ge $origin.X -and $point.X -lt ($origin.X+$client.Right) -and
        $point.Y -ge $origin.Y -and $point.Y -lt ($origin.Y+$client.Bottom) -and $hitOwner -eq $ProcessId -and
        ($hit -eq $window -or [Desktop]::IsChild($window,$hit))) }
}
function Test-ButtonDelivery {
    $token = Invoke-CaptureMessage 2 $ProcessId
    if ($token -ne $script:captureToken) { throw 'Helper capture lease changed or is unrecorded; review again before another click.' }
    $ownerId = 0
    $threadId = [Desktop]::GetWindowThreadProcessId($window, [ref]$ownerId)
    $info = New-Object Desktop+GuiThreadInfo
    $info.Size = [Runtime.InteropServices.Marshal]::SizeOf($info)
    if ($ownerId -ne $ProcessId -or -not [Desktop]::GetGUIThreadInfo($threadId,[ref]$info)) { throw 'Game GUI identity/query changed.' }
    if ($info.Capture -ne [IntPtr]::Zero -and $info.Capture -ne $window) {
        $captureOwner = 0
        [Desktop]::GetWindowThreadProcessId($info.Capture,[ref]$captureOwner) | Out-Null
        if ($captureOwner -ne $ProcessId -or -not [Desktop]::IsChild($window,$info.Capture)) { throw 'Mouse capture moved outside the owned game window.' }
    }
    $hardware = Get-GameHardwarePoint
    if (-not $hardware.inside) { throw 'Hardware cursor is outside the verified owned client; use absolute Move and review before clicking.' }
    $foreground = [Desktop]::GetForegroundWindow()
    $foregroundPid = 0
    [Desktop]::GetWindowThreadProcessId($foreground,[ref]$foregroundPid) | Out-Null
    if ($foreground -ne $window -or $foregroundPid -ne $ProcessId) { throw 'Game lost exact foreground ownership during button delivery.' }
    return "$($info.Capture.ToInt64())/$token/$($hardware.point.X)/$($hardware.point.Y)"
}
if ($Action -eq 'CaptureDesktop') {
    $screen = [System.Windows.Forms.SystemInformation]::VirtualScreen
    Save-Screen $screen.Left $screen.Top $screen.Width $screen.Height
    exit 0
}
if ($Action -eq 'Probe') {
    $screen = [System.Windows.Forms.SystemInformation]::VirtualScreen
    $sessionId = [Diagnostics.Process]::GetCurrentProcess().SessionId
    if (-not [Environment]::UserInteractive -or $sessionId -eq 0 -or $screen.Width -le 0 -or $screen.Height -le 0) {
        throw "Guest has no usable interactive desktop: session=$sessionId screen=$screen"
    }
    @{ user = [Security.Principal.WindowsIdentity]::GetCurrent().Name; sessionId = $sessionId;
       width = $screen.Width; height = $screen.Height; interactive = [Environment]::UserInteractive;
       controlHeld = (([Desktop]::GetAsyncKeyState(0x11) -band 0x8000) -ne 0);
       altHeld = (([Desktop]::GetAsyncKeyState(0x12) -band 0x8000) -ne 0);
       shiftHeld = (([Desktop]::GetAsyncKeyState(0x10) -band 0x8000) -ne 0);
       windowsHeld = ((([Desktop]::GetAsyncKeyState(0x5B) -bor [Desktop]::GetAsyncKeyState(0x5C)) -band 0x8000) -ne 0) } | ConvertTo-Json
    exit 0
}
$process = Get-Process -Id $ProcessId
if ($Action -eq 'DismissNotifications') {
    # Explicit recovery for the inspected Windows notification/calendar flyout,
    # not a game-input fallback or an arbitrary shell keyboard facility.
    $worker = Get-Content 'C:\DarkReignRE\Exchange\worker.json' -Raw | ConvertFrom-Json
    $lease = Get-Content 'C:\DarkReignRE\Exchange\session.json' -Raw | ConvertFrom-Json
    if ($worker.session -ne $lease.session -or $worker.generation -ne $lease.generation -or
        $worker.gameId -ne $ProcessId -or -not $worker.running -or $worker.state -ne 'ready') {
        throw 'Owned live game/worker lease changed; no shell input sent.'
    }
    $before = [Desktop]::GetForegroundWindow()
    $shellOwner = 0
    [Desktop]::GetWindowThreadProcessId($before, [ref]$shellOwner) | Out-Null
    $shellClass = New-Object System.Text.StringBuilder 256
    [Desktop]::GetClassName($before, $shellClass, 256) | Out-Null
    $shell = Get-Process -Id $shellOwner
    $session = [Diagnostics.Process]::GetCurrentProcess().SessionId
    if ($ExpectedShellWindow -le 0 -or $ExpectedShellProcess -le 0 -or
        $before.ToInt64() -ne $ExpectedShellWindow -or $shellOwner -ne $ExpectedShellProcess -or
        $shellClass.ToString() -ne 'Windows.UI.Core.CoreWindow' -or
        $shell.Path -ne "$env:WINDIR\SystemApps\ShellExperienceHost_cw5n1h2txyewy\ShellExperienceHost.exe" -or
        $session -eq 0 -or $shell.SessionId -ne $session -or $process.SessionId -ne $session -or
        -not [Environment]::UserInteractive) { throw 'Inspected notification flyout identity/session changed; no input sent.' }
    if ([Desktop]::GetForegroundWindow() -ne $before) { throw 'Notification flyout lost foreground; no input sent.' }
    foreach ($key in @(0x11, 0x12, 0x10, 0x5B, 0x5C, 27)) {
        if (([Desktop]::GetAsyncKeyState($key) -band 0x8000) -ne 0) { throw 'Guest modifier/Escape is held; no shell input sent.' }
    }
    if ([Desktop]::GetForegroundWindow() -ne $before) { throw 'Notification flyout lost foreground after modifier checks; no input sent.' }
    [Desktop]::keybd_event(27, 1, 0, [UIntPtr]::Zero)
    [Desktop]::keybd_event(27, 1, 2, [UIntPtr]::Zero)
    Start-Sleep -Milliseconds 250
    $after = [Desktop]::GetForegroundWindow()
    $afterOwner = 0
    [Desktop]::GetWindowThreadProcessId($after, [ref]$afterOwner) | Out-Null
    $receipt = @{ action = $Action; beforeWindow = $before.ToInt64(); beforeProcess = $shellOwner;
        beforeClass = $shellClass.ToString(); sessionId = $session; afterWindow = $after.ToInt64();
        afterProcess = $afterOwner; keyCode = 27; keyPairs = 1; mouseButtonEvents = 0;
        status = $(if ($after -eq $before) { 'Escape sent; dismissal unconfirmed' } else { 'dismissed' }) }
    $receipt | ConvertTo-Json -Compress | Add-Content -Encoding UTF8 'C:\DarkReignRE\Exchange\interaction.jsonl'
    $receipt | ConvertTo-Json -Compress
    if ($after -eq $before) { throw 'Escape sent; dismissal unconfirmed. No retry attempted.' }
    exit 0
}
if ($Action -eq 'Focus') {
    $windowDeadline = [DateTime]::UtcNow.AddSeconds(5)
    do {
        $process.Refresh()
        if ($process.HasExited) { throw 'Game exited before guest focus could be established.' }
        if ($process.MainWindowHandle -ne [IntPtr]::Zero) { break }
        Start-Sleep -Milliseconds 100
    } while ([DateTime]::UtcNow -lt $windowDeadline)
}
$window = $process.MainWindowHandle
$script:largestWindow = $window
$script:largestArea = 0
[Desktop]::EnumWindows({ param($candidate, $unused)
    $owner = 0
    [Desktop]::GetWindowThreadProcessId($candidate, [ref]$owner) | Out-Null
    if ($owner -eq $ProcessId -and [Desktop]::IsWindowVisible($candidate)) {
        $bounds = New-Object Desktop+Rect
        if (-not [Desktop]::GetWindowRect($candidate, [ref]$bounds)) {
            throw "GetWindowRect failed for guest window ${candidate}: $([Runtime.InteropServices.Marshal]::GetLastWin32Error())"
        }
        if ($Action -eq 'Inspect') {
            $class = New-Object System.Text.StringBuilder 256
            [Desktop]::GetClassName($candidate, $class, 256) | Out-Null
            $client = New-Object Desktop+Rect
            [Desktop]::GetClientRect($candidate, [ref]$client) | Out-Null
            Write-Host "Handle=$candidate Class=$class Window=$($bounds.Left),$($bounds.Top),$($bounds.Right),$($bounds.Bottom) Client=$($client.Right)x$($client.Bottom)"
        }
        $area = ($bounds.Right - $bounds.Left) * ($bounds.Bottom - $bounds.Top)
        if ($area -gt $script:largestArea) { $script:largestWindow = $candidate; $script:largestArea = $area }
    }
    return $true
}, [IntPtr]::Zero) | Out-Null
if ($Action -eq 'Inspect') {
    $foregroundProcess = 0
    $foregroundHandle = [Desktop]::GetForegroundWindow()
    [Desktop]::GetWindowThreadProcessId($foregroundHandle, [ref]$foregroundProcess) | Out-Null
    $foregroundClass = New-Object System.Text.StringBuilder 256
    [Desktop]::GetClassName($foregroundHandle, $foregroundClass, 256) | Out-Null
    $foregroundDetails = Get-Process -Id $foregroundProcess
    Write-Output "Guest foreground HWND=$foregroundHandle Class=$foregroundClass Path=$($foregroundDetails.Path) Session=$($foregroundDetails.SessionId)"
    Write-Output "Guest foreground process: $foregroundProcess $((Get-Process -Id $foregroundProcess -ErrorAction SilentlyContinue).ProcessName)"
    Write-Output "Guest screen: $([System.Windows.Forms.SystemInformation]::VirtualScreen)"
    Write-Output "Desktop helper session: $([Diagnostics.Process]::GetCurrentProcess().SessionId); game session: $($process.SessionId)"
    Write-Output "Game responding: $($process.Responding); CPU seconds: $($process.CPU)"
    $gameDirectory = Split-Path $process.Path
    Write-Output 'Guest wrapper configuration:'
    Get-Content (Join-Path $gameDirectory 'dxcfg.ini')
    Get-ChildItem $gameDirectory -Filter '*.log' | ForEach-Object {
        Write-Output "Game log: $($_.Name)"
        Get-Content $_.FullName -Tail 30
    }
    exit 0
}
$window = $script:largestWindow
if ($window -eq 0) { throw 'Process has no main window.' }
if ($Action -eq 'Place') {
    if ($Width -lt 320 -or $Width -gt 1920 -or $Height -lt 200 -or $Height -gt 1080) {
        throw 'Guest window size outside supported bounds.'
    }
    $bounds = New-Object Desktop+Rect
    $bounds.Right = $Width; $bounds.Bottom = $Height
    $style = [Desktop]::GetWindowLong($window, -16)
    $extended = [Desktop]::GetWindowLong($window, -20)
    # Preserve the game's window style; only ordinary OS window geometry changes.
    $unsignedStyle = [BitConverter]::ToUInt32([BitConverter]::GetBytes($style), 0)
    $unsignedExtended = [BitConverter]::ToUInt32([BitConverter]::GetBytes($extended), 0)
    if (-not [Desktop]::AdjustWindowRectEx([ref]$bounds, $unsignedStyle, $false, $unsignedExtended)) {
        throw 'Could not calculate guest window frame.'
    }
    if (-not [Desktop]::SetWindowPos($window, [IntPtr]::Zero, 40, 40,
        ($bounds.Right - $bounds.Left), ($bounds.Bottom - $bounds.Top), 0x50)) {
        throw "Guest SetWindowPos failed: $([Runtime.InteropServices.Marshal]::GetLastWin32Error())"
    }
    Write-Output "Placed guest game window with requested client ${Width}x${Height}; no game memory modified."
    exit 0
}
if ($script:largestArea -le 0 -and $Action -in @('Capture', 'MenuAction', 'Click', 'Move')) {
    throw 'Game has no visible, nonempty guest window; inspect the guest desktop instead.'
}
# Captures are read-only: no restoration, activation or synthetic key events.
# Operator visual review replaces the former receipt/pixel-approval system.
if ($Action -eq 'Key' -and $KeyCode -eq 19) {
    if ($WindowMessages) { throw 'Pause requires standard guest keyboard input.' }
    foreach ($modifier in @(16, 17, 18, 19, 91, 92)) {
        if (([Desktop]::GetAsyncKeyState($modifier) -band 0x8000) -ne 0) {
            throw 'Pause requires released guest modifiers and Pause key.'
        }
    }
    if ([Desktop]::GetForegroundWindow() -ne $window) {
        throw 'Pause requires the exact owned game foreground; no activation or input sent.'
    }
    if ([Desktop]::PauseKey($false) -ne 1) { throw 'Guest Pause down was not accepted.' }
    try { Start-Sleep -Milliseconds 120 }
    finally {
        if ([Desktop]::PauseKey($true) -ne 1) { throw 'Guest Pause up was not accepted.' }
    }
    @{ keyCode = 19; delivery = 'guest-SendInput-VK_PAUSE'; foregroundProcessId = $ProcessId } | ConvertTo-Json -Compress
    exit 0
}
if ($Action -in @('Focus', 'MenuAction', 'Click', 'Move', 'Key')) {
    if ([Desktop]::IsIconic($window)) { [Desktop]::ShowWindow($window, 9) | Out-Null }
    # Activate only the owned guest window. Never use Space or a mouse click to
    # obtain foreground rights, or attach input queues (which may block).
    $activation = New-Object -ComObject WScript.Shell
    $activationAlt = $false
    $focusDeadline = [DateTime]::UtcNow.AddSeconds(2)
    do {
        $foregroundOwner = 0
        $foregroundWindow = [Desktop]::GetForegroundWindow()
        [Desktop]::GetWindowThreadProcessId($foregroundWindow, [ref]$foregroundOwner) | Out-Null
        if ($foregroundOwner -eq $ProcessId -and $foregroundWindow -eq $window) { break }
        $activation.AppActivate($ProcessId) | Out-Null
        [Desktop]::SetForegroundWindow($window) | Out-Null
        if (-not $activationAlt) {
            # Windows permits foreground activation after Alt. This key pair is
            # confined to the isolated guest, never Space/menu selection. Record
            # it separately; only send requested input after the HWND/PID check.
            [Desktop]::keybd_event(0x12, 0x38, 0, [UIntPtr]::Zero)
            [Desktop]::keybd_event(0x12, 0x38, 2, [UIntPtr]::Zero)
            $activationAlt = $true
            [Desktop]::SetForegroundWindow($window) | Out-Null
        }
        Start-Sleep -Milliseconds 100
    } while ([DateTime]::UtcNow -lt $focusDeadline)
    $foregroundOwner = 0
    $foregroundWindow = [Desktop]::GetForegroundWindow()
    [Desktop]::GetWindowThreadProcessId($foregroundWindow, [ref]$foregroundOwner) | Out-Null
    if ($foregroundOwner -ne $ProcessId -or $foregroundWindow -ne $window) {
        throw "Guest focus not confirmed (game=$ProcessId foreground=$foregroundOwner, activationAlt=$activationAlt); no requested key or mouse click sent."
    }
    if ($Action -eq 'Focus') {
        @{ gameId = $ProcessId; foregroundProcessId = $foregroundOwner; foregroundWindow = $foregroundWindow.ToInt64();
           focused = $true; activationAlt = $activationAlt; mouseButtonEvents = 0 } | ConvertTo-Json -Compress
        exit 0
    }
    if ($Action -eq 'Key') {
        if ($KeyCode -notin @(27, 13, 32, 9, 19, 78, 89)) { throw 'Unsupported guest key.' }
        $scan = [Desktop]::MapVirtualKey($KeyCode, 0)
        if ($WindowMessages) {
            if (-not [Desktop]::PostMessage($window, 0x100, [IntPtr]$KeyCode, [IntPtr](1 + ($scan -shl 16)))) { throw 'Could not post guest key-down.' }
            Start-Sleep -Milliseconds 120
            if (-not [Desktop]::PostMessage($window, 0x101, [IntPtr]$KeyCode, [IntPtr](0xC0000001L + ($scan -shl 16)))) { throw 'Could not post guest key-up.' }
            @{ keyCode = $KeyCode; delivery = 'owned-window-messages'; gameId = $ProcessId;
               foregroundProcessId = $foregroundOwner; mouseButtonEvents = 0 } | ConvertTo-Json -Compress
            exit 0
        }
        [Desktop]::keybd_event([byte]$KeyCode, [byte]$scan, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 120
        [Desktop]::keybd_event([byte]$KeyCode, [byte]$scan, 2, [UIntPtr]::Zero)
        @{ keyCode = $KeyCode; delivery = 'guest-keyboard'; foregroundProcessId = $foregroundOwner; activationAlt = $activationAlt;
           gameId = $ProcessId; mouseButtonEvents = 0 } | ConvertTo-Json -Compress
        exit 0
    }
    $keepCaptureForReview = $false
    $pair = $null
    try {
    Read-HelperCaptureLease
    if ($Action -eq 'Click' -and $Relative -and ($X -ne 0 -or $Y -ne 0)) { throw 'Click cannot move the reviewed software cursor; Move, capture/review, then Click0/0 --relative.' }
    if (($Action -eq 'Move' -and $Relative) -or $Action -eq 'MenuAction') { Request-GameMouseCapture }
    if ($Action -eq 'MenuAction') {
        $client = New-Object Desktop+Rect
        if (-not [Desktop]::GetClientRect($window, [ref]$client) -or $client.Right -ne 640 -or $client.Bottom -ne 480) { throw 'Named menu coordinates require the qualified 640x480 client.' }
        if (-not $Target) { throw 'Missing named menu target.' }
        $counts = switch ($Target) { 'quit' { @(640, 850) }; 'credits' { @(560, 710) }; 'previous' { @(150, 860) }; 'darker' { @(250, 850) }; 'brighter' { @(1040, 850) } }
        Send-RelativeMove -4096 -4096
        Send-RelativeMove $counts[0] $counts[1]
    } elseif ($WindowMessages) {
        $position = [IntPtr](($Y -shl 16) -bor ($X -band 0xffff))
        [Desktop]::PostMessage($window, 0x200, [IntPtr]::Zero, $position) | Out-Null
    } elseif ($Relative) {
        if ($X -ne 0 -or $Y -ne 0) { Send-RelativeMove $X $Y }
    } else {
        $point = New-Object Desktop+Point
        $point.X = $X; $point.Y = $Y
        if (-not [Desktop]::ClientToScreen($window, [ref]$point)) { throw 'Could not convert owned guest client coordinates.' }
        if ($Action -eq 'Move') {
            # Absolute positioning is also needed to keep hardware button input
            # inside the owned window while gameplay uses a relative software cursor.
            if (-not [Desktop]::SetCursorPos($point.X, $point.Y)) { throw 'Could not position the guest cursor.' }
            $actual = New-Object Desktop+Point
            if (-not [Desktop]::GetCursorPos([ref]$actual)) { throw 'Could not verify guest cursor position.' }
        } else {
            throw 'Absolute clicks cannot reposition a reviewed target. Use absolute Move, capture/review, then Click0/0 --relative.'
        }
    }
    if ($Action -eq 'Move') {
        # Reposition only before the next screenshot review, never inside Click.
        # SetCursorPos retains the existing GOG helpers; its logical effect is
        # recorded, not assumed to preserve the reviewed game cursor.
        $beforeLogical = Invoke-CaptureMessage 3 $ProcessId
        $hardware = Get-GameHardwarePoint
        $repositioned = $false
        if (-not $hardware.inside) {
            $client = New-Object Desktop+Rect
            $center = New-Object Desktop+Point
            if (-not [Desktop]::GetClientRect($window,[ref]$client)) { throw 'Cannot obtain owned client for absolute Move.' }
            $center.X = [int]($client.Right/2); $center.Y = [int]($client.Bottom/2)
            if (-not [Desktop]::ClientToScreen($window,[ref]$center) -or -not [Desktop]::SetCursorPos($center.X,$center.Y)) { throw 'Owned guest SetCursorPos failed.' }
            $repositioned = $true
            Start-Sleep -Milliseconds 150
        }
        $afterLogical = Invoke-CaptureMessage 3 $ProcessId
        $hardware = Get-GameHardwarePoint
        if (-not $hardware.inside) { throw 'Absolute Move did not place hardware inside owned client; review required, no buttons sent.' }
        # Validate the lease and exact foreground after movement too. A Move
        # failure must not strand capture acquired before visual review.
        Test-ButtonDelivery | Out-Null
        $keepCaptureForReview = $true
        @{ action=$Action; reviewed=$false; foregroundProcessId=$ProcessId; gameWindow=$window.ToInt64();
            actualX=$hardware.point.X; actualY=$hardware.point.Y; repositioned=$repositioned;
            logicalBefore=$beforeLogical; logicalAfter=$afterLogical; logicalChanged=($beforeLogical -ne $afterLogical);
            reviewRequired=$true; captureToken=$script:captureToken; button=$Button; target=$Target } | ConvertTo-Json -Compress
    }
    if ($Action -in @('Click', 'MenuAction')) {
        if ($WindowMessages -and $Action -eq 'Click') {
            $down = if ($Button -eq 'right') { 0x204 } else { 0x201 }
            $up = if ($Button -eq 'right') { 0x205 } else { 0x202 }
            $mask = if ($Button -eq 'right') { 2 } else { 1 }
            $sendDown = { if (-not [Desktop]::PostMessage($window,$down,[IntPtr]$mask,$position)) { throw 'Guest down post failed.' } }
            $sendUp = { if (-not [Desktop]::PostMessage($window,$up,[IntPtr]::Zero,$position)) { throw 'Guest up post failed.' } }
        } else {
            $down = if ($Button -eq 'right' -and $Action -eq 'Click') { 8 } else { 2 }
            $up = if ($Button -eq 'right' -and $Action -eq 'Click') { 16 } else { 4 }
            $sendDown = {
                if (([Desktop]::GetAsyncKeyState(1) -band 0x8000) -or ([Desktop]::GetAsyncKeyState(2) -band 0x8000)) { throw 'Guest button already held; no second down sent.' }
                if (-not [Desktop]::MouseButton($down)) { throw 'Guest down injection incomplete.' }
            }
            $sendUp = { if (-not [Desktop]::MouseButton($up)) { throw 'Guest up injection incomplete.' } }
        }
        $pair = Invoke-ReviewedButtonPair -Validate { Test-ButtonDelivery } -Down $sendDown -Up $sendUp `
            -Pause { Start-Sleep -Milliseconds 40 } -Release { Release-HelperCaptureLease }
        $pair.action=$Action; $pair.target=$Target; $pair.button=$Button; $pair.reviewed=[bool]$Reviewed
        $pair.foregroundProcessId=$ProcessId
        $pair.delivery = $(if ($WindowMessages) { 'owned-window-posts' } else { 'SendInput-accepted-not-atomic' })
        $pair | ConvertTo-Json -Compress | Add-Content -Encoding UTF8 'C:\DarkReignRE\Exchange\interaction.jsonl'
        if ($pair.status -ne 'complete') { throw "Guest button delivery incomplete: $($pair.error)" }
        $pair | ConvertTo-Json -Compress
    }
    } finally {
        if (-not $keepCaptureForReview -and $null -eq $pair) {
            try { Release-HelperCaptureLease }
            catch {
                @{ action=$Action; status='incomplete'; error=$_.Exception.Message; phase='capture-cleanup' } |
                    ConvertTo-Json -Compress | Add-Content -Encoding UTF8 'C:\DarkReignRE\Exchange\interaction.jsonl'
                throw
            }
        }
    }
    exit 0
}
if ($Action -eq 'Capture') {
        $rect = New-Object Desktop+Rect
        if (-not [Desktop]::GetWindowRect($window, [ref]$rect)) {
            throw "GetWindowRect failed: $([Runtime.InteropServices.Marshal]::GetLastWin32Error())"
        }
        Save-Screen $rect.Left $rect.Top ($rect.Right - $rect.Left) ($rect.Bottom - $rect.Top)
}
