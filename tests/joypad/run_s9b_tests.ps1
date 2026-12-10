<#
.SYNOPSIS
    Build and run the CPU-only S9B geometry regression tests with MSVC.
.EXAMPLE
    powershell -ExecutionPolicy Bypass -File tests/joypad/run_s9b_tests.ps1
#>
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$buildDir = Join-Path $repoRoot 'build\s9b-tests'

if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $vcvars = Get-ChildItem -Path 'C:\Program Files\Microsoft Visual Studio\*\*\VC\Auxiliary\Build\vcvars64.bat' |
        Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
    if (-not $vcvars) { throw 'Cannot find the MSVC x64 toolchain.' }
    cmd.exe /d /c "call `"$vcvars`" >nul 2>&1 && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path ('env:' + $matches[1]) -Value $matches[2] }
    }
    if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
        throw 'MSVC environment initialization failed.'
    }
}

New-Item -ItemType Directory -Path $buildDir -Force | Out-Null
$compileArgs = @('/nologo', '/std:c++latest', '/Zc:preprocessor', '/EHsc', '/utf-8',
    '/W3', '/MD', '/O2', '/Gy', '/bigobj', '/DUNICODE', '/D_UNICODE',
    '/DENKITS_TASK_PRIORITIES_NUM=3')
$includes = @('include', 'deps', 'stb', 'zstd\lib', 'lmdb\libraries\liblmdb',
    'spine-runtimes-cpp-38\include', 'box2d\include', 'enkiTS\src', 'soloud\include',
    'ogg\include', 'opus\include', 'opusfile\include')
foreach ($include in $includes) { $compileArgs += '/I' + (Join-Path $repoRoot $include) }
foreach ($source in @('tests\joypad\s9b_tests.cpp', 'src\xx_frame.cpp', 'src\xx_s9.cpp', 'src\xx_s9b.cpp')) {
    $compileArgs += Join-Path $repoRoot $source
}
# The test source supplies tripwires for unused renderer entry points.
$compileArgs += @('/Fes9b_tests.exe', '/link', '/OPT:REF')
Push-Location $buildDir
try {
    & cl.exe @compileArgs
    if ($LASTEXITCODE -ne 0) { throw "S9B test compilation failed ($LASTEXITCODE)." }
    & (Join-Path $buildDir 's9b_tests.exe')
    if ($LASTEXITCODE -ne 0) { throw "S9B geometry regression failed ($LASTEXITCODE)." }
} finally {
    Pop-Location
}
