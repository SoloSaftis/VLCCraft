# SPDX-License-Identifier: LGPL-2.1-or-later
# Use LLVM-MinGW to compile the exact shader embedded in the renderer.
param([string]$Compiler = 'x86_64-w64-mingw32-clang++.exe')
$ErrorActionPreference = 'Stop'
$source = Resolve-Path "$PSScriptRoot/../../modules/video_output/win32"
$temp = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString()))
try {
    & $Compiler "-I$source" "-I$temp" -O2 -static "$PSScriptRoot/test_shader.cpp" -o "$temp/test.exe" -ld3d11 -ld3dcompiler
    if ($LASTEXITCODE) { throw "Test compilation failed ($LASTEXITCODE)" }
    & "$temp/test.exe"
    if ($LASTEXITCODE) { throw "Shader test failed ($LASTEXITCODE)" }
} finally {
    Remove-Item -LiteralPath "$temp/test.exe" -ErrorAction SilentlyContinue
    [IO.Directory]::Delete($temp.FullName)
}
