# Builds everything the port needs from your own copy of the game:
#   1. extracts the base game .pkg, then the 1.02 update .pkg over it
#   2. decrypts EBOOT.BIN (via RPCS3) and jet.pak / sound.pak (with your .rap)
#   3. stages game\EBOOT.ELF and the virtual PS3 drives under vfs\
#   (builder.exe passes the three files and the RPCS3 folder explicitly.)
param(
    [string]$GameFiles = (Join-Path (Split-Path -Parent $PSScriptRoot) 'game files'),
    [string]$Rpcs3     = "$env:USERPROFILE\Downloads\RPCS3",
    [string]$BasePkg   = '',
    [string]$UpdatePkg = '',
    [string]$Rap       = ''
)
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root
function Need($p) { if (-not (Test-Path -LiteralPath $p)) { throw "Missing: $p" } }

$base   = if ($BasePkg)   { $BasePkg }   else { Join-Path $GameFiles 'jetpack_joyride_deluxe.pkg' }
$update = if ($UpdatePkg) { $UpdatePkg } else { Join-Path $GameFiles 'jetpack_joyride_deluxe_102_update.pkg' }
$rap    = if ($Rap)       { $Rap }       else { Join-Path $GameFiles 'jetpack_joyride_deluxe.rap' }
$rpcs3x = Join-Path $Rpcs3 'rpcs3.exe'
Need $base; Need $update; Need $rap; Need $rpcs3x

Write-Host '== 1. Extract base game + 1.02 update' -ForegroundColor Cyan
Remove-Item -Recurse -Force work -ErrorAction SilentlyContinue
python tools\pkg_extract.py $base   work\pkg; if ($LASTEXITCODE) { throw 'base pkg extract failed' }
python tools\pkg_extract.py $update work\pkg; if ($LASTEXITCODE) { throw 'update pkg extract failed' }

Write-Host '== 2. Decrypt' -ForegroundColor Cyan
New-Item -ItemType Directory -Force work\dec | Out-Null
Copy-Item work\pkg\USRDIR\EBOOT.BIN work\dec\
# RPCS3 finds the license in its own dev_hdd0\home\<user>\exdata; put ours there if it is missing.
$exdata = Join-Path $Rpcs3 'dev_hdd0\home\00000001\exdata'
$rapName = 'UP4249-NPUB31615_00-JETPACKJOYRIDE00.rap'
if (-not (Test-Path (Join-Path $exdata $rapName))) {
    New-Item -ItemType Directory -Force $exdata | Out-Null
    Copy-Item $rap (Join-Path $exdata $rapName)
}
& $rpcs3x --no-gui --decrypt "$Root\work\dec\EBOOT.BIN" | Out-Null
Need work\dec\EBOOT.elf
foreach ($f in 'jet', 'sound') {
    python tools\edat_decrypt.py "work\pkg\USRDIR\$f.pak.edat" $rap "work\dec\$f.pak"
    if ($LASTEXITCODE) { throw "$f.pak.edat decrypt failed" }
}

Write-Host '== 3. Stage' -ForegroundColor Cyan
New-Item -ItemType Directory -Force game | Out-Null
Copy-Item work\dec\EBOOT.elf game\EBOOT.ELF -Force
$title = 'vfs\hdd0\game\NPUB31615'
Remove-Item -Recurse -Force vfs -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force "$title\USRDIR\movies", 'vfs\hdd1', 'vfs\bdvd', 'vfs\dev_flash\sys\external' | Out-Null
# The game opens jet.pak.edat / sound.pak.edat. They get the decrypted bytes under the same
# names: the runtime only decrypts files that start with "NPD", so plain data passes through.
Copy-Item work\dec\jet.pak   "$title\USRDIR\jet.pak.edat"
Copy-Item work\dec\sound.pak "$title\USRDIR\sound.pak.edat"
# Coin store removed, GET COINS greyed, title sign text (see the script).
python tools\patch_jet_pak.py "$title\USRDIR\jet.pak.edat"
if ($LASTEXITCODE) { throw 'jet.pak patch failed' }
Copy-Item work\pkg\USRDIR\movies\* "$title\USRDIR\movies\"
Copy-Item work\pkg\PARAM.SFO, work\pkg\ICON0.PNG, work\pkg\PS3LOGO.DAT $title
Copy-Item -Recurse work\pkg\TROPDIR $title
# Firmware: the audio mixer loads the ATRAC decoder from /dev_flash at run time.
foreach ($pic in 'flashATRAC.pic', 'flashMP3.pic') {
    $src = Join-Path $Rpcs3 "dev_flash\sys\external\$pic"
    Need $src
    Copy-Item $src 'vfs\dev_flash\sys\external\'
}
# The settings menu draws in the game's own font and plays its own click sound.
python tools\extract_port_assets.py work\dec\jet.pak work\dec\sound.pak game\port
if ($LASTEXITCODE) { throw 'port asset extraction failed' }
Write-Host "Done. game\EBOOT.ELF and vfs\ are ready." -ForegroundColor Green
