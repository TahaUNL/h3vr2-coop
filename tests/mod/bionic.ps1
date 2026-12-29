# Runs this suite with Android's C library on a Linux kernel (WSL, x86-64): the crash handler, the mapped
# journal and the log are system code, and what Windows has instead proves nothing about them. Needs the
# NDK and a WSL distribution; nothing is installed there, the program is one static file.
#
#   .\tests\mod\bionic.ps1 [-Filter Journal] [-Suite mod]
# Other suites were written for MSVC: -Loose ignores warnings, -Without leaves test files out.
#   .\tests\mod\bionic.ps1 -Suite net -Loose -Without allocation_tests.cpp
param([string]$Filter = '', [string]$Suite = 'mod', [string[]]$Without = @(), [switch]$Loose, [string]$Ndk, [int]$Jobs = 3)
$ErrorActionPreference = 'Stop'
$Without = @($Without | ForEach-Object { $_ -split ',' })
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $root 'tools\build-common.ps1')
try {
    $clang = Join-Path (Get-NdkBin $Ndk $root) 'clang++.exe'
    $out = Join-Path $root "build\bionic\$Suite"
    $sources = @(Get-ChildItem (Join-Path $root "tests\$Suite") -Filter *.cpp | Where-Object Name -NotIn $Without | ForEach-Object FullName) + (Join-Path $root 'tests\main.cpp')
    $left = @(); $defines = @()
    foreach ($line in Get-Content (Join-Path $root "tests\$Suite\suite.txt")) {
        $line = ($line -replace '#.*$', '').Trim()
        if (-not $line -or $line -match '^lib\s') { continue }
        if ($line -match '^define\s+(.+)$') { $defines += "-D$($matches[1])"; continue }
        $path = Join-Path $root $line.TrimStart('-')
        $files = if (Test-Path $path -PathType Leaf) { @((Resolve-Path $path).Path) } else { @(Get-ChildItem $path -Recurse -Filter *.cpp | ForEach-Object FullName) }
        if ($line.StartsWith('-')) { $left += $files } else { $sources += $files }
    }
    $sources = @($sources | Select-Object -Unique | Where-Object { $_ -notin $left })
    $target = '--target=x86_64-linux-android32'
    $flags = @($target, '-std=c++20', '-O1', '-g1', '-fexceptions', '-fno-rtti', "-I$root\src", "-I$root\tests") + $defines + $(if ($Loose) { '-w' } else { '-Wall', '-Wextra', '-Werror', '-Wshadow' })
    $jobList = @($sources | ForEach-Object { New-CompileJob $clang $flags $_ "$out\obj" $root })
    Invoke-Compile $jobList $Jobs
    $list = Join-Path $out 'link.rsp'
    ($jobList.Object | ForEach-Object { '"' + ($_ -replace '\\', '/') + '"' }) | Set-Content $list
    & $clang $target -static "@$list" -o "$out\tests"
    if ($LASTEXITCODE -ne 0) { throw 'the program could not be linked' }
    $there = (wsl.exe wslpath -a ("$out\tests" -replace '\\', '/')).Trim()
    $arguments = if ($Filter) { "--filter $Filter" } else { '' }
    $work = "/tmp/coop-$Suite-tests"
    # The folder stays there; every test empties its own part of it before it begins.
    wsl.exe -e sh -c "mkdir -p $work && cp '$there' $work/tests && chmod +x $work/tests && cd $work && ./tests $arguments"
    if ($LASTEXITCODE -ne 0) { throw "tests failed (exit code $LASTEXITCODE)" }
    Write-Host "BIONIC TESTS OK | $Suite" -ForegroundColor Green
    exit 0
} catch {
    Write-Host "BIONIC TESTS FAILED | $($_.Exception.Message)" -ForegroundColor Red
    exit 1
}
