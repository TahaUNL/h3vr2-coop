# Builds the mod, build\android\libh3vr2-coop.so (arm64-v8a, API 32), from everything under src\ with
# the NDK's clang, and checks the result. Only what changed is compiled again.
#
#   .\build.ps1              the mod
#   .\build.ps1 -Check       compile only, no library: a quick look at whether the code is right
#   -Only src\il2,src\base   just these files or folders (implies -Check)
#   -Ndk <folder>            default: $env:ANDROID_NDK_ROOT, else ..\tools\android-ndk\android-ndk-r30
param([string]$Ndk, [string[]]$Only, [switch]$Check, [int]$Jobs = 3)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
. (Join-Path $root 'tools\build-common.ps1')

$target = '--target=aarch64-linux-android32'
$flags = Get-ModFlags $root
$hookLibrary = "$root\src\il2\third_party\And64InlineHook"

# The hooking library must be exactly what was reviewed.
function Assert-HookLibrary {
    $known = @{
        'And64InlineHook.cpp'          = '1bcde805aca8ee3b6c8fb25509da152556b96b969b8cbdb68e35f0b4989d8b32'
        'And64InlineHook.hpp'          = '75de282c5d073386ef948ec0f922376053dc71f04a4ab031e4eee37b164ac69b'
        'upstream\And64InlineHook.cpp' = 'd3f96008e82acc3e07584673d0f5a9970b342e1e0c375c7cf3ecf636ea078170'
        'upstream\And64InlineHook.hpp' = 'e56f2c6f4a17f4dbf9c40fc8a869d0812b58c70714ce14dfc2ad038f328e6d99'
        'LICENSE'                      = '64e79a082234d162e8669d49e0fe40cbbe4314db7ac53b358cd0746a841489de'
    }
    foreach ($file in $known.Keys) {
        if ((Get-FileHash (Join-Path $hookLibrary $file) -Algorithm SHA256).Hash -ne $known[$file]) { throw "third_party\And64InlineHook\$file is not the reviewed file" }
    }
}

# What the loader and the headset need from the library. Returns the list of violations.
function Test-Library([string]$File, [string]$Bin, [bool]$EntryPoints) {
    $text = (& "$Bin\llvm-readelf.exe" -h -l -d $File) -join "`n"
    $defined = @(& "$Bin\llvm-nm.exe" -D --defined-only $File | ForEach-Object { ($_ -split '\s+')[-1] } | Where-Object { $_ } | Sort-Object)
    $undefined = @(& "$Bin\llvm-nm.exe" -D --undefined-only $File | ForEach-Object { ($_ -split '\s+')[-1] })
    @($text, '---- exports', $defined, '---- imports', $undefined) | Set-Content "$File.txt"
    if ($text -notmatch 'Machine:\s+AArch64') { 'not an AArch64 library' }
    $needed = [regex]::Matches($text, 'NEEDED\)\s+Shared library: \[([^\]]+)\]') | ForEach-Object { $_.Groups[1].Value }
    $more = $needed | Where-Object { $_ -notin 'liblog.so', 'libdl.so', 'libc.so', 'libm.so' }
    if ($more) { "needs $($more -join ', ')" }
    if ($text -match 'TEXTREL') { 'has text relocations' }
    $align = [regex]::Matches($text, '(?m)^\s+LOAD\s.*\s(0x[0-9a-f]+)\s*$') | ForEach-Object { $_.Groups[1].Value } | Select-Object -Unique
    if (($align -join ',') -ne '0x4000') { "segments aligned to $($align -join ','), not to 16 KB" }
    if ($text -notmatch 'GNU_EH_FRAME') { 'has no unwind table: exceptions of the game could not pass through our frames' }
    $strange = $defined | Where-Object { $_ -notin 'setup', 'load', 'late_load', 'unload' }
    if ($strange) { "exports $($strange -join ', ')" }
    if ($EntryPoints -and ('setup' -notin $defined -or 'late_load' -notin $defined)) { 'does not export setup and late_load' }
}

try {
    $bin = Get-NdkBin $Ndk $root
    $clang = Join-Path $bin 'clang++.exe'
    Assert-HookLibrary
    Update-Generated $root
    $out = Join-Path $root 'build\android'
    $sources = @(Get-ChildItem "$root\src" -Recurse -Filter *.cpp | Where-Object { $_.FullName -notmatch '\\third_party\\|\\src\\gen\\' } | ForEach-Object FullName)
    if ($Only) {
        $Check = $true
        $wanted = @($Only | ForEach-Object { $_ -split ',' } | ForEach-Object { (Resolve-Path (Join-Path $root $_)).Path })
        $sources = @($sources | Where-Object { $s = $_; $wanted | Where-Object { $s -eq $_ -or $s.StartsWith("$_\") } })
        if (-not $sources) { throw "nothing to compile in $($Only -join ', ')" }
    }
    $jobList = @($sources | ForEach-Object { New-CompileJob $clang $flags $_ "$out\obj" $root })
    if (-not $Only) { $jobList += New-HookLibraryJob $clang $flags "$out\obj" $root }
    Invoke-Compile $jobList $Jobs
    if ($Check) { Write-Host "BUILD OK | $($jobList.Count) files compile" -ForegroundColor Green; exit 0 }

    $library = Join-Path $out 'libh3vr2-coop.so'
    $list = Join-Path $out 'link.rsp'
    ($jobList.Object | ForEach-Object { '"' + ($_ -replace '\\', '/') + '"' }) | Set-Content $list
    & $clang $target -shared -static-libstdc++ -fexceptions -fno-rtti `
        '-Wl,--no-undefined' '-Wl,-z,text' '-Wl,-z,max-page-size=16384' '-Wl,-z,common-page-size=16384' '-Wl,--gc-sections' `
        '-Wl,--undefined=_ZN3il24initEv' '-Wl,--undefined=_ZN3il25readyEv' '-Wl,--undefined=_ZN3il211resolve_allEv' `
        '-Wl,--as-needed' '-Wl,--eh-frame-hdr' '-Wl,--undefined-version' "-Wl,--version-script=$root\tools\exports.map" '-Wl,--exclude-libs,ALL' `
        '-Wl,--build-id=sha1' '-Wl,-soname,libh3vr2-coop.so' "@$list" -llog -ldl -o "$library.full"
    if ($LASTEXITCODE -ne 0) { throw 'the library could not be linked' }
    # The full file keeps the function names for crash reports; the headset gets the stripped one.
    & "$bin\llvm-strip.exe" --strip-all -o $library "$library.full"
    if ($LASTEXITCODE -ne 0) { throw 'llvm-strip failed' }
    $entryPoints = [bool](Get-ChildItem "$root\src\mod" -Filter *.cpp -ErrorAction SilentlyContinue)
    $faults = @(Test-Library $library $bin $entryPoints)
    if ($faults) { throw "the library $($faults -join '; it ')" }
    Assert-NothingOffLimits $root $library, $root
    $note = if ($entryPoints) { '' } else { ' (no entry points: src\mod is empty)' }
    Write-Host ("BUILD OK | {0}: {1:N0} bytes, sha256 {2}{3}" -f $library, (Get-Item $library).Length, (Get-FileHash $library).Hash.Substring(0, 16).ToLower(), $note) -ForegroundColor Green
    exit 0
} catch {
    Write-Host "BUILD FAILED | $($_.Exception.Message)" -ForegroundColor Red
    exit 1
}
