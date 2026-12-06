# build.ps1 - builds bin\dinput8.dll and dist\FW_MouseFix_<version>.zip (needs MSVC x86 + Windows SDK).
#   powershell -NoProfile -ExecutionPolicy Bypass -File build.ps1
param([string]$Version = '1.0')
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$msvc = Get-ChildItem "${env:ProgramFiles(x86)}\Microsoft Visual Studio\*\*\VC\Tools\MSVC\*", "${env:ProgramFiles}\Microsoft Visual Studio\*\*\VC\Tools\MSVC\*" -Directory -ErrorAction SilentlyContinue |
        Where-Object { Test-Path "$($_.FullName)\bin\Hostx86\x86\cl.exe" } | Sort-Object Name | Select-Object -Last 1
if (-not $msvc) { throw "MSVC x86 toolchain (cl.exe) not found" }
$kits = "${env:ProgramFiles(x86)}\Windows Kits\10"
$sdk = Get-ChildItem "$kits\Lib" -Directory | Where-Object { Test-Path "$($_.FullName)\um\x86\kernel32.lib" } |
       Sort-Object Name | Select-Object -Last 1
if (-not $sdk) { throw "Windows SDK with x86 libraries not found" }
$m = $msvc.FullName; $v = $sdk.Name
$env:PATH    = "$m\bin\Hostx86\x86;$env:PATH"
$env:INCLUDE = "$m\include;$kits\Include\$v\ucrt;$kits\Include\$v\um;$kits\Include\$v\shared"
$env:LIB     = "$m\lib\x86;$kits\Lib\$v\ucrt\x86;$kits\Lib\$v\um\x86"
$bin = "$here\bin"; $obj = "$here\obj"
New-Item -ItemType Directory -Force $bin, $obj | Out-Null
& cl.exe /nologo /W3 /O2 /MT /GS /D_CRT_SECURE_NO_WARNINGS /LD "$here\src\fw_mousefix.c" "/Fo$obj\\" "/Fe$bin\dinput8.dll" `
    /link "/DEF:$here\src\fw_mousefix.def" "/IMPLIB:$obj\dinput8.lib" kernel32.lib
if ($LASTEXITCODE) { throw "build failed" }
$dist = "$here\dist\FW_MouseFix_$Version"
if (Test-Path $dist) { Remove-Item -Recurse -Force $dist }
New-Item -ItemType Directory -Force $dist | Out-Null
Copy-Item "$bin\dinput8.dll", "$here\mousefix.ini", "$here\README.md", "$here\LICENSE" $dist
Compress-Archive -Path "$dist\*" -DestinationPath "$dist.zip" -Force
Write-Host "Build OK: $dist.zip"
