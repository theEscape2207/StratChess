<#
.SYNOPSIS
    Build the tree twice and assert the project's objects and executables come out
    byte-identical.

.DESCRIPTION
    #381 established a byte-identical cold-vs-warm comparison for Debug and left it a
    procedure; nothing in Scripts/ implemented it, and no equivalent existed for
    Release at all. This is that comparison, for the configuration that ships.

    Release could not inherit Debug's basis. /Brepro has two halves, and on the engine
    target only one of them does anything: under ThinLTO the compiler writes LLVM
    bitcode with a content hash rather than a COFF object, so there is no
    TimeDateStamp for the compile-side /Brepro to zero, and identity there rests on
    frontend determinism instead. The linker-side /Brepro still settles the PE header.
    The compile flag must not be removed on that finding: the ~89 non-LTO compile
    edges (the test target, the dependencies) do emit real COFF and do need it.

    Measured on 2026-09-19 over both modes: 105 of 108 artifacts byte-identical. The
    three that differ are CMake's own configure probes -- CompilerIdCXX.exe,
    ShowIncludes/main.obj and the _CMakeLTOTest binaries -- none of which go through
    strat_configure_target, so none ever sees /Brepro. They are out of scope below,
    named rather than pattern-excluded so that a new unreproducible artifact is a
    failure rather than a silent exemption.

    Scope is this project's two targets: the objects under CMakeFiles/<target>.dir/
    and both executables. Dependency artifacts are excluded deliberately -- Catch2
    builds a real static library, it does not go through strat_configure_target and so
    never receives /Brepro, and /Brepro does not strip a TimeDateStamp from a .lib
    header anyway. It is also built outside the preset's build directory and is not
    rebuilt by an ordinary edit. Gating on it would mean fixing a dependency's build
    for no benefit to what ships.

.PARAMETER Mode
    Determinism -- two cold builds with the compiler cache disabled. Asserts the
                   toolchain itself is deterministic. This is the mode that answers
                   "is the Release image reproducible".
    Cache       -- three builds: an uncached reference, a cold build that populates a
                   private cache, and a third served from it. The reference is what
                   makes the mode mean anything. Comparing the cold cached build with
                   the warm one compares a cache entry against the copy it was made
                   from, which holds however wrong the cache is; against an uncached
                   reference the comparison asserts the property the local sccache
                   (Docs/Workflow.md -> Compiler cache) rests on -- that building
                   through the cache ships what the compiler alone produces. Runs on
                   a private sccache server and cache, so the shared one is untouched.
    CrossPath   -- four uncached builds: Release and Debug in each of two detached
                   worktrees of HEAD at different path lengths. Asserts what a cache
                   shared across worktrees rests on: an object built in one tree is
                   byte-for-byte the object the other would build, so a cross-tree hit
                   cannot hand over a path baked in by the tree that stored it. Compares
                   every Debug object and lib (the dependencies' included) and the
                   Release engine exe. Each configuration builds one target: Debug the
                   tests, which compile every engine source too, Release the engine. Not
                   compared: the Release test target (accepted gap: a path that enters
                   it only under Release flags or NDEBUG), the engine's ThinLTO
                   bitcode objects (their absolute source_filename never reaches the
                   exe), Debug exes and PDBs (/pdbsourcepath names the linking tree by
                   design), and CMake's configure probes. Both trees share
                   STRAT_DEPS_SOURCE_CACHE, which is asserted: a tree without it clones
                   the dependencies inside itself and its objects differ.
                   -Config narrows it to one configuration (two builds), which is how CI
                   runs it: one job per configuration, in parallel. Without -Config it
                   builds both. CI runs it per PR on build-configuration diffs and nightly.

.PARAMETER Config
    Build configuration. Defaults to Release: the configuration that ships, and the
    one that had no basis. -Mode CrossPath builds both unless -Config is given.

.PARAMETER CrossPathScope
    Print 'true' when the diff since -BaseRef warrants -Mode CrossPath, else 'false', and
    exit. True for a build-configuration change (CMakeLists.txt, cmake/, CMakePresets.json,
    build.ps1, the LLVM pin in Scripts/LlvmToolchain.psd1), a change to this script or the shared guard-scope machinery, or a diff
    that could not be computed. CI's classify job reads it.

.PARAMETER BaseRef
    Ref the -CrossPathScope diff is taken against. Default 'origin/main'.

.PARAMETER SelfTest
    Run synthetic scope and comparison tests and exit. Pure: no build, no toolchain.

.HOW TO INVOKE
    pwsh -File Scripts/Test-ReleaseReproducibility.ps1
    pwsh -File Scripts/Test-ReleaseReproducibility.ps1 -Mode Cache
    pwsh -File Scripts/Test-ReleaseReproducibility.ps1 -Mode CrossPath [-Config Debug]
    pwsh -File Scripts/Test-ReleaseReproducibility.ps1 -SelfTest

    Two full builds, three in -Mode Cache, four in -Mode CrossPath (two with -Config), so budget minutes
    rather than seconds. Run it when a change touches the build configuration or the
    toolchain. Only -Mode CrossPath runs automatically, in CI.
#>

[CmdletBinding(DefaultParameterSetName = 'Run')]
param(
    [Parameter(ParameterSetName = 'Run')]
    [ValidateSet('Determinism', 'Cache', 'CrossPath')]
    [string]$Mode = 'Determinism',

    [Parameter(ParameterSetName = 'Run')]
    [ValidateSet('Release', 'Debug')]
    [string]$Config = 'Release',

    [Parameter(Mandatory, ParameterSetName = 'CrossPathScope')]
    [switch]$CrossPathScope,

    [Parameter(ParameterSetName = 'CrossPathScope')]
    [string]$BaseRef = 'origin/main',

    [Parameter(Mandatory, ParameterSetName = 'SelfTest')]
    [switch]$SelfTest
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'GuardScope.ps1')

# Everything this project builds itself, and nothing else. Directory prefixes rather
# than a wildcard over the tree: CMake's configure probes live beside these and are
# reproducible in neither configuration.
$script:ScopedObjectPrefix = @(
    'CMakeFiles/StratChessEvolved.dir/'
    'CMakeFiles/StratChessTests.dir/'
)
$script:ScopedFile = @(
    'StratChessEvolved.exe'
    'StratChessTests.exe'
)
# The one Release artifact -Mode CrossPath builds and compares.
$script:CrossPathReleaseExe = 'StratChessEvolved.exe'

function Select-ScopedArtifact {
    <#
      .SYNOPSIS
        The subset of build-relative paths this gate asserts over.
    #>
    param(
        [Parameter(Mandatory)][AllowEmptyCollection()][AllowEmptyString()][string[]]$Path
    )

    $kept = [System.Collections.Generic.List[string]]::new()
    foreach ($candidate in $Path) {
        if ([string]::IsNullOrWhiteSpace($candidate)) { continue }
        $normalised = $candidate -replace '\\', '/'

        if ($script:ScopedFile -contains $normalised) {
            $kept.Add($normalised)
            continue
        }
        foreach ($prefix in $script:ScopedObjectPrefix) {
            if ($normalised.StartsWith($prefix, [System.StringComparison]::OrdinalIgnoreCase)) {
                $kept.Add($normalised)
                break
            }
        }
    }

    return $kept
}

function Compare-ArtifactHash {
    <#
      .SYNOPSIS
        Verdict over two path->hash maps: what differs, what only one build produced.
      .DESCRIPTION
        An artifact present in one build and absent from the other is a difference,
        not a skip. A comparison that silently intersected the two sets would report
        a clean run for a build that stopped emitting something.
    #>
    param(
        [Parameter(Mandatory)][hashtable]$First,
        [Parameter(Mandatory)][hashtable]$Second
    )

    $differing = [System.Collections.Generic.List[string]]::new()
    $missing = [System.Collections.Generic.List[string]]::new()

    foreach ($key in $First.Keys) {
        if (-not $Second.ContainsKey($key)) { $missing.Add("$key (absent from the second build)"); continue }
        if ($First[$key] -ne $Second[$key]) { $differing.Add($key) }
    }
    foreach ($key in $Second.Keys) {
        if (-not $First.ContainsKey($key)) { $missing.Add("$key (absent from the first build)") }
    }

    $compared = $First.Count
    # An empty comparison is a failure. It is what a renamed target, a wrong build
    # directory or a scope filter that stopped matching all look like, and each of
    # those would otherwise report success.
    $ok = ($compared -gt 0) -and ($differing.Count -eq 0) -and ($missing.Count -eq 0)

    return [pscustomobject]@{
        Compared  = $compared
        Differing = @($differing)
        Missing   = @($missing)
        Ok        = [bool]$ok
    }
}

function Get-ArtifactHash {
    <#
      .SYNOPSIS
        Build-relative path -> SHA-256, over the scoped artifacts of one build tree.
    #>
    param(
        [Parameter(Mandatory)][string]$BuildDir,
        # Build-relative paths in, the kept subset out. Select-ScopedArtifact by default.
        [scriptblock]$Selector = { param($Path) Select-ScopedArtifact -Path $Path }
    )

    $table = @{}
    $files = @(Get-ChildItem -LiteralPath $BuildDir -Recurse -File |
        Where-Object { $_.Extension -in '.obj', '.lib', '.exe' })

    foreach ($file in $files) {
        $relative = [System.IO.Path]::GetRelativePath($BuildDir, $file.FullName) -replace '\\', '/'
        if (@(& $Selector @($relative)).Count -eq 0) { continue }
        $table[$relative] = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
    }

    return $table
}

function Get-CacheHitCount {
    <#
      .SYNOPSIS
        Cache hits in parsed `sccache --show-stats --stats-format=json`, summed over
        languages. cache_hits already includes the direct-mode ones, which sccache also
        reports on their own as direct_cache_hits, so only it is read.
      .DESCRIPTION
        -Mode Cache is worthless unless the second build actually read the cache: a
        launcher that silently did not engage turns it into a slower rerun of
        -Mode Determinism that still reports PASS. Counting the hits is what tells
        the two apart.
    #>
    param(
        [Parameter(Mandatory)][object]$Stats
    )

    $hits = 0
    $section = $Stats.PSObject.Properties['stats']
    if (-not $section) { return 0 }
    $counter = $section.Value.PSObject.Properties['cache_hits']
    if ($counter) {
        foreach ($language in $counter.Value.counts.PSObject.Properties) { $hits += [long]$language.Value }
    }

    return $hits
}

function Get-BuildPlan {
    <#
      .SYNOPSIS
        The ordered builds a mode runs, and which two of them are compared.
      .DESCRIPTION
        A function rather than two inline labels so the shape of each mode is
        assertable without a toolchain. The one property worth protecting is Cache
        mode's reference build: with the cache enabled for it, the comparison holds
        whatever the cache returns, because the warm build is served the bytes the
        cold one stored.
    #>
    param(
        [Parameter(Mandatory)][ValidateSet('Determinism', 'Cache')][string]$Mode
    )

    if ($Mode -eq 'Cache') {
        return @(
            [pscustomobject]@{ Label = 'Build 1 of 3 (compiler cache disabled, the reference)'; CacheEnabled = $false; Compare = $true }
            [pscustomobject]@{ Label = 'Build 2 of 3 (cold cache, populating it)'; CacheEnabled = $true; Compare = $false }
            [pscustomobject]@{ Label = 'Build 3 of 3 (warm cache, served from it)'; CacheEnabled = $true; Compare = $true }
        )
    }

    return @(
        [pscustomobject]@{ Label = 'Build 1 of 2 (compiler cache disabled)'; CacheEnabled = $false; Compare = $true }
        [pscustomobject]@{ Label = 'Build 2 of 2 (compiler cache disabled)'; CacheEnabled = $false; Compare = $true }
    )
}

# Where a CrossPath difference would come from: the build configuration. -like patterns
# over repository-relative paths, for Resolve-GuardScope.
# The LLVM pin too: a compiler bump is how a path came back last time (anonymous-namespace
# mangling under clang 22, #1140).
$script:CrossPathWatch = @('*CMakeLists.txt', 'cmake/*', 'CMakePresets.json', 'build.ps1', 'Scripts/LlvmToolchain.psd1')

function Test-CrossPathWarranted {
    <#
      .SYNOPSIS
        Whether a Get-ChangeTier.ps1 result warrants -Mode CrossPath.
      .DESCRIPTION
        A change outside the watched files that bakes in an absolute path is caught by
        the next nightly run, not on its PR: an accepted gap (#1140), since __FILE__
        is tree-relative and the build configuration is where such a path comes from.
    #>
    param(
        [Parameter(Mandatory)][object]$Change
    )

    $scope = Resolve-GuardScope -Change $Change -Detector @('Scripts/Test-ReleaseReproducibility.ps1') `
        -Watch $script:CrossPathWatch
    return ($scope.Mode -ne 'Scoped') -or (@($scope.Files).Count -gt 0)
}

function Select-CrossPathArtifact {
    <#
      .SYNOPSIS
        The subset of build-relative paths -Mode CrossPath compares for one configuration.
      .DESCRIPTION
        Release: the engine exe only; the test target is not built, and the
        engine's ThinLTO bitcode keeps an absolute source_filename that never reaches the
        exe. Debug: every object and lib, the dependencies' included, except CMake's
        configure probes (any CMakeFiles/ subdirectory that is not a <target>.dir, and
        FetchContent sub-builds): ShowIncludes/main.obj differs between two uncached
        runs in one tree. Debug exes are not .obj/.lib, so they are out by construction.
    #>
    param(
        [Parameter(Mandatory)][AllowEmptyCollection()][AllowEmptyString()][string[]]$Path,
        [Parameter(Mandatory)][ValidateSet('Release', 'Debug')][string]$Configuration
    )

    $kept = [System.Collections.Generic.List[string]]::new()
    foreach ($candidate in $Path) {
        if ([string]::IsNullOrWhiteSpace($candidate)) { continue }
        $normalised = $candidate -replace '\\', '/'

        if ($Configuration -eq 'Release') {
            if ($normalised -eq $script:CrossPathReleaseExe) { $kept.Add($normalised) }
            continue
        }
        if ($normalised -notmatch '\.(obj|lib)$') { continue }
        if ($normalised -match '(^|/)CMakeFiles/(?![^/]+\.dir/)') { continue }
        if ($normalised -match '(^|/)[^/]+-subbuild/') { continue }
        $kept.Add($normalised)
    }

    return $kept
}

function Get-CMakeCacheValue {
    <#
      .SYNOPSIS
        One entry's value from a CMakeCache.txt, or '' when it is absent.
    #>
    param(
        [Parameter(Mandatory)][string]$CachePath,
        [Parameter(Mandatory)][string]$Name
    )

    if (-not (Test-Path -LiteralPath $CachePath)) { return '' }
    $match = Select-String -LiteralPath $CachePath -Pattern "^$([regex]::Escape($Name)):\w+=(.*)$" |
        Select-Object -First 1
    if (-not $match) { return '' }
    return $match.Matches[0].Groups[1].Value.Trim()
}

function Test-SameDepSources {
    <#
      .SYNOPSIS
        '' when every recorded STRAT_DEPS_SOURCE_CACHE is set and equal, else the reason.
      .DESCRIPTION
        A tree configured without it clones the dependencies inside itself, and its
        objects then differ from the other tree's by path: a failure that names the
        configuration, not the toolchain. Checked so the gate fails on that, saying so.
    #>
    param(
        [Parameter(Mandatory)][AllowEmptyCollection()][AllowEmptyString()][string[]]$Value
    )

    if (@($Value).Count -eq 0) { return 'no build tree recorded STRAT_DEPS_SOURCE_CACHE' }
    if (@($Value | Where-Object { [string]::IsNullOrWhiteSpace($_) }).Count -gt 0) {
        return 'a build tree was configured without STRAT_DEPS_SOURCE_CACHE'
    }
    $distinct = @($Value | Sort-Object -Unique)
    if ($distinct.Count -gt 1) {
        return "the build trees disagree on STRAT_DEPS_SOURCE_CACHE: $($distinct -join ' vs ')"
    }
    return ''
}

function Invoke-SelfTest {
    $script:selfTestFailures = 0
    Write-Host '==> Self-test' -ForegroundColor Cyan

    function Assert-Equal {
        param(
            [Parameter(Mandatory)][string]$Name,
            [Parameter(Mandatory)][AllowEmptyString()][string]$Expected,
            [Parameter(Mandatory)][AllowEmptyString()][string]$Actual
        )

        if ($Expected -eq $Actual) {
            Write-Host "  PASS  $Name" -ForegroundColor Green
        }
        else {
            Write-Host "  FAIL  $Name (expected '$Expected', got '$Actual')" -ForegroundColor Red
            $script:selfTestFailures++
        }
    }

    # --- scope ---------------------------------------------------------------
    $candidates = @(
        'CMakeFiles/StratChessEvolved.dir/StratEngine/AIPerplex.cpp.obj'
        'CMakeFiles/StratChessTests.dir/StratChessTests/SearchServiceTests.cpp.obj'
        'StratChessEvolved.exe'
        'StratChessTests.exe'
        # The three CMake probes the 2026-09-19 measurement found irreproducible.
        'CMakeFiles/4.3.1-msvc1/CompilerIdCXX/CMakeCXXCompilerId.exe'
        'CMakeFiles/ShowIncludes/main.obj'
        'CMakeFiles/_CMakeLTOTest-CXX/bin/boo.exe'
        # A dependency artifact, deliberately out of scope.
        '_deps/catch2-build/src/Catch2.lib'
    )
    $scoped = @(Select-ScopedArtifact -Path $candidates)
    Assert-Equal -Name 'scope keeps both targets and both executables, nothing else' `
        -Expected '4' -Actual "$($scoped.Count)"
    Assert-Equal -Name 'scope excludes the CMake configure probes' `
        -Expected 'False' -Actual "$($scoped -contains 'CMakeFiles/ShowIncludes/main.obj')"

    $backslashed = @(Select-ScopedArtifact -Path @('CMakeFiles\StratChessEvolved.dir\StratEngine\Eval.cpp.obj'))
    Assert-Equal -Name 'a Windows-separator path is in scope too' -Expected '1' -Actual "$($backslashed.Count)"

    Assert-Equal -Name 'an empty path list yields an empty scope' `
        -Expected '0' -Actual "$(@(Select-ScopedArtifact -Path @()).Count)"

    # --- comparison ----------------------------------------------------------
    $base = @{ 'StratChessEvolved.exe' = 'AAA'; 'CMakeFiles/StratChessEvolved.dir/a.obj' = 'BBB' }

    $same = Compare-ArtifactHash -First $base -Second @{ 'StratChessEvolved.exe' = 'AAA'; 'CMakeFiles/StratChessEvolved.dir/a.obj' = 'BBB' }
    Assert-Equal -Name 'two identical builds pass' -Expected 'True' -Actual "$($same.Ok)"
    Assert-Equal -Name 'the compared count is reported' -Expected '2' -Actual "$($same.Compared)"

    # The situation the gate exists for.
    $changed = Compare-ArtifactHash -First $base -Second @{ 'StratChessEvolved.exe' = 'ZZZ'; 'CMakeFiles/StratChessEvolved.dir/a.obj' = 'BBB' }
    Assert-Equal -Name 'FALSIFY: one differing hash fails' -Expected 'False' -Actual "$($changed.Ok)"
    Assert-Equal -Name 'FALSIFY: the differing artifact is named' `
        -Expected 'StratChessEvolved.exe' -Actual "$($changed.Differing -join ',')"

    $dropped = Compare-ArtifactHash -First $base -Second @{ 'StratChessEvolved.exe' = 'AAA' }
    Assert-Equal -Name 'FALSIFY: an artifact the second build did not produce fails' `
        -Expected 'False' -Actual "$($dropped.Ok)"

    $added = Compare-ArtifactHash -First @{ 'StratChessEvolved.exe' = 'AAA' } -Second $base
    Assert-Equal -Name 'FALSIFY: an artifact only the second build produced fails' `
        -Expected 'False' -Actual "$($added.Ok)"

    $empty = Compare-ArtifactHash -First @{} -Second @{}
    Assert-Equal -Name 'FALSIFY: comparing nothing fails, never passes vacuously' `
        -Expected 'False' -Actual "$($empty.Ok)"

    # --- cache warmth --------------------------------------------------------
    # sccache 0.22's JSON shape, trimmed to the counters read.
    # Measured shape: an all-hits build reported 156 cache_hits, all 156 also direct.
    $warmStats = '{"stats":{"cache_hits":{"counts":{"C/C++":102}},"direct_cache_hits":{"counts":{"C/C++":97}},"cache_misses":{"counts":{"C/C++":3}}}}' | ConvertFrom-Json
    Assert-Equal -Name 'direct-mode hits are not counted twice' -Expected '102' -Actual "$(Get-CacheHitCount -Stats $warmStats)"

    # The situation the warmth check exists for: a cache that was never consulted.
    $coldStats = '{"stats":{"cache_hits":{"counts":{}},"direct_cache_hits":{"counts":{}},"cache_misses":{"counts":{"C/C++":114}}}}' | ConvertFrom-Json
    Assert-Equal -Name 'FALSIFY: a cache that served nothing reports zero hits' -Expected '0' -Actual "$(Get-CacheHitCount -Stats $coldStats)"

    $noCounters = '{"stats":{"compile_requests":0}}' | ConvertFrom-Json
    Assert-Equal -Name 'a stats dump with no hit counters reports zero hits' -Expected '0' -Actual "$(Get-CacheHitCount -Stats $noCounters)"

    # --- build plan ----------------------------------------------------------
    $determinism = @(Get-BuildPlan -Mode Determinism)
    Assert-Equal -Name 'Determinism runs two builds' -Expected '2' -Actual "$($determinism.Count)"
    Assert-Equal -Name 'Determinism disables the cache for both' `
        -Expected 'False,False' -Actual "$(($determinism | ForEach-Object { $_.CacheEnabled }) -join ',')"
    Assert-Equal -Name 'Determinism compares both builds' `
        -Expected '2' -Actual "$(@($determinism | Where-Object { $_.Compare }).Count)"

    $cache = @(Get-BuildPlan -Mode Cache)
    Assert-Equal -Name 'Cache runs three builds' -Expected '3' -Actual "$($cache.Count)"
    # The finding this mode was rebuilt around: a cached reference compares a cache
    # entry with the copy it was made from, which passes whatever the cache returns.
    Assert-Equal -Name 'FALSIFY: Cache mode reference build is uncached' `
        -Expected 'False' -Actual "$($cache[0].CacheEnabled)"
    Assert-Equal -Name 'Cache mode populates, then serves, from the cache' `
        -Expected 'True,True' -Actual "$(($cache[1..2] | ForEach-Object { $_.CacheEnabled }) -join ',')"
    Assert-Equal -Name 'Cache mode compares the uncached reference against the warm build' `
        -Expected 'True,False,True' -Actual "$(($cache | ForEach-Object { $_.Compare }) -join ',')"
    Assert-Equal -Name 'every mode compares exactly two builds' `
        -Expected '2' -Actual "$(@($cache | Where-Object { $_.Compare }).Count)"

    # --- cross-path scope -------------------------------------------------------
    $debugCandidates = @(
        'CMakeFiles/StratChessEvolved.dir/StratEngine/Eval.cpp.obj'
        'CMakeFiles/StratChessTests.dir/StratChessTests/SeeTests.cpp.obj'
        '_deps/catch2-build/src/CMakeFiles/Catch2.dir/Unity/unity_0_cxx.cxx.obj'
        '_deps/catch2-build/src/Catch2d.lib'
        'StratChessEvolved.exe'
        'StratChessTests.exe'
        'StratChessTests.pdb'
        'CMakeFiles/ShowIncludes/main.obj'
        'CMakeFiles/_CMakeLTOTest-CXX/bin/CMakeFiles/foo.dir/foo.cpp.obj'
        'CMakeFiles/_CMakeLTOTest-CXX/bin/foo.lib'
        '_deps/catch2-subbuild/CMakeFiles/x.obj'
    )
    $debugKept = @(Select-CrossPathArtifact -Path $debugCandidates -Configuration Debug)
    Assert-Equal -Name 'CrossPath Debug keeps project and dependency objects and libs' `
        -Expected '4' -Actual "$($debugKept.Count)"
    Assert-Equal -Name "CrossPath Debug keeps Catch2's lib" `
        -Expected 'True' -Actual "$($debugKept -contains '_deps/catch2-build/src/Catch2d.lib')"
    # The probe the 2026-12-21 measurement found differing between two uncached runs.
    Assert-Equal -Name 'FALSIFY: CrossPath Debug drops the ShowIncludes probe' `
        -Expected 'False' -Actual "$($debugKept -contains 'CMakeFiles/ShowIncludes/main.obj')"
    Assert-Equal -Name 'CrossPath Debug drops exes and PDBs' `
        -Expected '0' -Actual "$(@($debugKept | Where-Object { $_ -match '\.(exe|pdb)$' }).Count)"

    $releaseKept = @(Select-CrossPathArtifact -Path $debugCandidates -Configuration Release)
    Assert-Equal -Name 'CrossPath Release keeps the engine exe alone' `
        -Expected 'StratChessEvolved.exe' -Actual "$($releaseKept -join ',')"

    # --- cross-path trigger ----------------------------------------------------
    $triggerCases = @(
        @{ Name = 'a CMakeLists.txt change runs it'; Files = @('CMakeLists.txt'); Failed = $false; Expected = 'True' }
        @{ Name = 'a cmake/ module change runs it'; Files = @('cmake/DependencySources.cmake'); Failed = $false; Expected = 'True' }
        @{ Name = 'a preset change runs it'; Files = @('CMakePresets.json'); Failed = $false; Expected = 'True' }
        @{ Name = 'a build.ps1 change runs it'; Files = @('build.ps1'); Failed = $false; Expected = 'True' }
        @{ Name = 'an LLVM pin change runs it'; Files = @('Scripts/LlvmToolchain.psd1'); Failed = $false; Expected = 'True' }
        @{ Name = 'a change to this gate runs it'; Files = @('Scripts/Test-ReleaseReproducibility.ps1'); Failed = $false; Expected = 'True' }
        @{ Name = 'a diff that could not be computed runs it'; Files = @(); Failed = $true; Expected = 'True' }
        @{ Name = 'FALSIFY: an engine-only change does not run it'; Files = @('StratEngine/Eval.cpp'); Failed = $false; Expected = 'False' }
        @{ Name = 'a CMakeLists.txt added in a subdirectory runs it'; Files = @('StratEngine/CMakeLists.txt'); Failed = $false; Expected = 'True' }
        @{ Name = 'FALSIFY: a docs-only change does not run it'; Files = @('Docs/CI.md'); Failed = $false; Expected = 'False' }
    )
    foreach ($case in $triggerCases) {
        $change = [pscustomobject]@{ ChangedFiles = $case.Files; DiffFailed = $case.Failed }
        Assert-Equal -Name $case.Name -Expected $case.Expected -Actual "$(Test-CrossPathWarranted -Change $change)"
    }

    # --- dependency-source agreement ------------------------------------------
    $sameDeps = Test-SameDepSources -Value @('C:/s/DepSources', 'C:/s/DepSources', 'C:/s/DepSources', 'C:/s/DepSources')
    Assert-Equal -Name 'trees sharing one dependency-source cache agree' -Expected '' -Actual $sameDeps
    # The trap the 2026-12-21 probe found.
    Assert-Equal -Name 'FALSIFY: a tree without the dependency-source cache fails' `
        -Expected 'True' -Actual "$((Test-SameDepSources -Value @('C:/s/DepSources', '')) -ne '')"
    Assert-Equal -Name 'FALSIFY: trees on different dependency-source caches fail' `
        -Expected 'True' -Actual "$((Test-SameDepSources -Value @('C:/s/DepSources', 'C:/t/DepSources')) -ne '')"

    $failures = $script:selfTestFailures
    if ($failures -gt 0) {
        Write-Host "$failures self-test case(s) FAILED." -ForegroundColor Red
        return $false
    }
    Write-Host 'Self-test PASSED.' -ForegroundColor Green
    return $true
}

if ($SelfTest) {
    if (Invoke-SelfTest) { exit 0 }
    exit 1
}

if ($CrossPathScope) {
    $change = & (Join-Path $PSScriptRoot 'Get-ChangeTier.ps1') -BaseRef $BaseRef
    $warranted = Test-CrossPathWarranted -Change $change
    Write-Host "CrossPath gate warranted: $warranted" -ForegroundColor DarkGray
    Write-Output $warranted.ToString().ToLowerInvariant()
    exit 0
}

function Get-PresetName {
    param([Parameter(Mandatory)][ValidateSet('Release', 'Debug')][string]$Configuration)
    if ($Configuration -eq 'Debug') { return 'windows-clang-cl-debug' }
    return 'windows-clang-cl'
}

$repoRoot = Split-Path $PSScriptRoot -Parent
$buildScript = Join-Path $repoRoot 'build.ps1'
$preset = Get-PresetName -Configuration $Config
$buildDir = Join-Path $repoRoot "build\$preset"

# Cache mode's cache is private to this run, so it starts genuinely cold, and served by a
# private server: sccache reads its directory once, at server start, so the shared server
# on build.ps1's port would fill the shared cache instead. Determinism builds uncached.
$cacheDir = Join-Path ([System.IO.Path]::GetTempPath()) "strat-repro-cache-$([guid]::NewGuid().ToString('N'))"
$privateSccachePort = '4228'

function Invoke-CrossPathBuild {
    <#
      .SYNOPSIS
        Build one tree's CrossPath target for a configuration uncached, and hash what is compared.
    #>
    param(
        [Parameter(Mandatory)][string]$TreeRoot,
        [Parameter(Mandatory)][ValidateSet('Release', 'Debug')][string]$Configuration
    )

    # Debug builds the test target alone: it compiles every engine source as well as its
    # own and Catch2's, so the engine target would only compile them a second time. Its
    # two own sources, StratChessEvolved.cpp and StartupCpuCheck.cpp, are covered by the
    # Release exe. Release
    # builds the engine alone: its test target has the same files and path flags as Debug's,
    # so only a path under NDEBUG or a Release-only flag would go unseen.
    $verb = if ($Configuration -eq 'Debug') { 'tests' } else { 'main' }
    Write-Host "`n==> $Configuration ($verb) in $TreeRoot" -ForegroundColor Cyan
    & (Join-Path $TreeRoot 'build.ps1') $verb -Config $Configuration | Out-Host
    if ($LASTEXITCODE -ne 0) {
        throw "$Configuration build in $TreeRoot failed (build.ps1 exited $LASTEXITCODE)."
    }

    $treeBuildDir = Join-Path $TreeRoot "build\$(Get-PresetName -Configuration $Configuration)"
    $treeCache = Join-Path $treeBuildDir 'CMakeCache.txt'

    # Uncached means no launcher at all: STRAT_NO_COMPILER_CACHE keeps build.ps1 from
    # setting one, and CMAKE_CXX_COMPILER_LAUNCHER is cleared so CI's ccache stays out.
    $launcher = Get-CMakeCacheValue -CachePath $treeCache -Name 'CMAKE_CXX_COMPILER_LAUNCHER'
    if ($launcher) {
        throw "$treeBuildDir compiles through '$launcher'; this gate compares uncached builds."
    }

    # The selector runs inside Get-ArtifactHash and reads $Configuration from this scope.
    $table = Get-ArtifactHash -BuildDir $treeBuildDir -Selector {
        param($Path) Select-CrossPathArtifact -Path $Path -Configuration $Configuration
    }
    Write-Host "  $($table.Count) artifact(s) hashed." -ForegroundColor DarkGray

    return [pscustomobject]@{
        Hash       = $table
        DepSources = Get-CMakeCacheValue -CachePath $treeCache -Name 'STRAT_DEPS_SOURCE_CACHE'
    }
}

function Invoke-CrossPathGate {
    <#
      .SYNOPSIS
        -Mode CrossPath: build HEAD in two detached worktrees at different path lengths
        and compare. Returns the exit code.
      .DESCRIPTION
        Committed HEAD, not the working tree: the gate is about one commit, and CI is
        where it runs. Both trees share the main checkout's git directory, so build.ps1
        resolves the same pinned LLVM and the same dependency sources for both.
    #>
    param(
        [Parameter(Mandatory)][ValidateSet('Release', 'Debug')][string[]]$Configurations
    )

    $workRoot = Join-Path ([System.IO.Path]::GetTempPath()) "strat-crosspath-$([guid]::NewGuid().ToString('N').Substring(0, 8))"
    # The lengths differ, so a path anywhere in an artifact shows up as a difference.
    $treeNames = @('a', 'tree-b-with-a-noticeably-longer-path')
    $envNames = @('STRAT_NO_COMPILER_CACHE', 'CMAKE_CXX_COMPILER_LAUNCHER', 'STRAT_DEPS_SOURCE_CACHE')
    # build.ps1 exports STRAT_DEPS_SOURCE_CACHE into this process, hence restored too.
    $savedEnv = @{}
    foreach ($envName in $envNames) { $savedEnv[$envName] = [Environment]::GetEnvironmentVariable($envName) }

    $createdTrees = [System.Collections.Generic.List[string]]::new()
    $tables = @{}
    $depValues = [System.Collections.Generic.List[string]]::new()
    try {
        $env:STRAT_NO_COMPILER_CACHE = '1'
        Remove-Item Env:\CMAKE_CXX_COMPILER_LAUNCHER -ErrorAction SilentlyContinue
        # STRAT_DEPS_SOURCE_CACHE is left to build.ps1 (CI's value, or its default beside the
        # main checkout both trees share); Test-SameDepSources checks the trees agreed.

        foreach ($treeName in $treeNames) {
            $tree = Join-Path $workRoot $treeName
            & git -C $repoRoot worktree add --detach $tree HEAD | Out-Host
            if ($LASTEXITCODE -ne 0) { throw "git worktree add $tree failed (exit $LASTEXITCODE)." }
            $createdTrees.Add($tree)

            $combined = @{}
            foreach ($buildConfig in $Configurations) {
                $built = Invoke-CrossPathBuild -TreeRoot $tree -Configuration $buildConfig
                foreach ($key in $built.Hash.Keys) { $combined["$buildConfig/$key"] = $built.Hash[$key] }
                $depValues.Add($built.DepSources)
            }
            $tables[$treeName] = $combined
        }
    }
    finally {
        foreach ($envName in $envNames) {
            [Environment]::SetEnvironmentVariable($envName, $savedEnv[$envName])
        }
        foreach ($tree in $createdTrees) {
            & git -C $repoRoot worktree remove --force $tree 2>&1 | Out-Host
        }
        if (Test-Path -LiteralPath $workRoot) {
            Remove-Item -LiteralPath $workRoot -Recurse -Force -ErrorAction SilentlyContinue
        }
        & git -C $repoRoot worktree prune 2>&1 | Out-Host
    }

    $first = $tables[$treeNames[0]]
    $second = $tables[$treeNames[1]]
    $verdict = Compare-ArtifactHash -First $first -Second $second
    $releaseCount = @($first.Keys | Where-Object { $_ -like 'Release/*' }).Count
    $debugCount = @($first.Keys | Where-Object { $_ -like 'Debug/*' }).Count

    Write-Host "`n--- Cross-path summary ---" -ForegroundColor Cyan
    Write-Host ("  {0,-22} {1}" -f 'Release engine exe', $releaseCount) -ForegroundColor DarkGray
    Write-Host ("  {0,-22} {1}" -f 'Debug objects and libs', $debugCount) -ForegroundColor DarkGray
    Write-Host ("  {0,-22} {1}" -f 'Differing', $verdict.Differing.Count) -ForegroundColor DarkGray
    Write-Host ("  {0,-22} {1}" -f 'Present in one tree', $verdict.Missing.Count) -ForegroundColor DarkGray
    foreach ($item in @($verdict.Differing) + @($verdict.Missing)) {
        Write-Host "  DIFF  $item" -ForegroundColor Red
    }

    $depReason = Test-SameDepSources -Value @($depValues)
    if ($depReason) {
        Write-Host "`nFAIL: $depReason. The trees were not configured alike, so a difference" -ForegroundColor Red
        Write-Host 'would name the configuration, not the toolchain.' -ForegroundColor Yellow
        return 1
    }
    # Both builds would have to lose the exe for the comparison alone to miss it.
    $expectedRelease = if ($Configurations -contains 'Release') { 1 } else { 0 }
    $debugMissing = ($Configurations -contains 'Debug') -and $debugCount -eq 0
    if ($releaseCount -ne $expectedRelease -or $debugMissing) {
        Write-Host "`nFAIL: expected $expectedRelease Release engine exe(s), and Debug objects if Debug was built;" -ForegroundColor Red
        Write-Host 'the scope filter or a target name moved.' -ForegroundColor Yellow
        return 1
    }
    if (-not $verdict.Ok) {
        Write-Host "`nFAIL: an artifact depends on where the tree lives." -ForegroundColor Red
        Write-Host 'Look for an absolute path the build bakes in: a define, a /FI or -I the prefix map' -ForegroundColor Yellow
        Write-Host 'does not cover, or a dependency built without the path flags (#1140 slice 1).' -ForegroundColor Yellow
        Write-Host 'A shared compiler cache would hand that path from one worktree to another.' -ForegroundColor Yellow
        return 1
    }

    Write-Host "`nPASS: $($verdict.Compared) artifact(s) byte-identical across both trees." -ForegroundColor Green
    return 0
}

if ($Mode -eq 'CrossPath') {
    # -Config defaults to Release for the other modes; here only an explicit one narrows.
    $crossConfigs = @(if ($PSBoundParameters.ContainsKey('Config')) { $Config } else { 'Release', 'Debug' })
    Write-Host "==> Cross-path reproducibility ($($crossConfigs -join ' and '), two worktrees of HEAD)" -ForegroundColor Cyan
    Write-Host "  $(2 * $crossConfigs.Count) uncached builds; this takes minutes." -ForegroundColor DarkGray
    exit (Invoke-CrossPathGate -Configurations $crossConfigs)
}

$useCache = $Mode -eq 'Cache'
$sccacheExe = $null
if ($useCache) {
    # The pin build.ps1 uses, installed here first so the stats below read the same binary.
    . (Join-Path $PSScriptRoot 'LlvmToolchain.ps1')
    . (Join-Path $PSScriptRoot 'CompilerCache.ps1')
    $sccacheExe = Install-PinnedSccache -ToolchainsDir (Get-LlvmToolchainsDir -RepoRoot $repoRoot)
}

function Invoke-ScopedBuild {
    <#
      .SYNOPSIS
        Wipe the build directory, build both targets, and hash the scoped artifacts.
      .DESCRIPTION
        The same directory every time, deliberately: /Z7 embeds each object's path in
        its debug$S record, so two differently-named build directories differ by
        construction and would report a failure no toolchain could fix.
    #>
    param(
        [Parameter(Mandatory)][string]$Label,
        [Parameter(Mandatory)][bool]$CacheEnabled
    )

    Write-Host "`n==> $Label" -ForegroundColor Cyan
    if (Test-Path -LiteralPath $buildDir) {
        Remove-Item -LiteralPath $buildDir -Recurse -Force
    }

    $envNames = @('STRAT_NO_COMPILER_CACHE', 'SCCACHE_DIR', 'SCCACHE_SERVER_PORT')
    $savedEnv = @{}
    foreach ($envName in $envNames) { $savedEnv[$envName] = [Environment]::GetEnvironmentVariable($envName) }
    try {
        if ($CacheEnabled) {
            Remove-Item Env:\STRAT_NO_COMPILER_CACHE -ErrorAction SilentlyContinue
            $env:SCCACHE_DIR = $cacheDir
            $env:SCCACHE_SERVER_PORT = $privateSccachePort
        }
        else {
            $env:STRAT_NO_COMPILER_CACHE = '1'
        }
        # Piped to Out-Host: a native command's stdout inside a function is part of
        # the function's return value, and this one returns a hash table.
        & $buildScript all -Config $Config | Out-Host
        if ($LASTEXITCODE -ne 0) {
            throw "$Label failed (build.ps1 exited $LASTEXITCODE)."
        }
    }
    finally {
        # SetEnvironmentVariable with $null removes the variable, so an unset one stays unset.
        foreach ($envName in $envNames) { [Environment]::SetEnvironmentVariable($envName, $savedEnv[$envName]) }
    }

    $table = Get-ArtifactHash -BuildDir $buildDir
    Write-Host "  $($table.Count) scoped artifact(s) hashed." -ForegroundColor DarkGray
    return $table
}

# Runs the pinned sccache against this run's private server. Returns its stdout.
function Invoke-PrivateSccache {
    param([Parameter(Mandatory)][string[]]$Arguments)
    $savedDir = $env:SCCACHE_DIR
    $savedPort = $env:SCCACHE_SERVER_PORT
    try {
        $env:SCCACHE_DIR = $cacheDir
        $env:SCCACHE_SERVER_PORT = $privateSccachePort
        return @(& $sccacheExe @Arguments 2>$null)
    }
    finally {
        [Environment]::SetEnvironmentVariable('SCCACHE_DIR', $savedDir)
        [Environment]::SetEnvironmentVariable('SCCACHE_SERVER_PORT', $savedPort)
    }
}

# Hits since the last zeroing: the counters are zeroed before the warm build, so a hit the
# cold build happened to get does not count.
function Get-PrivateCacheHitCount {
    $json = (Invoke-PrivateSccache -Arguments @('--show-stats', '--stats-format=json')) -join ''
    if (-not $json) { return 0 }
    return (Get-CacheHitCount -Stats ($json | ConvertFrom-Json))
}

Write-Host "==> Release reproducibility ($Mode, $Config)" -ForegroundColor Cyan
Write-Host "  Build directory: $buildDir" -ForegroundColor DarkGray
$plan = @(Get-BuildPlan -Mode $Mode)
Write-Host "  $($plan.Count) full builds; this takes minutes." -ForegroundColor DarkGray

try {
    $comparable = [System.Collections.Generic.List[hashtable]]::new()
    foreach ($step in $plan) {
        # The warm build is the one cached build that is compared.
        if ($step.CacheEnabled -and $step.Compare) { Invoke-PrivateSccache -Arguments @('--zero-stats') | Out-Null }
        $hash = Invoke-ScopedBuild -Label $step.Label -CacheEnabled $step.CacheEnabled
        if ($step.Compare) { $comparable.Add($hash) }
    }
    $firstHash = $comparable[0]
    $secondHash = $comparable[1]

    # Read before the cache directory is removed below.
    $cacheHits = 0
    if ($useCache) {
        $cacheHits = Get-PrivateCacheHitCount
    }
}
finally {
    # The private server holds the cache directory open; stop it before deleting that.
    if ($useCache) { Invoke-PrivateSccache -Arguments @('--stop-server') | Out-Null }
    if (Test-Path -LiteralPath $cacheDir) {
        Remove-Item -LiteralPath $cacheDir -Recurse -Force -ErrorAction SilentlyContinue
    }
}

$verdict = Compare-ArtifactHash -First $firstHash -Second $secondHash

Write-Host "`n--- Reproducibility summary ---" -ForegroundColor Cyan
Write-Host ("  {0,-22} {1}" -f 'Mode', $Mode) -ForegroundColor DarkGray
Write-Host ("  {0,-22} {1}" -f 'Artifacts compared', $verdict.Compared) -ForegroundColor DarkGray
Write-Host ("  {0,-22} {1}" -f 'Differing', $verdict.Differing.Count) -ForegroundColor DarkGray
Write-Host ("  {0,-22} {1}" -f 'Present in one build', $verdict.Missing.Count) -ForegroundColor DarkGray

if ($useCache) {
    Write-Host ("  {0,-22} {1}" -f 'Cache hits (warm)', $cacheHits) -ForegroundColor DarkGray
}

foreach ($item in @($verdict.Differing) + @($verdict.Missing)) {
    Write-Host "  DIFF  $item" -ForegroundColor Red
}

# Before the verdict, because a cache that served nothing makes the comparison above
# answer the Determinism question instead -- with a PASS that reads as this one.
if ($useCache -and $cacheHits -eq 0) {
    Write-Host ''
    Write-Host 'FAIL: the warm build read nothing from the compiler cache, so this run did' -ForegroundColor Red
    Write-Host 'not compare a cached build against an uncached one. Check that build.ps1 still' -ForegroundColor Yellow
    Write-Host 'puts the pinned sccache in front of clang-cl (Docs/Workflow.md -> Compiler cache).' -ForegroundColor Yellow
    exit 1
}

if (-not $verdict.Ok) {
    Write-Host ''
    if ($verdict.Compared -eq 0) {
        Write-Host 'FAIL: nothing was compared. The scope filter matched no artifact, which means' -ForegroundColor Red
        Write-Host 'the build directory or a target name moved -- not that the build is reproducible.' -ForegroundColor Yellow
    }
    else {
        Write-Host 'FAIL: the Release build is not reproducible.' -ForegroundColor Red
        Write-Host 'The engine target links with ThinLTO, where the compile-side /Brepro is inert and' -ForegroundColor Yellow
        Write-Host 'identity rests on frontend determinism; the linker-side /Brepro settles the PE.' -ForegroundColor Yellow
        Write-Host 'A newly-embedded timestamp, path or __DATE__ is the thing to look for (#513).' -ForegroundColor Yellow
    }
    exit 1
}

Write-Host ''
Write-Host "PASS: $($verdict.Compared) artifact(s) byte-identical across the compared builds." -ForegroundColor Green
exit 0
