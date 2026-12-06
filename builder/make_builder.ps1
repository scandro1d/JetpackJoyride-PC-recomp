# Rebuilds ..\builder.exe from Builder.cs with the C# compiler that ships with
# Windows (.NET Framework 4). builder.ico is made from builder.png if it is
# missing (needs Python with Pillow for that step only).
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
$csc = "$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
if (-not (Test-Path $csc)) { $csc = "$env:WINDIR\Microsoft.NET\Framework\v4.0.30319\csc.exe" }
if (-not (Test-Path $csc)) { throw '.NET Framework 4 C# compiler not found' }
if (-not (Test-Path builder.ico)) {
    python -c "from PIL import Image; Image.open('builder.png').convert('RGBA').save('builder.ico', sizes=[(16,16),(20,20),(24,24),(32,32),(40,40),(48,48),(64,64),(128,128),(256,256)])"
    if ($LASTEXITCODE) { throw 'icon conversion failed' }
}
& $csc /nologo /target:winexe /optimize+ /platform:anycpu "/out:..\builder.exe" /win32icon:builder.ico /win32manifest:builder.manifest `
    /reference:System.Windows.Forms.dll /reference:System.Drawing.dll Builder.cs
if ($LASTEXITCODE) { throw 'compile failed' }
Write-Host 'Built ..\builder.exe' -ForegroundColor Green
