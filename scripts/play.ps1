# Starts the game. Console output goes to play.log in the project folder.
# (Double-clicking build\JetpackJoyride.exe works too; this just keeps the log.)
param([switch]$Console)   # -Console: also show the log live in this window
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root
$exe = 'build\JetpackJoyride.exe'
if (-not (Test-Path $exe)) { throw 'Not built yet: run scripts\build.ps1' }
if (-not (Test-Path 'game\EBOOT.ELF')) { throw 'Game files not staged: run scripts\prepare_game.ps1' }
$ErrorActionPreference = 'Continue'
if ($Console) { cmd /c "`"$exe`" 2>&1" | Tee-Object play.log }
else          { cmd /c "`"$exe`" > play.log 2>&1" }
Write-Host "Exit code $LASTEXITCODE (log: play.log)"
