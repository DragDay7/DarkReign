param([ValidateRange(5, 120)][int]$WaitSeconds = 15, [switch]$SkipIntro, [switch]$Interactive,
      [string]$GameArguments)

$ErrorActionPreference = 'Stop'
if ($env:USERNAME -ne 'WDAGUtilityAccount') { throw 'Standalone startup is Sandbox-only.' }
$exchange = 'C:\DarkReignRE\Exchange'
$runtime = 'C:\DarkReignRE\Native\game'
if (Get-Process -Name 'dkreign-re', 'darkreign' -ErrorAction SilentlyContinue) {
    throw 'A standalone process is already running in this Sandbox.'
}
. "$PSScriptRoot\guest-native-stage.ps1"
Stage-NativeRuntime -Runtime $runtime
$native = Join-Path $runtime 'dkreign-re.exe'
$log = Join-Path $runtime 'native-startup.log'
$tacticsLog = Join-Path $runtime 'TACTICS.LOG'
$resultPath = Join-Path $exchange 'native-startup-result.txt'
$screenshotPath = Join-Path $exchange 'native-startup.png'
foreach ($old in $log, $tacticsLog, $resultPath, $screenshotPath,
         (Join-Path $exchange 'native-startup.log'), (Join-Path $exchange 'TACTICS.LOG')) {
    if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old }
}
$env:DARKREIGN_NATIVE_TRACE_STARTUP = '1'
$launch = @{ FilePath = $native; WorkingDirectory = $runtime; PassThru = $true }
if ($GameArguments) { $launch.ArgumentList = $GameArguments }
$process = Start-Process @launch
try {
    if ($SkipIntro) {
        for ($i = 0; $i -lt 20 -and !$process.HasExited; ++$i) {
            if ((Test-Path -LiteralPath $log) -and
                (Select-String -LiteralPath $log -Pattern 'Smacker .* buffer ready' -Quiet)) {
                Start-Sleep -Milliseconds 750
                & 'C:\DarkReignRE\Source\Tools\desktop.ps1' -ProcessId $process.Id -Action Key -KeyCode 32
                break
            }
            Start-Sleep -Milliseconds 250
        }
    }
    $normalExit = $process.WaitForExit($WaitSeconds * 1000)
    $process.Refresh()
    if (!$normalExit) {
        Add-Type -AssemblyName System.Windows.Forms, System.Drawing
        $bounds = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
        $image = New-Object System.Drawing.Bitmap($bounds.Width, $bounds.Height)
        $graphics = [System.Drawing.Graphics]::FromImage($image)
        try {
            $graphics.CopyFromScreen($bounds.Location, [System.Drawing.Point]::Empty, $bounds.Size)
            $image.Save($screenshotPath, [System.Drawing.Imaging.ImageFormat]::Png)
        } finally {
            $graphics.Dispose()
            $image.Dispose()
        }
    }
    @(
        "originalExePresent=$([bool](Test-Path (Join-Path $runtime 'dkreign.exe')))"
        "sha256=$((Get-FileHash -LiteralPath $native).Hash)"
        "pid=$($process.Id)"
        "title=$($process.MainWindowTitle)"
        "exited=$normalExit"
        "exitCode=$(if ($normalExit) { $process.ExitCode })"
    ) | Set-Content -LiteralPath $resultPath -Encoding Ascii
} finally {
    if (!$Interactive -and !$process.HasExited) {
        $process.Kill()
        $null = $process.WaitForExit(5000)
    }
    if (Test-Path $log) { Copy-Item -LiteralPath $log -Destination $exchange -Force }
    if (Test-Path $tacticsLog) { Copy-Item -LiteralPath $tacticsLog -Destination $exchange -Force }
}
