<#
.SYNOPSIS
    Compare two engine builds for behavioural identity at fixed depth.

.DESCRIPTION
    The gate CLAUDE.md and Docs/Workflow.md name for a change that claims to
    preserve behaviour: "identical node counts and best moves at Threads=1".
    Run-Bench measures nps and Run-EloMatch measures strength; this is the third
    question — do two binaries search the same tree and reach the same answer.

    Per position, at Threads=1 and a fixed depth, it compares EVERY per-iteration
    'info depth' line — depth, score, nodes and the full PV — plus the final line
    and 'bestmove', with the wall-clock 'time' and reporting-only 'hashfull'
    fields stripped, since neither describes search behaviour. Comparing just the last
    line is a weaker check: two builds can agree on the answer and disagree on how
    they reached it, and for a refactor the path is exactly what is under test.

    Every 'info string' line the search emits is compared too — the node split and
    the trigger counters (frontier, lmp, quietsee, singular, ttstats, aspiration) — so a change that
    rewords, drops or adds one fails the gate. The exceptions are compared only when
    BOTH builds emit them, and a one-sided line is reported rather than counted as a
    difference:
      - 'treenodes', the node split. A build predating it emits none,
        the normal case for an old baseline.
      - 'ordering', 'lmr', 'lmrhistory', 'lmrcut', 'nodetypes', 'nullmove', 'pruning',
        'qsearch', 'correction', 'probcut' and 'razor', the STRAT_SEARCH_PROFILE lines. A profile build then
        compares against a default build of the same commit, which proves node
        identity only; the tests pin those lines' wording.

    WHAT THIS CANNOT ANSWER. Where node counts change by design — an evaluation
    term, a move-ordering change — a difference here is the intended effect, not a
    finding. Run-Bench plus an SPRT is the route for those. This is a gate only for
    changes that claim to change nothing.

    Nor does it cover behaviour under abort: a fixed-depth search never runs the
    clock out, so anything about what an interrupted search stores or reports is
    outside it (that is what #299's SPRT was for).

    INLINING. Identical node counts cannot show a function the compiler stopped
    inlining: a per-node callee of pvs() moved to another file stops being inlined
    by Release ThinLTO and costs a call on every node. So when both binaries have the linker
    map their own link wrote beside them (<exe>.map), the run also lists the engine
    functions only the after build has out of line. Each is new code or a call the
    before build inlined; one on the per-node path costs nps. The list informs and
    never changes the exit code. A map whose time is not the exe's is another
    link's and is not read.

.PARAMETER After
    The candidate binary. Required.

.PARAMETER Before
    The baseline binary, when you already have one. Mutually exclusive with
    -BaselineRef.

.PARAMETER BaselineRef
    Build the baseline from a git ref instead (typically origin/main), in a
    throwaway detached worktree, and cache the result per commit under -CacheRoot.
    Mutually exclusive with -Before.

    This exists because building the "before" side by hand is where the check goes
    wrong. Checking out a file list over the working tree cannot restore a file
    that the baseline never had, so a NEW file stays in the tree and is compiled
    into the "before" build — and CMakeLists.txt globs with CONFIGURE_DEPENDS, so
    a stray new .cpp is picked up with nothing to notice it. That build is not a
    baseline; it is the candidate minus part of the diff. Building a whole tree at
    a ref is correct by construction and needs no file list.

    Not implemented with 'git stash push -u' either, though that is also correct
    by construction: the stash stack is shared with every other worktree of this
    repo and another session can pop what this one pushed (CLAUDE.md).

.PARAMETER Depth
    Fixed search depth. Default 12, matching Run-Bench.ps1 and the equivalence
    results already recorded in Docs/Changelog.md, so one depth is quoted across
    the measurement scripts. Deeper is a strictly stronger check here — every
    additional iteration is another compared line — and unlike Run-Bench there is
    no lower bound to respect, since nothing is being timed. The cost is search
    time on both binaries, twelve searches for the built-in set.

    Completion is strict: every position must emit both `info depth <Depth>` and
    `bestmove`. A terminal, mate, or other early-stop custom position that ends
    before -Depth is rejected rather than compared as a fixed-depth result.
    Choose nonterminal positions or lower -Depth for custom suites.

.PARAMETER Positions
    Optional file of positions, one per line; blank lines and lines starting with
    '#' are ignored. Each line is either a UCI position argument ('startpos',
    'startpos moves e2e4 e7e5', 'fen <FEN>') or a bare FEN, which is accepted and
    prefixed with 'fen'. Every FEN needs its side-to-move field or the engine
    silently answers for the wrong side (bug #46).

    Defaults to the built-in set of six from issue #330.

.PARAMETER Config
    Configuration for a -BaselineRef build. Defaults to the candidate's own,
    inferred from its build/<preset>/ path, else Release.

.PARAMETER CacheRoot
    Where -BaselineRef builds are cached. Defaults to StratChessSupport\Equivalence
    beside the main checkout, the same placement build.ps1 uses for its shared dependency
    cache.

.PARAMETER AllowSameBinary
    Compare a binary against itself. Refused by default, because a run that
    silently did that reports "identical" exactly as confidently as a real pass.
    Deliberately doing it is the harness's own determinism check.

.PARAMETER SelfTest
    Run the comparator's assertion table and exit. No engine, no build.

.OUTPUTS
    Exit code 0 when every position is identical, 1 otherwise.

.HOW TO INVOKE (from bash, cmd, or PowerShell)
    pwsh -ExecutionPolicy Bypass -File C:\...\Scripts\Compare-SearchEquivalence.ps1 -After <exe> -BaselineRef origin/main

.EXAMPLE
    # The usual gate: candidate you just built, baseline built from origin/main.
    Compare-SearchEquivalence.ps1 -After .\build\windows-clang-cl\StratChessEvolved.exe -BaselineRef origin/main

.EXAMPLE
    # Two binaries you already have.
    Compare-SearchEquivalence.ps1 -Before .\before.exe -After .\build\windows-clang-cl\StratChessEvolved.exe -Depth 14

.EXAMPLE
    Compare-SearchEquivalence.ps1 -SelfTest
#>
[CmdletBinding()]
param(
    [string]$After = '',

    [string]$Before = '',

    [string]$BaselineRef = '',

    [ValidateRange(1, 30)]
    [int]$Depth = 12,

    [string]$Positions = '',

    [ValidateSet('Release', 'Debug')]
    [string]$Config = '',

    [string]$CacheRoot = '',

    [switch]$AllowSameBinary,

    [switch]$SelfTest
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

# Threads is deliberately not a parameter. Lazy SMP makes node counts
# non-deterministic, so at Threads>1 there is no equivalence to check and a
# reported difference would mean nothing.
$ThreadCount = 1

# How far apart a map's and its exe's write times may be and still be one link (Test-MapFromSameLink).
$MapLinkToleranceSeconds = 10

. (Join-Path $PSScriptRoot 'LinkerMap.ps1')
. (Join-Path $PSScriptRoot 'LinkerMapPairing.ps1')

# Issue #330's set: two positions reached by a move list and four FENs spanning
# middlegame, endgame and a sharp tactical position. Every FEN carries its
# side-to-move field (bug #46).
$DefaultPositions = @(
    @{ Name = 'startpos';    Spec = 'startpos' }
    @{ Name = 'ruy-lopez';   Spec = 'startpos moves e2e4 e7e5 g1f3 b8c6 f1b5' }
    @{ Name = 'kiwipete';    Spec = 'fen r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1' }
    @{ Name = 'rook-endgm';  Spec = 'fen 8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1' }
    @{ Name = 'attack-mid';  Spec = 'fen rn3k1r/pp2bBpp/2p2n2/q5N1/3P4/1P6/P1P3PP/R1BQ1RK1 w - - 0 1' }
    @{ Name = 'quiet-mid';   Spec = 'fen 4rrk1/pp1n1pp1/3bp2p/3p4/2PP4/1P1B1N2/P4PPP/R2QR1K1 w - - 0 1' }
)

# ---------------------------------------------------------------------------
# Pure helpers — everything -SelfTest asserts lives here
# ---------------------------------------------------------------------------

function ConvertTo-PositionSpec {
    <#
        A line of a positions file into a UCI 'position' argument. A bare FEN is
        accepted so a Run-Bench positions file works here unchanged.
    #>
    param([Parameter(Mandatory)][string]$Line)

    $t = $Line.Trim()
    if ($t -match '^(startpos|fen)\b') { return $t }
    return "fen $t"
}

function ConvertTo-ComparableLines {
    <#
        Engine output into the lines that carry search behaviour, normalised.

        'time' and 'nps' are stripped because they are wall clock and legitimately
        differ between two runs of the SAME binary. 'hashfull' is sampled telemetry and
        can differ without the search tree changing. 'seldepth' is a property of the
        search, but older builds do not print it, so keeping it would fail every
        old-vs-new comparison; every other field on these lines is a property of the search.

        The final 'info depth' line keeps only its first pv move: an older baseline
        prints that move alone, and the full line repeats the last iteration's,
        which is compared already.

        Every 'info string' line from the first 'info depth' on is kept verbatim: those
        are what `go` reports (node split, trigger counters), so a change that rewords,
        drops or adds one is a difference. Everything before — the 'uci' banner, option
        echoes, position diagnostics — is dropped: it says nothing about the search.
    #>
    param([Parameter(Mandatory)][AllowEmptyString()][string]$Output)

    $inSearch = $false
    $kept = foreach ($raw in ($Output -split "`r?`n")) {
        $line = $raw.Trim()
        if ($line -match '^info depth \d+') { $inSearch = $true }
        if ($line -match '^info depth \d+' -or $line -match '^bestmove ') {
            $line -replace ' (?:seldepth|nps|hashfull|time) \d+', ''
        } elseif ($inSearch -and $line -match '^info string ') {
            $line
        }
    }
    $kept = @($kept)
    for ($i = $kept.Count - 1; $i -ge 0; $i--) {
        if ($kept[$i] -match '^info depth \d+') {
            $kept[$i] = $kept[$i] -replace ' pv (\S+).*$', ' pv $1'
            break
        }
    }
    return $kept
}

# 'info string' keys compared only when both builds emit them; see the help above.
$OptionalInfoKeys = @('treenodes', 'ordering', 'lmr', 'lmrhistory', 'lmrcut', 'nodetypes', 'nullmove', 'pruning', 'qsearch', 'correction', 'probcut', 'razor')

# The 'info string' keys a STRAT_SEARCH_PROFILE build adds: the first word of every sink() line in a
# SearchTelemetry.h struct compiled under kSearchProfileCompiled, whether the line starts as a literal
# or as std::string("key ..."). Read from the header so a new profile line cannot be missed here.
function Get-ProfileInfoKeys {
    param([Parameter(Mandatory)][string]$HeaderText)
    foreach ($block in ($HeaderText -split '(?m)^struct ')) {
        if ($block -notmatch 'compiled = kSearchProfileCompiled;') { continue }
        $keyMatches = [regex]::Matches($block, 'sink\((?:std::string\()?"(\w+) ')
        # A sink this pattern cannot read (a built string, a bare key) must not drop the struct silently.
        if ($keyMatches.Count -eq 0) { throw "no literal sink key in profile struct '$(($block -split '\s')[0])'" }
        foreach ($m in $keyMatches) { $m.Groups[1].Value }
    }
}

function Test-HasInfoString {
    param(
        [Parameter(Mandatory)][AllowEmptyCollection()][string[]]$Lines,
        [Parameter(Mandatory)][string]$Key
    )
    return @($Lines | Where-Object { $_ -match "^info string $Key " }).Count -gt 0
}

function Remove-InfoStringLines {
    param(
        [Parameter(Mandatory)][AllowEmptyCollection()][string[]]$Lines,
        [Parameter(Mandatory)][string]$Key
    )
    return @($Lines | Where-Object { $_ -notmatch "^info string $Key " })
}

function Compare-Transcript {
    <#
        Two normalised transcripts. Returns the FIRST difference, because that is
        the one that explains the rest: once two searches diverge, every later
        line differs as a consequence.
    #>
    param(
        [Parameter(Mandatory)][AllowEmptyCollection()][string[]]$BeforeLines,
        [Parameter(Mandatory)][AllowEmptyCollection()][string[]]$AfterLines
    )

    $n = [Math]::Max($BeforeLines.Count, $AfterLines.Count)
    for ($i = 0; $i -lt $n; $i++) {
        $b = if ($i -lt $BeforeLines.Count) { $BeforeLines[$i] } else { '(no line — transcript ends here)' }
        $a = if ($i -lt $AfterLines.Count)  { $AfterLines[$i] }  else { '(no line — transcript ends here)' }
        if ($b -cne $a) {
            return [pscustomobject]@{
                Identical = $false
                Index     = $i + 1
                Before    = $b
                After     = $a
                Compared  = $i
            }
        }
    }

    return [pscustomobject]@{
        Identical = $true
        Index     = 0
        Before    = ''
        After     = ''
        Compared  = $n
    }
}

function Get-BuildFlavour {
    <#
        Configuration from a binary's path, which is the only place it is
        recorded: CMake presets emit into build/<preset>/, and a cached
        baseline mirrors that layout on purpose so this keeps working for it.
        Returns $null when the path says nothing.
    #>
    param([Parameter(Mandatory)][string]$Path)

    $p = $Path.Replace('\', '/')
    if ($p -match '/windows-clang-cl(-debug)?/[^/]+\.exe$') {
        return [pscustomobject]@{
            Config = if ($Matches[1]) { 'Debug' } else { 'Release' }
        }
    }
    return $null
}

function Test-MapFromSameLink {
    <#
      .SYNOPSIS
        Whether a map's write time places it in the exe's link. lld-link writes both within
        milliseconds; a map minutes away is a previous link's, left behind by a link that wrote none.
    #>
    param(
        [Parameter(Mandatory)][datetime]$ExeTime,
        [Parameter(Mandatory)][datetime]$MapTime
    )
    return [math]::Abs(($MapTime - $ExeTime).TotalSeconds) -le $MapLinkToleranceSeconds
}

function Get-OutOfLineVerdict {
    <#
      .SYNOPSIS
        Engine functions only the after map has, from each map's Get-UniqueEngineSymbol table.
        Compared is false with a Reason when a table is empty: a Debug or non-ThinLTO map names
        no '.lto.' object, and an empty list there would read as "nothing changed".
    #>
    param(
        [Parameter(Mandatory)][hashtable]$BeforeByKey,
        [Parameter(Mandatory)][hashtable]$AfterByKey
    )
    if ($BeforeByKey.Count -eq 0 -or $AfterByKey.Count -eq 0) {
        return [pscustomobject]@{ Compared = $false; Reason = 'a map names no ThinLTO engine object (not a Release clang-cl link)'; OnlyAfter = @() }
    }
    $unpaired = Get-UnpairedEngineFunction -BaselineByKey $BeforeByKey -CandidateByKey $AfterByKey
    return [pscustomobject]@{ Compared = $true; Reason = ''; OnlyAfter = @($unpaired.OnlyCandidate) }
}

# ---------------------------------------------------------------------------
# Self-test
# ---------------------------------------------------------------------------

if ($SelfTest) {
    $failures = 0

    function Assert-Case {
        param([string]$Name, [bool]$Ok, [string]$Detail = '')
        if ($Ok) {
            Write-Host ("  PASS  {0}" -f $Name) -ForegroundColor Green
        } else {
            Write-Host ("  FAIL  {0}{1}" -f $Name, $(if ($Detail) { " — $Detail" } else { '' })) -ForegroundColor Red
            $script:failures++
        }
    }

    $sampleOut = @(
        'id name StratChessEvolved'
        'uciok'
        'readyok'
        'info string position: ok'
        'info depth 1 score cp 24 nodes 21 hashfull 0 time 3 pv e2e4'
        'info depth 2 score cp 12 nodes 97 hashfull 14 time 5 pv e2e4 e7e5'
        'info depth 2 score cp 12 nodes 140 hashfull 18 time 9 pv e2e4 e7e5'
        'info string treenodes main 100 qs 40'
        'info string frontier skips 17'
        'bestmove e2e4'
    ) -join "`n"

    $lines = ConvertTo-ComparableLines -Output $sampleOut
    Assert-Case 'keeps info depth / search info string / bestmove lines only' ($lines.Count -eq 6) "got $($lines.Count)"
    Assert-Case 'drops info string lines before the search' (@($lines | Where-Object { $_ -match 'position: ok' }).Count -eq 0)

    # A counter line reworded, dropped or added is a difference -- the output invariant a
    # telemetry refactor must hold.
    $r = Compare-Transcript (ConvertTo-ComparableLines $sampleOut) (ConvertTo-ComparableLines ($sampleOut -replace 'frontier skips', 'frontier skipped'))
    Assert-Case 'reworded counter line is caught' ((-not $r.Identical) -and $r.Index -eq 5) "diff at $($r.Index)"
    $r = Compare-Transcript (ConvertTo-ComparableLines $sampleOut) (ConvertTo-ComparableLines ($sampleOut -replace "info string frontier skips 17`n", ''))
    Assert-Case 'dropped counter line is caught' ((-not $r.Identical) -and $r.Index -eq 5) "diff at $($r.Index)"
    $r = Compare-Transcript (ConvertTo-ComparableLines $sampleOut) (ConvertTo-ComparableLines ($sampleOut -replace 'bestmove e2e4', "info string lmp skips 3`nbestmove e2e4"))
    Assert-Case 'added counter line is caught' ((-not $r.Identical) -and $r.Index -eq 6) "diff at $($r.Index)"
    Assert-Case 'strips time and hashfull fields' ($lines[0] -eq 'info depth 1 score cp 24 nodes 21 pv e2e4')

    # Both fields vary without changing the searched tree.
    $telemetryDiff = ($sampleOut -replace ' time 5 ', ' time 5000 ') -replace ' hashfull 14 ', ' hashfull 999 '
    $r = Compare-Transcript (ConvertTo-ComparableLines $sampleOut) (ConvertTo-ComparableLines $telemetryDiff)
    Assert-Case 'telemetry-only differences compare identical' $r.Identical "first diff at line $($r.Index)"

    # A build printing seldepth and nps compares identical to one without them.
    $withNps = $sampleOut -replace 'depth (\d) score', 'depth $1 seldepth 9 score' -replace ' hashfull (\d+) ', ' nps 4000 hashfull $1 '
    $r = Compare-Transcript (ConvertTo-ComparableLines $sampleOut) (ConvertTo-ComparableLines $withNps)
    Assert-Case 'seldepth and nps fields compare identical to a build without them' $r.Identical "first diff at line $($r.Index)"

    $r = Compare-Transcript (ConvertTo-ComparableLines $sampleOut) (ConvertTo-ComparableLines $sampleOut)
    Assert-Case 'identical output compares identical' $r.Identical
    Assert-Case 'identical run reports the compared-line count' ($r.Compared -eq 6) "got $($r.Compared)"

    # A divergence at an EARLY iteration with the same final answer — the case a
    # last-line-only probe misses, and the reason this script exists.
    $earlyDiff = $sampleOut -replace 'nodes 97', 'nodes 96'
    $r = Compare-Transcript (ConvertTo-ComparableLines $sampleOut) (ConvertTo-ComparableLines $earlyDiff)
    Assert-Case 'early-iteration node difference is caught' ((-not $r.Identical) -and $r.Index -eq 2) "diff at $($r.Index)"

    $pvDiff = $sampleOut -replace 'pv e2e4 e7e5', 'pv e2e4 c7c5'
    $r = Compare-Transcript (ConvertTo-ComparableLines $sampleOut) (ConvertTo-ComparableLines $pvDiff)
    Assert-Case 'pv difference is caught' ((-not $r.Identical) -and $r.Index -eq 2) "diff at $($r.Index)"

    # Only the final line's pv tail is ignored, so an old build's one-move final line matches.
    $oldFinal = $sampleOut -replace 'nodes 140 hashfull 18 time 9 pv e2e4 e7e5', 'nodes 140 hashfull 18 time 9 pv e2e4'
    $r = Compare-Transcript (ConvertTo-ComparableLines $sampleOut) (ConvertTo-ComparableLines $oldFinal)
    Assert-Case 'final-line pv tail compares identical' $r.Identical "first diff at line $($r.Index)"
    $finalMoveDiff = $sampleOut -replace 'time 9 pv e2e4 e7e5', 'time 9 pv d2d4 e7e5'
    $r = Compare-Transcript (ConvertTo-ComparableLines $sampleOut) (ConvertTo-ComparableLines $finalMoveDiff)
    Assert-Case 'final-line first pv move difference is caught' ((-not $r.Identical) -and $r.Index -eq 3) "diff at $($r.Index)"

    $bestDiff = $sampleOut -replace 'bestmove e2e4', 'bestmove d2d4'
    $r = Compare-Transcript (ConvertTo-ComparableLines $sampleOut) (ConvertTo-ComparableLines $bestDiff)
    Assert-Case 'bestmove difference is caught' ((-not $r.Identical) -and $r.Index -eq 6) "diff at $($r.Index)"

    # One side stopping an iteration earlier is a difference, not a shorter pass.
    $truncated = @(ConvertTo-ComparableLines $sampleOut)[0..2]
    $r = Compare-Transcript (ConvertTo-ComparableLines $sampleOut) $truncated
    Assert-Case 'a shorter transcript is a difference' ((-not $r.Identical) -and $r.Index -eq 4) "diff at $($r.Index)"

    $r = Compare-Transcript @() @()
    Assert-Case 'two empty transcripts compare identical' ($r.Identical -and $r.Compared -eq 0)

    $noSplit = @(Remove-InfoStringLines (ConvertTo-ComparableLines $sampleOut) 'treenodes')
    Assert-Case 'node-split lines can be dropped' ($noSplit.Count -eq 5)

    # A profile line is dropped by its own key only; a key is not a prefix of a longer one.
    $profiled = ConvertTo-ComparableLines ($sampleOut -replace 'bestmove e2e4', "info string ordering cuts 3 index 3/0/0/0/0`ninfo string lmr reduced 2 researched 0`ninfo string lmrx 1`nbestmove e2e4")
    $noOrdering = @(Remove-InfoStringLines $profiled 'ordering')
    Assert-Case 'ordering lines can be dropped' ($noOrdering.Count -eq 8 -and (Test-HasInfoString $noOrdering 'lmr')) "got $($noOrdering.Count)"
    $noLmr = @(Remove-InfoStringLines $profiled 'lmr')
    Assert-Case 'lmr removal keeps other keys' ($noLmr.Count -eq 8 -and (Test-HasInfoString $noLmr 'lmrx')) "got $($noLmr.Count)"
    $profileKeys = @(Get-ProfileInfoKeys (Get-Content -Raw (Join-Path (Split-Path $PSScriptRoot -Parent) 'StratEngine/SearchTelemetry.h')))
    Assert-Case 'profile keys are read from SearchTelemetry.h' ('lmrhistory' -in $profileKeys -and 'qsearch' -in $profileKeys -and 'correction' -in $profileKeys -and 'singular' -notin $profileKeys) "got $($profileKeys -join ', ')"
    $missingKeys = @(@('treenodes') + $profileKeys | Where-Object { $_ -notin $OptionalInfoKeys })
    Assert-Case 'optional keys cover the profile lines' ($missingKeys.Count -eq 0) "missing: $($missingKeys -join ', ')"
    Assert-Case 'a default transcript has no profile line' (@($profileKeys | Where-Object { Test-HasInfoString (ConvertTo-ComparableLines $sampleOut) $_ }).Count -eq 0)

    Assert-Case 'FEN line becomes a fen spec' ((ConvertTo-PositionSpec '8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1') -eq 'fen 8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1')
    Assert-Case 'startpos passes through'      ((ConvertTo-PositionSpec 'startpos') -eq 'startpos')
    Assert-Case 'move list passes through'     ((ConvertTo-PositionSpec 'startpos moves e2e4 e7e5') -eq 'startpos moves e2e4 e7e5')
    Assert-Case 'fen spec passes through'      ((ConvertTo-PositionSpec 'fen 8/8/8/8/8/8/8/K1k5 w - - 0 1') -eq 'fen 8/8/8/8/8/8/8/K1k5 w - - 0 1')

    $f = Get-BuildFlavour 'C:\repo\build\windows-clang-cl\StratChessEvolved.exe'
    Assert-Case 'Release inferred' ($null -ne $f -and $f.Config -eq 'Release')
    $f = Get-BuildFlavour 'C:/repo/build/windows-clang-cl-debug/StratChessEvolved.exe'
    Assert-Case 'Debug inferred' ($null -ne $f -and $f.Config -eq 'Debug')
    Assert-Case 'unknown path infers nothing' ($null -eq (Get-BuildFlavour 'C:\tmp\before.exe'))

    $linkTime = [datetime]'2026-11-22T18:09:40.266'
    Assert-Case 'a map written with its exe is that link''s' (Test-MapFromSameLink -ExeTime $linkTime -MapTime $linkTime.AddMilliseconds(17))
    Assert-Case 'FALSIFY: a map minutes older is a previous link''s' (-not (Test-MapFromSameLink -ExeTime $linkTime -MapTime $linkTime.AddMinutes(-5)))
    Assert-Case 'FALSIFY: a map minutes newer is another link''s' (-not (Test-MapFromSameLink -ExeTime $linkTime -MapTime $linkTime.AddMinutes(5)))

    $engineObject = 'StratChessEvolved.exe.lto.AIPerplex.cpp.obj'
    function New-MapTable {
        param([string[]]$Name)
        $records = @(for ($i = 0; $i -lt $Name.Count; $i++) {
            [pscustomobject]@{ Name = $Name[$i]; Address = [uint64](0x1000 + 0x40 * $i); Object = $engineObject }
        })
        return Get-UniqueEngineSymbol -Placed @(Get-SymbolPlacement -Symbol $records)
    }
    $pvsName = '?pvs@AIPerplex@@AEAAHXZ'
    $pollName = '?poll_search_limits@AIPerplex@@AEAAXXZ'
    $verdict = Get-OutOfLineVerdict -BeforeByKey (New-MapTable @($pvsName)) -AfterByKey (New-MapTable @($pvsName, $pollName))
    Assert-Case 'FALSIFY: a function only the after map has is listed' ($verdict.Compared -and ($verdict.OnlyAfter -join ',') -eq $pollName) "got '$($verdict.OnlyAfter -join ',')'"
    $verdict = Get-OutOfLineVerdict -BeforeByKey (New-MapTable @($pvsName, $pollName)) -AfterByKey (New-MapTable @($pvsName))
    Assert-Case 'a function only the before map has is not listed' ($verdict.Compared -and $verdict.OnlyAfter.Count -eq 0)
    $verdict = Get-OutOfLineVerdict -BeforeByKey @{} -AfterByKey (New-MapTable @($pvsName))
    Assert-Case 'FALSIFY: a map with no ThinLTO object is not compared, never an empty pass' ((-not $verdict.Compared) -and $verdict.Reason)

    Write-Host ''
    if ($failures -gt 0) {
        Write-Host "$failures self-test case(s) FAILED." -ForegroundColor Red
        exit 1
    }
    Write-Host 'All self-test cases passed.' -ForegroundColor Green
    exit 0
}

# ---------------------------------------------------------------------------
# Engine driving
# ---------------------------------------------------------------------------

# The shared driver owns the request, the completion check and the shutdown sequence.
. (Join-Path $PSScriptRoot 'UciDriver.ps1')

function Invoke-FixedDepthSearch {
    param(
        [Parameter(Mandatory)][string]$ExePath,
        [Parameter(Mandatory)][string]$WorkDir,
        [Parameter(Mandatory)][string]$Spec,
        [Parameter(Mandatory)][int]$SearchDepth
    )

    $out = Invoke-UciFixedDepthSearch -ExePath $ExePath -WorkDir $WorkDir -Position $Spec `
                                      -SearchDepth $SearchDepth -Threads $ThreadCount -Description $Spec
    return ConvertTo-ComparableLines -Output $out
}

function Resolve-PositionList {
    param([string]$Path)

    if (-not $Path) { return $DefaultPositions }
    if (-not (Test-Path $Path)) { throw "Positions file not found: $Path" }

    $i = 0
    $list = foreach ($line in Get-Content $Path) {
        $t = $line.Trim()
        if (-not $t -or $t.StartsWith('#')) { continue }
        $i++
        @{ Name = "pos-$i"; Spec = (ConvertTo-PositionSpec $t) }
    }

    if (-not $list) { throw "No positions found in $Path" }
    return @($list)
}

function Get-MainCheckoutParent {
    param([Parameter(Mandatory)][string]$RepoPath)

    $commonDir = & git -C $RepoPath rev-parse --path-format=absolute --git-common-dir 2>$null
    if ($LASTEXITCODE -ne 0 -or -not $commonDir) {
        throw "Not a git repository (or git unavailable): $RepoPath"
    }
    $mainCheckout = $commonDir -replace '[\\/]\.git[\\/]?$', ''
    return (Split-Path $mainCheckout -Parent)
}

function New-BaselineBinary {
    <#
        Build $Ref in a throwaway detached worktree and cache the binary per
        commit. Cached under build/<preset>/ layout so Get-BuildFlavour can still
        read its configuration off the path.
    #>
    param(
        [Parameter(Mandatory)][string]$RepoPath,
        [Parameter(Mandatory)][string]$Ref,
        [Parameter(Mandatory)][string]$ConfigName,
        [Parameter(Mandatory)][string]$Root
    )

    $sha = (& git -C $RepoPath rev-parse "$Ref^{commit}" 2>$null)
    if ($LASTEXITCODE -ne 0 -or -not $sha) { throw "Cannot resolve ref '$Ref' to a commit." }
    $sha = $sha.Trim()
    $short = $sha.Substring(0, 12)

    $preset = 'windows-clang-cl'
    if ($ConfigName -eq 'Debug') { $preset += '-debug' }

    $cached = Join-Path $Root "$short\build\$preset\StratChessEvolved.exe"
    if (Test-Path $cached) {
        Write-Host "Baseline: reusing cached build of $Ref ($short)" -ForegroundColor DarkGray
        if (-not (Test-Path -LiteralPath ([System.IO.Path]::ChangeExtension($cached, '.map')))) {
            Write-Host "Baseline: cached before maps were kept; delete $(Join-Path $Root $short) to rebuild it with one" -ForegroundColor DarkGray
        }
        return $cached
    }

    $wt = Join-Path $Root "worktree-$short"
    # A previous run killed mid-build leaves both the directory and git's
    # registration behind; prune first so 'worktree add' does not refuse.
    if (Test-Path $wt) {
        & git -C $RepoPath worktree remove --force $wt 2>$null | Out-Null
        if (Test-Path $wt) { Remove-Item -Recurse -Force $wt }
    }
    & git -C $RepoPath worktree prune 2>$null | Out-Null

    Write-Host "Baseline: building $Ref ($short) as $preset — this takes a few minutes" -ForegroundColor Cyan
    # Out-Host, not bare: a native command's stdout inside a function joins the
    # function's OUTPUT stream, so 'HEAD is now at ...' and every line of the build
    # below would be returned alongside the binary path and the caller would receive
    # an array. Out-Host keeps them visible and out of the return value.
    & git -C $RepoPath worktree add --detach $wt $sha | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "git worktree add failed for $sha" }

    Push-Location $wt
    try {
        # Invoked FROM the baseline worktree, not merely by its path. build.ps1 takes
        # its own root from $PSScriptRoot, but the `cmake --preset` it runs resolves
        # CMakePresets.json against the CURRENT DIRECTORY -- so calling it by path
        # from another worktree configures and builds that other tree instead, quietly
        # succeeds, and leaves nothing at the path this function then looks for.
        # Setting the location cannot be delegated to build.ps1: -BaselineRef builds
        # whatever build.ps1 that commit shipped.
        #
        # Its shared dependency cache resolves through the common git dir, so no
        # dependency is re-cloned for the throwaway tree.
        & pwsh -ExecutionPolicy Bypass -File (Join-Path $wt 'build.ps1') main -Config $ConfigName | Out-Host
        if ($LASTEXITCODE -ne 0) { throw "Baseline build failed (exit $LASTEXITCODE) for $Ref ($short)." }

        $built = Join-Path $wt "build\$preset\StratChessEvolved.exe"
        if (-not (Test-Path $built)) { throw "Baseline build produced no binary at $built" }

        New-Item -ItemType Directory -Force -Path (Split-Path $cached -Parent) | Out-Null
        Copy-Item $built $cached -Force
        # The map rides along for the inlining report. Copy-Item keeps its time, which is
        # how Get-LinkMap tells it is this exe's own.
        $builtMap = [System.IO.Path]::ChangeExtension($built, '.map')
        if (Test-Path -LiteralPath $builtMap) {
            Copy-Item -LiteralPath $builtMap ([System.IO.Path]::ChangeExtension($cached, '.map')) -Force
        }
    }
    finally {
        Pop-Location
        & git -C $RepoPath worktree remove --force $wt 2>$null | Out-Null
        if (Test-Path $wt) { Remove-Item -Recurse -Force $wt -ErrorAction SilentlyContinue }
        & git -C $RepoPath worktree prune 2>$null | Out-Null
    }

    return $cached
}

function Get-LinkMap {
    <# The map the exe's own link wrote beside it as Path, or a null Path and the Reason. #>
    param([Parameter(Mandatory)][string]$ExePath)

    $mapPath = [System.IO.Path]::ChangeExtension($ExePath, '.map')
    if (-not (Test-Path -LiteralPath $mapPath)) {
        return [pscustomobject]@{ Path = $null; Reason = "no $(Split-Path -Leaf $mapPath) beside $ExePath" }
    }
    if (-not (Test-MapFromSameLink -ExeTime (Get-Item -LiteralPath $ExePath).LastWriteTimeUtc -MapTime (Get-Item -LiteralPath $mapPath).LastWriteTimeUtc)) {
        return [pscustomobject]@{ Path = $null; Reason = "$mapPath was not written by the link that wrote its exe" }
    }
    return [pscustomobject]@{ Path = $mapPath; Reason = '' }
}

function Write-OutOfLineReport {
    <# Prints the engine functions only the after build has out of line; see INLINING above. #>
    param(
        [Parameter(Mandatory)][string]$BeforeExe,
        [Parameter(Mandatory)][string]$AfterExe
    )

    $linkMaps = @((Get-LinkMap -ExePath $BeforeExe), (Get-LinkMap -ExePath $AfterExe))
    $missing = @($linkMaps | Where-Object { -not $_.Path })
    if ($missing.Count -gt 0) {
        Write-Host "INLINING: not checked -- $(($missing | ForEach-Object { $_.Reason }) -join '; ')." -ForegroundColor Yellow
        return
    }
    $tables = foreach ($linkMap in $linkMaps) {
        (Get-UniqueEngineSymbol -Placed @(Get-SymbolPlacement -Symbol @(Get-MapCodeSymbol -Line @(Get-Content -LiteralPath $linkMap.Path))))
    }
    $verdict = Get-OutOfLineVerdict -BeforeByKey $tables[0] -AfterByKey $tables[1]
    if (-not $verdict.Compared) {
        Write-Host "INLINING: not checked -- $($verdict.Reason)." -ForegroundColor Yellow
        return
    }
    if ($verdict.OnlyAfter.Count -eq 0) {
        Write-Host 'INLINING: no engine function is out of line only in the after build.' -ForegroundColor Green
        return
    }
    Write-Host ("INLINING: $($verdict.OnlyAfter.Count) engine function(s) out of line only in the after build: new code, or" +
                ' a call the before build inlined. A per-node callee of pvs() or quiescence() among them costs' +
                ' nps that node counts cannot show (Docs/EngineContracts.md).') -ForegroundColor Yellow
    foreach ($name in $verdict.OnlyAfter) { Write-Host "          $name" -ForegroundColor Yellow }
}

# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------

if (-not $After)                        { throw "-After is required (the candidate binary)." }
if ($Before -and $BaselineRef)          { throw "-Before and -BaselineRef are mutually exclusive: pick a baseline binary or a ref to build one from." }
if (-not $Before -and -not $BaselineRef) { throw "Supply a baseline: -Before <exe>, or -BaselineRef origin/main to build one." }

$RepoRoot = Split-Path $PSScriptRoot -Parent
$afterPath = (Resolve-Path $After).Path
$afterFlavour = Get-BuildFlavour $afterPath

if ($BaselineRef) {
    $configName = if ($Config) { $Config } elseif ($afterFlavour) { $afterFlavour.Config } else { 'Release' }
    if (-not $CacheRoot) {
        $CacheRoot = Join-Path (Get-MainCheckoutParent -RepoPath $RepoRoot) 'StratChessSupport\Equivalence'
    }
    $beforePath = New-BaselineBinary -RepoPath $RepoRoot -Ref $BaselineRef `
                                     -ConfigName $configName -Root $CacheRoot
} else {
    $beforePath = (Resolve-Path $Before).Path
}

$beforeFlavour = Get-BuildFlavour $beforePath

$beforeHash = (Get-FileHash -Path $beforePath -Algorithm SHA256).Hash.Substring(0, 12).ToLower()
$afterHash  = (Get-FileHash -Path $afterPath  -Algorithm SHA256).Hash.Substring(0, 12).ToLower()

if ($beforeHash -eq $afterHash -and -not $AllowSameBinary) {
    throw ("Both sides are the same binary (sha $beforeHash). An equivalence run that quietly" +
           " compares a binary against itself reports 'identical' just as confidently as a real" +
           " pass. Pass -AllowSameBinary if that self-check is what you meant.")
}

if ($beforeFlavour -and $afterFlavour -and $beforeFlavour.Config -ne $afterFlavour.Config) {
    Write-Host ("WARNING : configuration differs — before is $($beforeFlavour.Config), after is" +
                " $($afterFlavour.Config).") -ForegroundColor Yellow
}

$positionList = @(Resolve-PositionList -Path $Positions)

# A common working directory for both engines, so neither can pick up a
# game_settings.json or a logs/ directory the other does not see.
$workDir = Join-Path ([System.IO.Path]::GetTempPath()) "StratChessEquivalence-run"
New-Item -ItemType Directory -Force -Path $workDir | Out-Null

Write-Host ''
Write-Host "Before  : $beforePath  (sha $beforeHash)"
Write-Host "After   : $afterPath  (sha $afterHash)"
$setName = if ($Positions) { Split-Path -Leaf $Positions } else { 'builtin' }
Write-Host "Depth   : $Depth    Threads: $ThreadCount    Positions: $($positionList.Count) ($setName)"
Write-Host ''

$totalCompared = 0
$differing     = [System.Collections.Generic.List[object]]::new()
$droppedKeys   = [System.Collections.Generic.SortedSet[string]]::new()

foreach ($p in $positionList) {
    $b = Invoke-FixedDepthSearch -ExePath $beforePath -WorkDir $workDir -Spec $p.Spec -SearchDepth $Depth
    $a = Invoke-FixedDepthSearch -ExePath $afterPath  -WorkDir $workDir -Spec $p.Spec -SearchDepth $Depth

    # A line only one build emits is dropped from both sides: its absence says nothing
    # about the searched tree.
    foreach ($key in $OptionalInfoKeys) {
        if ((Test-HasInfoString $b $key) -ne (Test-HasInfoString $a $key)) {
            $b = @(Remove-InfoStringLines $b $key)
            $a = @(Remove-InfoStringLines $a $key)
            $droppedKeys.Add($key) | Out-Null
        }
    }

    $r = Compare-Transcript -BeforeLines $b -AfterLines $a
    $totalCompared += $r.Compared

    if ($r.Identical) {
        Write-Host ("  IDENTICAL  {0,-12} {1,3} lines" -f $p.Name, $r.Compared) -ForegroundColor Green
    } else {
        Write-Host ("  DIFFERENT  {0,-12} first difference at compared line {1}" -f $p.Name, $r.Index) -ForegroundColor Red
        Write-Host ("      position: $($p.Spec)")
        Write-Host ("      before  : $($r.Before)")
        Write-Host ("      after   : $($r.After)")
        $differing.Add($p)
    }
}

Write-Host ''
if ($droppedKeys.Count -gt 0) {
    Write-Host ("NOTE    : only one build emits 'info string' $($droppedKeys -join ', '); excluded from both" +
                " sides rather than counted as a difference.") -ForegroundColor Yellow
}
# The report informs; an unreadable map must not cost the node verdict below.
try {
    Write-OutOfLineReport -BeforeExe $beforePath -AfterExe $afterPath
} catch {
    Write-Host "INLINING: not checked -- $($_.Exception.Message)" -ForegroundColor Yellow
}

if ($differing.Count -eq 0) {
    Write-Host "IDENTICAL across $totalCompared compared lines, $($positionList.Count) positions at depth $Depth." -ForegroundColor Green
    exit 0
}

Write-Host "DIFFERENT: $($differing.Count) of $($positionList.Count) positions diverge at depth $Depth." -ForegroundColor Red
Write-Host "The two builds do not search the same tree. If that was expected, this check is not the" -ForegroundColor Red
Write-Host "right gate for the change — Run-Bench plus an SPRT is."                                   -ForegroundColor Red
exit 1
