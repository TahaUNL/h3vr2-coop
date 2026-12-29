# Shared by build.ps1 and build-host.ps1: finding the compilers, and compiling a list of sources in
# parallel while skipping what did not change.

# Puts the MSVC x64 tools into this process (does nothing when cl.exe is already there).
function Import-Msvc {
    if (Get-Command cl.exe -ErrorAction SilentlyContinue) { return }
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { throw 'vswhere not found; install Visual Studio Build Tools with the C++ workload' }
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'no Visual Studio installation with the MSVC x64 tools found' }
    $env:PATH = (Split-Path $vswhere) + ';' + $env:PATH   # vcvars calls vswhere itself
    $vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    foreach ($line in (cmd /c "`"$vcvars`" >nul && set")) {
        if ($line -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($matches[1])" -Value $matches[2] }
    }
    if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) { throw "vcvars64.bat did not provide cl.exe ($vcvars)" }
}

# The bin folder of the NDK's clang.
function Get-NdkBin([string]$Ndk, [string]$Root) {
    if (-not $Ndk) { $Ndk = if ($env:ANDROID_NDK_ROOT) { $env:ANDROID_NDK_ROOT } else { Join-Path $Root '..\tools\android-ndk\android-ndk-r30' } }
    $bin = Join-Path $Ndk 'toolchains\llvm\prebuilt\windows-x86_64\bin'
    if (-not (Test-Path (Join-Path $bin 'clang++.exe'))) { throw "clang++ not found under $bin (pass -Ndk or set ANDROID_NDK_ROOT)" }
    (Resolve-Path $bin).Path
}

# How the mod is compiled for the headset. The lab compiles its test libraries the same way.
function Get-ModFlags([string]$Root) {
    @('--target=aarch64-linux-android32', '-std=c++20', '-O2', '-fPIC', '-DNDEBUG', "-I$Root\src", "-I$Root\src\il2\third_party\And64InlineHook",
        '-fexceptions', '-fno-rtti',
        '-funwind-tables', '-fasynchronous-unwind-tables',   # exceptions of the game run through our frames
        '-fno-delete-null-pointer-checks',                   # a call on null ends in an il2::Error, see il2\object.hpp
        '-ffp-contract=off',                                 # the same float results on every machine
        '-fvisibility=hidden', '-fvisibility-inlines-hidden', '-ffunction-sections', '-fdata-sections',
        '-Wall', '-Wextra', '-Werror', '-Wshadow', '-Wundefined-inline',
        '-Wno-missing-field-initializers', '-Wno-missing-designated-field-initializers')   # what is left out has its default
}
# The hooking library, third-party code as published: without warnings.
function New-HookLibraryJob([string]$Clang, [string[]]$Flags, [string]$ObjectDir, [string]$Root) {
    New-CompileJob $Clang (@($Flags | Where-Object { $_ -notmatch '^-W' }) + '-w') "$Root\src\il2\third_party\And64InlineHook\And64InlineHook.cpp" $ObjectDir $Root
}

# src\gen, made from the owner's copy of the game, up to date with that and with the generators. On a machine
# without the game nothing happens; only what needs the headers fails there.
function Update-Generated([string]$Root) {
    $gen = Join-Path $Root 'src\gen'
    if (Test-Path (Join-Path $Root '..\local\store-200522')) {
        python (Join-Path $Root 'tools\bindgen') --if-needed | Out-Host
        if ($LASTEXITCODE -ne 0) { throw 'the headers of the game (src\gen) could not be generated' }
    }
    # The table of the game's sounds. Its generator leaves the file alone when nothing in it changes, so the
    # time of the last run is kept beside it.
    $sources = @('maps\10-sounds.tsv', 'out\sound-015\events-all.tsv' | ForEach-Object { Join-Path $Root "..\local\re\$_" })
    if (Test-Path $sources[0]) {
        $last = Join-Path $gen 'sound_table.time'
        $newest = (@(Get-ChildItem (Join-Path $Root 'tools\sounds') -File) + @(Get-Item $sources -ErrorAction SilentlyContinue) | Measure-Object LastWriteTimeUtc -Maximum).Maximum
        if (-not (Test-Path "$gen\sound_table.hpp") -or -not (Test-Path $last) -or (Get-Item $last).LastWriteTimeUtc -lt $newest) {
            $begun = [DateTime]::UtcNow
            python (Join-Path $Root 'tools\sounds') | Out-Host
            if ($LASTEXITCODE -ne 0) { throw 'the table of the sounds (src\gen\sound_table.hpp) could not be made' }
            Set-Content $last 'when tools/sounds has run'
            [IO.File]::SetLastWriteTimeUtc($last, $begun)
        }
    }
}

# Nothing that goes out may name what this project never touches in the game. Which things these are is private (tools\bindgen\off_limits.py).
function Assert-NothingOffLimits([string]$Root, [string[]]$Paths) {
    if (-not (Test-Path (Join-Path $Root '..\local\re\off-limits.json'))) { Write-Host '  there is no list of what is off limits, so nothing was looked for'; return }
    python (Join-Path $Root 'tools\bindgen\off_limits.py') @Paths | Out-Host
    if ($LASTEXITCODE -ne 0) { throw 'this names what is off limits, and must not go out' }
}

# Headers a compiled object depends on, from the compiler's own dependency file.
function Read-Dependencies([string]$File) {
    $text = [IO.File]::ReadAllText($File)
    if ($text.StartsWith('{')) {   # cl /sourceDependencies
        $data = (ConvertFrom-Json $text).Data
        return @($data.Source) + @($data.Includes | Where-Object { $_ -notmatch '(?i)\\(program files|windows kits)' })
    }
    $text = $text -replace '\\\r?\n', ' '   # clang -MD: "object: source header header"
    $text = $text.Substring($text.IndexOf(': ') + 2) -replace '\\ ', "`0"
    return @($text -split '\s+' | Where-Object { $_ } | ForEach-Object { $_ -replace "`0", ' ' } | Where-Object { $_ -notmatch 'android-ndk' })
}

function Test-UpToDate($Job) {
    if (-not ([IO.File]::Exists($Job.Object) -and [IO.File]::Exists($Job.Deps) -and [IO.File]::Exists("$($Job.Object).cmd"))) { return $false }
    if ([IO.File]::ReadAllText("$($Job.Object).cmd") -cne $Job.Command) { return $false }
    $built = [IO.File]::GetLastWriteTimeUtc($Job.Object)
    foreach ($d in (Read-Dependencies $Job.Deps)) {
        if (-not [IO.File]::Exists($d) -or [IO.File]::GetLastWriteTimeUtc($d) -gt $built) { return $false }
    }
    return $true
}

# One compile job. $Arguments must not contain the source, the object or the dependency switches.
function New-CompileJob([string]$Exe, [string[]]$Arguments, [string]$Source, [string]$ObjectDir, [string]$Root) {
    $name = ($Source.Substring($Root.Length).TrimStart('\', '/') -replace '[\\/:]', '_') -replace '\.(cpp|c|S)$', ''
    $msvc = (Split-Path $Exe -Leaf) -match '^cl(\.exe)?$'
    $object = Join-Path $ObjectDir ($name + $(if ($msvc) { '.obj' } else { '.o' }))
    $deps = "$object.d"
    $full = if ($msvc) { $Arguments + @('/c', "/Fo$object", '/sourceDependencies', $deps, $Source) }
            else { $Arguments + @('-c', $Source, '-o', $object, '-MD', '-MF', $deps) }
    [pscustomobject]@{ Exe = $Exe; Args = $full; Source = $Source; Object = $object; Deps = $deps; Command = "$Exe " + ($full -join ' '); Root = $Root }
}

# What has been compiled once on this PC need not be compiled again (compile-cache.cs), if there is a folder for it: $env:COOP_CACHE,
# or ..\local\compile-cache. $env:COOP_CACHE = 'off' compiles everything here. $null without a folder.
function Get-CompileCache {
    if ($script:CompileCache) { return $script:CompileCache }
    $folder = if ($env:COOP_CACHE) { $env:COOP_CACHE } else { Join-Path $PSScriptRoot '..\..\local\compile-cache' }
    if ($folder -eq 'off' -or $env:BENCH -eq 'old' -or -not (Test-Path $folder)) { return $null }
    $source = [IO.File]::ReadAllText("$PSScriptRoot\compile-cache.cs")
    $name = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes("$($PSVersionTable.PSVersion) $source"))).Substring(0, 16)
    $program = Join-Path $folder "program\$name.dll"
    if (-not (Test-Path $program)) {
        New-Item -ItemType Directory -Force (Split-Path $program) | Out-Null
        $new = "$program.$PID"
        Add-Type -TypeDefinition $source -OutputAssembly $new
        try { Move-Item $new $program -ErrorAction Stop } catch { Remove-Item $new -ErrorAction SilentlyContinue }   # another one was faster
    }
    [void][Reflection.Assembly]::Load([IO.File]::ReadAllBytes($program))   # and not from the file, which would be in use then
    $script:CompileCache = [Coop.CompileCache]::new((Resolve-Path $folder).Path)
    $script:CompileCache
}

# Compiles what is out of date, at most $Parallel at a time. Throws after printing every error.
function Invoke-Compile($Jobs, [int]$Parallel) {
    $cache = Get-CompileCache
    $known = 0
    if ($cache) {
        $all = [Coop.CompileJob[]]@($Jobs | ForEach-Object { [Coop.CompileJob]@{ Exe = $_.Exe; Args = $_.Args; Source = $_.Source; Object = $_.Object; Deps = $_.Deps; Command = $_.Command; Root = $_.Root } })
        $old = $cache.OutOfDate($all)
        $todo = @($cache.Missing($old))
        $known = $old.Count - $todo.Count
        if ($known) { Write-Host "  $known objects of $($Jobs.Count) are known already" }
    } else { $todo = @($Jobs | Where-Object { -not (Test-UpToDate $_) }) }
    if (-not $todo) { if (-not $known) { Write-Host "  $($Jobs.Count) objects up to date" }; return }
    foreach ($dir in ($todo | ForEach-Object { Split-Path $_.Object } | Select-Object -Unique)) { New-Item -ItemType Directory -Force $dir | Out-Null }
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $failed = @($todo | ForEach-Object -ThrottleLimit $Parallel -Parallel {
        $job = $_
        $cache = $using:cache
        $started = [DateTime]::UtcNow
        # The object goes too: it can be a link into the cache, which no compiler may write into.
        Remove-Item "$($job.Object).cmd", $job.Object -ErrorAction SilentlyContinue
        $arguments = $job.Args
        $text = (& $job.Exe @arguments 2>&1 | ForEach-Object { "$_" }) -join "`n"
        $code = $LASTEXITCODE
        $leaf = Split-Path $job.Source -Leaf
        $text = (($text -split "`n") | Where-Object { $_.Trim() -and $_.Trim() -ne $leaf }) -join "`n"
        if ($text) { [Console]::Out.WriteLine($text) }
        if ($code -ne 0) { $job.Source }
        elseif ($cache) { $cache.Keep($job, $started) }
        else {
            [IO.File]::SetLastWriteTimeUtc($job.Object, $started)   # a header saved during the compile counts as newer
            [IO.File]::WriteAllText("$($job.Object).cmd", $job.Command)
        }
    })
    if ($failed) { throw "compile failed: $(($failed | ForEach-Object { Split-Path $_ -Leaf }) -join ', ')" }
    Write-Host ('  compiled {0} of {1} objects in {2:0.0} s' -f $todo.Count, $Jobs.Count, $clock.Elapsed.TotalSeconds)
    if ($cache) { $cache.TidyOnceADay($(if ($env:COOP_CACHE_GB) { $env:COOP_CACHE_GB } else { 4 })) }
}
