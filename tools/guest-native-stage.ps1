function Stage-NativeRuntime {
    param([Parameter(Mandatory)][string]$Runtime)

    $session = Get-Content -LiteralPath 'C:\DarkReignRE\Exchange\session.json' -Raw | ConvertFrom-Json
    if ($env:USERNAME -ne 'WDAGUtilityAccount' -or $session.mode -ne 'native') {
        throw 'Native staging requires a native project Sandbox.'
    }
    $source = 'C:\DarkReignRE\Source\FutureOfWar'
    $binary = 'C:\DarkReignRE\Source\Bin\dkreign-re.exe'
    $native = Join-Path $Runtime 'dkreign-re.exe'
    if (Test-Path -LiteralPath $Runtime) {
        # Retain settings and saves between launches in the same disposable guest.
        $original = Join-Path $Runtime 'dkreign.exe'
        if ((Get-FileHash -LiteralPath $binary).Hash -ne (Get-FileHash -LiteralPath $native).Hash -or
            !(Test-Path -LiteralPath $original -PathType Leaf) -or
            (Get-FileHash -LiteralPath "$source\dkreign.exe").Hash -ne (Get-FileHash -LiteralPath $original).Hash -or
            (Get-ChildItem -LiteralPath $Runtime -Filter '*.dll' -File)) {
            throw 'Guest native executable or middleware layout changed; prepare a new Sandbox.'
        }
        return
    }

    New-Item -ItemType Directory -Path (Split-Path -Parent $Runtime) -Force | Out-Null
    $temporary = "$Runtime-$([guid]::NewGuid().ToString('N'))"
    New-Item -ItemType Directory -Path $temporary | Out-Null
    try {
        # The host validates the allowlisted contents of these asset directories.
        Copy-Item -LiteralPath "$source\dark" -Destination $temporary -Recurse
        if (Test-Path -LiteralPath "$source\music" -PathType Container) {
            Copy-Item -LiteralPath "$source\music" -Destination $temporary -Recurse
        }
        foreach ($file in @('dkreign.exe', 'TACTICS.CFG')) {
            Copy-Item -LiteralPath "$source\$file" -Destination $temporary
        }
        if (Test-Path -LiteralPath "$source\servers.dat" -PathType Leaf) {
            Copy-Item -LiteralPath "$source\servers.dat" -Destination $temporary
        }
        Copy-Item -LiteralPath $binary -Destination $temporary
        New-Item -ItemType Directory -Path "$temporary\save" | Out-Null
        [IO.Directory]::Move($temporary, $Runtime)
    } finally {
        if (Test-Path -LiteralPath $temporary) { Remove-Item -LiteralPath $temporary -Recurse -Force }
    }
}
