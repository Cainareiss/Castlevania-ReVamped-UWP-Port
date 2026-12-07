param(
    [string]$Project = (Join-Path $PWD 'Castlevania ReVamped Open Source Edition.yyp'),
    [string]$RuntimeRoot = '',
    [string]$UserFolder = '',
    [string]$BuildRoot = (Join-Path $PSScriptRoot 'build-vm')
)

$ErrorActionPreference = 'Stop'

if (-not (Test-Path -LiteralPath $Project -PathType Leaf)) {
    throw "GameMaker project not found: $Project"
}

if (-not $RuntimeRoot) {
    $runtimeRoots = @(
        (Join-Path $env:ProgramData 'GameMakerStudio2-LTS2026\Cache\runtimes')
    ) | Where-Object { Test-Path -LiteralPath $_ -PathType Container }
    $runtime = $runtimeRoots | ForEach-Object {
        Get-ChildItem -LiteralPath $_ -Directory -Filter 'runtime-*'
    } | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'bin\igor\windows\x64\Igor.exe') } |
        Sort-Object { [version]($_.Name -replace '^runtime-', '') } -Descending |
        Select-Object -First 1
    if ($null -eq $runtime) {
        throw 'No complete Windows runtime was found. Open GameMaker and let the initial runtime download finish.'
    }
    $RuntimeRoot = $runtime.FullName
}

if (-not (Test-Path -LiteralPath $RuntimeRoot -PathType Container)) {
    throw "GameMaker runtime folder not found: $RuntimeRoot"
}

$igorPath = Join-Path $RuntimeRoot 'bin\igor\windows\x64\Igor.exe'
if (-not (Test-Path -LiteralPath $igorPath -PathType Leaf)) {
    throw "Windows x64 Igor.exe is not installed in $RuntimeRoot. Open GameMaker and let the runtime installation finish."
}

if (-not $UserFolder) {
    $userRoots = @(
        (Join-Path $env:APPDATA 'GameMakerStudio2-LTS2026'),
        (Join-Path $env:APPDATA 'GameMakerStudio2')
    ) | Where-Object { Test-Path -LiteralPath $_ -PathType Container }

    $license = foreach ($root in $userRoots) {
        Get-ChildItem -LiteralPath $root -File -Filter 'licence.plist' -Recurse -ErrorAction SilentlyContinue
    }
    $license = $license | Select-Object -First 1
    if ($null -eq $license) {
        throw 'GameMaker login has not created licence.plist yet. Sign in through the open GameMaker window; do not share account credentials.'
    }
    $UserFolder = $license.DirectoryName
}

if (-not (Test-Path -LiteralPath $UserFolder -PathType Container)) {
    throw "GameMaker user folder not found: $UserFolder"
}

$buildDrive = Get-PSDrive -Name ([IO.Path]::GetPathRoot($BuildRoot).Substring(0, 1)) -ErrorAction Stop
if ($buildDrive.Free -lt 2GB) {
    throw "At least 2 GiB must be free on the build drive. Current free space: $([math]::Round($buildDrive.Free / 1GB, 2)) GiB."
}

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$runRoot = Join-Path $BuildRoot $stamp
$cacheDir = Join-Path $BuildRoot 'cache'
$tempDir = Join-Path $BuildRoot 'temp'
$outputDir = Join-Path $runRoot 'output'
New-Item -ItemType Directory -Force -Path $cacheDir, $tempDir, $outputDir | Out-Null

$oldTemp = $env:TEMP
$oldTmp = $env:TMP
try {
    $env:TEMP = $tempDir
    $env:TMP = $tempDir

    $zipPath = Join-Path $outputDir "CastlevaniaReVamped-WindowsVM-$stamp.zip"
    $outputName = Join-Path $outputDir "CastlevaniaReVamped-WindowsVM-$stamp"
    $arguments = @(
        "/uf=$UserFolder"
        "/rp=$RuntimeRoot"
        "/project=$Project"
        "/cache=$cacheDir"
        "/temp=$tempDir"
        "/of=$outputName"
        "/tf=$zipPath"
        '/runtime=VM'
        '--'
        'Windows'
        'PackageZip'
    )

    Write-Host "GameMaker runtime: $RuntimeRoot"
    Write-Host "Project copy:      $Project"
    Write-Host "Build scratch:     $BuildRoot"
    # Native compiler warnings on stderr are not PowerShell terminating errors.
    # Check Igor's exit code so redirected build logs work in Windows PowerShell.
    $previousErrorAction = $ErrorActionPreference
    try {
        $ErrorActionPreference = 'Continue'
        & $igorPath @arguments
        $igorExitCode = $LASTEXITCODE
    } finally {
        $ErrorActionPreference = $previousErrorAction
    }
    if ($igorExitCode -ne 0) {
        throw "GameMaker Igor failed with exit code $igorExitCode."
    }
    if (-not (Test-Path -LiteralPath $zipPath -PathType Leaf)) {
        throw "GameMaker reported success but the package was not created: $zipPath"
    }

    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $archive = [System.IO.Compression.ZipFile]::OpenRead($zipPath)
    try {
        $entry = $archive.Entries |
            Where-Object { $_.FullName -match '(^|/)data\.win$' } |
            Select-Object -First 1
        if ($null -eq $entry) {
            throw "The GameMaker package contains no data.win: $zipPath"
        }

        $dataWinPath = Join-Path $runRoot 'data.win'
        $sourceStream = $entry.Open()
        try {
            $destinationStream = [IO.File]::Open($dataWinPath, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
            try {
                $sourceStream.CopyTo($destinationStream)
            }
            finally {
                $destinationStream.Dispose()
            }
        }
        finally {
            $sourceStream.Dispose()
        }
    }
    finally {
        $archive.Dispose()
    }

    [pscustomobject]@{
        DataWin = $dataWinPath
        Package = $zipPath
        Bytes = (Get-Item -LiteralPath $dataWinPath).Length
        NextBuildCommand = "`$env:CVR_DATA_WIN = '$dataWinPath'; native\build.cmd"
    } | Format-List
}
finally {
    $env:TEMP = $oldTemp
    $env:TMP = $oldTmp
}
