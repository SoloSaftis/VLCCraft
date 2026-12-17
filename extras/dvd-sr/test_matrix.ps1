# SPDX-License-Identifier: LGPL-2.1-or-later
# Windows Intel GPU test. Neither device selection nor fallback is mocked.
param(
    [Parameter(Mandatory)][string]$OpenCLInclude,
    [string]$Compiler = 'x86_64-w64-mingw32-clang++.exe'
)
$ErrorActionPreference = 'Stop'
$source = Resolve-Path "$PSScriptRoot/../../modules/video_output/win32"
$headers = Resolve-Path $OpenCLInclude
if (!(Test-Path "$headers/CL/cl_d3d11.h")) { throw 'Missing Khronos D3D11 declarations' }
$temp = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid().ToString()))
$files = @('reference.exe','matrix.exe','input.y','matrix.f32','reference.f32')
try {
    foreach ($build in 'reference','matrix') {
        $flags = @("-I$source",'-O2','-static')
        if ($build -eq 'matrix') { $flags += "-I$headers" }
        & $Compiler @flags "$PSScriptRoot/test_shader.cpp" -o "$temp/$build.exe" -ld3d11 -ld3dcompiler
        if ($LASTEXITCODE) { throw "Compilation failed for $build" }
    }
    Add-Type -TypeDefinition @"
using System;
using System.IO;
public static class LiveActionComparison {
    public static void Verify(string path, int pixels) {
        byte[] reference = File.ReadAllBytes(Path.Combine(path, "reference.f32"));
        byte[] matrix = File.ReadAllBytes(Path.Combine(path, "matrix.f32"));
        if (reference.Length != pixels * 16 || reference.Length != matrix.Length)
            throw new InvalidDataException("Unexpected output dimensions");
        double sum = 0, peak = 0;
        for (int i=0; i<reference.Length; i+=4) {
            double d = Math.Abs(BitConverter.ToSingle(reference,i)-BitConverter.ToSingle(matrix,i));
            sum += d;
            peak = Math.Max(peak,d);
        }
        double mean = sum/(pixels*4);
        Console.WriteLine("Mean absolute error {0:G5}, peak {1:G5}", mean, peak);
        if (!(mean < 0.00025 && peak < 1.0/255))
            throw new InvalidDataException("Excessive deviation from D3D11 Quality");
    }
}
"@
    foreach ($layout in 'tail','nv12','720p') {
        $pixels = switch ($layout) { 'tail' { 720*82 } 'nv12' { 720*576 } '720p' { 1280*720 } }
        $luma = [byte[]]::new($pixels)
        [Random]::new(42).NextBytes($luma)
        [IO.File]::WriteAllBytes("$temp/input.y",$luma)
        foreach ($build in 'reference','matrix') {
            $log = & "$temp/$build.exe" "$temp/input.y" "$temp/$build.f32" quality $layout
            if ($LASTEXITCODE) { throw "GPU test failed for $build $layout ($LASTEXITCODE)" }
            $log
            $expected = if ($build -eq 'matrix') { 'Quality Intel XMX active' } else { 'Quality active' }
            if (($log -join ' ') -notmatch $expected) { throw "Unexpected backend for $build $layout" }
        }
        [LiveActionComparison]::Verify($temp.FullName, $pixels)
    }
} finally {
    foreach ($name in $files) {
        Remove-Item -LiteralPath (Join-Path $temp $name) -ErrorAction SilentlyContinue
    }
    [IO.Directory]::Delete($temp.FullName)
}
