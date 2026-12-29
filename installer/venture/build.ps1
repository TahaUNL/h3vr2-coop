# Builds Venture's own venture-cli.exe, unchanged, out of the source package: twice from nothing, and only lets it out when both are the same:
#   pwsh -NoProfile -File build.ps1
# In the unpacked source package it takes what lies beside it; in the repository it takes ..\out\ed341cc1\venture-cli-0.3.3-ed341cc1-source.zip (package.ps1).
# Needed besides: git, Python 3, and the three tools of sources.tsv (llvm-mingw, cmake, ninja), unpacked in -Toolchains.
# Nothing is downloaded: whatever is started here has no way out to the network.
param(
    [string]$Package = "$PSScriptRoot\..\out\ed341cc1\venture-cli-0.3.3-ed341cc1-source.zip",
    [string]$Toolchains = $env:H3VR2_VENTURE_TOOLCHAINS,
    [string]$Out,
    [string]$Work,
    [int]$Jobs = 3,
    [int]$Times = 2,
    # Only for the tests: a patch and another name. What is built with one never goes out.
    [string[]]$Also = @(),
    [string]$Name = 'venture-cli'
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$inPackage = Test-Path "$PSScriptRoot\source\CMakeLists.txt"
$root = if ($inPackage) { $PSScriptRoot } else { Split-Path $PSScriptRoot }
if (-not $Out) { $Out = "$root\out\ed341cc1" }
if (-not $Work) { $Work = "$root\work\build-$Name" }
$forTests = [bool]$Also
if ($forTests -and $Name -eq 'venture-cli') { throw 'What is built for the tests needs a name of its own (-Name).' }

if (-not $Toolchains) {
    for ($up = $root; $up -and -not $Toolchains; $up = Split-Path $up) {
        $there = "$up\tools\venture-src-0.2.5\.devdata\dev-cache\toolchains"
        if (Test-Path $there) { $Toolchains = $there }
    }
    if (-not $Toolchains) { throw 'Say with -Toolchains where llvm-mingw, cmake and ninja of sources.tsv are unpacked.' }
}
$llvm = "$Toolchains\llvm-mingw-20260922-ucrt-x86_64\bin"
$cmake = "$Toolchains\cmake-4.4.3-windows-x86_64\bin"
$ninja = "$Toolchains\ninja-1.13.2"
foreach ($tool in "$llvm\clang++.exe", "$llvm\llvm-strip.exe", "$cmake\cmake.exe", "$ninja\ninja.exe") { if (-not (Test-Path $tool)) { throw "$tool is missing" } }
$git = (Get-Command git).Source
$python = (Get-Command python).Source

function Slashes([string]$path) { $path.Replace('\', '/') }
function Run([string]$log, [string]$what, [scriptblock]$command) {
    & $command *>> $log
    if ($LASTEXITCODE) { Get-Content $log -Tail 30 | Out-Host; throw "$what failed: $log" }
}

# Only for what is started from here on: no way out, nobody's own folders, no settings of whoever builds it.
$before = @{}
foreach ($v in Get-ChildItem env:) { $before[$v.Name] = $v.Value }
function Set-Surroundings {
    foreach ($v in Get-ChildItem env: | Where-Object Name -Match '^(VENTURE_|QUESTPORT_|CMAKE_|CFLAGS|CXXFLAGS|CPPFLAGS|LDFLAGS|CC$|CXX$|PYTHON|GIT_)') { Remove-Item "env:$($v.Name)" }
    foreach ($v in 'HTTP_PROXY', 'HTTPS_PROXY', 'ALL_PROXY') { Set-Item "env:$v" 'http://127.0.0.1:9' }
    $env:NO_PROXY = ''
    New-Item -ItemType Directory -Force "$Work\appdata" | Out-Null
    $env:LOCALAPPDATA = $env:APPDATA = (Resolve-Path "$Work\appdata").Path      # Venture's CMake would write into the folder of an installed Venture
    $env:GIT_CEILING_DIRECTORIES = Slashes $Work                               # or git takes the repository around it for the one that is meant
    $env:GIT_CONFIG_NOSYSTEM = '1'; $env:GIT_CONFIG_GLOBAL = 'NUL'
    $env:SOURCE_DATE_EPOCH = '0'; $env:PYTHONDONTWRITEBYTECODE = '1'
    $env:PATH = "$llvm;$ninja;$cmake;$(Split-Path $python);$env:SystemRoot\System32;$env:SystemRoot"
}

if (Test-Path $Work) { Remove-Item $Work -Recurse -Force }
New-Item -ItemType Directory -Force $Work, $Out | Out-Null
$Work = (Resolve-Path $Work).Path; $Out = (Resolve-Path $Out).Path
$logs = "$Out\logs"; New-Item -ItemType Directory -Force $logs | Out-Null
$also = @($Also | ForEach-Object { (Resolve-Path $_).Path })
$hashes = @()
try {
    Set-Surroundings
    # Another folder and another length of its name each time: neither may show in the exe.
    foreach ($place in @('a', 'the-second-one', 'the-third-one-of-all')[0..($Times - 1)]) {
        $clock = [Diagnostics.Stopwatch]::StartNew()
        $here = "$Work\$place"; $log = "$logs\$Name-$place.log"
        New-Item -ItemType Directory -Force $here | Out-Null
        if (Test-Path $log) { Remove-Item $log }
        if ($inPackage) { $from = $PSScriptRoot; New-Item -ItemType Directory "$here\p" | Out-Null; Copy-Item "$from\source" "$here\p\source" -Recurse }
        else {
            Run $log 'unpacking the package' { & "$env:SystemRoot\System32\tar.exe" -xf $Package -C $here }
            $from = (Get-ChildItem $here -Directory | Select-Object -First 1).FullName
            Rename-Item $from "$here\p"; $from = "$here\p"
        }
        $source = "$here\p\source"; $build = "$here\b"

        foreach ($patch in $also) {
            "== $(Split-Path $patch -Leaf)" >> $log
            Push-Location $source
            try {
                Run $log "$(Split-Path $patch -Leaf)" { & $git -c core.autocrlf=false apply --verbose --whitespace=nowarn $patch }
                # A patch that git has passed over in silence can't be taken out again either.
                Run $log "$(Split-Path $patch -Leaf), the look afterwards," { & $git -c core.autocrlf=false apply --reverse --check --whitespace=nowarn $patch }
            } finally { Pop-Location }
        }

        # Venture's own cache looks for each archive under this name, and for its hash.
        $cache = "$source\.deps\fetch"
        foreach ($a in Get-Content "$from\sources.tsv" | ConvertFrom-Csv -Delimiter "`t" | Where-Object { $_.where -in 'in the exe', 'only to configure' -and $_.what -ne 'venture' }) {
            if ((Get-FileHash "$from\libraries\$($a.file)").Hash -ne $a.sha256) { throw "$($a.file) is not the one of sources.tsv" }
            New-Item -ItemType Directory -Force "$cache\$($a.what)-tmp" | Out-Null
            Copy-Item "$from\libraries\$($a.file)" "$cache\$($a.what)-tmp\$(($a.address -split '/')[-1])"
        }
        "== configuring" >> $log
        Run $log 'configuring' {
            & "$cmake\cmake.exe" -G Ninja -S (Slashes $source) -B (Slashes $build) `
                "-DCMAKE_C_COMPILER=$(Slashes $llvm)/clang.exe" "-DCMAKE_CXX_COMPILER=$(Slashes $llvm)/clang++.exe" "-DCMAKE_RC_COMPILER=$(Slashes $llvm)/llvm-rc.exe" `
                "-DCMAKE_MAKE_PROGRAM=$(Slashes $ninja)/ninja.exe" "-DPython3_EXECUTABLE=$(Slashes $python)" `
                "-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=$(Slashes $source)/cmake/FetchCache.cmake" "-DVENTURE_FETCH_CACHE_DIR=$(Slashes $cache)" -DFETCHCONTENT_UPDATES_DISCONNECTED=ON `
                -DCMAKE_BUILD_TYPE=MinSizeRel -DVENTURE_BUILD_RUNTIME=OFF -DVENTURE_BUILD_TESTS=OFF -DVENTURE_BUILD_LAUNCHER=ON `
                -DVENTURE_PROBE_CACHE=OFF "-DVENTURE_EYE_SCALE_FILE=$(Slashes $from)/tables/eye-scale.json" "-DVENTURE_STEAM_ART_FILE=$(Slashes $from)/tables/steam-art.json" `
                "-DCMAKE_EXE_LINKER_FLAGS=-Wl,--no-insert-timestamp"
        }
        "== building" >> $log
        Run $log 'building' { & "$ninja\ninja.exe" -C $build -j $Jobs venture-cli }
        $exe = "$here\$Name.exe"
        Copy-Item "$build\bin\venture-cli.exe" $exe
        & "$llvm\llvm-strip.exe" --strip-all $exe; if ($LASTEXITCODE) { throw 'llvm-strip failed' }

        $text = [Text.Encoding]::Latin1.GetString([IO.File]::ReadAllBytes($exe))
        if (-not $forTests -and $text -match 'COOP_TEST_|-coop\.') { throw 'something of ours stands in it: it is not Venture''s unchanged one' }
        foreach ($mine in $before.USERNAME, $before.COMPUTERNAME, $here, (Slashes $here)) { if ($mine -and $text.Contains($mine)) { throw 'the name or the folders of whoever has built it stand in it' } }
        $hash = (Get-FileHash $exe).Hash.ToLower(); $hashes += $hash
        '{0}: {1:N0} bytes, SHA-256 {2}, {3:N0} s' -f $place, (Get-Item $exe).Length, $hash, $clock.Elapsed.TotalSeconds
        Copy-Item "$build\build.ninja" "$logs\$Name-build.ninja" -Force
        # What it needs of Windows, and what was linked in.
        & "$llvm\llvm-objdump.exe" -p $exe | Select-String 'DLL Name' | ForEach-Object { $_.Line.Trim() } | Sort-Object -Unique > "$logs\$Name-dlls.txt"
        if ($place -eq 'a') { Copy-Item $exe "$Work\$Name.exe" }
        Get-ChildItem $here -Directory | Remove-Item -Recurse -Force
    }
} finally {
    foreach ($v in Get-ChildItem env:) { if (-not $before.ContainsKey($v.Name)) { Remove-Item "env:$($v.Name)" } }
    foreach ($v in $before.Keys) { Set-Item "env:$v" $before[$v] }
}
if (($hashes | Select-Object -Unique).Count -ne 1) { throw "not the same twice: the exes lie in $Work, compare them" }
if ($Times -lt 2 -and -not $forTests) { 'Built only once: whether it comes out the same every time has not been looked at.' }
Copy-Item "$Work\$Name.exe" "$Out\$Name.exe" -Force
Remove-Item $Work -Recurse -Force
'{0}: {1:N0} bytes, SHA-256 {2}{3}' -f "$Name.exe", (Get-Item "$Out\$Name.exe").Length, $hashes[0], $(if ($hashes.Count -gt 1) { ", the same $($hashes.Count) times" } else { '' })
