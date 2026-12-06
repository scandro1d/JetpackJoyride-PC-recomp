# Clones ps3recomp at the tested commit and applies this port's patch to it.
$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root
$commit = 'e85647a3'
if (-not (Test-Path ps3recomp\.git)) {
    git clone https://github.com/sp00nznet/ps3recomp.git ps3recomp
    if ($LASTEXITCODE) { throw 'git clone failed' }
}
git -C ps3recomp checkout -q -f $commit
git -C ps3recomp clean -q -fd
git -C ps3recomp apply --whitespace=nowarn "$Root\patches\ps3recomp.patch"
if ($LASTEXITCODE) { throw 'patch did not apply' }
python -m pip install -q -r ps3recomp\requirements.txt
Write-Host "ps3recomp ready at $commit (+ patches\ps3recomp.patch)" -ForegroundColor Green
