# Runs tests as a double click would start them: pwsh -NoProfile -File tests\unpackaged.ps1 the_link::
# Whatever is started by an app out of a package (PowerShell from the Store, for one) writes into a registry that nobody else sees: Windows and the browsers
# then do not know a link that a test has made up. So Windows itself starts them here, without a window. One after the other, and those that are left out
# elsewhere with the others. -Set: variables for them, "INSTALLER=C:\...". The tests have to be built before: cargo test --no-run
# Not at the same time as another run of it, and not while somebody tries the real thing: the link of a made-up name is a link of this PC, too.
param([Parameter(Mandatory)][string]$Tests, [string[]]$Set = @(), [string]$Log, [int]$Minutes = 9, [switch]$Show)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
# With "pwsh -File" several values arrive as one text.
$Set = @($Set | ForEach-Object { $_ -split ',(?=\w+=)' })
# As long as one of these is there, a program has the real link in its hand, and wants to give it back.
foreach ($note in 'link', 'link-try\oculus') { if (Test-Path "HKCU:\Software\H3VR2 Co-op\$note") { throw "somebody is trying the real thing at this moment: HKCU\Software\H3VR2 Co-op\$note" } }
$run = "$root\target\unpackaged.cmd"
if (Get-CimInstance Win32_Process -Filter "Name = 'cmd.exe'" | Where-Object CommandLine -Like '*\target\unpackaged.cmd*') { throw 'another run of this goes on already: one after the other' }
$exe = Get-ChildItem "$root\target\debug" -Recurse -Filter 'H3VR2_Coop_Installer-*.exe' | Sort-Object LastWriteTime | Select-Object -Last 1
if (-not $exe) { throw 'the tests have not been built: cargo test --no-run' }
if (-not $Log) { $Log = "$root\target\unpackaged.txt" }
Remove-Item $Log -ErrorAction SilentlyContinue
# The real link belongs to Meta's app. No test may touch it, and that is looked at here.
function Get-RealLink { (reg query 'HKCU\Software\Classes\oculus' /s 2>&1) -join "`n" }
$real = Get-RealLink
[IO.File]::WriteAllLines($run, @('@echo off', 'chcp 65001 >nul') + ($Set | ForEach-Object { "set `"$($_ -replace '%', '%%')`"" }) + "`"$($exe.FullName)`" $Tests --include-ignored --test-threads 1$(if ($Show) { ' --nocapture' }) >`"$Log`" 2>&1")
$hidden = New-CimInstance -CimClass (Get-CimClass Win32_ProcessStartup) -Property @{ ShowWindow = [uint16]0 } -ClientOnly
$started = Invoke-CimMethod Win32_Process -MethodName Create -Arguments @{ CommandLine = "cmd.exe /d /c `"`"$run`"`""; CurrentDirectory = $root; ProcessStartupInformation = $hidden }
if ($started.ReturnValue) { throw "Windows did not start it: $($started.ReturnValue)" }
$end = (Get-Date).AddMinutes($Minutes)
while ((Get-Process -Id $started.ProcessId -ErrorAction SilentlyContinue) -and (Get-Date) -lt $end) { Start-Sleep -Milliseconds 300 }
$said = Get-Content $Log -Encoding utf8
$said
if (Get-Process -Id $started.ProcessId -ErrorAction SilentlyContinue) { 'STILL RUNNING'; exit 2 }
if ((Get-RealLink) -cne $real) { 'THE REAL oculus: LINK HAS CHANGED'; exit 3 }
if ($said -match '^running 0 tests') { "no test is called $Tests in $($exe.Name). The newest one has to be built with all features: cargo test --no-run"; exit 4 }
if (-not ($said -match '^test result: ok')) { exit 1 }
