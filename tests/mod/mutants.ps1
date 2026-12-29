# Proves that tests can fail. Every COOP_MUT("name") in the sources of a suite is a deliberately broken
# variant; for each one the test named in tests\<suite>\mutants.txt must fail when it is switched on, and
# pass when it is not. Also fails when a variant has no test or a test no variant.
#
#   .\tests\mod\mutants.ps1 [-Suite mod,panel] [-Only journal]
param([string[]]$Suite = @('mod', 'panel'), [string]$Only = '', [switch]$NoBuild, [int]$Jobs = 2)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$problems = @(); $caught = 0

# A broken variant may hang: then it is stopped, which counts as noticed.
function Invoke-Test([string]$Exe, [string]$Test, [string]$Mutation) {
    $start = [Diagnostics.ProcessStartInfo]::new($Exe, "--filter $Test")
    $start.WorkingDirectory = Split-Path $Exe
    $start.RedirectStandardOutput = $start.RedirectStandardError = $true
    $start.UseShellExecute = $false
    if ($Mutation) { $start.Environment['COOP_MUT'] = $Mutation } else { [void]$start.Environment.Remove('COOP_MUT') }
    $process = [Diagnostics.Process]::Start($start)
    $output = $process.StandardOutput.ReadToEndAsync()
    [void]$process.StandardError.ReadToEndAsync()
    $ended = $process.WaitForExit(20000)
    if (-not $ended) { $process.Kill($true); $process.WaitForExit() }
    $lines = $output.Result -split "`r?`n"
    [pscustomobject]@{
        Code  = $(if ($ended) { $process.ExitCode } else { 1 })
        Ran   = -not $ended -or [bool]($lines | Select-String '^\[ (PASS|FAIL) \]')
        First = $(if ($ended) { $lines | Select-String 'FAILED ' | Select-Object -First 1 } else { 'hangs' })
    }
}

foreach ($name in $Suite | ForEach-Object { $_ -split ',' }) {
    if (-not $NoBuild) {
        & (Join-Path $root 'build-host.ps1') -Suite $name -NoRun -Jobs $Jobs | Out-Null
        if ($LASTEXITCODE -ne 0) { Write-Host "MUTANTS FAILED: the suite $name does not build" -ForegroundColor Red; exit 1 }
    }
    $exe = Join-Path $root "build\host\$name\${name}_tests.exe"
    $list = Get-Content (Join-Path $root "tests\$name\mutants.txt")
    $folder = ($list | Select-String '^#\s*sources:\s*(\S+)').Matches[0].Groups[1].Value
    $tests = [ordered]@{}
    foreach ($line in $list) {
        $line = ($line -replace '#.*$', '').Trim()
        if (-not $line) { continue }
        $variant, $test = $line -split '\s+', 2
        $tests[$variant] = $test
    }
    # What is in a glue folder runs in the lab only, and has its own list there. (That of the results' hook: lab\scores.)
    $used = @(Get-ChildItem (Join-Path $root $folder) -Include *.cpp, *.hpp -Recurse | Where-Object FullName -notmatch '\\glue\\|\\scores_android\.' | Select-String -Pattern 'COOP_MUT\("([a-z0-9_]+)"\)' -AllMatches |
        ForEach-Object { $_.Matches } | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)
    foreach ($u in $used) { if (-not $tests.Contains($u)) { $problems += "no test for $u" } }
    foreach ($k in $tests.Keys) { if ($k -notin $used) { $problems += "$k is not in the sources" } }
    foreach ($k in $tests.Keys) {
        if ($Only -and $k -notmatch $Only) { continue }
        $right = Invoke-Test $exe $tests[$k] ''
        $broken = Invoke-Test $exe $tests[$k] $k
        if (-not $right.Ran) { $problems += "no test $($tests[$k]) (for $k)"; continue }
        if ($right.Code -ne 0) { $problems += "$($tests[$k]) fails without any variant"; continue }
        if ($broken.Code -eq 0) { $problems += "$k is not noticed by $($tests[$k])"; continue }
        $caught++
        Write-Host ('{0,-30} caught by {1}' -f $k, $tests[$k])
        if ($broken.First) { Write-Host "    $($broken.First.ToString().Trim())" }
    }
}
if ($problems) { $problems | ForEach-Object { Write-Host $_ }; Write-Host "MUTANTS FAILED: $caught caught, $($problems.Count) problem(s)" -ForegroundColor Red; exit 1 }
Write-Host "MUTANTS OK: $caught broken variants, all caught" -ForegroundColor Green
exit 0
