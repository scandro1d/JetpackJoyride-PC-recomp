# Loader -> PPU lift -> SPU lift. Writes recompiled\ and project\spu\ (both generated, not committed).
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root
if (-not (Test-Path game\EBOOT.ELF)) { throw 'Run scripts\prepare_game.ps1 first' }
python ps3recomp\tools\ppu_loader.py game\EBOOT.ELF -o analysis\
if ($LASTEXITCODE) { throw 'loader failed' }
python ps3recomp\tools\ppu_lifter.py game\EBOOT.ELF --functions analysis\EBOOT.functions.json `
    --hle-stubs analysis\EBOOT.imports.json --weak --chunks 48 --output recompiled\ `
    --insn-patches patches\insn_patches.json
if ($LASTEXITCODE) { throw 'PPU lift failed' }
# SPU: the MultiStream audio mixer (see tools\spu_lift_codeend.py for why it needs a code end)
Remove-Item -Recurse -Force analysis\spu -ErrorAction SilentlyContinue
python ps3recomp\tools\extract_spu_images.py game\EBOOT.ELF --output analysis\spu\raw
if ($LASTEXITCODE) { throw 'SPU image extract failed' }
New-Item -ItemType Directory -Force analysis\spu\images | Out-Null
Move-Item analysis\spu\raw\spu_0000_at_00A58600.elf analysis\spu\images\multistream.elf
Remove-Item -Recurse -Force project\spu -ErrorAction SilentlyContinue
python ps3recomp\tools\build_spu_workloads.py --images analysis\spu\images --lifted project\spu `
    --out project\spu\spu_workloads.c --constructor --lifter tools\spu_lift_codeend.py
if ($LASTEXITCODE) { throw 'SPU lift failed' }
# The firmware ATRAC decoder the mixer loads at run time (the music); see the script.
python tools\lift_atrac_plugin.py vfs\dev_flash\sys\external\flashATRAC.pic project\spu
if ($LASTEXITCODE) { throw 'ATRAC decoder lift failed' }
Write-Host 'Lift done. Next: scripts\build.ps1' -ForegroundColor Green
