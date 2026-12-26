<#
.SYNOPSIS
    Build wrapper for StratChessEvolved.

.DESCRIPTION
    Drives the CMake presets in CMakePresets.json and exposes simple build verbs.
    Builds with clang-cl from the pinned LLVM in Scripts/LlvmToolchain.psd1, the only
    Windows toolchain, installing it on first use; defaults to Release.

    Imports the Visual Studio developer environment itself, so this works from a
    plain PowerShell, a git hook or an agent session — clang-cl needs
    INCLUDE/LIB set, and nothing outside a Developer Prompt has them.

.PARAMETER Verb
    main            Build the engine executable
    tests           Build the test executable
    all             Build both (default)
    run-tests       Build tests then run fast tier only (excludes [slow])
    extended-tests  Build tests then run all tiers including [slow]

.PARAMETER Tag
    Optional Catch2 tag filter for run-tests, e.g. "[formatter]" or "[perft]".

.PARAMETER Config
    Build configuration: Release (default) or Debug.

.PARAMETER Coverage
    Build the test binary into the windows-clang-cl-coverage preset, instrumented for
    LLVM source-based coverage. 'tests' verb, clang-cl Release only. Scripts/Get-Coverage.ps1
    drives it: it runs the binary with a profile path and turns the profile into a report.

.PARAMETER Publish
    Build into the windows-clang-cl-publish preset: Release with STRAT_RELEASE=ON, so the
    engine reports the plain project version. .github/workflows/release.yml drives it;
    Docs/Releasing.md has the procedure.

.PARAMETER SelfTest
    Run build-wrapper regression tests without configuring or building. Covers the
    processor-architecture fallback, the artifact-freshness verdict, and the pinned
    sccache's install, server check and launcher lifecycle.

.NOTES
    After building, each artifact is checked against the newest source the build
    consumes. The target just built is fatal if still older; an artifact this verb did
    not rebuild is a warning naming the newer source and its consumers -- 'run-tests'
    builds only the test binary, so the tactical suite, UCI eval and Run-Bench would
    otherwise read a stale engine silently.

.EXAMPLE
    .\build.ps1
    .\build.ps1 tests
    .\build.ps1 run-tests
    .\build.ps1 run-tests "[formatter]"
    .\build.ps1 extended-tests
    .\build.ps1 all -Config Debug
    .\build.ps1 tests -Coverage
    .\build.ps1 all -Publish
    .\build.ps1 -SelfTest
#>
[CmdletBinding()]
param(
    [Parameter(Position=0)]
    [ValidateSet('main', 'tests', 'all', 'run-tests', 'extended-tests')]
    [string]$Verb = 'all',

    [Parameter(Position=1)]
    [string]$Tag = '',

    [ValidateSet('Release', 'Debug')]
    [string]$Config = 'Release',

    [switch]$Coverage,

    [switch]$Publish,

    [switch]$SelfTest
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$RepoRoot = $PSScriptRoot

$Preset = 'windows-clang-cl'
if ($Config -eq 'Debug') { $Preset += '-debug' }
if ($Coverage) {
    # Only 'tests': a run verb would scatter default.profraw into the working directory,
    # and the engine binary is never instrumented.
    if ($Verb -ne 'tests' -or $Config -ne 'Release') {
        Write-Error "-Coverage takes the 'tests' verb with -Config Release. Run Scripts/Get-Coverage.ps1 for a report."
        exit 1
    }
    $Preset += '-coverage'
}
if ($Publish) {
    if ($Config -ne 'Release' -or $Coverage) {
        Write-Error "-Publish builds the shipping configuration: Release, without -Coverage."
        exit 1
    }
    $Preset += '-publish'
}

$BuildDir = Join-Path $RepoRoot "build\$Preset"
$TestExe  = Join-Path $BuildDir 'StratChessTests.exe'
$ShardedTests = Join-Path $RepoRoot 'Scripts\Invoke-ShardedTests.ps1'

# Test-ArtifactFreshness and Get-BuildRelevantSources: shared with
# Get-BuildArtifact.ps1, which needs the same verdict at read time.
. (Join-Path $RepoRoot 'Scripts\BuildFreshness.ps1')
# The pinned LLVM: install, version check, tree reconcile and foreign-tool guard. Its
# self-test is Install-LlvmToolchain.ps1's.
. (Join-Path $RepoRoot 'Scripts\LlvmToolchain.ps1')
# The pinned sccache: install, server settings and launcher ownership. Needs the LLVM
# library above; its self-test is this script's.
. (Join-Path $RepoRoot 'Scripts\CompilerCache.ps1')

function Resolve-ProcessorArchitecture {
    param(
        [AllowEmptyString()][string]$CurrentArchitecture,
        [AllowEmptyString()][string]$VsTargetArchitecture
    )

    if (-not [string]::IsNullOrWhiteSpace($CurrentArchitecture)) {
        return $CurrentArchitecture
    }

    if ($VsTargetArchitecture -ieq 'x64') {
        return 'AMD64'
    }

    throw "PROCESSOR_ARCHITECTURE is missing and vcvars64 reported target '$VsTargetArchitecture'. A fresh CMake configure cannot identify x86-64."
}

# Is a just-built artifact stale only because ninja re-ran CMake and had nothing to rebuild?
# A CMakeLists.txt edit that changes no compile or link command regenerates build.ninja
# and leaves the binary alone, so its mtime stays behind although it is current. True when
# every source newer than the artifact is CMakeLists.txt, build.ninja is newer still, and
# build.ninja still builds the artifact -- a renamed or moved target leaves an orphan.
# CMakePresets.json never qualifies: this script configures only a tree with no cache, so
# a preset edit has not reached an existing tree.
function Test-StaleOnlyByRegeneration {
    param(
        [DateTime]$ArtifactWriteTime,
        [object[]]$Sources,
        [object]$GeneratorWriteTime,
        [bool]$GeneratorBuildsArtifact
    )

    if ($null -eq $GeneratorWriteTime -or -not $GeneratorBuildsArtifact) { return $false }
    $newer = @($Sources | Where-Object { $_.WriteTime -ge $ArtifactWriteTime })
    if ($newer.Count -eq 0) { return $false }
    foreach ($source in $newer) {
        if (-not $source.RegeneratesBuild) { return $false }
        if ([DateTime]$GeneratorWriteTime -le $source.WriteTime) { return $false }
    }
    return $true
}

# Reports on one artifact. $Fatal for the target that was just built -- a stale
# artifact there means the build did not produce what it claimed, which must not pass
# silently. A warning for artifacts a verb deliberately did not rebuild. A just-built
# artifact stale only by regeneration gets build.ninja's mtime instead of failing.
function Assert-ArtifactFresh {
    param(
        [string]$ArtifactPath,
        [object[]]$Sources,
        [string]$Consumers = '',
        [switch]$Fatal
    )

    $writeTime = (Test-Path $ArtifactPath) ? (Get-Item $ArtifactPath).LastWriteTime : $null
    $verdict = Test-ArtifactFreshness -ArtifactWriteTime $writeTime -Sources $Sources

    if ($verdict.Reason -eq 'no-sources') {
        Write-Warning "Freshness check found no sources to compare against - the watched globs matched nothing."
        return
    }
    if ($verdict.Fresh) { return }
    if ($verdict.Reason -eq 'missing' -and -not $Fatal) { return }

    if ($Fatal -and $verdict.Reason -eq 'stale') {
        $generator = Join-Path $BuildDir 'build.ninja'
        $generatedAt = $null
        $buildsArtifact = $false
        if (Test-Path $generator) {
            $generatedAt = (Get-Item $generator).LastWriteTime
            $outputLine = "build $(Split-Path $ArtifactPath -Leaf):"
            $buildsArtifact = [bool](Select-String -Path $generator -SimpleMatch -Pattern $outputLine -Quiet)
        }
        if (Test-StaleOnlyByRegeneration -ArtifactWriteTime $writeTime -Sources $Sources `
                -GeneratorWriteTime $generatedAt -GeneratorBuildsArtifact $buildsArtifact) {
            # Ninja just found the binary current, so restore the mtime ordering that every
            # later check, here and in Get-BuildArtifact.ps1, reads as fresh.
            (Get-Item $ArtifactPath).LastWriteTime = $generatedAt
            return
        }
    }

    $name = Split-Path $ArtifactPath -Leaf
    $newer = Split-Path $verdict.NewestSourcePath -Leaf
    if ($Fatal) {
        Write-Error "$name is older than $newer even after building it. The build reported success without producing a current binary."
        exit 1
    }

    Write-Host ""
    Write-Warning "$name is STALE - $newer is newer, and this verb did not rebuild it."
    if ($Consumers) {
        Write-Host "         $Consumers will read the old binary." -ForegroundColor Yellow
    }
    Write-Host "         Rebuild it with: .\build.ps1 all" -ForegroundColor Yellow
}

# Which way an already-configured build tree has to move to match this build. A tree
# records its launcher at configure time and this script reconfigures only when there is
# no cache at all, so no mismatch repairs itself:
#
#                          | sccache wanted          | caching off
#   cache says this pin    | steady state            | 'remove'
#   cache says ccache, or  | 'set': stale launcher,  | 'remove'
#     another sccache pin  |   or a dead one         |
#   cache says none        | 'set': silent no-op     | steady state
#
# Caching is off under STRAT_NO_COMPILER_CACHE (the reproducibility gates' uncached
# builds). A launcher this script did not set is a further case: something else configured
# that tree, so it is reported and left exactly as it is. Repairing by value -- only what
# Test-OwnedCompilerLauncher claims -- keeps an unset from deleting a developer's own
# wrapper. The pinned launcher is a full path into a versioned directory, so a pin bump
# lands in the 'set' row rather than on a path that is gone.
#
# Kept here, beside Resolve-ProcessorArchitecture, because -SelfTest runs before the
# build functions further down are defined; Test-OwnedCompilerLauncher comes from
# Scripts/CompilerCache.ps1, dot-sourced above.
function Get-CompilerLauncherAction {
    param([AllowEmptyString()][string]$CachedLauncher, [AllowEmptyString()][string]$WantedLauncher)

    if (-not $CachedLauncher) { return $WantedLauncher ? 'set' : 'none' }
    if (-not (Test-OwnedCompilerLauncher -Launcher $CachedLauncher)) { return $WantedLauncher ? 'foreign' : 'none' }
    if (-not $WantedLauncher) { return 'remove' }
    if ((ConvertTo-ComparableToolPath $CachedLauncher) -eq (ConvertTo-ComparableToolPath $WantedLauncher)) { return 'none' }
    return 'set'
}

# Scripts/CompilerCache.ps1's cases: the manifest, the install (no network: a fixture zip
# stands in for the download) and the server-mismatch verdict. Returns the case and
# failure counts.
function Invoke-CompilerCacheSelfTest {
    $script:compilerCacheFailures = 0
    $count = 0
    function Write-CacheCase {
        param([string]$Name, [bool]$Passed, [string]$Detail)
        if ($Passed) { Write-Host "PASS: $Name" -ForegroundColor Green }
        else { Write-Host "FAIL: $Name ($Detail)" -ForegroundColor Red; $script:compilerCacheFailures++ }
    }

    $pin = Get-SccachePin
    $count++; Write-CacheCase 'the sccache manifest parses' ($pin.Exe -like '*/sccache.exe') "Exe '$($pin.Exe)'"

    $scratch = Join-Path ([IO.Path]::GetTempPath()) "strat-sccache-selftest-$([guid]::NewGuid().ToString('N'))"
    try {
        $inner = Join-Path $scratch 'fixture\sccache-v9.9.9-x86_64-pc-windows-msvc'
        New-Item -ItemType Directory -Path $inner -Force | Out-Null
        Set-Content -LiteralPath (Join-Path $inner 'sccache.exe') -Value 'not a real exe'
        $zip = Join-Path $scratch 'fixture.zip'
        Compress-Archive -Path $inner -DestinationPath $zip
        $fakePin = @{
            Version = '9.9.9'
            Url     = 'https://example.invalid/sccache.zip'
            Sha256  = (Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash
            Exe     = 'sccache-v9.9.9-x86_64-pc-windows-msvc/sccache.exe'
        }
        $downloads = [System.Collections.Generic.List[string]]::new()
        $downloader = { param($Url, $Destination) $downloads.Add($Url); Copy-Item -LiteralPath $zip -Destination $Destination }.GetNewClosure()

        $toolchains = Join-Path $scratch 'Toolchains'
        $exe = Install-PinnedSccache -ToolchainsDir $toolchains -Pin $fakePin -Downloader $downloader
        $expectedExe = Join-Path $toolchains 'sccache-9.9.9\sccache.exe'
        $count++; Write-CacheCase 'an install lands in sccache-<Version>' (($exe -eq $expectedExe) -and (Test-Path -LiteralPath $exe)) "got '$exe'"
        Install-PinnedSccache -ToolchainsDir $toolchains -Pin $fakePin -Downloader $downloader | Out-Null
        $count++; Write-CacheCase 'a valid install is not downloaded again' ($downloads.Count -eq 1) "$($downloads.Count) download(s)"
        $count++; Write-CacheCase 'the installed launcher is one build.ps1 owns' (Test-OwnedCompilerLauncher -Launcher ($exe -replace '\\', '/')) $exe

        $badPin = $fakePin.Clone()
        $badPin.Version = '9.9.8'
        $badPin.Sha256 = '0' * 64
        $threw = $false
        try { Install-PinnedSccache -ToolchainsDir $toolchains -Pin $badPin -Downloader $downloader | Out-Null }
        catch { $threw = $_.Exception.Message -match 'digest mismatch' }
        $leftBehind = Test-Path -LiteralPath (Join-Path $toolchains 'sccache-9.9.8')
        $count++; Write-CacheCase 'FALSIFY: a digest mismatch throws and installs nothing' ($threw -and -not $leftBehind) "threw=$threw, install left=$leftBehind"
    }
    finally {
        Remove-Item -LiteralPath $scratch -Recurse -Force -ErrorAction SilentlyContinue
    }

    $count++; Write-CacheCase '512M is 536870912 bytes' ((Get-SccacheSizeBytes '512M') -eq 536870912) "$(Get-SccacheSizeBytes '512M')"

    # The server verdict, on sccache 0.22's own JSON shape: cache_location escapes twice.
    $dir = 'C:\S\StratChessSupport\Sccache'
    $location = 'Local disk: "C:\\S\\StratChessSupport\\Sccache"'
    $mismatchCases = @(
        @{ Name = 'a server matching the pin is kept'; Version = '0.22.0'; Location = $location; Cap = 536870912; Expected = '' }
        @{ Name = 'FALSIFY: an older server is stopped'; Version = '0.21.0'; Location = $location; Cap = 536870912; Expected = 'version' }
        @{ Name = 'FALSIFY: a server on another cache directory is stopped'; Version = '0.22.0'; Location = 'Local disk: "C:\\Temp\\private"'; Cap = 536870912; Expected = 'cache' }
        @{ Name = 'FALSIFY: a server with the default 10 GiB cap is stopped'; Version = '0.22.0'; Location = $location; Cap = 10737418240; Expected = 'cap' }
        @{ Name = 'a reply without a version is a mismatch, not a throw'; Version = $null; Location = $location; Cap = 536870912; Expected = 'version' }
    )
    foreach ($case in $mismatchCases) {
        $stats = [pscustomobject]@{ cache_location = $case.Location; max_cache_size = $case.Cap }
        if ($null -ne $case.Version) { $stats | Add-Member -NotePropertyName version -NotePropertyValue $case.Version }
        $reason = Get-SccacheServerMismatch -Stats $stats -Version '0.22.0' -CacheDir $dir -MaxSize 536870912
        $passed = if ($case.Expected) { $reason -match "^$($case.Expected) " } else { $reason -eq '' }
        $count++; Write-CacheCase $case.Name $passed "got '$reason'"
    }

    # Directory and port travel together: a pair is a caller's private cache, a lone value a
    # developer's own sccache, which must neither be taken over nor fill the shared cache.
    $savedDir = $env:SCCACHE_DIR
    $savedPort = $env:SCCACHE_SERVER_PORT
    $envCases = @(
        @{ Name = 'a private directory and port are both kept'; Dir = 'C:\private'; Port = '4228'; ExpectDir = 'C:\private'; ExpectPort = '4228' }
        @{ Name = 'nothing set gets the shared cache and port'; Dir = $null; Port = $null; ExpectDir = $dir; ExpectPort = '4227' }
        @{ Name = "FALSIFY: a developer's lone port is not taken over"; Dir = $null; Port = '4226'; ExpectDir = $dir; ExpectPort = '4227' }
        @{ Name = "FALSIFY: a developer's lone directory is not used"; Dir = 'C:\rust-cache'; Port = $null; ExpectDir = $dir; ExpectPort = '4227' }
    )
    try {
        foreach ($case in $envCases) {
            [Environment]::SetEnvironmentVariable('SCCACHE_DIR', $case.Dir)
            [Environment]::SetEnvironmentVariable('SCCACHE_SERVER_PORT', $case.Port)
            Set-SccacheEnvironment -CacheDir $dir
            $passed = ($env:SCCACHE_DIR -eq $case.ExpectDir) -and ($env:SCCACHE_SERVER_PORT -eq $case.ExpectPort)
            $count++; Write-CacheCase $case.Name $passed "got '$env:SCCACHE_DIR' on '$env:SCCACHE_SERVER_PORT'"
        }
        [Environment]::SetEnvironmentVariable('SCCACHE_BASEDIRS_GIT_ROOT', $null)
        Set-SccacheEnvironment -CacheDir $dir
        $count++; Write-CacheCase 'worktrees share the cache: git-root basedirs is on' ($env:SCCACHE_BASEDIRS_GIT_ROOT -eq 'true') "got '$env:SCCACHE_BASEDIRS_GIT_ROOT'"
    }
    finally {
        [Environment]::SetEnvironmentVariable('SCCACHE_DIR', $savedDir)
        [Environment]::SetEnvironmentVariable('SCCACHE_SERVER_PORT', $savedPort)
        foreach ($name in 'SCCACHE_CACHE_SIZE', 'SCCACHE_IGNORE_SERVER_IO_ERROR', 'SCCACHE_BASEDIRS_GIT_ROOT') { [Environment]::SetEnvironmentVariable($name, $null) }
    }
    return [pscustomobject]@{ Count = $count; Failures = $script:compilerCacheFailures }
}

function Invoke-SelfTest {
    $cases = @(
        @{ Name = 'existing architecture is preserved'; Current = 'AMD64'; Target = 'x64'; Expected = 'AMD64' }
        @{ Name = 'missing architecture uses VS x64 target'; Current = ''; Target = 'x64'; Expected = 'AMD64' }
        @{ Name = 'missing architecture without VS target fails'; Current = ''; Target = ''; ExpectError = $true }
        @{ Name = 'missing architecture with unsupported target fails'; Current = ''; Target = 'arm64'; ExpectError = $true }
    )
    # Freshness verdicts. The stale case is the falsification: it must fail while
    # naming the file that made it stale, or the check would be untrustworthy in
    # exactly the situation it exists for.
    $t0 = [DateTime]'2026-01-01T12:00:00'
    $freshnessCases = @(
        @{ Name = 'artifact newer than every source is fresh'
           Artifact = $t0.AddSeconds(1)
           Sources  = @([pscustomobject]@{ Path = 'a.cpp'; WriteTime = $t0 })
           Fresh    = $true }
        @{ Name = 'artifact older than a source is stale and names it'
           Artifact = $t0
           Sources  = @([pscustomobject]@{ Path = 'old.cpp'; WriteTime = $t0.AddSeconds(-10) },
                        [pscustomobject]@{ Path = 'edited.h'; WriteTime = $t0.AddSeconds(1) })
           Fresh    = $false
           Newest   = 'edited.h' }
        @{ Name = 'artifact exactly as old as its newest source is stale'
           Artifact = $t0
           Sources  = @([pscustomobject]@{ Path = 'a.cpp'; WriteTime = $t0 })
           Fresh    = $false
           Reason   = 'stale' }
        @{ Name = 'missing artifact is not fresh'
           Artifact = $null
           Sources  = @([pscustomobject]@{ Path = 'a.cpp'; WriteTime = $t0 })
           Fresh    = $false
           Reason   = 'missing' }
        @{ Name = 'empty source set is reported, not assumed clean'
           Artifact = $t0
           Sources  = @()
           Fresh    = $true
           Reason   = 'no-sources' }
    )

    # A CMakeLists.txt edit that ninja regenerated for and found nothing to rebuild leaves a
    # current binary behind it. The other cases are the falsification: a newer source file,
    # a regeneration that never happened, an orphaned binary or a preset edit stay fatal.
    $cmakeLists = [pscustomobject]@{ Path = 'CMakeLists.txt'; WriteTime = $t0.AddSeconds(1); RegeneratesBuild = $true }
    $regenerationCases = @(
        @{ Name = 'binary behind only a regenerated CMakeLists.txt is current'
           Sources = @($cmakeLists); Generated = $t0.AddSeconds(2); Expected = $true }
        @{ Name = 'binary that build.ninja no longer builds is stale'
           Sources = @($cmakeLists); Generated = $t0.AddSeconds(2); Orphaned = $true; Expected = $false }
        @{ Name = 'binary behind CMakeLists.txt that ninja never regenerated for is stale'
           Sources = @($cmakeLists); Generated = $t0; Expected = $false }
        @{ Name = 'binary behind a source file as well is stale'
           Sources = @($cmakeLists, [pscustomobject]@{ Path = 'a.cpp'; WriteTime = $t0.AddSeconds(1); RegeneratesBuild = $false })
           Generated = $t0.AddSeconds(2); Expected = $false }
        @{ Name = 'binary behind CMakePresets.json is stale'
           Sources = @([pscustomobject]@{ Path = 'CMakePresets.json'; WriteTime = $t0.AddSeconds(1); RegeneratesBuild = $false })
           Generated = $t0.AddSeconds(2); Expected = $false }
        @{ Name = 'binary with no build.ninja beside it is stale'
           Sources = @($cmakeLists); Generated = $null; Expected = $false }
    )

    # Source-set partitioning, against the real tree. Falsifies the bug the split exists
    # for: with one shared set, a test-only file is "newer than" the main binary that no
    # rebuild of it can ever answer, so build.ps1 fails fatally from then on.
    # Compared as full paths under $RepoRoot, never as a substring of one: a worktree of
    # this repository lives under a directory called StratChessEvolved itself, so every
    # source path contains that name.
    # Each case asserts BOTH halves: the other artifact's directory is absent, and every directory
    # this one is built from is present. Exclusion alone would pass just as happily on a source set
    # that had lost a root altogether, which fails the opposite way — a stale binary reported fresh.
    $partitionCases = @(
        @{ Name = "the main binary's sources are StratEngine + StratChessEvolved, not StratChessTests"
           Artifact = 'Main'; Excluded = 'StratChessTests'; Included = @('StratEngine', 'StratChessEvolved', 'third_party\fathom\tbchess.c') }
        @{ Name = "the test binary's sources are StratEngine + StratChessTests, not StratChessEvolved"
           Artifact = 'Tests'; Excluded = 'StratChessEvolved'; Included = @('StratEngine', 'StratChessTests', 'third_party\fathom\tbchess.c') }
    )

    # Every launcher-lifecycle state. The repairs are the point: without them a tree
    # configured before the pin caches nothing while looking healthy, and one still naming
    # ccache or an older pin compiles through a launcher that is stale or gone.
    # The foreign-launcher cases are the falsification: repairing on a boolean instead of on
    # the recorded value silently deletes a developer's own wrapper -- including their own
    # sccache, which is not the pin.
    $pinnedLauncher = 'C:/S/StratChessSupport/Toolchains/sccache-0.22.0/sccache.exe'
    $launcherCases = @(
        @{ Name = 'the pinned sccache already recorded is left alone';    Recorded = $pinnedLauncher; Wanted = $pinnedLauncher; Expected = 'none' }
        @{ Name = 'the pin recorded with other slashes and case is left alone'
           Recorded = 'c:\s\stratchesssupport\toolchains\sccache-0.22.0\SCCACHE.EXE'; Wanted = $pinnedLauncher; Expected = 'none' }
        @{ Name = 'caching off and nothing recorded is left alone';       Recorded = '';     Wanted = ''; Expected = 'none' }
        @{ Name = 'nothing recorded gets the pin';                        Recorded = '';     Wanted = $pinnedLauncher; Expected = 'set' }
        @{ Name = 'a ccache tree migrates to the pin';                    Recorded = 'ccache'; Wanted = $pinnedLauncher; Expected = 'set' }
        @{ Name = 'an older pin moves to the current one'
           Recorded = 'C:/S/StratChessSupport/Toolchains/sccache-0.21.0/sccache.exe'; Wanted = $pinnedLauncher; Expected = 'set' }
        @{ Name = 'caching off removes the pin';                          Recorded = $pinnedLauncher; Wanted = ''; Expected = 'remove' }
        @{ Name = 'caching off removes ccache';                           Recorded = 'ccache'; Wanted = ''; Expected = 'remove' }
        @{ Name = 'FALSIFY: a foreign wrapper is never replaced';         Recorded = 'C:/tools/wrap.exe'; Wanted = $pinnedLauncher; Expected = 'foreign' }
        @{ Name = 'FALSIFY: a foreign wrapper is never unset';            Recorded = 'C:/tools/wrap.exe'; Wanted = ''; Expected = 'none' }
        @{ Name = "FALSIFY: a developer's own sccache is foreign"
           Recorded = 'C:/Users/x/.cargo/bin/sccache.exe'; Wanted = $pinnedLauncher; Expected = 'foreign' }
    )

    $failures = 0
    foreach ($case in $launcherCases) {
        $actual = Get-CompilerLauncherAction -CachedLauncher $case.Recorded -WantedLauncher $case.Wanted
        if ($actual -eq $case.Expected) {
            Write-Host "PASS: $($case.Name)" -ForegroundColor Green
        } else {
            Write-Host "FAIL: $($case.Name) (expected '$($case.Expected)', got '$actual')" -ForegroundColor Red
            $failures++
        }
    }

    $library = Invoke-CompilerCacheSelfTest
    $failures += $library.Failures

    foreach ($case in $partitionCases) {
        $set = Get-BuildRelevantSources -Root $RepoRoot -Artifact $case.Artifact
        $excludedDir = (Join-Path $RepoRoot $case.Excluded) + [IO.Path]::DirectorySeparatorChar
        $leaked = @($set | Where-Object { $_.Path.StartsWith($excludedDir, [StringComparison]::OrdinalIgnoreCase) })

        $missing = @()
        foreach ($included in $case.Included) {
            # A directory with any file in the set, or a file that is in it.
            $includedPath = Join-Path $RepoRoot $included
            $includedDir = $includedPath + [IO.Path]::DirectorySeparatorChar
            $covered = @($set | Where-Object { $_.Path -eq $includedPath -or
                $_.Path.StartsWith($includedDir, [StringComparison]::OrdinalIgnoreCase) })
            if ($covered.Count -eq 0) { $missing += $included }
        }

        $passed = ($leaked.Count -eq 0) -and ($missing.Count -eq 0)
        $detail = "$($leaked.Count) file(s) under '$excludedDir'; no files from: $($missing -join ', ')"

        if ($passed) {
            Write-Host "PASS: $($case.Name)" -ForegroundColor Green
        } else {
            Write-Host "FAIL: $($case.Name) ($detail)" -ForegroundColor Red
            $failures++
        }
    }

    foreach ($case in $regenerationCases) {
        $actual = Test-StaleOnlyByRegeneration -ArtifactWriteTime $t0 -Sources $case.Sources `
            -GeneratorWriteTime $case.Generated -GeneratorBuildsArtifact (-not $case.ContainsKey('Orphaned'))
        if ($actual -eq $case.Expected) {
            Write-Host "PASS: $($case.Name)" -ForegroundColor Green
        } else {
            Write-Host "FAIL: $($case.Name) (expected $($case.Expected), got $actual)" -ForegroundColor Red
            $failures++
        }
    }

    foreach ($case in $freshnessCases) {
        $verdict = Test-ArtifactFreshness -ArtifactWriteTime $case.Artifact -Sources $case.Sources
        $passed = $verdict.Fresh -eq $case.Fresh
        $detail = "expected Fresh=$($case.Fresh), got $($verdict.Fresh)"
        if ($passed -and $case.ContainsKey('Reason')) {
            $passed = $verdict.Reason -eq $case.Reason
            $detail = "expected Reason='$($case.Reason)', got '$($verdict.Reason)'"
        }
        if ($passed -and $case.ContainsKey('Newest')) {
            $passed = $verdict.NewestSourcePath -eq $case.Newest
            $detail = "expected NewestSourcePath='$($case.Newest)', got '$($verdict.NewestSourcePath)'"
        }

        if ($passed) {
            Write-Host "PASS: $($case.Name)" -ForegroundColor Green
        } else {
            Write-Host "FAIL: $($case.Name) ($detail)" -ForegroundColor Red
            $failures++
        }
    }

    foreach ($case in $cases) {
        $expectsError = $case.ContainsKey('ExpectError')
        $passed = $false
        $detail = 'expected an exception'
        try {
            $actual = Resolve-ProcessorArchitecture -CurrentArchitecture $case.Current -VsTargetArchitecture $case.Target
            if (-not $expectsError) {
                $passed = $actual -eq $case.Expected
                $detail = "expected '$($case.Expected)', got '$actual'"
            }
        } catch {
            $passed = $expectsError
            $detail = $_.Exception.Message
        }

        if ($passed) {
            Write-Host "PASS: $($case.Name)" -ForegroundColor Green
        } else {
            Write-Host "FAIL: $($case.Name) ($detail)" -ForegroundColor Red
            $failures++
        }
    }

    $total = $cases.Count + $freshnessCases.Count + $partitionCases.Count + $launcherCases.Count + $regenerationCases.Count + $library.Count
    if ($failures) { Write-Host "$failures self-test case(s) FAILED." -ForegroundColor Red }
    else { Write-Host "$total self-test cases passed." -ForegroundColor Green }
    return $failures -eq 0
}

if ($SelfTest) {
    if (Invoke-SelfTest) { exit 0 }
    exit 1
}

# ---------------------------------------------------------------------------
# One-time bootstrap: point this checkout's hooks at the tracked .githooks/
# directory so new clones/worktrees get FEN + fast-test enforcement without
# a manual setup step. Idempotent — only writes when the value differs.
# ---------------------------------------------------------------------------
$currentHooksPath = git config --get core.hooksPath 2>$null
if ($currentHooksPath -ne '.githooks') {
    git config core.hooksPath .githooks
    Write-Host "Configured core.hooksPath = .githooks" -ForegroundColor DarkGray
}

# GitHub honours .git-blame-ignore-revs automatically; local `git blame` does not
# unless blame.ignoreRevsFile is set, so the reformat commit stays hidden from
# blame here too.
$currentBlameIgnoreRevs = git config --get blame.ignoreRevsFile 2>$null
if ($currentBlameIgnoreRevs -ne '.git-blame-ignore-revs') {
    git config blame.ignoreRevsFile .git-blame-ignore-revs
    Write-Host "Configured blame.ignoreRevsFile = .git-blame-ignore-revs" -ForegroundColor DarkGray
}

# ---------------------------------------------------------------------------
# Developer environment
#
# vcvars64.bat is the only supported way to get the compiler's INCLUDE/LIB and
# the Windows SDK onto the environment. It also puts cmake and ninja on PATH.
# The compiler is not VS's: the pinned LLVM's bin goes first on PATH below.
# ---------------------------------------------------------------------------
function Import-VsDevEnvironment {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) {
        Write-Error "vswhere.exe not found at: $vswhere`nIs Visual Studio installed?"
        exit 1
    }

    $vsRoot = (& $vswhere -latest -property installationPath) | Select-Object -First 1
    if (-not $vsRoot) {
        Write-Error "No Visual Studio installation found via vswhere."
        exit 1
    }

    $vcvars = Join-Path $vsRoot 'VC\Auxiliary\Build\vcvars64.bat'
    if (-not (Test-Path $vcvars)) {
        Write-Error "vcvars64.bat not found at: $vcvars`nIs the C++ workload installed?"
        exit 1
    }

    cmd /c "`"$vcvars`" >nul 2>&1 && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($matches[1])" -Value $matches[2] }
    }

    # Some agent shells omit this standard Windows variable, and vcvars64 does
    # not restore it. Fresh CMake trees need it for CMAKE_SYSTEM_PROCESSOR.
    $env:PROCESSOR_ARCHITECTURE = Resolve-ProcessorArchitecture `
        -CurrentArchitecture $env:PROCESSOR_ARCHITECTURE `
        -VsTargetArchitecture $env:VSCMD_ARG_TGT_ARCH

    foreach ($tool in @('cmake', 'ninja')) {
        if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) {
            Write-Error "$tool not on PATH after vcvars64. Install the 'C++ CMake tools for Windows' VS component."
            exit 1
        }
    }

    # The pinned LLVM, installed into StratChessSupport\Toolchains on first use. There is
    # no fallback to VS's clang-cl: two compilers could then produce a shipping exe and
    # nothing would say which did, so any install or version failure throws and stops the
    # build here. Its bin goes first on PATH and every other LLVM directory leaves it (VS's,
    # which vcvars64 appends, and the runner image's): the compiler itself is named at
    # configure, but CMake also searches PATH for optional tools.
    $llvm = Initialize-PinnedLlvm -RepoRoot $RepoRoot
    $script:LlvmBin = $llvm.Bin
    Write-Host "Compiler: $($llvm.VersionLine) ($(Join-Path $llvm.Bin 'clang-cl.exe'))" -ForegroundColor DarkGray
}

# Shared dependency sources (cmake/DependencySources.cmake): one checkout per tag in
# StratChessSupport beside the main checkout, so only the first worktree on a machine
# clones and the rest need no network. Each tree still builds them privately.
#
# Handed over through the environment, not -D, so Ninja's own re-run of CMake inherits it
# too: that is how a tree configured without the variable adopts the cache on its next
# build. A value already set wins, which is how CI points it at the directory it caches.
function Set-SharedDepSources {
    if ($env:STRAT_DEPS_SOURCE_CACHE) { return }

    $commonDir = & git -C $RepoRoot rev-parse --path-format=absolute --git-common-dir 2>$null
    if ($LASTEXITCODE -ne 0 -or -not $commonDir) { return }

    $mainCheckout = $commonDir -replace '[\\/]\.git[\\/]?$', ''
    $env:STRAT_DEPS_SOURCE_CACHE = (Join-Path (Split-Path $mainCheckout -Parent) 'StratChessSupport\DepSources') -replace '\\', '/'
}

# The pinned sccache turns a repeated compile into a cache read (Docs/Workflow.md ->
# Compiler cache), so a wiped or re-switched tree rebuilds warm. Its cache is
# shared by every worktree on the machine, in StratChessSupport, for the same reason the
# dependency sources are.
#
# Returns the launcher path, or '' when caching is off: under STRAT_NO_COMPILER_CACHE,
# which the reproducibility gates set for their uncached builds. The caller treats '' as
# "no launcher", which is also what removes one from a tree that has it recorded. CI never
# gets here: its launcher comes from the workflow (Invoke-CMakeBuild).
function Get-CompilerCacheLauncher {
    if ($env:STRAT_NO_COMPILER_CACHE) { return '' }
    return (Initialize-CompilerCache -RepoRoot $RepoRoot)
}

# What launcher, if any, this build tree already compiles through. Returns the recorded
# value rather than a yes/no: the repair below owns only what Test-OwnedCompilerLauncher
# claims, so it has to be able to tell a launcher it configured from one a developer did.
# An empty value is none -- CMake keeps the variable with an empty value once it is unset.
function Get-CMakeCacheLauncher {
    param([string]$CachePath)

    if (-not (Test-Path $CachePath)) { return '' }
    $match = Select-String -Path $CachePath -Pattern '^CMAKE_CXX_COMPILER_LAUNCHER:\w+=(.*)$'
    if (-not $match) { return '' }
    return $match.Matches.Groups[1].Value.Trim()
}

# Repairs a mismatched tree in place. Ninja then rebuilds it once, because the launcher
# is part of every compile command line -- served warm from the cache, unless the pin itself
# changed what sccache hashes. A ccache tree from before sccache migrates here, and so does
# a tree naming an older pin.
#
# 'foreign' is not repaired at all: something else configured that tree, and unsetting a
# launcher this script never set would silently disable a developer's own wrapper. It is
# reported once and left alone.
function Repair-CompilerLauncher {
    param([string]$Action, [string]$CachedLauncher, [string]$WantedLauncher)

    if ($Action -eq 'foreign') {
        Write-Warning "$Preset compiles through '$CachedLauncher', not the pinned sccache - leaving it alone. Builds will not use the shared cache."
        return
    }

    $why = if ($Action -eq 'remove') {
        'STRAT_NO_COMPILER_CACHE is set: building uncached'
    } elseif ($CachedLauncher) {
        "this build tree compiles through '$CachedLauncher', not the pinned sccache"
    } else {
        'this build tree was configured without the compiler cache'
    }
    Write-Host "`n==> Reconfiguring $Preset ($why)" -ForegroundColor Cyan

    $launcherArg = if ($Action -eq 'set') {
        @('-D', "CMAKE_CXX_COMPILER_LAUNCHER:STRING=$WantedLauncher")
    } else {
        @('-U', 'CMAKE_CXX_COMPILER_LAUNCHER')
    }
    Invoke-CMakeConfigure -Arguments (@('-S', $RepoRoot, '-B', $BuildDir, '--log-level=WARNING') + $launcherArg)
}

# No compiler-cache switch around configure: CMake's try_compile probes send no compile
# through the launcher with this CMake, so they leave no dead cache entries.
function Invoke-CMakeConfigure {
    param([string[]]$Arguments)

    & cmake @Arguments
    if ($LASTEXITCODE -ne 0) {
        Write-Error "Configure failed (exit $LASTEXITCODE): $Preset"
        exit $LASTEXITCODE
    }
}

function Invoke-CMakeBuild {
    param([string[]]$Targets)

    # cmake --preset resolves CMakePresets.json against the current directory,
    # not against any path given on the command line -- so invoking this script
    # by absolute path from another worktree configures and builds THAT tree.
    # Pinning the working directory here, around the only two cmake calls, makes
    # the whole script cwd-independent without disturbing callers that already
    # set their own location (e.g. a -BaselineRef checkout building an old
    # commit's copy of this file).
    Push-Location $RepoRoot
    try {
        Set-SharedDepSources
        # CI keeps its own ccache (Docs/CI.md), handed to CMake through the workflow's
        # CMAKE_CXX_COMPILER_LAUNCHER environment variable at first configure, so a runner's
        # tree is neither given the pin nor reconciled.
        $inCi = $env:GITHUB_ACTIONS -eq 'true'
        $launcher = if ($inCi) { '' } else { Get-CompilerCacheLauncher }

        # A tree configured with any compiler but the pin -- a bare 'clang-cl', VS's copy, an
        # older pin -- loses its cache here and is configured afresh: CMake cannot switch
        # compilers in place.
        Reset-ForeignToolchainTree -BuildDir $BuildDir -Bin $script:LlvmBin

        # Configure only when there is no cache: Ninja re-runs CMake by itself when
        # CMakeLists.txt or CMakePresets.json change, so configuring every time only
        # adds latency. An existing tree still has its launcher decision reconciled --
        # that one is recorded at configure time and never revisited.
        $cmakeCache = Join-Path $BuildDir 'CMakeCache.txt'
        if (-not (Test-Path $cmakeCache)) {
            Write-Host "`n==> Configuring $Preset" -ForegroundColor Cyan
            # --log-level=WARNING drops the ~20 lines of compiler-ABI/pthread probing
            # CMake emits on every reconfigure; warnings and errors still surface.
            # The compiler is named here, not in the presets, so the manifest is the one
            # place that says which clang-cl builds. A tree configured outside this script
            # gets cl.exe, which CMakeLists.txt refuses, rather than whatever clang-cl
            # PATH happens to hold.
            $configureArgs = @('--preset', $Preset, '--log-level=WARNING') + @(Get-LlvmConfigureArgs -Bin $script:LlvmBin)
            if ($launcher) { $configureArgs += @('-D', "CMAKE_CXX_COMPILER_LAUNCHER:STRING=$launcher") }

            Invoke-CMakeConfigure -Arguments $configureArgs
        } elseif (-not $inCi) {
            $cachedLauncher = Get-CMakeCacheLauncher $cmakeCache
            $action = Get-CompilerLauncherAction -CachedLauncher $cachedLauncher -WantedLauncher $launcher
            if ($action -ne 'none') {
                Repair-CompilerLauncher -Action $action -CachedLauncher $cachedLauncher -WantedLauncher $launcher
            }
        }

        # Every LLVM tool the tree records must come from the pin. This is what keeps VS's
        # clang 22 and the runner image's LLVM out for good, whatever CMake finds. Checked
        # again after the build, since Ninja may re-run CMake itself.
        Assert-PinnedToolchainTree -BuildDir $BuildDir -Bin $script:LlvmBin

        $label = if ($Targets) { $Targets -join ', ' } else { 'all targets' }
        Write-Host "`n==> Building $label ($Preset)" -ForegroundColor Cyan

        $buildArgs = @('--build', '--preset', $Preset)
        foreach ($t in $Targets) { $buildArgs += @('--target', $t) }

        # Ninja's \r-based progress bar becomes runs of blank lines once captured
        # non-interactively; dropping empty lines keeps real progress and errors
        # visible without the padding. Native command output still streams through
        # the pipeline, and $LASTEXITCODE still reflects cmake's own exit code.
        & cmake @buildArgs | Where-Object { $_ -ne '' }
        if ($LASTEXITCODE -ne 0) {
            Write-Error "Build failed (exit $LASTEXITCODE): $label"
            exit $LASTEXITCODE
        }
        Assert-PinnedToolchainTree -BuildDir $BuildDir -Bin $script:LlvmBin
    } finally {
        Pop-Location
    }
}

Import-VsDevEnvironment
Write-Host "Preset: $Preset | Config: $Config" -ForegroundColor DarkGray

# ---------------------------------------------------------------------------
# Verbs
#
# Ninja builds every requested target in one invocation and parallelises across
# them, so 'all' needs no job orchestration of its own.
# ---------------------------------------------------------------------------
$MainExe = Join-Path $BuildDir 'StratChessEvolved.exe'

# Which artifacts a verb leaves untouched, and who then reads them. A stale binary has
# produced wrong measurements more than once: the verb builds one target and the next
# step measures the other, and nothing says so.
$engineConsumers = 'The tactical suite, UCI eval and Run-Bench'

switch ($Verb) {
    'main' {
        Invoke-CMakeBuild -Targets @('StratChessEvolved')
        Assert-ArtifactFresh -ArtifactPath $MainExe -Sources (Get-BuildRelevantSources -Root $RepoRoot -Artifact Main) -Fatal
        Assert-ArtifactFresh -ArtifactPath $TestExe -Sources (Get-BuildRelevantSources -Root $RepoRoot -Artifact Tests) -Consumers 'Run-Tests.ps1 and Validate-PreCommit.ps1'
    }
    'tests' {
        Invoke-CMakeBuild -Targets @('StratChessTests')
        Assert-ArtifactFresh -ArtifactPath $TestExe -Sources (Get-BuildRelevantSources -Root $RepoRoot -Artifact Tests) -Fatal
        Assert-ArtifactFresh -ArtifactPath $MainExe -Sources (Get-BuildRelevantSources -Root $RepoRoot -Artifact Main) -Consumers $engineConsumers
    }
    'all' {
        Invoke-CMakeBuild -Targets @()
        Assert-ArtifactFresh -ArtifactPath $MainExe -Sources (Get-BuildRelevantSources -Root $RepoRoot -Artifact Main) -Fatal
        Assert-ArtifactFresh -ArtifactPath $TestExe -Sources (Get-BuildRelevantSources -Root $RepoRoot -Artifact Tests) -Fatal
    }
    'run-tests' {
        Invoke-CMakeBuild -Targets @('StratChessTests')
        Assert-ArtifactFresh -ArtifactPath $TestExe -Sources (Get-BuildRelevantSources -Root $RepoRoot -Artifact Tests) -Fatal
        Assert-ArtifactFresh -ArtifactPath $MainExe -Sources (Get-BuildRelevantSources -Root $RepoRoot -Artifact Main) -Consumers $engineConsumers
        Write-Host ""
        # An explicit tag runs in one process, so its Catch2 output streams as usual.
        if ($Tag) {
            Write-Host "==> Running tests ($Tag)" -ForegroundColor Cyan
            & $TestExe $Tag
            exit $LASTEXITCODE
        }
        Write-Host '==> Running tests (~[slow])' -ForegroundColor Cyan
        & $ShardedTests -Exe $TestExe
        exit $LASTEXITCODE
    }
    'extended-tests' {
        Invoke-CMakeBuild -Targets @('StratChessTests')
        Assert-ArtifactFresh -ArtifactPath $TestExe -Sources (Get-BuildRelevantSources -Root $RepoRoot -Artifact Tests) -Fatal
        Assert-ArtifactFresh -ArtifactPath $MainExe -Sources (Get-BuildRelevantSources -Root $RepoRoot -Artifact Main) -Consumers $engineConsumers
        Write-Host ""
        if ($Tag) {
            Write-Warning "extended-tests ignores the Tag parameter ('$Tag'). Use run-tests to filter by tag."
        }
        Write-Host "==> Running all tests including [slow]" -ForegroundColor Cyan
        & $ShardedTests -Exe $TestExe -Filter ''
        exit $LASTEXITCODE
    }
}
