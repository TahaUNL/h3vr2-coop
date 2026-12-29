# Builds dist\H3VR2-Coop-Installer.exe as it goes out, and has it look at itself: pwsh -NoProfile -File build.ps1
# `cargo build --release` makes the same program, but the folders of whoever has built it stand in its messages.
param([int]$Jobs = 4)
$ErrorActionPreference = 'Stop'
$cargo = (Get-Command cargo -ErrorAction SilentlyContinue)?.Source ?? "$env:USERPROFILE\.cargo\bin\cargo.exe"
$plain = "target.x86_64-pc-windows-msvc.rustflags=['--remap-path-prefix=$env:USERPROFILE\.cargo=cargo', '--remap-path-prefix=$env:USERPROFILE\.rustup=rustup', '--remap-path-prefix=$PSScriptRoot=installer']"
Push-Location $PSScriptRoot
try { & $cargo build --release --locked -j $Jobs --config $plain; if ($LASTEXITCODE) { throw 'the build failed' } } finally { Pop-Location }
New-Item -ItemType Directory -Force "$PSScriptRoot\dist" | Out-Null
$exe = "$PSScriptRoot\dist\H3VR2-Coop-Installer.exe"
Copy-Item "$PSScriptRoot\target\release\H3VR2-Coop-Installer.exe" $exe -Force
& $exe --check | Out-Host
$right = $LASTEXITCODE -eq 0
# In itself and in what is packed in it, where nobody sees it from outside: the mod is built on the same PC.
$inside = Join-Path ([IO.Path]::GetTempPath()) "h3vr2-coop-inside-$PID"; $his = "[\\/]Users[\\/]+$([regex]::Escape($env:USERNAME))"
try {
    & $exe --unpack $inside | Out-Null; if ($LASTEXITCODE) { throw 'what is packed in it does not come out' }
    $folders = @($exe; (Get-ChildItem -LiteralPath $inside -File).FullName) | Where-Object {
        $b = [IO.File]::ReadAllBytes($_); [Text.Encoding]::Latin1.GetString($b) -match $his -or [Text.Encoding]::Unicode.GetString($b) -match $his } | Split-Path -Leaf
} finally { Remove-Item -LiteralPath $inside -Recurse -Force -ErrorAction Ignore }
'{0:N1} MB, SHA-256 {1}' -f ((Get-Item $exe).Length / 1MB), (Get-FileHash $exe).Hash.ToLower()
if ($folders) { throw "the folders of whoever has built it stand in it: $($folders -join ', ')" }
if (-not $right) { throw 'it is not fit to go out' }
