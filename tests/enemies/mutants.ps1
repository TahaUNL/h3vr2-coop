# Proves that the tests of the enemies feature can fail. Every COOP_MUT("name") in src\game\enemies is a
# deliberately broken variant; for each one the test named in mutants.txt must fail when it is switched on,
# and pass when it is not. Also fails when a variant has no test or a test no variant.
#
#   .\tests\enemies\mutants.ps1                 all of them (builds first)
#   .\tests\enemies\mutants.ps1 -Only kill      those whose name contains "kill"
param([string]$Only = '', [switch]$NoBuild)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not $NoBuild) {
    & (Join-Path $root 'build-host.ps1') -Suite enemies -Jobs 2 -NoRun | Out-Null
    if ($LASTEXITCODE -ne 0) { Write-Host 'MUTANTS FAILED: the suite does not build' -ForegroundColor Red; exit 1 }
}
$exe = Join-Path $root 'build\host\enemies\enemies_tests.exe'

$tests = [ordered]@{}
foreach ($line in Get-Content (Join-Path $PSScriptRoot 'mutants.txt')) {
    $line = ($line -replace '#.*$', '').Trim()
    if (-not $line) { continue }
    $name, $test = $line -split '\s+', 2
    $tests[$name] = $test
}

$problems = @()
$sources = @(Get-ChildItem (Join-Path $root 'src\game\enemies') -File)   # those of the glue: lab\enemies\mutants.ps1
$used = @($sources | Select-String -Pattern 'COOP_MUT\("([a-z0-9_]+)"\)' -AllMatches | ForEach-Object { $_.Matches } |
    ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)
foreach ($u in $used) { if (-not $tests.Contains($u)) { $problems += "no test for $u" } }
foreach ($k in $tests.Keys) { if ($k -notin $used) { $problems += "$k is not in the sources" } }

# A broken variant may hang: then it is stopped, which counts as noticed.
function Invoke-Test([string]$Test, [string]$Mutation) {
    $start = [Diagnostics.ProcessStartInfo]::new($exe, "--filter $Test")
    $start.RedirectStandardOutput = $start.RedirectStandardError = $true
    $start.UseShellExecute = $false
    if ($Mutation) { $start.Environment['COOP_MUT'] = $Mutation } else { [void]$start.Environment.Remove('COOP_MUT') }
    $process = [Diagnostics.Process]::Start($start)
    $output = $process.StandardOutput.ReadToEndAsync()
    [void]$process.StandardError.ReadToEndAsync()
    # By its own time and not by the clock: on a full PC it gets little of that. One that sleeps uses none: ten minutes.
    for ($quarters = 0; -not ($ended = $process.WaitForExit(250)); $quarters++) {
        if ($process.TotalProcessorTime.TotalSeconds -gt 20 -or $quarters -gt 4 * 600) { break }
    }
    if (-not $ended) { $process.Kill($true); $process.WaitForExit() }
    $lines = $output.Result -split "`r?`n"
    [pscustomobject]@{
        Code  = $(if ($ended) { $process.ExitCode } else { 1 })
        Ran   = -not $ended -or [bool]($lines | Select-String '^\[ (PASS|FAIL) \]')
        First = $(if ($ended) { $lines | Select-String 'FAILED ' | Select-Object -First 1 } else { 'hangs' })
    }
}

$caught = 0
foreach ($k in $tests.Keys) {
    if ($Only -and $k -notmatch $Only) { continue }
    $right = Invoke-Test $tests[$k] ''
    $broken = Invoke-Test $tests[$k] $k
    if (-not $right.Ran) { $problems += "no test $($tests[$k]) (for $k)"; continue }
    if ($right.Code -ne 0) { $problems += "$($tests[$k]) fails without any variant"; continue }
    if ($broken.Code -eq 0) { $problems += "$k is not noticed by $($tests[$k])"; continue }
    $caught++
    Write-Host ('{0,-28} caught by {1}' -f $k, $tests[$k])
    if ($broken.First) { Write-Host "    $($broken.First.ToString().Trim())" }
}
if ($problems) { $problems | ForEach-Object { Write-Host $_ }; Write-Host "MUTANTS FAILED: $caught caught, $($problems.Count) problem(s)" -ForegroundColor Red; exit 1 }
Write-Host "MUTANTS OK: $caught broken variants, all caught" -ForegroundColor Green
exit 0
