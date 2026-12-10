<#
.SYNOPSIS
    检查引擎每个 src/*.cpp 能否单独通过编译（头文件自包含门禁）。

.DESCRIPTION
    读取 compile_commands.json 中的真实编译参数，把每个源文件单独送进 cl.exe /Zs
    （只做语法与语义检查，不产出 obj），逐文件报告结果。

.PARAMETER BuildDir
    包含 compile_commands.json 的构建目录。默认依次尝试 cmake-build-debug、
    cmake-build-release、build。

.PARAMETER IncludeMac
    同时检查 macOS 专用源文件（默认跳过）。

.PARAMETER KeepLogs
    保留每个失败文件的完整编译输出到 $env:TEMP 下。

.EXAMPLE
    pwsh tests/standalone-compile/check-standalone.ps1 -BuildDir cmake-build-release
#>
[CmdletBinding()]
param(
    [string]$BuildDir,
    [switch]$IncludeMac,
    [switch]$KeepLogs,
    [switch]$SkipTuCoverage
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$srcDir = Join-Path $repoRoot 'src'

function Fail-Env([string]$msg) {
    Write-Host "[环境] $msg" -ForegroundColor Red
    exit 2
}

# ---------------------------------------------------------------- 定位 vcvars
function Import-MsvcEnvironment {
    if (Get-Command cl.exe -ErrorAction SilentlyContinue) { return }

    $candidates = @()
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path -LiteralPath $vswhere) {
        $installPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if ($installPath) {
            $candidates += (Join-Path $installPath 'VC\Auxiliary\Build\vcvars64.bat')
        }
    }
    $candidates += Get-ChildItem -Path 'C:\Program Files\Microsoft Visual Studio\*\*\VC\Auxiliary\Build\vcvars64.bat' -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -ExpandProperty FullName
    $vcvars = $candidates | Where-Object { $_ -and (Test-Path -LiteralPath $_) } | Select-Object -First 1

    if (-not $vcvars) { Fail-Env "找不到 vcvars64.bat，请从已初始化 MSVC 环境的终端运行，或安装 Visual Studio C++ 工作负载。" }

    cmd /c "call `"$vcvars`" >nul 2>&1 && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path ('env:' + $matches[1]) -Value $matches[2] }
    }
    if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) { Fail-Env "vcvars 已调用但仍找不到 cl.exe。" }
}

# ------------------------------------------------------- 从 compile_commands 取参数
function Split-CommandLine([string]$command) {
    $tokens = @()
    $cur = New-Object System.Text.StringBuilder
    $inQuote = $false
    foreach ($ch in $command.ToCharArray()) {
        if ($ch -eq '"') { $inQuote = -not $inQuote; continue }
        if (-not $inQuote -and [char]::IsWhiteSpace($ch)) {
            if ($cur.Length -gt 0) { $tokens += $cur.ToString(); $cur.Clear() | Out-Null }
            continue
        }
        [void]$cur.Append($ch)
    }
    if ($cur.Length -gt 0) { $tokens += $cur.ToString() }
    return $tokens
}

function Get-CompileArguments {
    $dirs = if ($BuildDir) { @($BuildDir) } else { @('cmake-build-debug', 'cmake-build-release', 'build') }
    foreach ($d in $dirs) {
        $cc = Join-Path (Join-Path $repoRoot $d) 'compile_commands.json'
        if (-not (Test-Path -LiteralPath $cc)) { continue }
        $entries = Get-Content -LiteralPath $cc -Raw | ConvertFrom-Json
        $entry = $entries | Where-Object { ($_.file -replace '\\', '/') -match '/src/(xx|tu_[a-z]+)\.cpp$' } | Select-Object -First 1
        if (-not $entry) { continue }

        $raw = if ($entry.arguments) { @($entry.arguments) } else { Split-CommandLine $entry.command }
        $compiler = $raw[0]
        $core = @()
        foreach ($a in ($raw | Select-Object -Skip 1)) {
            if ($a -match '^[-/](Fo|Fd)') { continue }
            if ($a -match '^[-/]c$') { continue }
            if ($a -match '^[-/](GL|MP|FS|showIncludes|Zs)$') { continue }
            if ($a -match '\.cpp$' -or $a -match '\.c$') { continue }
            $core += $a
        }
        Write-Host "[参数] 来自 $cc" -ForegroundColor DarkGray
        return @{ Compiler = $compiler; Core = $core }
    }

    # 兜底：与 CMakeLists.txt 中的 include 目录保持一致
    Write-Host "[参数] 未找到 compile_commands.json，使用脚本内置参数" -ForegroundColor Yellow
    $includes = @('include', 'deps', 'stb', 'zstd\lib', 'lmdb\libraries\liblmdb',
        'spine-runtimes-cpp-38\include', 'box2d\include', 'box2d\src', 'enkiTS\src',
        'soloud\include', 'ogg\include', 'opus\include', 'opusfile\include')
    $core = @('-DENKITS_TASK_PRIORITIES_NUM=3', '-DUNICODE', '-D_UNICODE', '/DWIN32', '/D_WINDOWS',
        '/EHsc', '/MD', '-std:c++latest', '/utf-8', '/fp:fast', '/bigobj', '/Zc:preprocessor', '/nologo')
    foreach ($i in $includes) { $core += ('-I' + (Join-Path $repoRoot $i)) }
    return @{ Compiler = 'cl.exe'; Core = $core }
}

# --------------------------------------------------- 校验 TU 聚合文件的完整性
function Test-TuCoverage {
    $aggregators = @(Get-ChildItem -LiteralPath $srcDir -Filter *.cpp |
        Where-Object { $_.Name -eq 'xx.cpp' -or $_.Name -like 'tu_*.cpp' })
    $expected = @(Get-ChildItem -LiteralPath $srcDir -Filter *.cpp |
        Where-Object { $_.Name -ne 'xx.cpp' -and $_.Name -notlike 'tu_*.cpp' -and $_.Name -notlike '*_mac.cpp' } |
        Sort-Object Name | Select-Object -ExpandProperty Name)

    if ($aggregators.Count -eq 0) { Fail-Env "找不到 xx.cpp / tu_*.cpp 聚合文件。" }

    $ok = $true
    $union = @()
    foreach ($agg in $aggregators) {
        $members = @(Select-String -LiteralPath $agg.FullName -Pattern '^#include "(.+)\.cpp"' |
            ForEach-Object { $_.Matches[0].Groups[1].Value + '.cpp' })
        $dups = @($members | Group-Object | Where-Object Count -gt 1 | ForEach-Object Name)
        $extra = @($members | Where-Object { $expected -notcontains $_ })

        if ($agg.Name -eq 'xx.cpp') {
            # The single-unit build must still see every engine source.
            $problems = $dups + $extra + @($expected | Where-Object { $members -notcontains $_ })
            if ($problems.Count -eq 0) {
                Write-Host ("  [覆盖] OK   {0}  ({1} 个文件)" -f $agg.Name, $members.Count) -ForegroundColor Green
            }
            else {
                $ok = $false
                Write-Host ("  [覆盖] FAIL {0}：与 src 下的源文件清单不一致" -f $agg.Name) -ForegroundColor Red
                if ($dups.Count) { Write-Host ('        重复: ' + ($dups -join ', ')) -ForegroundColor DarkYellow }
                $miss = @($expected | Where-Object { $members -notcontains $_ })
                if ($miss.Count) { Write-Host ('        缺失: ' + ($miss -join ', ')) -ForegroundColor DarkYellow }
                if ($extra.Count) { Write-Host ('        多余: ' + ($extra -join ', ')) -ForegroundColor DarkYellow }
            }
        }
        else {
            # Each tu_*.cpp contributes a slice; duplicates and unknown files are local errors.
            if ($dups.Count -eq 0 -and $extra.Count -eq 0) {
                Write-Host ("  [覆盖] OK   {0}  ({1} 个文件)" -f $agg.Name, $members.Count) -ForegroundColor Green
            }
            else {
                $ok = $false
                Write-Host ("  [覆盖] FAIL {0}" -f $agg.Name) -ForegroundColor Red
                if ($dups.Count) { Write-Host ('        重复: ' + ($dups -join ', ')) -ForegroundColor DarkYellow }
                if ($extra.Count) { Write-Host ('        多余: ' + ($extra -join ', ')) -ForegroundColor DarkYellow }
            }
            $union += $members
        }
    }

    # Union of the layered units must cover every engine source exactly once.
    $unionDups = @($union | Group-Object | Where-Object Count -gt 1 | ForEach-Object Name)
    $unionMissing = @($expected | Where-Object { $union -notcontains $_ })
    if ($unionDups.Count -eq 0 -and $unionMissing.Count -eq 0) {
        Write-Host ("  [覆盖] OK   tu_* 合集 = {0} 个源文件，无遗漏无重复" -f $union.Count) -ForegroundColor Green
    }
    else {
        $ok = $false
        Write-Host "  [覆盖] FAIL tu_* 合集与 src 不一致" -ForegroundColor Red
        if ($unionDups.Count) { Write-Host ('        跨 TU 重复: ' + ($unionDups -join ', ')) -ForegroundColor DarkYellow }
        if ($unionMissing.Count) { Write-Host ('        未被任何 TU 包含: ' + ($unionMissing -join ', ')) -ForegroundColor DarkYellow }
    }
    return $ok
}

# ------------------------------------------------------------------- 主流程
Import-MsvcEnvironment
$cfg = Get-CompileArguments

if (-not $SkipTuCoverage) {
    Write-Host "校验 TU 聚合文件覆盖（xx.cpp 与每个 tu_*.cpp 必须恰好包含全部引擎源文件）`n" -ForegroundColor Cyan
    if (-not (Test-TuCoverage)) {
        Write-Host "`n聚合文件与 src 下的源文件不一致，先修正 tu_*.cpp 再继续。" -ForegroundColor Red
        exit 1
    }
    Write-Host ''
}

$files = Get-ChildItem -LiteralPath $srcDir -Filter *.cpp | Where-Object {
    # xx.cpp and the tu_*.cpp aggregators only include other .cpp files; their members are checked instead.
    $_.Name -ne 'xx.cpp' -and $_.Name -notlike 'tu_*.cpp' -and ($IncludeMac -or $_.Name -notlike '*_mac.cpp')
}
if ($files.Count -eq 0) { Fail-Env "src 下没有找到待检查的 .cpp 文件。" }

Write-Host "检查 $($files.Count) 个源文件（$repoRoot）`n" -ForegroundColor Cyan

$failed = @()
$index = 0
foreach ($f in $files) {
    $index++
    $log = Join-Path $env:TEMP ("xx_sc_" + $f.BaseName + ".log")
    $output = & $cfg.Compiler @($cfg.Core) '/Zs' $f.FullName 2>&1 | Out-String
    $output | Set-Content -LiteralPath $log -Encoding UTF8

    $errors = ($output -split "`n") | Where-Object { $_ -match ': error ' }
    if ($errors.Count -eq 0) {
        Write-Host ("  [{0,2}/{1}] OK   {2}" -f $index, $files.Count, $f.Name) -ForegroundColor Green
        if (-not $KeepLogs) { Remove-Item -LiteralPath $log -Force -ErrorAction SilentlyContinue }
    }
    else {
        Write-Host ("  [{0,2}/{1}] FAIL {2}  ({3} 处错误)" -f $index, $files.Count, $f.Name, $errors.Count) -ForegroundColor Red
        $errors | Select-Object -First 2 | ForEach-Object { Write-Host ('        ' + $_.Trim()) -ForegroundColor DarkYellow }
        if ($KeepLogs) { Write-Host "        完整输出: $log" -ForegroundColor DarkGray }
        else { Remove-Item -LiteralPath $log -Force -ErrorAction SilentlyContinue }
        $failed += $f.Name
    }
}

Write-Host ''
if ($failed.Count -eq 0) {
    Write-Host "全部通过：$($files.Count)/$($files.Count) 个源文件可独立编译。" -ForegroundColor Green
    exit 0
}
Write-Host "失败 $($failed.Count) 个：$($failed -join ', ')" -ForegroundColor Red
Write-Host "修法见 tests/standalone-compile/README.md" -ForegroundColor Yellow
exit 1