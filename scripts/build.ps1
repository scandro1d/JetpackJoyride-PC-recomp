# Configures (first time) and builds JetpackJoyride.exe with clang-cl + Ninja.
# The compiler writes build\JetpackJoyride.exe; it is then copied to -OutDir
# (default: the project folder, next to game\ and vfs\). For any other folder,
# game\ and vfs\ are copied there too so it runs on its own.
param([int]$Jobs = 12, [string]$Config = 'Release', [string]$OutDir = '')
. "$PSScriptRoot\env.ps1"
Import-VsEnv
Set-Location $Root
if (-not (Test-Path 'build\build.ninja')) {
    cmake -S project -B build -G Ninja "-DCMAKE_BUILD_TYPE=$Config" `
        -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl `
        "-DPS3RECOMP_DIR=$Root\ps3recomp" "-DRECOMP_DIR=$Root\recompiled" "-DSPU_DIR=$Root\project\spu"
    if ($LASTEXITCODE) { throw 'cmake configure failed' }
}
cmake --build build -j $Jobs
if ($LASTEXITCODE) { throw 'build failed' }

$out = if ($OutDir) { [IO.Path]::GetFullPath($OutDir).TrimEnd('\') } else { $Root }
if (-not $out.Contains('\')) { $out += '\' }   # a drive root such as D:
New-Item -ItemType Directory -Force $out | Out-Null
Copy-Item -Force 'build\JetpackJoyride.exe' (Join-Path $out 'JetpackJoyride.exe')
if ($out.TrimEnd('\') -ne $Root.TrimEnd('\')) {
    foreach ($d in 'game', 'vfs') {
        if (-not (Test-Path $d)) { throw "$d\ is missing: run scripts\prepare_game.ps1 first" }
        Write-Host "Copying $d\ to $out"
        robocopy (Join-Path $Root $d) (Join-Path $out $d) /E /NFL /NDL /NJH /NJS /NP | Out-Null
        if ($LASTEXITCODE -ge 8) { throw "copying $d\ failed (robocopy $LASTEXITCODE)" }
    }
    $global:LASTEXITCODE = 0
}
Write-Host "Built: $(Join-Path $out 'JetpackJoyride.exe')" -ForegroundColor Green
