param([ValidateRange(60, 1800)][int]$LifetimeSeconds = 1800, [string]$Generation)
$ErrorActionPreference = 'Stop'
$exchange = 'C:\DarkReignRE\Exchange'
if ($env:USERNAME -ne 'WDAGUtilityAccount' -or -not (Test-Path "$exchange\session.json")) {
    throw 'Sandbox guest worker refused to run outside its configured guest.'
}
$workerLease=[IO.File]::Open((Join-Path $exchange 'worker-live.lease'),[IO.FileMode]::OpenOrCreate,[IO.FileAccess]::ReadWrite,[IO.FileShare]::None)
$sessionRecord=Get-Content "$exchange\session.json" -Raw | ConvertFrom-Json
$session = $sessionRecord.session
$workerGeneration = if ($Generation) { $Generation } else { $session }
if(($sessionRecord.generation -and $sessionRecord.generation -cne $workerGeneration)){$workerLease.Dispose();throw 'Worker startup generation fence failed.'}
@{ tokenUser = [Security.Principal.WindowsIdentity]::GetCurrent().Name;
   environmentUser = $env:USERNAME; sessionId = [Diagnostics.Process]::GetCurrentProcess().SessionId } |
    ConvertTo-Json | Set-Content "$exchange\worker-start.json"
$runtime = 'C:\DarkReignRE\Runtime\game'
$bin = 'C:\DarkReignRE\Bin'
$launcher = $null
$gameId = 0
$state = 'preparing'
$activeReHooks = $false
$deadline = [DateTime]::UtcNow.AddSeconds($LifetimeSeconds)
$stdout = "$exchange\launch.log"
$stderr = "$exchange\launch-error.log"

function Record-Interaction($Value) {
    $Value | ConvertTo-Json -Compress -Depth 8 | Add-Content -Encoding UTF8 "$exchange\interaction.jsonl"
}

function Write-Json($Path, $Value) {
    $temporary = "$Path.tmp"
    $Value | ConvertTo-Json -Depth 8 | Set-Content -Encoding UTF8 $temporary
    $retryDeadline = [DateTime]::UtcNow.AddSeconds(2)
    while ($true) {
        try { Move-Item $temporary $Path -Force; break }
        catch [System.IO.IOException] {
            if ([DateTime]::UtcNow -ge $retryDeadline) { throw }
            Start-Sleep -Milliseconds 25
        }
        catch [System.UnauthorizedAccessException] {
            if ([DateTime]::UtcNow -ge $retryDeadline) { throw }
            Start-Sleep -Milliseconds 25
        }
    }
}

function Update-Worker {
    $fence=Get-Content "$exchange\session.json" -Raw | ConvertFrom-Json
    if($fence.session -cne $session -or ($fence.generation -and $fence.generation -cne $workerGeneration)){throw 'Worker generation fence changed; no stale publication.'}
    if ($script:launcher -and (Test-Path $stdout)) {
        $text = Get-Content $stdout -Raw
        if ($text -match 'PID=(\d+)') { $script:gameId = [int]$Matches[1] }
    }
    $running = $false
    $exitCode = $null
    $recordedReturn = $null
    $matchesReturn = $false
    if ($script:launcher) {
        $script:launcher.Refresh()
        $running = -not $script:launcher.HasExited
        if (-not $running) {
            $exitCode = $script:launcher.ExitCode
            if ($script:activeReHooks -and (Test-Path "$runtime\re_hooks.log")) {
                Copy-Item "$runtime\re_hooks.log" "$exchange\re_hooks.log" -Force
            }
            if ((Test-Path "$runtime\compatibility.log")) {
                Copy-Item "$runtime\compatibility.log" "$exchange\compatibility.log" -Force
                $events = Get-Content "$exchange\compatibility.log" -Raw
                if ($null -ne $exitCode -and $events -match 'Original application returned HICON=0x([0-9A-Fa-f]{8})') {
                    $recordedReturn = [Convert]::ToUInt32($Matches[1], 16)
                    $exitUnsigned = [BitConverter]::ToUInt32([BitConverter]::GetBytes([int]$exitCode), 0)
                    $matchesReturn = $recordedReturn -eq $exitUnsigned
                }
            }
        }
    }
    Write-Json "$exchange\worker.json" @{
        session = $session; heartbeat = [DateTime]::UtcNow.ToString('o')
        state = $script:state; workerId = $PID; guest = $env:COMPUTERNAME
        gameId = $script:gameId; running = $running; launcherExitCode = $exitCode
        recordedApplicationReturn = $recordedReturn; exitMatchesRecordedApplicationReturn = $matchesReturn
        expires = $deadline.ToString('o'); inputScope = 'sandbox-guest-only'
        generation = $workerGeneration
    }
}

function Stop-Game {
    if ($script:launcher) {
        $script:launcher.Refresh()
        if (-not $script:launcher.HasExited) {
            # Closing this launcher closes its job and only its project-owned child.
            Stop-Process -Id $script:launcher.Id -Force
        }
    }
}

function Invoke-Desktop {
    param([string[]]$DesktopArguments, [bool]$RequireGame = $true)
    if ($RequireGame) {
        if (-not $script:gameId) { throw 'No project-owned game has been launched.' }
        $game = Get-Process -Id $script:gameId -ErrorAction Stop
        if ($game.Path -ne "$runtime\dkreign.exe") { throw 'Game identity/path mismatch.' }
    }
    $arguments = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
        'C:\DarkReignRE\Source\Tools\desktop.ps1', '-ProcessId', $script:gameId) + $DesktopArguments
    $start = New-Object System.Diagnostics.ProcessStartInfo
    $start.FileName = "$env:WINDIR\System32\WindowsPowerShell\v1.0\powershell.exe"
    $start.Arguments = $arguments -join ' '
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $helper = New-Object System.Diagnostics.Process
    $helper.StartInfo = $start
    if (-not $helper.Start()) { throw 'Could not start guest desktop helper.' }
    $outputTask = $helper.StandardOutput.ReadToEndAsync()
    $errorTask = $helper.StandardError.ReadToEndAsync()
    if (-not $helper.WaitForExit(10000)) {
        $helper.Kill()
        throw 'Guest desktop helper timed out.'
    }
    $output = $outputTask.GetAwaiter().GetResult()
    $errorText = $errorTask.GetAwaiter().GetResult()
    $output | Set-Content "$exchange\desktop.log"
    $errorText | Set-Content "$exchange\desktop-error.log"
    if ($helper.ExitCode -ne 0) { throw "Guest desktop helper exit $($helper.ExitCode): $errorText" }
    return $output
}

try {
    Update-Worker
    New-Item -ItemType Directory -Force $runtime, $bin | Out-Null
    # A real interactive guest desktop is required before any game process.
    $probe = Invoke-Desktop -DesktopArguments @('-Action', 'Probe') -RequireGame $false
    $probe | Set-Content "$exchange\probe.json"
    $state = 'ready'
    Update-Worker
    $lastHeartbeat = [DateTime]::MinValue
    while ([DateTime]::UtcNow -lt $deadline) {
        if (([DateTime]::UtcNow - $lastHeartbeat).TotalSeconds -ge 3) {
            Update-Worker
            $lastHeartbeat = [DateTime]::UtcNow
        }
        $requestPath = "$exchange\request.json"
        if (-not (Test-Path $requestPath)) { Start-Sleep -Milliseconds 200; continue }
        $request = $null
        $requestAction = $null
        $result = @{ id = $null; session = $session; ok = $false; error = $null }
        try {
            $request = Get-Content $requestPath -Raw | ConvertFrom-Json
            if ($null -eq $request -or $request.GetType() -ne [System.Management.Automation.PSCustomObject]) {
                throw 'Request root must be a JSON object; no dispatch.'
            }
            $result.id = $request.id
            $requestAction = $request.action
            if ($request.session -ne $session) { throw 'Stale request session.' }
            if ($request.generation -and $request.generation -ne $workerGeneration) { throw 'Stale worker-generation request.' }
            $fence=Get-Content "$exchange\session.json" -Raw | ConvertFrom-Json
            if($fence.session -cne $session -or ($fence.generation -and $fence.generation -cne $workerGeneration)){throw 'Worker generation fence changed; no dispatch.'}
            switch ($request.action) {
                'launch' {
                    if ($launcher -and -not $launcher.HasExited) { throw 'A project game is already running.' }
                    $allowed = 'id', 'session', 'generation', 'action', 'mode', 'timeout', 'compatibility', 're_hooks'
                    if ($request.PSObject.Properties.Name | Where-Object { $_ -notin $allowed }) {
                        throw 'Unsupported comparison launch option.'
                    }
                    if ($request.PSObject.Properties['re_hooks'] -and $request.re_hooks -isnot [bool]) {
                        throw 'The RE hooks option must be a Boolean.'
                    }
                    $reArgument = ''
                    if ($request.re_hooks) {
                        if ($request.mode -ne 'hybrid') {
                            throw 'Native RE hooks require a hybrid launch.'
                        }
                        $reArgument = ' --re-hooks'
                        [IO.File]::Delete("$runtime\re_hooks.log")
                        [IO.File]::Delete("$exchange\re_hooks.log")
                    }
                    if ($request.mode -notin @('baseline', 'hybrid')) { throw 'Unknown launch mode.' }
                    $seconds = [int]$request.timeout
                    if ($seconds -lt 1 -or $seconds -gt 1200) { throw 'Launch timeout must be 1..1200.' }
                    $gameId = 0
                    Set-Content -Encoding UTF8 "$exchange\interaction.jsonl" ''
                    Record-Interaction @{ event = 'launch'; mode = $request.mode; input = $false }
                    Remove-Item "$runtime\compatibility.log" -Force -ErrorAction SilentlyContinue
                    $compatibility = [string]$request.compatibility
                    if ($compatibility -notin @('none', 'cnc-ddraw')) { throw 'Unsupported compatibility profile.' }
                    # Stage the original only for comparison launches. Native
                    # Sandbox runs never copy it from the read-only mapping.
                    if (-not (Test-Path "$runtime\dkreign.exe")) {
                        Copy-Item 'C:\DarkReignRE\Source\Game\*' $runtime -Recurse -Force
                    }
                    Copy-Item 'C:\DarkReignRE\Source\Bin\darkreign-launcher.exe' $bin -Force
                    if ($request.mode -eq 'hybrid' -or $compatibility -eq 'cnc-ddraw') {
                        Copy-Item 'C:\DarkReignRE\Source\Bin\darkreign-hybrid.dll' $runtime -Force
                    }
                    $wrapperArgument = if ($compatibility -eq 'cnc-ddraw') { ' --cnc-ddraw' } else { '' }
                    $launcher = Start-Process "$bin\darkreign-launcher.exe" -PassThru -WindowStyle Hidden `
                        -ArgumentList "--runtime $runtime --$($request.mode) --timeout $seconds$wrapperArgument$reArgument" `
                        -RedirectStandardOutput $stdout -RedirectStandardError $stderr
                    $activeReHooks = $reArgument -ne ''
                    # Keep the handle open so .NET can retrieve the exit code after termination.
                    $null = $launcher.Handle
                    $launchDeadline = [DateTime]::UtcNow.AddSeconds(15)
                    do {
                        Start-Sleep -Milliseconds 100
                        Update-Worker
                    } while (-not $gameId -and -not $launcher.HasExited -and [DateTime]::UtcNow -lt $launchDeadline)
                    if (-not $gameId) { throw 'No game PID was reported; inspect guest launch logs.' }
                    $result.mode = $request.mode
                    $result.gameId = $gameId
                    $result.focus = (Invoke-Desktop -DesktopArguments @('-Action', 'Focus')) | ConvertFrom-Json
                    Record-Interaction @{ event = 'focus'; gameId = $gameId; result = $result.focus }
                }
                'focus' {
                    $result.focus = (Invoke-Desktop -DesktopArguments @('-Action', 'Focus')) | ConvertFrom-Json
                    Record-Interaction @{ event = 'focus'; gameId = $gameId; result = $result.focus }
                }
                'capture' {
                    $captureAction = if ($request.desktop) { 'CaptureDesktop' } else { 'Capture' }
                    Invoke-Desktop -DesktopArguments @('-Action', $captureAction, '-Output', "$exchange\screenshot.png") `
                        -RequireGame (-not $request.desktop) | Out-Null
                    $result.screenshot = 'artifacts/sandbox/current/exchange/screenshot.png'
                    if (-not $request.desktop) {
                        $result.sha256 = (Get-FileHash "$exchange\screenshot.png" -Algorithm SHA256).Hash
                        $captureRecord = @{ event = 'capture'; gameId = $gameId; sha256 = $result.sha256; input = $false }
                        Record-Interaction $captureRecord
                    }
                }
                'probe' {
                    $result.desktop = (Invoke-Desktop -DesktopArguments @('-Action', 'Probe') -RequireGame $false) | ConvertFrom-Json
                }
                'inspect' {
                    $result.windows = Invoke-Desktop @('-Action', 'Inspect')
                    if ($gameId) {
                        $helper = Start-Process "$env:WINDIR\SysWOW64\WindowsPowerShell\v1.0\powershell.exe" `
                            -PassThru -WindowStyle Hidden -ArgumentList @('-NoProfile', '-Command',
                            "(Get-Process -Id $gameId).Modules | Select-Object ModuleName,FileName | ConvertTo-Json | Set-Content $exchange\modules.json")
                        $null = $helper.Handle
                        if (-not $helper.WaitForExit(5000)) { Stop-Process -Id $helper.Id -Force; throw 'Module inspection timed out.' }
                        if ($helper.ExitCode -ne 0) { throw 'Module inspection failed.' }
                    }
                }
                'key' {
                    $keys = @{ escape = 27; enter = 13; space = 32; tab = 9; pause = 19 }
                    if (-not $keys.ContainsKey([string]$request.key)) { throw 'Unsupported key.' }
                    $arguments = @('-Action', 'Key', '-KeyCode', $keys[[string]$request.key])
                    if ($request.window_messages) { $arguments += '-WindowMessages' }
                    $result.input = (Invoke-Desktop $arguments) | ConvertFrom-Json
                    Record-Interaction @{ event = 'key'; gameId = $gameId; result = $result.input }
                }
                { $_ -in @('click', 'move') } {
                    if ($request.action -eq 'click' -and $request.reviewed -ne $true) { throw 'Mouse clicks require visual review; Space is the intro skip.' }
                    $x = [int]$request.x; $y = [int]$request.y
                    if ([Math]::Abs([long]$x) -gt 4096 -or [Math]::Abs([long]$y) -gt 4096) { throw 'Pointer input out of bounds.' }
                    if ($request.relative -and $request.window_messages) { throw 'Relative and window-message modes are exclusive.' }
                    $pointerAction = if ($request.action -eq 'click') { 'Click' } else { 'Move' }
                    $arguments = @('-Action', $pointerAction, '-X', $x, '-Y', $y)
                    if ($request.relative) { $arguments += '-Relative' }
                    if ($request.action -eq 'click' -and $request.button) {
                        if ($request.button -notin @('left','right')) { throw 'Unsupported guest mouse button.' }
                        $arguments += @('-Button', [string]$request.button)
                    }
                    if ($request.window_messages) { $arguments += '-WindowMessages' }
                    if ($request.reviewed -eq $true) { $arguments += '-Reviewed' }
                    $result.input = (Invoke-Desktop $arguments) | ConvertFrom-Json
                    Record-Interaction @{ event = $request.action; gameId = $gameId; result = $result.input }
                }
                'menu-action' {
                    if ($request.reviewed -ne $true -or $request.target -notin @('quit', 'credits', 'previous', 'darker', 'brighter')) {
                        throw 'Choose a supported menu target after visual review; no Construction Kit action exists.'
                    }
                    $result.input = (Invoke-Desktop @('-Action', 'MenuAction', '-Target', $request.target, '-Reviewed')) | ConvertFrom-Json
                    Record-Interaction @{ event = 'menu-action'; target = $request.target;
                        gameId = $gameId; result = $result.input }
                }
                'place' {
                    $width = [int]$request.width; $height = [int]$request.height
                    if ($width -lt 320 -or $width -gt 1920 -or $height -lt 200 -or $height -gt 1080) {
                        throw 'Guest window size outside supported bounds.'
                    }
                    $result.placement = Invoke-Desktop -DesktopArguments @('-Action', 'Place', '-Width', $width, '-Height', $height)
                }
                'stop' { Stop-Game; $result.forced = $true }
                'shutdown' { Stop-Game; $state = 'stopped' }
                default { throw 'Unsupported guest action.' }
            }
            $result.ok = $true
        } catch {
            $result.error = $_.Exception.Message
            # A helper can fail after a partial focus/movement operation. Never
            # label every error as proof that no input occurred; retain its error.
            Record-Interaction @{ event = 'refused-or-incomplete'; action = $requestAction; error = $result.error }
        }
        Remove-Item $requestPath -Force
        Write-Json "$exchange\result.json" $result
        Update-Worker
        if ($state -eq 'stopped') { break }
    }
} catch {
    $state = 'failed'
    $_ | Out-String | Set-Content "$exchange\worker-error.log"
} finally {
    try {
        Stop-Game
        if ($state -ne 'failed') { $state = 'stopped' }
        Update-Worker
    } finally {$workerLease.Dispose()}
}
