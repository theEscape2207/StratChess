<#
.SYNOPSIS
    Dispatch a strength-lab run, print its URL and when it ends in Copenhagen time.

.DESCRIPTION
    Wraps 'gh workflow run strength.yml' so the end time comes from the run itself
    rather than from mental arithmetic across time zones. The workflow's
    setup job announces the run's expected end in UTC ("Announce the slots held");
    this script waits for that annotation, converts it to Europe/Copenhagen, and
    prints it. The duration estimate therefore has one source: strength.yml.

    Before dispatching it refuses when a lab run is already pending: GitHub keeps
    one pending run per concurrency group, so a new dispatch would silently cancel
    it. After dispatching, a run that queues behind a running lab is reported as
    queued, without an end time.

    When the end is more than an hour away, or unknown, it prints a reminder to end
    the session with a start prompt for reading the result: an idle session gets
    compacted after about 55 minutes.

    Exit 0 dispatched (estimate printed or queued), 1 refused, failed or setup rejected
    the run.

.PARAMETER Ref
    Branch (or tag) to measure; it must exist on origin.

.PARAMETER ReferenceRef
    strength.yml's reference_ref: merge-base, a tag or a SHA.

.PARAMETER Batch
    full (the ship gate), max (only on the owner's go: holds all 20 CI slots),
    normal or custom.

.PARAMETER Field
    Any other strength.yml input as name=value, passed through as -f, e.g.
    -Field 'candidate_uci_options=Contempt=20'.

.PARAMETER SelfTest
    Run the end-time and reminder logic against fixed cases and exit.

.HOW TO INVOKE
    pwsh -File Scripts/Start-StrengthLab.ps1 -Ref my-branch
    pwsh -File Scripts/Start-StrengthLab.ps1 -Ref my-branch -Field 'candidate_uci_options=Contempt=20'
    pwsh -File Scripts/Start-StrengthLab.ps1 -SelfTest
#>

[CmdletBinding(DefaultParameterSetName = 'Run')]
param(
    [Parameter(Mandatory, ParameterSetName = 'Run')]
    [string]$Ref,

    [Parameter(ParameterSetName = 'Run')]
    [string]$ReferenceRef = 'merge-base',

    [Parameter(ParameterSetName = 'Run')]
    [string]$Batch = 'full',

    [Parameter(ParameterSetName = 'Run')]
    [AllowEmptyCollection()]
    [string[]]$Field = @(),

    [Parameter(Mandatory, ParameterSetName = 'SelfTest')]
    [switch]$SelfTest
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$script:OwnerZone = [TimeZoneInfo]::FindSystemTimeZoneById('Europe/Copenhagen')
$script:StartPromptAfterMinutes = 60
$script:Invariant = [Globalization.CultureInfo]::InvariantCulture
$script:SetupTimeoutMinutes = 5

function ConvertTo-Utc {
    param([Parameter(Mandatory)]$Value)

    # ConvertFrom-Json already yields a [datetime]; only a string is parsed.
    if ($Value -is [datetime]) { return $Value.ToUniversalTime() }
    return [datetime]::Parse($Value, $script:Invariant,
        [Globalization.DateTimeStyles]::AdjustToUniversal -bor [Globalization.DateTimeStyles]::AssumeUniversal)
}

function Get-AnnouncedEnd {
    <#
      .SYNOPSIS
        The "~HH:MM UTC" end from setup's announcement, as a [timespan] time of day,
        or $null when the announcement carries no estimate.
    #>
    param([Parameter(Mandatory)][AllowEmptyString()][string]$Message)

    $m = [regex]::Match($Message, 'ending ~(\d{2}):(\d{2}) UTC')
    if (-not $m.Success) { return $null }
    return [timespan]::new([int]::Parse($m.Groups[1].Value, $script:Invariant),
        [int]::Parse($m.Groups[2].Value, $script:Invariant), 0)
}

function Resolve-EndUtc {
    <#
      .SYNOPSIS
        The first UTC instant at or after AnchorUtc whose time of day is TimeOfDay.
        The announcement carries no date; an end earlier in the day than the
        announcement itself is on the next day.
    #>
    param([Parameter(Mandatory)][timespan]$TimeOfDay, [Parameter(Mandatory)][datetime]$AnchorUtc)

    $candidate = [datetime]::SpecifyKind($AnchorUtc.Date + $TimeOfDay, [DateTimeKind]::Utc)
    if ($candidate -lt $AnchorUtc) { $candidate = $candidate.AddDays(1) }
    return $candidate
}

function Format-OwnerTime {
    param([Parameter(Mandatory)][datetime]$Utc)

    $local = [TimeZoneInfo]::ConvertTimeFromUtc($Utc, $script:OwnerZone)
    return $local.ToString('HH:mm', $script:Invariant)
}

function Test-NeedsStartPrompt {
    <#
      .SYNOPSIS
        True when the session should end with a start prompt: the end is unknown or
        more than StartPromptAfterMinutes away.
    #>
    param([AllowNull()][Nullable[datetime]]$EndUtc, [Parameter(Mandatory)][datetime]$NowUtc)

    if ($null -eq $EndUtc) { return $true }
    return ($EndUtc - $NowUtc).TotalMinutes -gt $script:StartPromptAfterMinutes
}

function Format-EndLine {
    param([Parameter(Mandatory)][datetime]$EndUtc, [Parameter(Mandatory)][bool]$Waved)

    $sprtNote = if ($Waved) { ', earlier if the SPRT decides at a wave' } else { '' }
    return ('Ends ~{0} Copenhagen ({1} UTC){2}.' -f
        (Format-OwnerTime $EndUtc), $EndUtc.ToString('HH:mm', $script:Invariant), $sprtNote)
}

$script:StartPromptReminder = 'Reminder: end this session with a start prompt for reading the result; an idle session is compacted after ~55 min.'

function Invoke-SelfTest {
    $failures = 0
    $cases = @(
        # Name, announced HH:MM, anchor (UTC), expected Copenhagen end
        @{ Name = 'winter +1 h';                 Hhmm = '12:15'; Anchor = '2026-12-08T08:00:00Z'; Expect = '13:15' }
        @{ Name = 'summer +2 h';                 Hhmm = '12:15'; Anchor = '2026-07-08T08:00:00Z'; Expect = '14:15' }
        @{ Name = 'crosses midnight UTC';        Hhmm = '03:10'; Anchor = '2026-12-08T22:40:00Z'; Expect = '04:10' }
        # 2026-10-25 01:00 UTC: CEST (+2) -> CET (+1).
        @{ Name = 'autumn DST: before switch';   Hhmm = '00:30'; Anchor = '2026-10-24T21:00:00Z'; Expect = '02:30' }
        @{ Name = 'autumn DST: after switch';    Hhmm = '03:00'; Anchor = '2026-10-24T22:00:00Z'; Expect = '04:00' }
        # 2027-03-28 01:00 UTC: CET (+1) -> CEST (+2).
        @{ Name = 'spring DST: before switch';   Hhmm = '00:30'; Anchor = '2027-03-27T21:00:00Z'; Expect = '01:30' }
        @{ Name = 'spring DST: after switch';    Hhmm = '02:00'; Anchor = '2027-03-27T22:00:00Z'; Expect = '04:00' }
    )
    foreach ($c in $cases) {
        $message = "Batch full holds 18 of 20 concurrent-job slots, leaving 2 for PR CI; at most 4 h 39 min, ending ~$($c.Hhmm) UTC at the earliest, later while PR CI holds slots."
        $end = Resolve-EndUtc -TimeOfDay (Get-AnnouncedEnd $message) -AnchorUtc (ConvertTo-Utc $c.Anchor)
        $actual = Format-OwnerTime $end
        if ($actual -eq $c.Expect) { Write-Host "  PASS  $($c.Name)" -ForegroundColor Green }
        else { Write-Host "  FAIL  $($c.Name): expected $($c.Expect), got $actual" -ForegroundColor Red; $failures++ }
    }

    $now = ConvertTo-Utc '2026-12-10T12:00:00Z'
    $checks = @(
        @{ Name = 'midnight end lands on the next day'; Actual = (Resolve-EndUtc -TimeOfDay ([timespan]'03:10:00') -AnchorUtc (ConvertTo-Utc '2026-12-08T22:40:00Z')).ToString('yyyy-MM-dd', $script:Invariant); Expect = '2026-12-09' }
        @{ Name = 'datetime input stays UTC';  Actual = (ConvertTo-Utc ([datetime]::SpecifyKind([datetime]'2026-12-10T12:00:00', [DateTimeKind]::Utc))).ToString('HH:mm', $script:Invariant); Expect = '12:00' }
        @{ Name = 'no estimate parses to null';  Actual = ($null -eq (Get-AnnouncedEnd 'Batch custom holds 4 of 20 concurrent-job slots, leaving 16 for PR CI; no end-time estimate outside 10+0.1, Threads=1, concurrency 3.')); Expect = $true }
        @{ Name = '59 min away: no reminder';    Actual = (Test-NeedsStartPrompt -EndUtc $now.AddMinutes(59) -NowUtc $now); Expect = $false }
        @{ Name = '61 min away: reminder';       Actual = (Test-NeedsStartPrompt -EndUtc $now.AddMinutes(61) -NowUtc $now); Expect = $true }
        @{ Name = 'unknown end: reminder';       Actual = (Test-NeedsStartPrompt -EndUtc $null -NowUtc $now); Expect = $true }
        @{ Name = 'waved line names the SPRT';   Actual = ((Format-EndLine -EndUtc $now -Waved $true) -match 'SPRT'); Expect = $true }
        @{ Name = 'fixed line omits the SPRT';   Actual = ((Format-EndLine -EndUtc $now -Waved $false) -match 'SPRT'); Expect = $false }
    )
    foreach ($c in $checks) {
        if ("$($c.Actual)" -eq "$($c.Expect)") { Write-Host "  PASS  $($c.Name)" -ForegroundColor Green }
        else { Write-Host "  FAIL  $($c.Name): expected '$($c.Expect)', got '$($c.Actual)'" -ForegroundColor Red; $failures++ }
    }

    if ($failures -gt 0) { Write-Host "$failures self-test case(s) FAILED." -ForegroundColor Red; return $false }
    Write-Host 'Self-test PASSED.' -ForegroundColor Green
    return $true
}

if ($SelfTest) {
    if (Invoke-SelfTest) { exit 0 }
    exit 1
}

# ----------------------------------------------------------------------------------
# Dispatch
# ----------------------------------------------------------------------------------
Set-Location (Split-Path -Parent $PSScriptRoot)

function Invoke-Gh {
    param([Parameter(Mandatory)][string[]]$Argument)

    $out = & gh @Argument
    if ($LASTEXITCODE -ne 0) { throw "gh $($Argument -join ' ') exited $LASTEXITCODE" }
    return ($out | Out-String)
}

function Get-LabRuns {
    $json = Invoke-Gh -Argument @('run', 'list', '--workflow', 'strength.yml', '--limit', '20',
        '--json', 'databaseId,status,url,createdAt,startedAt,headBranch')
    return @($json | ConvertFrom-Json)
}

$before = @(Get-LabRuns)
$pending = @($before | Where-Object { $_.status -in @('queued', 'pending', 'waiting', 'requested') })
if ($pending.Count -gt 0) {
    Write-Host "REFUSED: lab run $($pending[0].url) is already waiting. GitHub keeps one pending run per" -ForegroundColor Red
    Write-Host '  concurrency group, so a new dispatch would silently cancel it. Dispatch after it starts.' -ForegroundColor Red
    exit 1
}
$knownIds = @($before | ForEach-Object { $_.databaseId })

$dispatchArgs = @('workflow', 'run', 'strength.yml', '--ref', $Ref, '-f', "reference_ref=$ReferenceRef", '-f', "batch=$Batch")
foreach ($f in $Field) { $dispatchArgs += @('-f', $f) }
Invoke-Gh -Argument $dispatchArgs | Out-Host

# The dispatch API returns no run id; the new run is the one that was not there before.
$run = $null
for ($i = 0; $i -lt 15 -and -not $run; $i++) {
    Start-Sleep -Seconds 2
    $run = @(Get-LabRuns | Where-Object { $_.databaseId -notin $knownIds -and $_.headBranch -eq $Ref }) | Select-Object -First 1
}
if (-not $run) {
    Write-Host "Dispatched, but no new strength.yml run on '$Ref' appeared within 30 s; do not re-dispatch. Find it with: gh run list --workflow strength.yml" -ForegroundColor Yellow
    exit 0
}
Write-Host "Run: $($run.url)" -ForegroundColor Cyan

$running = @(Get-LabRuns | Where-Object { $_.status -eq 'in_progress' -and $_.databaseId -ne $run.databaseId })
if ($running.Count -gt 0) {
    $since = Format-OwnerTime (ConvertTo-Utc $running[0].startedAt)
    Write-Host "Queued behind $($running[0].url) (running since $since Copenhagen); this run starts when that one ends." -ForegroundColor Yellow
    Write-Host $script:StartPromptReminder -ForegroundColor Yellow
    exit 0
}

# Wait for setup to finish: its last step announces the slots held and the end.
$deadline = (Get-Date).ToUniversalTime().AddMinutes($script:SetupTimeoutMinutes)
$setup = $null
while ((Get-Date).ToUniversalTime() -lt $deadline) {
    $jobs = @(((Invoke-Gh -Argument @('run', 'view', "$($run.databaseId)", '--json', 'jobs')) | ConvertFrom-Json).jobs)
    $setup = @($jobs | Where-Object { $_.name -eq 'setup' }) | Select-Object -First 1
    if ($setup -and $setup.status -eq 'completed') { break }
    Start-Sleep -Seconds 10
}
if (-not $setup -or $setup.status -ne 'completed') {
    Write-Host "setup did not finish within $($script:SetupTimeoutMinutes) min; read the end time from the run summary." -ForegroundColor Yellow
    Write-Host $script:StartPromptReminder -ForegroundColor Yellow
    exit 0
}
if ($setup.conclusion -ne 'success') {
    Write-Host "setup refused the run ($($setup.conclusion)): $($run.url)" -ForegroundColor Red
    exit 1
}

$repo = ((Invoke-Gh -Argument @('repo', 'view', '--json', 'nameWithOwner')) | ConvertFrom-Json).nameWithOwner
$annotations = @((Invoke-Gh -Argument @('api', "repos/$repo/check-runs/$($setup.databaseId)/annotations")) | ConvertFrom-Json)
$announcement = @($annotations | Where-Object { $_.message -like 'Batch *' }) | Select-Object -First 1
if (-not $announcement) {
    Write-Host 'setup made no announcement; read the end time from the run summary.' -ForegroundColor Yellow
    Write-Host $script:StartPromptReminder -ForegroundColor Yellow
    exit 0
}
Write-Host $announcement.message

$nowUtc = (Get-Date).ToUniversalTime()
$timeOfDay = Get-AnnouncedEnd $announcement.message
$endUtc = $null
if ($null -ne $timeOfDay) {
    $endUtc = Resolve-EndUtc -TimeOfDay $timeOfDay -AnchorUtc (ConvertTo-Utc $setup.completedAt)
    Write-Host (Format-EndLine -EndUtc $endUtc -Waved ($announcement.message -match 'at most')) -ForegroundColor Green
}
if (Test-NeedsStartPrompt -EndUtc $endUtc -NowUtc $nowUtc) {
    Write-Host $script:StartPromptReminder -ForegroundColor Yellow
}
exit 0
