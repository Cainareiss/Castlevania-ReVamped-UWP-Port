[CmdletBinding()]
param(
    [string]$ProjectRoot = (Split-Path -Parent $PSScriptRoot)
)

$ErrorActionPreference = 'Stop'

$projectFile = Join-Path $ProjectRoot 'Castlevania ReVamped Open Source Edition.yyp'
if (-not (Test-Path -LiteralPath $projectFile -PathType Leaf)) {
    throw "GameMaker project file was not found: $projectFile"
}

$gmlFiles = Get-ChildItem -LiteralPath $ProjectRoot -Recurse -File -Filter '*.gml'
$objectGmlFiles = Get-ChildItem -LiteralPath (Join-Path $ProjectRoot 'objects') -Recurse -File -Filter '*.gml'
$hasSecureSave = $false
$hasUwpDisplayGuards = $false

foreach ($gmlFile in $gmlFiles) {
    if (Select-String -LiteralPath $gmlFile.FullName -Pattern 'ds_map_secure_(save|load)' -Quiet) {
        $hasSecureSave = $true
        break
    }
}

foreach ($objectGmlFile in $objectGmlFiles) {
    if (Select-String -LiteralPath $objectGmlFile.FullName -Pattern 'os_uwp.*os_xboxone|os_xboxone.*os_uwp' -Quiet) {
        $hasUwpDisplayGuards = $true
        break
    }
}

$checks = @(
    [pscustomobject]@{ Name = 'GameMaker project'; Pass = (Test-Path -LiteralPath $projectFile -PathType Leaf); Detail = $projectFile },
    [pscustomobject]@{ Name = 'Windows target options'; Pass = (Test-Path -LiteralPath (Join-Path $ProjectRoot 'options\windows\options_windows.yy') -PathType Leaf); Detail = 'options/windows/options_windows.yy' },
    [pscustomobject]@{ Name = 'Xbox input icons'; Pass = (Test-Path -LiteralPath (Join-Path $ProjectRoot 'sprites\sprControls_Xbox\sprControls_Xbox.yy') -PathType Leaf); Detail = 'sprites/sprControls_Xbox' },
    [pscustomobject]@{ Name = 'Secure save usage'; Pass = $hasSecureSave; Detail = 'ds_map_secure_save/load' },
    [pscustomobject]@{ Name = 'UWP display guards'; Pass = $hasUwpDisplayGuards; Detail = 'window operations are guarded' }
)

$checks | Format-Table -AutoSize

if ($checks.Pass -contains $false) {
    throw 'One or more Xbox/UWP source checks failed.'
}

Write-Output 'Source validation passed. Package compilation still requires the GameMaker UWP/Xbox target and signing toolchain.'
