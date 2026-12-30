param(
    [Parameter(Mandatory=$true)][string]$GameDir,
    [switch]$Restore
)
$ErrorActionPreference='Stop'
$game=(Resolve-Path -LiteralPath $GameDir).Path
$config=Join-Path $game 'em2dx_visuals.ini'
if (!(Test-Path -LiteralPath "$game/DEM2.exe" -PathType Leaf) -or !(Test-Path -LiteralPath $config -PathType Leaf)) {
    throw 'Choose the game folder containing DEM2.exe and em2dx_visuals.ini.'
}
$action='--check'
if ($Restore) {
    & "$PSScriptRoot/tools/Assert-GameClosed.ps1" -GameDir $game
    $action='--restore'
}
& "$PSScriptRoot/tools/em2dx_restore_display.exe" $action $config
if ($LASTEXITCODE -ne 0) { throw 'Display recovery could not complete.' }
if (!$Restore) { Write-Output 'Preview only. Close the game and run again with -Restore to apply.' }
