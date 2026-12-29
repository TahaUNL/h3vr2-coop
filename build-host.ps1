# Builds and runs the host tests with MSVC. Every folder under tests\ is a suite and becomes
# build\host\<suite>\<suite>_tests.exe.
#
#   .\build-host.ps1                     all suites
#   .\build-host.ps1 -Suite net          one suite (or several: -Suite net,il2)
#   .\build-host.ps1 -Suite net -Filter Ack      only tests whose name contains "Ack"
#   .\build-host.ps1 -Suite net -TestArgs '--seeds','300'     passed on to the executable
#   -Checked   unoptimised, checked standard library     -Asan   address sanitizer     -NoRun   build only
#
# A suite is compiled from its own *.cpp files, tests\main.cpp and, by default, src\base and
# src\<suite>. A file tests\<suite>\suite.txt replaces that default; one entry per line:
#   src/base/log.cpp       a source file or a whole folder, relative to the repository
#   -src/il2/hook.cpp      leave this file or folder out again
#   define NAME=1          a preprocessor definition
#   lib ws2_32.lib         a library to link (ws2_32.lib and iphlpapi.lib are always there)
param(
    [string[]]$Suite,
    [string]$Filter = '',
    [string[]]$TestArgs = @(),
    [switch]$Checked,
    [switch]$Asan,
    [switch]$NoRun,
    [int]$Jobs = 3
)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
. (Join-Path $root 'tools\build-common.ps1')

function Get-Sources([string]$Path) {
    $full = Join-Path $root $Path
    if (Test-Path $full -PathType Leaf) { return (Resolve-Path $full).Path }
    if (-not (Test-Path $full)) { throw "no such source: $Path" }
    @(Get-ChildItem $full -Recurse -Filter *.cpp | ForEach-Object FullName)
}

function Build-Suite([string]$Name) {
    $dir = Join-Path $root "tests\$Name"
    $entries = @("src/base")
    if (Test-Path (Join-Path $root "src\$Name")) { $entries += "src/$Name" }
    $list = Join-Path $dir 'suite.txt'
    if (Test-Path $list) { $entries = @(Get-Content $list | ForEach-Object { ($_ -replace '#.*$', '').Trim() } | Where-Object { $_ }) }
    $sources = @(Get-Sources "tests/$Name") + (Join-Path $root 'tests\main.cpp')
    $without = @(); $defines = @(); $libs = @('ws2_32.lib', 'iphlpapi.lib')
    foreach ($e in $entries) {
        if ($e -match '^define\s+(.+)$') { $defines += "/D$($matches[1])" }
        elseif ($e -match '^lib\s+(.+)$') { $libs += $matches[1] }
        elseif ($e.StartsWith('-')) { $without += Get-Sources $e.Substring(1) }
        else { $sources += Get-Sources $e }
    }
    $sources = @($sources | Select-Object -Unique | Where-Object { $_ -notin $without })

    $flavour = 'host' + $(if ($Checked) { '-checked' }) + $(if ($Asan) { '-asan' })
    $out = Join-Path $root "build\$flavour\$Name"
    # 4459: a local name in a template that some file also has as a global one. 4324: padding that alignas asks for.
    $flags = @('/nologo', '/std:c++20', '/permissive-', '/Zc:__cplusplus', '/Zc:preprocessor', '/utf-8', '/W4', '/WX', '/wd4459', '/wd4324', '/EHsc', '/GR-',
               '/fp:precise', '/bigobj', '/Z7', '/DNOMINMAX', '/DWIN32_LEAN_AND_MEAN', '/D_CRT_SECURE_NO_WARNINGS', '/DCOOP_OFF_LIMITS', "/I$root\src", "/I$root\tests")
    $flags += if ($Checked) { '/Od', '/MTd', '/D_DEBUG' } else { '/O2', '/MT' }
    if ($Asan) { $flags += '/fsanitize=address' } elseif ($Checked) { $flags += '/RTC1' }
    $jobList = @($sources | ForEach-Object { New-CompileJob 'cl.exe' ($flags + $defines) $_ "$out\obj" $root })
    Invoke-Compile $jobList $Jobs

    $exe = Join-Path $out "${Name}_tests.exe"
    $objects = @($jobList.Object)
    $linkLine = ($objects + $libs) -join "`n"
    $newest = ($objects | ForEach-Object { [IO.File]::GetLastWriteTimeUtc("$_.cmd") } | Measure-Object -Maximum).Maximum
    $stamp = "$exe.link"
    if (-not (Test-Path $exe) -or -not (Test-Path $stamp) -or [IO.File]::ReadAllText($stamp) -cne $linkLine -or [IO.File]::GetLastWriteTimeUtc($stamp) -lt $newest) {
        Remove-Item $stamp -ErrorAction SilentlyContinue
        $response = Join-Path $out 'link.rsp'
        ($objects + $libs | ForEach-Object { "`"$_`"" }) | Set-Content $response -Encoding utf8BOM   # else link.exe misreads a path with other letters than a to z
        & link.exe /nologo /DEBUG /INCREMENTAL:NO "/OUT:$exe" "@$response" | Where-Object { $_ } | Out-Host
        if ($LASTEXITCODE -ne 0) { throw "link failed ($Name)" }
        [IO.File]::WriteAllText($stamp, $linkLine)
    }
    $exe
}

$all = @(Get-ChildItem (Join-Path $root 'tests') -Directory | Where-Object { Get-ChildItem $_.FullName -Recurse -Filter *.cpp } | ForEach-Object Name)
$names = if ($Suite) { @($Suite | ForEach-Object { $_ -split ',' }) } else { $all }
$results = @()
$bad = $false
try {
    foreach ($n in $names) { if ($n -notin $all) { throw "no suite '$n' (there are: $($all -join ', '))" } }
    Import-Msvc
    Update-Generated $root
} catch { Write-Host "HOST TESTS FAILED: $($_.Exception.Message)" -ForegroundColor Red; exit 1 }
foreach ($n in $names) {
    try {
        Write-Host "[$n]"
        $exe = Build-Suite $n
        if ($NoRun) { $results += "$n built"; continue }
        $arguments = @($TestArgs) + $(if ($Filter) { '--filter', $Filter })
        Push-Location (Split-Path $exe)
        try { & $exe @arguments | Tee-Object -Variable lines | Out-Host } finally { Pop-Location }
        if ($LASTEXITCODE -ne 0) { throw "tests failed (exit code $LASTEXITCODE)" }
        $results += "${n}: $($lines[-1])"
    } catch {
        $bad = $true
        $results += "${n}: $($_.Exception.Message)"
    }
}
if ($bad) { Write-Host "HOST TESTS FAILED | $($results -join ' | ')" -ForegroundColor Red; exit 1 }
Write-Host "HOST TESTS OK | $($results -join ' | ')" -ForegroundColor Green
exit 0
