# Makes the one file of a release: builds the program with the mod in it, puts its proof behind its last byte, and looks at it twice. It uploads nothing.
#   pwsh -NoProfile -File release.ps1 -Key my.pem             of the version in Cargo.toml, which has to be that of the mod as well
#   pwsh -NoProfile -File release.ps1 -Key my.pem -Again      that version once more, because nobody has got it yet
#   pwsh -NoProfile -File release.ps1 -NewKey my.pem          makes a key of your own, and says what then has to stand in src\release.rs
# -Key: signs the program. -Out: a folder in it for each version. -Mod: the library of the mod; without it build.rs looks for it (README.md, "Building").
# -NeverNamed: a list of names, as tools\bindgen\off_limits.py in the repository of the mod reads it; a program that has one of them in it does not go out.
# The first two and the last one can also stand in the variables H3VR2_COOP_SIGNS_WITH, H3VR2_COOP_RELEASES and H3VR2_COOP_NEVER_NAMED.
param([string]$Mod, [string]$Key = $env:H3VR2_COOP_SIGNS_WITH, [string]$Out = ($env:H3VR2_COOP_RELEASES ? $env:H3VR2_COOP_RELEASES : "$PSScriptRoot\dist\releases"),
    [string]$NeverNamed = $env:H3VR2_COOP_NEVER_NAMED, [switch]$Again, [int]$Jobs = 4, [string]$NewKey)
$ErrorActionPreference = 'Stop'
$FILE = 'H3VR2-Coop-Installer.exe'; $MARK = [Text.Encoding]::ASCII.GetBytes('H3VR2-CO-OP-SEAL')
if ($NewKey) {
    if (Test-Path -LiteralPath $NewKey) { throw "$NewKey is there already" }
    $k = [Security.Cryptography.ECDsa]::Create([Security.Cryptography.ECCurve]::CreateFromFriendlyName('nistP256')); $q = $k.ExportParameters($false).Q
    [IO.File]::WriteAllText($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($NewKey), $k.ExportPkcs8PrivateKeyPem() + "`n")
    'const KEY: &str = "{0}";' -f [Convert]::ToHexString($q.X + $q.Y).ToLower()
    return
}
if (-not $Key) { throw "Which key signs it? -Key. Whoever has none yet: README.md, `"With a key of your own`"." }
if ($NeverNamed -and -not (Test-Path -LiteralPath $NeverNamed)) { throw "The list is not there: $NeverNamed" }
if (-not (Test-Path -LiteralPath $Key)) { throw "The key is not there: $Key. Whoever is not its owner needs another one: README.md, `"With a key of your own`"." }
$version = [regex]::Match([IO.File]::ReadAllText("$PSScriptRoot\Cargo.toml"), '(?m)^version = "(\d+\.\d+\.\d+)"').Groups[1].Value
$repository = [regex]::Match([IO.File]::ReadAllText("$PSScriptRoot\Cargo.toml"), '(?m)^repository = "([^"]+)"').Groups[1].Value
$to = Join-Path $Out $version $FILE
if ((Test-Path -LiteralPath $to) -and -not $Again) { throw "There is a version $version already: $to. Whoever has that would never get another one of the same number. If nobody has it yet: -Again." }

# ---------------------------------------------------------------- built, and checked for the first time
$unpacked = "$PSScriptRoot\assets\libh3vr2-coop.so"; $was = if ($Mod -and (Test-Path -LiteralPath $unpacked)) { [IO.File]::ReadAllBytes($unpacked) }
try {
    if ($Mod) { Copy-Item -LiteralPath $Mod $unpacked -Force }
    & "$PSScriptRoot\build.ps1" -Jobs $Jobs | Out-Host
} finally {
    if ($was) { [IO.File]::WriteAllBytes($unpacked, $was) } elseif ($Mod) { Remove-Item -LiteralPath $unpacked -ErrorAction Ignore }
}

# ---------------------------------------------------------------- its version, the signature over everything up to there, and the mark: src\release.rs
$all = [IO.MemoryStream]::new(); $all.Write([IO.File]::ReadAllBytes("$PSScriptRoot\dist\$FILE")); $all.Write([Text.Encoding]::ASCII.GetBytes($version.PadRight(16, "`0")))
$signer = [Security.Cryptography.ECDsa]::Create()
try { $signer.ImportFromPem([IO.File]::ReadAllText($Key)); $signature = $signer.SignData($all.ToArray(), 'SHA256') } finally { $signer.Dispose() }
$all.Write($signature); $all.Write($MARK)
New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null
$part = "$to.part.exe"; [IO.File]::WriteAllBytes($part, $all.ToArray())

# ---------------------------------------------------------------- and looked at, before it gets its name: by itself, and by somebody who knows nothing of it
try {
    $says = & $part --check | Out-String
    if ($LASTEXITCODE -or $says -notmatch "(?m)^ok    sealed as version $([regex]::Escape($version))\r?`$") { throw "It does not accept itself. Is the key that of src\release.rs?`n$says" }
    $b = [IO.File]::ReadAllBytes($part); $n = $b.Length
    $public = [Convert]::FromHexString([regex]::Match([IO.File]::ReadAllText("$PSScriptRoot\src\release.rs"), '(?m)^const KEY: &str = "([0-9a-f]{128})";').Groups[1].Value)
    $p = [Security.Cryptography.ECParameters]::new(); $p.Curve = [Security.Cryptography.ECCurve]::CreateFromFriendlyName('nistP256')
    $q = [Security.Cryptography.ECPoint]::new(); $q.X = $public[0..31]; $q.Y = $public[32..63]; $p.Q = $q
    $eyes = [Security.Cryptography.ECDsa]::Create($p)
    $sealed = $eyes.VerifyData([ArraySegment[byte]]::new($b, 0, $n - 80), [ArraySegment[byte]]::new($b, $n - 80, 64), 'SHA256')
    $named = [Text.Encoding]::ASCII.GetString($b, $n - 96, 16).TrimEnd("`0"); $mark = [Text.Encoding]::ASCII.GetString($b, $n - 16, 16)
    if (-not $sealed -or $named -ne $version -or $mark -ne 'H3VR2-CO-OP-SEAL') { throw "The seal does not hold: signature $sealed, version '$named', mark '$mark'" }
    # What must not be named in public, where there is a list of that.
    if ($NeverNamed) {
        $tool = ($env:H3VR2_COOP ?? "$PSScriptRoot\..") -split ';' | ForEach-Object { Join-Path $_ 'tools\bindgen\off_limits.py' } | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
        if (-not $tool) { throw "tools\bindgen\off_limits.py isn't there: it belongs to the repository of the mod. H3VR2_COOP can say where that is." }
        # What is packed in it can't be read from outside. The parts that are ours are looked at one by one; those of others name what they like.
        $inside = Join-Path ([IO.Path]::GetTempPath()) "h3vr2-coop-inside-$PID"
        try {
            & $part --unpack $inside | Out-Null; if ($LASTEXITCODE) { throw 'What is packed in it does not come out.' }
            $ours = 'libh3vr2-coop.so', 'coop.cfg', 'LICENSES.txt' | ForEach-Object { Join-Path $inside $_ }
            $ours | Where-Object { -not (Test-Path -LiteralPath $_) } | ForEach-Object { throw "$(Split-Path $_ -Leaf) is not in it" }
            python $tool --list $NeverNamed $part @ours | Out-Host; if ($LASTEXITCODE) { throw 'It names what is off limits, and must not go out.' }
        } finally { Remove-Item -LiteralPath $inside -Recurse -Force -ErrorAction Ignore }
    }
    Move-Item -LiteralPath $part $to -Force
} finally { Remove-Item -LiteralPath $part -ErrorAction Ignore }
if (git -C $PSScriptRoot status --porcelain 2>$null) { 'CAREFUL: not everything that it has been built from is committed.' }
"RELEASE OK | $version | {0:N0} bytes, SHA-256 {1} | $((Resolve-Path -LiteralPath $to).Path)" -f $n, (Get-FileHash -LiteralPath $to).Hash.ToLower()
"On GitHub: a release with the tag v$version and this one file, published with `"Set as the latest release`" and never as a pre-release: no window hears of one of those."
"Then look whether it has become that: $repository/releases/latest has to lead to $repository/releases/tag/v$version"
