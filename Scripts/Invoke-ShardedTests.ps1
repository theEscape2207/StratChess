<#
.SYNOPSIS
    Run the Catch2 test binary as several parallel shards and report one verdict.

.DESCRIPTION
    Used by build.ps1 (fast and extended tiers) and by the PR workflow on both platforms.

    Catch2 shuffles the tests before it cuts them into shards, so shards only partition the
    suite when all of them get the same seed. With different seeds some tests run twice and
    others never, and every shard still passes. Hence two rules here:

      - one seed, printed, goes to every shard;
      - the tests the shards report by name must be exactly those --list-tests names. Counts
        prove nothing: overlapping shards still hold a quarter of the suite each.

    A failing shard's whole output is printed. Reproduce it with the command printed beside it.

.PARAMETER Exe
    The test binary. Required unless -SelfTest.

.PARAMETER Filter
    Catch2 test filter. Default '~[slow]', the fast tier. '' runs what the bare binary does;
    '*' is wider, because it also matches hidden [.] tests.

.PARAMETER SelfTest
    Run the verdict and argument cases and exit. Pure: starts no process.

.OUTPUTS
    Exit code 0 when every shard passed and together they ran every test, 1 otherwise.

.HOW TO INVOKE
    pwsh -ExecutionPolicy Bypass -File C:\...\Scripts\Invoke-ShardedTests.ps1 -Exe C:\...\StratChessTests.exe
#>
[CmdletBinding()]
param(
    [string]$Exe,
    [string]$Filter = '~[slow]',
    [switch]$SelfTest
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# The CI runners' vCPU count.
$MaxShards = 4

# An empty filter must vanish rather than reach Catch2 as an empty argument.
function Get-FilterArgument {
    param([Parameter(Mandatory)][AllowEmptyString()][string]$TestFilter)
    return @(@($TestFilter) -ne '')
}

function Get-ShardArgument {
    param(
        [Parameter(Mandatory)][AllowEmptyString()][string]$TestFilter,
        [Parameter(Mandatory)][int]$Count,
        [Parameter(Mandatory)][int]$Index,
        [Parameter(Mandatory)][uint32]$Seed,
        # Where the one-line-per-test report goes; empty for the command printed to a reader.
        [string]$NameFile = ''
    )
    $report = if ($NameFile) { @('--reporter', 'console', '--reporter', "automake::out=$NameFile") } else { @() }
    return @(Get-FilterArgument -TestFilter $TestFilter) + @('--order', 'rand', '--rng-seed', "$Seed", '--shard-count', "$Count", '--shard-index', "$Index") + $report
}

# Pure: the test names in an automake report, one per test case that ran.
function Get-ReportedName {
    param([Parameter(Mandatory)][AllowEmptyString()][string]$Report)

    return @([regex]::Matches($Report, '(?m)^:test-result: [A-Z]+ (.*?)\s*$') | ForEach-Object { $_.Groups[1].Value.Trim() })
}

# Pure: the reasons this set of shard results is not a pass. Empty means it is.
function Get-ShardFailure {
    param(
        [Parameter(Mandatory)][string[]]$Listed,
        [Parameter(Mandatory)][AllowEmptyCollection()][object[]]$Result
    )

    $reasons = @($Result | Where-Object { $_.ExitCode -ne 0 } | ForEach-Object { "shard $($_.Index) exited $($_.ExitCode)" })
    # A crashed shard reports too few names; its exit code is the finding.
    if ($reasons.Count -gt 0) { return $reasons }

    # Counted rather than a set: two tests may share a name.
    $balance = [System.Collections.Generic.Dictionary[string, int]]::new([System.StringComparer]::Ordinal)
    foreach ($name in $Listed) { $balance[$name] = ($balance.ContainsKey($name) ? $balance[$name] : 0) + 1 }
    foreach ($r in $Result) {
        foreach ($name in $r.Names) { $balance[$name] = ($balance.ContainsKey($name) ? $balance[$name] : 0) - 1 }
    }
    $missed = @($balance.Keys | Where-Object { $balance[$_] -gt 0 })
    $extra = @($balance.Keys | Where-Object { $balance[$_] -lt 0 })
    if ($missed.Count -gt 0) { $reasons += "$($missed.Count) listed test(s) never ran, e.g. '$($missed[0])'" }
    if ($extra.Count -gt 0) { $reasons += "$($extra.Count) test(s) ran more than once or are not listed, e.g. '$($extra[0])'" }
    return $reasons
}

function Start-TestProcess {
    param([Parameter(Mandatory)][string]$Path, [Parameter(Mandatory)][string[]]$Argument)

    $info = [System.Diagnostics.ProcessStartInfo]::new($Path)
    foreach ($a in $Argument) { $info.ArgumentList.Add($a) }
    $info.WorkingDirectory = $PWD.ProviderPath
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    # Test names hold non-ASCII characters, and the console code page would mangle them.
    $info.StandardOutputEncoding = [System.Text.Encoding]::UTF8
    $info.StandardErrorEncoding = [System.Text.Encoding]::UTF8
    $started = [datetime]::Now
    $process = [System.Diagnostics.Process]::Start($info)
    # Both pipes are drained from the start: a full one would block the child.
    return [pscustomobject]@{
        Process = $process
        # Process.StartTime is unreadable on Linux once the process has exited.
        Started = $started
        Stdout  = $process.StandardOutput.ReadToEndAsync()
        Stderr  = $process.StandardError.ReadToEndAsync()
    }
}

if ($SelfTest) {
    function New-Result { param([int]$Index, [int]$ExitCode, [string[]]$Names)
        return [pscustomobject]@{ Index = $Index; ExitCode = $ExitCode; Names = $Names } }

    $cases = @(
        @{ Name = 'shards that partition the list pass'; Listed = @('a', 'b', 'c', 'd')
           Result = @((New-Result 0 0 @('d', 'a')), (New-Result 1 0 @('c', 'b'))); Expect = @() }
        @{ Name = 'two tests sharing a name pass'; Listed = @('a', 'a')
           Result = @((New-Result 0 0 @('a')), (New-Result 1 0 @('a'))); Expect = @() }
        @{ Name = 'FALSIFY: overlapping shards fail although their counts add up'; Listed = @('a', 'b', 'c', 'd')
           Result = @((New-Result 0 0 @('a', 'b')), (New-Result 1 0 @('b', 'c')))
           Expect = @("1 listed test(s) never ran, e.g. 'd'", '1 test(s) ran more than once') }
        @{ Name = 'names differing only in case are different tests'; Listed = @('a', 'A')
           Result = @((New-Result 0 0 @('a')), (New-Result 1 0 @('a'))); Expect = @('never ran', 'more than once') }
        @{ Name = 'a failing shard is named'; Listed = @('a', 'b')
           Result = @((New-Result 0 0 @('a')), (New-Result 1 1 @('b'))); Expect = @('shard 1 exited 1') }
        @{ Name = 'a crashed shard is named, not its missing tests'; Listed = @('a', 'b')
           Result = @((New-Result 0 -1073741819 @()), (New-Result 1 0 @('b'))); Expect = @('shard 0 exited -1073741819') }
        @{ Name = 'exit 0 without a report fails'; Listed = @('a', 'b')
           Result = @((New-Result 0 0 @('a')), (New-Result 1 0 @())); Expect = @('never ran') }
        @{ Name = 'no shards at all fails'; Listed = @('a'); Result = @(); Expect = @('never ran') }
    )

    $failedCases = 0
    foreach ($case in $cases) {
        $reasons = @(Get-ShardFailure -Listed $case.Listed -Result $case.Result)
        $ok = $reasons.Count -eq $case.Expect.Count
        for ($n = 0; $ok -and $n -lt $reasons.Count; $n++) { $ok = $reasons[$n].Contains($case.Expect[$n]) }
        if ($ok) { Write-Host "  PASS  $($case.Name)" -ForegroundColor Green }
        else {
            $failedCases++
            Write-Host "  FAIL  $($case.Name): got '$($reasons -join '; ')', expected '$($case.Expect -join '; ')'" -ForegroundColor Red
        }
    }

    $seeds = @(0..3 | ForEach-Object {
            $line = Get-ShardArgument -TestFilter '~[slow]' -Count 4 -Index $_ -Seed 7
            $line[[array]::IndexOf($line, '--rng-seed') + 1] })
    if ($seeds.Count -eq 4 -and @($seeds | Select-Object -Unique).Count -eq 1) {
        Write-Host '  PASS  every shard gets the same seed' -ForegroundColor Green
    }
    else { $failedCases++; Write-Host "  FAIL  shard seeds differ: $($seeds -join ', ')" -ForegroundColor Red }

    $bare = @(Get-ShardArgument -TestFilter '' -Count 4 -Index 0 -Seed 7)
    if ($bare[0] -eq '--order') { Write-Host '  PASS  an empty filter passes no filter argument' -ForegroundColor Green }
    else { $failedCases++; Write-Host "  FAIL  an empty filter became '$($bare[0])'" -ForegroundColor Red }

    $names = @(Get-ReportedName -Report ":test-result: PASS first: a b`r`n:test-result: SKIP second`n:test-result: FAIL third`n")
    if (($names -join '|') -ceq 'first: a b|second|third') { Write-Host '  PASS  report lines give up their names' -ForegroundColor Green }
    else { $failedCases++; Write-Host "  FAIL  report parsed as '$($names -join '|')'" -ForegroundColor Red }

    if ($failedCases -gt 0) { Write-Host "$failedCases self-test case(s) FAILED." -ForegroundColor Red; exit 1 }
    Write-Host "All $($cases.Count + 3) self-test cases passed." -ForegroundColor Green
    exit 0
}

if (-not $Exe -or -not (Test-Path -LiteralPath $Exe)) {
    Write-Host "FAIL: test binary not found: '$Exe'" -ForegroundColor Red
    exit 1
}
$testBinary = (Resolve-Path -LiteralPath $Exe).ProviderPath

$listing = Start-TestProcess -Path $testBinary -Argument (@(Get-FilterArgument -TestFilter $Filter) + @('--list-tests', '--verbosity', 'quiet'))
$listing.Process.WaitForExit()
$listed = @($listing.Stdout.Result -split "`r?`n" | ForEach-Object { $_.Trim() } | Where-Object { $_ })
if ($listing.Process.ExitCode -ne 0 -or $listed.Count -eq 0) {
    Write-Host "FAIL: no tests listed for '$Filter' (exit $($listing.Process.ExitCode))" -ForegroundColor Red
    Write-Host $listing.Stderr.Result
    exit 1
}

# Catch2 exits non-zero for a shard that holds no test.
$shardCount = [math]::Min($MaxShards, $listed.Count)
$seed = [uint32](Get-Random -Minimum 1 -Maximum ([int]::MaxValue))
Write-Host "$($listed.Count) test cases in $shardCount shards, seed $seed"

$reportDir = Join-Path ([System.IO.Path]::GetTempPath()) "strat-shards-$([guid]::NewGuid())"
New-Item -ItemType Directory -Path $reportDir | Out-Null
$clock = [System.Diagnostics.Stopwatch]::StartNew()
$running = @(0..($shardCount - 1) | ForEach-Object {
        Start-TestProcess -Path $testBinary -Argument (
            Get-ShardArgument -TestFilter $Filter -Count $shardCount -Index $_ -Seed $seed `
                -NameFile (Join-Path $reportDir "$_.txt")) })

$results = @()
for ($i = 0; $i -lt $running.Count; $i++) {
    $shard = $running[$i]
    $shard.Process.WaitForExit()
    $nameFile = Join-Path $reportDir "$i.txt"
    $report = (Test-Path -LiteralPath $nameFile) ? [string](Get-Content -LiteralPath $nameFile -Raw) : ''
    $result = [pscustomobject]@{
        Index    = $i
        ExitCode = $shard.Process.ExitCode
        Names    = @(Get-ReportedName -Report $report)
        Output   = $shard.Stdout.Result + $shard.Stderr.Result
    }
    $results += $result
    $seconds = ($shard.Process.ExitTime - $shard.Started).TotalSeconds.ToString('F1', [cultureinfo]::InvariantCulture)
    if ($result.ExitCode -eq 0) {
        Write-Host "  PASS  shard $i ($($result.Names.Count) test cases, $seconds s)" -ForegroundColor Green
    }
    else {
        Write-Host "  FAIL  shard $i (exit $($result.ExitCode), $seconds s)" -ForegroundColor Red
        Write-Host $result.Output
        $again = (Get-ShardArgument -TestFilter $Filter -Count $shardCount -Index $i -Seed $seed) -join ' '
        Write-Host "  Reproduce: $testBinary $again" -ForegroundColor Yellow
    }
}

Remove-Item -LiteralPath $reportDir -Recurse -Force -ErrorAction SilentlyContinue

$total = $clock.Elapsed.TotalSeconds.ToString('F1', [cultureinfo]::InvariantCulture)
$failures = @(Get-ShardFailure -Listed $listed -Result $results)
if ($failures.Count -gt 0) {
    $failures | ForEach-Object { Write-Host "FAIL: $_" -ForegroundColor Red }
    exit 1
}
Write-Host "All $($listed.Count) test cases passed in $total s." -ForegroundColor Green
exit 0
