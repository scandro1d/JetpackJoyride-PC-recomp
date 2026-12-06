# Dev helper: (re)starts the game in the background with the standard settings
# plus any extra NAME=VALUE pairs, waits, and reports the window title.
#   tools\devrun.ps1 -Wait 30 RSX_LIVE_DRAW=1 PS3_DEBUG=dbg.txt
param([int]$Wait = 30, [Parameter(ValueFromRemainingArguments)][string[]]$Env)
$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root
Get-Process JetpackJoyride -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Milliseconds 500
$env:PS3_TITLE = 'Jetpack Joyride Deluxe'
$env:PS3_VFS_ROOT = "$Root\vfs\bdvd"; $env:PS3_HDD0_ROOT = "$Root\vfs\hdd0"
$env:PS3_HDD1_ROOT = "$Root\vfs\hdd1"; $env:PS3_DEV_FLASH = "$Root\vfs\dev_flash"
$env:SPU_INTERP_UNLIFTED = '1'; $env:SPU_TAILRET = '1'; $env:SPU_HOST_STACK_BIG = '1'
$env:SPU_HOST_DEPTH_MAX = '500000'; $env:SPU_DMA_LAX = '1'
foreach ($kv in $Env) { $k, $v = $kv -split '=', 2; [Environment]::SetEnvironmentVariable($k, $v, 'Process') }
$p = Start-Process build\JetpackJoyride.exe 'game\EBOOT.ELF' -RedirectStandardError play.err.log -RedirectStandardOutput play.out.log -PassThru
Start-Sleep $Wait
if ($p.HasExited) { "EXITED code=$($p.ExitCode)" } else { "running: $((Get-Process -Id $p.Id).MainWindowTitle)" }
