# Dot-sourced by the other scripts: loads the Visual Studio x64 environment
# (clang-cl, cmake, ninja) into this PowerShell session.
$ErrorActionPreference = 'Stop'
$script:Root = Split-Path -Parent $PSScriptRoot

function Import-VsEnv {
    if ($env:JJ_VSENV -eq '1') { return }
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Llvm.Clang -property installationPath
    if (-not $vs) { throw 'Visual Studio with "C++ Clang tools for Windows" not found.' }
    $bat = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    foreach ($l in (cmd /c "`"$bat`" >nul 2>&1 && set")) {
        $i = $l.IndexOf('=')
        if ($i -gt 0) { [Environment]::SetEnvironmentVariable($l.Substring(0, $i), $l.Substring($i + 1), 'Process') }
    }
    foreach ($p in "$vs\VC\Tools\Llvm\x64\bin",
                   "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin",
                   "$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja") {
        if (Test-Path $p) { $env:PATH = "$p;$env:PATH" }
    }
    $env:JJ_VSENV = '1'
}
