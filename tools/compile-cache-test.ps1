# Tests of compile-cache.cs with small sources in two trees: .\tools\compile-cache-test.ps1 [-Cl]
# With the NDK's clang; -Cl: with the compiler of the host tests.
param([switch]$Cl)
$ErrorActionPreference = 'Stop'
$PSStyle.OutputRendering = 'PlainText'
$home_ = Join-Path ([IO.Path]::GetTempPath()) "compile cache test $PID"   # a blank in the path, as strangers have it
New-Item -ItemType Directory -Force "$home_\cache" | Out-Null
$env:COOP_CACHE = "$home_\cache"
. (Join-Path $PSScriptRoot 'build-common.ps1')
if ($Cl) { Import-Msvc; $compiler = 'cl.exe'; $more = '/nologo', '/std:c++20', '/EHsc', '/Z7', '/O2'; $include = '/I' } else {
    $compiler = Join-Path (Get-NdkBin '' (Split-Path $PSScriptRoot)) 'clang++.exe'; $more = '--target=aarch64-linux-android32', '-std=c++20', '-O2', '-g'; $include = '-I' }

$script:bad = 0
function Check([string]$What, $Is, $Wanted) {
    $good = "$Is" -eq "$Wanted"
    Write-Host "$(if ($good) { 'ok  ' } else { $script:bad++; 'FAIL' }) $What$(if (-not $good) { ": $Is, not $Wanted" })"
}
function Put([string]$File, [string]$Text) {
    New-Item -ItemType Directory -Force (Split-Path "$home_\$File") | Out-Null
    [IO.File]::WriteAllText("$home_\$File", $Text)
    Start-Sleep -Milliseconds 30   # the clock of the files is a coarse one
}
# Compiles x.cpp of a tree the way the scripts do. "known", "compiled", "up to date" or "failed".
function Make([string]$Tree, [string[]]$Also = @()) {
    $root = "$home_\$Tree"
    $script:CompileCache = $null   # as in a new call of the script
    $script:job = New-CompileJob $compiler ($more + $Also + "$include$root\src") "$root\src\x.cpp" "$root\build\obj" $root
    try { $said = (Invoke-Compile @($script:job) 1 6>&1 2>&1 | Out-String) } catch { return 'failed' }
    if ($said -match 'known already') { 'known' } elseif ($said -match 'up to date') { 'up to date' } elseif ($said -match 'compiled 1 of 1') { 'compiled' } else { $said }
}
function Sum { (Get-FileHash $script:job.Object).Hash }

try {
    foreach ($t in 'a', 'b') { Put "$t\src\x.cpp" "#include `"h/y.hpp`"`nint f() { return Y; }`n"; Put "$t\src\h\y.hpp" "#define Y 1`n" }
    Check 'the first time' (Make a) compiled
    $first = Sum
    Check 'nothing has changed' (Make a) 'up to date'
    Check 'the same in another tree' (Make b) known
    Check 'it is the same object' (Sum) $first
    Check 'and up to date there' (Make b) 'up to date'
    Put 'b\src\h\y.hpp' "#define Y 2`n"
    Check 'a header has changed' (Make b) compiled
    Check 'the object too' ((Sum) -ne $first) True
    Put 'b\src\h\y.hpp' "#define Y 1`n"
    Check 'and back again' (Make b) known
    Check 'the first object' (Sum) $first
    (Get-Item "$home_\a\src\h\y.hpp").LastWriteTimeUtc = [DateTime]::UtcNow; Start-Sleep -Milliseconds 30
    Check 'saved without a change' (Make a) known
    Check 'other switches' (Make b @('-DZ=1')) compiled
    Check 'these again in the first tree' (Make a @('-DZ=1')) known

    Put 'b\src\x.cpp' "#include `"h/y.hpp`"`nint f() { return Y; }`n"
    [void](Make b)
    Put 'b\src\more\y.hpp' "#define Y 3`n"
    Check 'a header of the same name that is not read: compiled once more, to be sure' (Make b @('-DZ=2')) compiled
    Remove-Item "$home_\b\src\more" -Recurse
    Put 'b\src\x.cpp' "#include `"y.hpp`"`nint f() { return Y; }`n"; Put 'b\src\y.hpp' "#define Y 1`n"
    Put 'a\src\x.cpp' "#include `"y.hpp`"`nint f() { return Y; }`n"; Put 'a\src\y.hpp' "#define Y 1`n"
    Check 'another source' (Make a) compiled
    Check 'known to the other tree' (Make b) known

    foreach ($t in 'a', 'b') { Put "$t\src\x.cpp" "const char* f() { return __FILE__; }`n" }
    Check 'it names its tree' (Make a) compiled
    Remove-Item $script:job.Object
    Check 'known in this tree' (Make a) known
    Check 'not given to another one' (Make b) compiled

    foreach ($t in 'a', 'b') { Put "$t\src\x.cpp" "const char* f() { return __TIME__; }`n" }
    Check 'it asks for the time' (Make a) compiled
    Check 'never kept' (Make b) compiled
    foreach ($t in 'a', 'b') { Put "$t\src\x.cpp" "#if __has_include(`"z.hpp`")`nint f() { return 1; }`n#else`nint f() { return 2; }`n#endif`n" }
    Check 'it asks for a file' (Make a) compiled
    Check 'never kept' (Make b) compiled

    foreach ($t in 'a', 'b') { Put "$t\src\x.cpp" "int g() { return 5; }`n" }
    Check 'one that will be damaged' (Make a) compiled
    $stored = Get-ChildItem "$home_\cache" -Recurse -Filter *.obj | Sort-Object CreationTimeUtc | Where-Object { (Get-FileHash $_).Hash -eq (Sum) } | Select-Object -First 1
    Remove-Item $script:job.Object   # the link of the tree, or both would be damaged
    [IO.File]::WriteAllText($stored.FullName, 'x')
    Check 'a damaged object is not taken' (Make b) compiled
    foreach ($t in 'a', 'b') { Put "$t\src\x.cpp" "int g( { return 5; }`n" }
    Check 'a mistake' (Make a) failed
    Check 'is none the second time either' (Make a) failed
    Check 'nor in another tree' (Make b) failed

    foreach ($t in 'a', 'b') { Put "$t\src\x.cpp" "int k() { return 7; }`n" }
    Check 'before it is off' (Make a) compiled
    $env:COOP_CACHE = 'off'
    Check 'off' (Make b) compiled
    Check 'off, in a tree with an object out of the cache' (Make a) compiled
    Check 'off, nothing has changed' (Make a) 'up to date'
    $env:COOP_CACHE = "$home_\cache"
    Check 'on again: what was made without it counts' (Make a) 'up to date'
    Write-Host ([Coop.CompileCache]::new("$home_\cache").Tidy(0))
    Check 'nothing is left when it may keep nothing' @(Get-ChildItem "$home_\cache" -Recurse -Filter *.obj).Count 0
} finally {
    Remove-Item $home_ -Recurse -Force
}
if ($script:bad) { Write-Host "FAILED: $script:bad"; exit 1 }
Write-Host 'PASSED'
