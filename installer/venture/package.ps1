# Makes the source of exactly the tool that goes out, as one file: pwsh -NoProfile -File package.ps1
# It takes Venture's own archive of 0.3.3, what Venture has changed since then (0.3.3-to-ed341cc1.patch), and the archives of the
# libraries (sources.tsv: names and hashes). Git's own number of all the files together has to be the one that Venture's commit has.
# Then it leaves out what comes without a licence (README.md, "What is left out"), and lays tables and scripts beside the rest.
# Nothing of ours is changed in it, and nothing is downloaded.
param(
    [string]$From,                                  # a folder in which the archives lie, at any depth
    [string]$Out = "$PSScriptRoot\..\out\ed341cc1",
    [string]$Work = "$PSScriptRoot\..\work\package"
)
$ErrorActionPreference = 'Stop'
$name = 'venture-cli-0.3.3-ed341cc1-source'
$since = '0.3.3-to-ed341cc1.patch'
$tree = 'ca3ee7cc9326b35d24f18e25133a15db8f6275b1'     # of commit ed341cc1ab811fcfbba11ebb6540e8079141d2e4: git rev-parse ed341cc1^{tree}, and GitHub says the same
$leftOut = 'third_party/steamworks', 'src/runtime/hle/steam', 'tools/codegen/steam'
$ours = 'LICENSE', 'README.md', 'NOTICES.txt', 'sources.tsv', $since, 'package.ps1', 'build.ps1', 'tables'

if (-not $From) {
    # Beside the installer's tree, or above it: the folder "tools" of whoever works on it.
    for ($up = $PSScriptRoot; $up -and -not $From; $up = Split-Path $up) { if (Test-Path "$up\tools\_downloads") { $From = "$up\tools\_downloads" } }
    if (-not $From) { throw 'Say with -From in which folder the archives of sources.tsv lie.' }
}
$archives = Get-Content "$PSScriptRoot\sources.tsv" | ConvertFrom-Csv -Delimiter "`t" | Where-Object where -in 'in the exe', 'only to configure'
$there = Get-ChildItem $From -Recurse -File -Include '*.tar.gz'
$found = @{}
foreach ($a in $archives) {
    $file = $there | Where-Object { $_.Length -eq [long]$a.bytes } | Where-Object { (Get-FileHash $_).Hash -eq $a.sha256 } | Select-Object -First 1
    if (-not $file) { throw "$($a.file) is missing in $From, or it is not the one of sources.tsv. It comes from $($a.address)" }
    $found[$a.what] = $file.FullName
}

if (Test-Path $Work) { Remove-Item $Work -Recurse -Force }
$top = "$Work\$name"
New-Item -ItemType Directory -Force "$top\source", "$top\libraries", $Out | Out-Null
$Out = (Resolve-Path $Out).Path
& "$env:SystemRoot\System32\tar.exe" -xzf $found.venture -C "$top\source" --strip-components=1
if ($LASTEXITCODE) { throw "Venture's archive can't be unpacked" }

# What Venture has changed since, and then: is it, file by file, what lies in Venture's main at that commit? Git says it with one number.
$row = Get-Content "$PSScriptRoot\sources.tsv" | ConvertFrom-Csv -Delimiter "`t" | Where-Object file -eq $since
if ((Get-FileHash "$PSScriptRoot\$since").Hash -ne $row.sha256) { throw "$since is not the one of sources.tsv" }
$settings = 'GIT_CONFIG_NOSYSTEM', 'GIT_CONFIG_GLOBAL', 'GIT_DIR', 'GIT_WORK_TREE', 'GIT_INDEX_FILE'; $before = @{}
foreach ($s in $settings) { $before[$s] = [Environment]::GetEnvironmentVariable($s) }
Push-Location "$top\source"
try {
    $env:GIT_CONFIG_NOSYSTEM = '1'; $env:GIT_CONFIG_GLOBAL = 'NUL'; $env:GIT_DIR = "$Work\git"; $env:GIT_WORK_TREE = "$top\source"; $env:GIT_INDEX_FILE = $null
    git init -q; if ($LASTEXITCODE) { throw 'git init' }
    foreach ($s in 'core.autocrlf false', 'core.filemode false', 'core.longpaths true', 'core.safecrlf false') { git config @($s -split ' ') }
    git apply --whitespace=nowarn "$PSScriptRoot\$since"; if ($LASTEXITCODE) { throw "$since doesn't fit" }
    git add -A -f .; if ($LASTEXITCODE) { throw 'git add' }
    # Windows has no mark for a file that can be started. The archive has it.
    foreach ($l in & "$env:SystemRoot\System32\tar.exe" -tvzf $found.venture) { if ($l -match '^-..x.* Venture-[^/]+/(\S+)$') { git update-index --chmod=+x $Matches[1] } }
    $is = git write-tree
} finally { Pop-Location; foreach ($s in $settings) { [Environment]::SetEnvironmentVariable($s, $before[$s]) } }
if ($is -ne $tree) { throw "this is not what Venture's main holds at that commit: git calls it $is, and that is $tree" }
Remove-Item "$Work\git" -Recurse -Force
"Venture's own files, all of them, are those of its commit: git calls them $is"

foreach ($folder in $leftOut) {
    if (-not (Test-Path "$top\source\$folder")) { throw "$folder isn't in Venture's archive: look at it again before anything of it is handed out" }
    Remove-Item "$top\source\$folder" -Recurse -Force
}
# Whatever Valve has written is out with that. A new release may have more of it, in another place.
$valve = Get-ChildItem "$top\source" -Recurse -File -Include *.h, *.hpp, *.cpp, *.c, *.txt, *.json, *.md | Select-String -Pattern 'Copyright.{0,20}Valve' -List
if ($valve) { throw "Valve's copyright stands in: $($valve.Path -join ', ')" }
foreach ($a in $archives | Where-Object what -ne 'venture') { Copy-Item $found[$a.what] "$top\libraries\$($a.file)" }
foreach ($one in $ours) { Copy-Item "$PSScriptRoot\$one" $top -Recurse }

# The same bytes every time: the order by name, one date for all, nothing of whoever has made it.
Add-Type -AssemblyName System.IO.Compression
$zip = "$Out\$name.zip"
$stream = [IO.File]::Create($zip)
$pack = [IO.Compression.ZipArchive]::new($stream, 'Create')
try {
    $files = [Collections.Generic.List[string]]::new()
    foreach ($f in [IO.Directory]::EnumerateFiles($top, '*', 'AllDirectories')) { $files.Add($f.Substring($Work.Length + 1).Replace('\', '/')) }
    $files.Sort([StringComparer]::Ordinal)
    foreach ($f in $files) {
        $how = if ($f.EndsWith('.tar.gz')) { 'NoCompression' } else { 'SmallestSize' }
        $entry = $pack.CreateEntry($f, $how)
        $entry.LastWriteTime = [DateTimeOffset]::new(2026, 12, 27, 0, 0, 0, [TimeSpan]::Zero)
        $to = $entry.Open()
        try { $bytes = [IO.File]::ReadAllBytes("$Work\$f"); $to.Write($bytes, 0, $bytes.Length) } finally { $to.Dispose() }
    }
} finally { $pack.Dispose(); $stream.Dispose() }
Remove-Item $Work -Recurse -Force
'{0}: {1} files, {2:N0} bytes, SHA-256 {3}' -f (Split-Path $zip -Leaf), $files.Count, (Get-Item $zip).Length, (Get-FileHash $zip).Hash.ToLower()
