<#
.SYNOPSIS
    Install the pinned LLVM toolchain (Scripts/LlvmToolchain.psd1) into the shared
    support folder, unless a valid install is already there, and verify clang-cl's version.

.DESCRIPTION
    The command-line entry point to Scripts/LlvmToolchain.ps1. The install lands in <repos>\StratChessSupport\Toolchains\llvm-<Version>, beside the main
    checkout, shared by every worktree. A failed download, digest, extraction or version
    check exits 1 and names the step: there is no fallback compiler.

.PARAMETER GitHubOutput
    Append clang-cl=<path> to $env:GITHUB_OUTPUT, for a later step to read.

.PARAMETER SelfTest
    Run the installer's cases offline in a temp directory and exit. No network, no zstd,
    no compiler.

.HOW TO INVOKE
    pwsh -File Scripts/Install-LlvmToolchain.ps1
    pwsh -File Scripts/Install-LlvmToolchain.ps1 -SelfTest
#>

[CmdletBinding(DefaultParameterSetName = 'Run')]
param(
    [Parameter(ParameterSetName = 'Run')]
    [switch]$GitHubOutput,

    [Parameter(Mandatory, ParameterSetName = 'SelfTest')]
    [switch]$SelfTest
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'LlvmToolchain.ps1')

function Invoke-SelfTest {
    $failures = 0
    $scratch = Join-Path ([System.IO.Path]::GetTempPath()) "strat-llvm-selftest-$([guid]::NewGuid().ToString('N'))"
    New-Item -ItemType Directory -Path $scratch | Out-Null
    Write-Host '==> Self-test' -ForegroundColor Cyan

    # A pin whose "archive" is a few known bytes, so the digest check is real.
    $archiveFile = Join-Path $scratch 'archive.bin'
    Set-Content -LiteralPath $archiveFile -Value 'not really a tar.zst' -NoNewline
    $realPin = Get-LlvmPin
    $fixturePin = $realPin.Clone()
    $fixturePin.Sha256 = (Get-FileHash -LiteralPath $archiveFile -Algorithm SHA256).Hash.ToLowerInvariant()
    $fixturePin.Members = @('bin/clang-cl.exe', 'bin/lld-link.exe', 'lib/clang/23/include')

    $goodDownloader = { param($Url, $Destination) Set-Content -LiteralPath $Destination -Value 'not really a tar.zst' -NoNewline }
    $badDownloader  = { param($Url, $Destination) Set-Content -LiteralPath $Destination -Value 'tampered' -NoNewline }
    $noDownloader   = { param($Url, $Destination) throw 'downloaded although a valid install was present' }
    $fullExtractor = {
        param($ArchivePath, $Destination, $Pin, $ToolchainsDir)
        foreach ($m in $Pin.Members) {
            $p = Join-Path $Destination $m
            if ($m -like '*.exe') { New-Item -ItemType File -Path $p -Force | Out-Null }
            else { New-Item -ItemType Directory -Path $p -Force | Out-Null }
        }
    }
    $shortExtractor = {
        param($ArchivePath, $Destination, $Pin, $ToolchainsDir)
        & $fullExtractor $ArchivePath $Destination $Pin $ToolchainsDir
        Remove-Item -LiteralPath (Join-Path $Destination 'bin/lld-link.exe')
    }
    # Another worktree's installer finishing while this one extracts.
    $racingExtractor = {
        param($ArchivePath, $Destination, $Pin, $ToolchainsDir)
        & $fullExtractor $ArchivePath $Destination $Pin $ToolchainsDir
        $winner = Join-Path $ToolchainsDir "llvm-$($Pin.Version)"
        & $fullExtractor $ArchivePath $winner $Pin $ToolchainsDir
        Set-Content -LiteralPath (Join-Path $winner '.strat-llvm-pin') -Value @(Get-LlvmStampLine -Pin $Pin)
        Set-Content -LiteralPath (Join-Path $winner 'winner.txt') -Value 'x'
    }

    # Each case gets its own Toolchains directory. Setup prepares it; Check returns
    # a list of problems, empty when the case passed.
    $cases = @(
        @{ Name = 'a fresh install writes a valid stamp and leaves no staging'
           Downloader = $goodDownloader; Extractor = $fullExtractor; ExpectThrow = ''
           Check = { param($Dir, $Bin)
               $target = Join-Path $Dir "llvm-$($fixturePin.Version)"
               if ($Bin -ne (Join-Path $target 'bin')) { "returned '$Bin'" }
               if (-not (Test-LlvmToolchain -Root $target -Pin $fixturePin)) { 'install not valid' }
               if (Get-ChildItem -LiteralPath $target -Filter '*.tar.zst' -Recurse) { 'archive left in the install' } } }
        @{ Name = 'FALSIFY: a digest mismatch throws and leaves neither target nor staging'
           Downloader = $badDownloader; Extractor = $fullExtractor; ExpectThrow = 'digest mismatch'
           Check = { param($Dir, $Bin)
               if (Test-Path -LiteralPath (Join-Path $Dir "llvm-$($fixturePin.Version)")) { 'target exists' } } }
        @{ Name = 'FALSIFY: an extraction missing a member throws, naming it, with no stamp'
           Downloader = $goodDownloader; Extractor = $shortExtractor; ExpectThrow = 'missing bin/lld-link.exe'
           Check = { param($Dir, $Bin)
               if (Test-Path -LiteralPath (Join-Path $Dir "llvm-$($fixturePin.Version)")) { 'target exists' } } }
        @{ Name = 'a valid install is reused without downloading'
           Setup = { param($Dir) Install-LlvmToolchain -ToolchainsDir $Dir -Pin $fixturePin -Downloader $goodDownloader -Extractor $fullExtractor | Out-Null }
           Downloader = $noDownloader; Extractor = $fullExtractor; ExpectThrow = ''
           Check = { param($Dir, $Bin) } }
        @{ Name = 'a stamp for another digest reinstalls'
           Setup = { param($Dir)
               $target = Join-Path $Dir "llvm-$($fixturePin.Version)"
               & $fullExtractor '' $target $fixturePin $Dir
               $stale = $fixturePin.Clone(); $stale.Sha256 = 'f' * 64
               Set-Content -LiteralPath (Join-Path $target '.strat-llvm-pin') -Value @(Get-LlvmStampLine -Pin $stale) }
           Downloader = $goodDownloader; Extractor = $fullExtractor; ExpectThrow = ''
           Check = { param($Dir, $Bin)
               if (-not (Test-LlvmToolchain -Root (Join-Path $Dir "llvm-$($fixturePin.Version)") -Pin $fixturePin)) { 'stamp not replaced' } } }
        @{ Name = 'a valid install appearing before the rename is adopted, staging removed'
           Downloader = $goodDownloader; Extractor = $racingExtractor; ExpectThrow = ''
           Check = { param($Dir, $Bin)
               if (-not (Test-Path -LiteralPath (Join-Path $Dir "llvm-$($fixturePin.Version)/winner.txt"))) { 'winner replaced' } } }
    )

    foreach ($case in $cases) {
        $caseDir = Join-Path $scratch ([guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Path $caseDir | Out-Null
        $problems = @()
        $returnedBin = $null
        try {
            if ($case.ContainsKey('Setup')) { & $case.Setup $caseDir }
            try {
                $returnedBin = Install-LlvmToolchain -ToolchainsDir $caseDir -Pin $fixturePin -Downloader $case.Downloader -Extractor $case.Extractor
                if ($case.ExpectThrow) { $problems += "expected a throw containing '$($case.ExpectThrow)'" }
            }
            catch {
                if (-not $case.ExpectThrow) { $problems += "threw: $_" }
                elseif ("$_" -notlike "*$($case.ExpectThrow)*") { $problems += "threw the wrong error: $_" }
            }
            $problems += @(& $case.Check $caseDir $returnedBin)
            if (Get-ChildItem -LiteralPath $caseDir -Filter '_staging-*' -Directory) { $problems += 'staging directory left behind' }
        }
        catch { $problems += "case errored: $_" }

        if ($problems.Count -eq 0) { Write-Host "  PASS  $($case.Name)" -ForegroundColor Green }
        else {
            Write-Host "  FAIL  $($case.Name) ($($problems -join '; '))" -ForegroundColor Red
            $failures++
        }
    }

    # Manifest validation: the shipped manifest parses; a malformed one is refused.
    $manifestCases = @(
        @{ Name = 'the shipped manifest parses'; Edit = $null; ExpectThrow = '' }
        @{ Name = 'FALSIFY: a digest that is not 64 hex characters is refused'
           Edit = @("Sha256        = '$($realPin.Sha256)'", "Sha256        = 'abc'"); ExpectThrow = 'Sha256 is not 64 hex' }
        @{ Name = 'a manifest without clang-cl in Members is refused'
           Edit = @("'bin/clang-cl.exe'", "'bin/clang.exe'"); ExpectThrow = "lacks 'bin/clang-cl.exe'" }
    )
    $shipped = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'LlvmToolchain.psd1') -Raw
    foreach ($case in $manifestCases) {
        $path = Join-Path $scratch "manifest-$([guid]::NewGuid().ToString('N')).psd1"
        $text = $shipped
        if ($case.Edit) {
            if (-not $text.Contains($case.Edit[0])) { throw "self-test fixture: '$($case.Edit[0])' not in the manifest" }
            $text = $text.Replace($case.Edit[0], $case.Edit[1])
        }
        Set-Content -LiteralPath $path -Value $text
        $outcome = try { Get-LlvmPin -ManifestPath $path | Out-Null; '' } catch { "$_" }
        $ok = if ($case.ExpectThrow) { $outcome -like "*$($case.ExpectThrow)*" } else { $outcome -eq '' }
        if ($ok) { Write-Host "  PASS  $($case.Name)" -ForegroundColor Green }
        else {
            Write-Host "  FAIL  $($case.Name) (got: '$outcome')" -ForegroundColor Red
            $failures++
        }
    }

    $configureArgs = @(Get-LlvmConfigureArgs -Bin 'C:\T\llvm-23.1.7\bin')
    $expectedArgs = @('-DCMAKE_CXX_COMPILER=C:/T/llvm-23.1.7/bin/clang-cl.exe', '-DCMAKE_RC_COMPILER=C:/T/llvm-23.1.7/bin/llvm-rc.exe')
    if (($configureArgs -join '|') -ceq ($expectedArgs -join '|')) {
        Write-Host '  PASS  configure args name clang-cl and llvm-rc with forward slashes' -ForegroundColor Green
    }
    else {
        Write-Host "  FAIL  configure args: $($configureArgs -join ' ')" -ForegroundColor Red
        $failures++
    }

    # zstd: installed from a zip laid out like the release's, and reused once valid.
    $zipRoot = Join-Path $scratch 'zstd-zip'
    $zipExe = Join-Path $zipRoot $realPin.Zstd.Exe
    New-Item -ItemType Directory -Path (Split-Path $zipExe -Parent) -Force | Out-Null
    Set-Content -LiteralPath $zipExe -Value 'not really zstd'
    $zipFile = Join-Path $scratch 'zstd.zip'
    Compress-Archive -Path (Join-Path $zipRoot '*') -DestinationPath $zipFile
    $zstdFixturePin = $realPin.Clone()
    $zstdFixturePin.Zstd = $realPin.Zstd.Clone()
    $zstdFixturePin.Zstd.Sha256 = (Get-FileHash -LiteralPath $zipFile -Algorithm SHA256).Hash
    $zstdDir = Join-Path $scratch 'zstd-case'
    New-Item -ItemType Directory -Path $zstdDir | Out-Null
    $zstdProblems = @()
    try {
        $zstdExe = Install-PinnedZstd -ToolchainsDir $zstdDir -Pin $zstdFixturePin -Downloader { param($Url, $Destination) Copy-Item -LiteralPath $zipFile -Destination $Destination }
        if ($zstdExe -ne (Join-Path $zstdDir "zstd-$($realPin.Zstd.Version)\zstd.exe")) { $zstdProblems += "returned '$zstdExe'" }
        if (-not (Test-ZstdInstall -Root (Split-Path $zstdExe -Parent) -Pin $zstdFixturePin)) { $zstdProblems += 'install not valid' }
        Install-PinnedZstd -ToolchainsDir $zstdDir -Pin $zstdFixturePin -Downloader $noDownloader | Out-Null
        if (Get-ChildItem -LiteralPath $zstdDir -Filter '_staging-*' -Directory) { $zstdProblems += 'staging directory left behind' }
    }
    catch { $zstdProblems += "threw: $_" }
    if ($zstdProblems.Count -eq 0) { Write-Host '  PASS  zstd installs from its zip and is reused once valid' -ForegroundColor Green }
    else {
        Write-Host "  FAIL  zstd install ($($zstdProblems -join '; '))" -ForegroundColor Red
        $failures++
    }

    # The support folder sits beside the main checkout, from the main checkout and from
    # a worktree under it alike. A fixture repository, since the answer is git-shaped.
    $fixtureMain = Join-Path $scratch 'repos\main'
    $fixtureWorktree = Join-Path $fixtureMain '.claude\worktrees\w'
    $expectedToolchains = Join-Path $scratch 'repos\StratChessSupport\Toolchains'
    & git init -q $fixtureMain | Out-Host
    & git -C $fixtureMain -c user.name=t -c user.email=t@t commit -q --allow-empty -m init | Out-Host
    & git -C $fixtureMain worktree add -q $fixtureWorktree | Out-Host
    foreach ($root in @($fixtureMain, $fixtureWorktree)) {
        $got = Get-LlvmToolchainsDir -RepoRoot $root
        if ([System.IO.Path]::GetFullPath($got) -ieq [System.IO.Path]::GetFullPath($expectedToolchains)) {
            Write-Host "  PASS  the toolchains folder from $(Split-Path $root -Leaf) is beside the main checkout" -ForegroundColor Green
        }
        else {
            Write-Host "  FAIL  the toolchains folder from $(Split-Path $root -Leaf): got $got" -ForegroundColor Red
            $failures++
        }
    }

    # The tree reconcile (D6): only the exact pinned clang-cl, however spelled, keeps a tree.
    $pinnedCompiler = 'C:\S\Toolchains\llvm-23.1.7\bin\clang-cl.exe'
    $treeCases = @(
        @{ Name = 'a tree on the pinned clang-cl is kept'; Cached = $pinnedCompiler; Expected = 'none' }
        @{ Name = 'a case or slash variant of the pin is kept'; Cached = 'c:/s/toolchains/LLVM-23.1.7/bin/clang-cl.exe'; Expected = 'none' }
        @{ Name = "FALSIFY: the bare 'clang-cl' older presets recorded resets"; Cached = 'clang-cl'; Expected = 'reset' }
        @{ Name = "FALSIFY: VS's clang-cl resets"; Cached = 'C:/Program Files/Microsoft Visual Studio/18/Community/VC/Tools/Llvm/x64/bin/clang-cl.exe'; Expected = 'reset' }
        @{ Name = 'FALSIFY: an older pin resets'; Cached = 'C:/S/Toolchains/llvm-23.1.6/bin/clang-cl.exe'; Expected = 'reset' }
        @{ Name = 'a cache with no compiler entry resets'; Cached = ''; Expected = 'reset' }
    )
    foreach ($case in $treeCases) {
        $got = Get-ToolchainTreeAction -CachedCompiler $case.Cached -PinnedCompiler $pinnedCompiler
        if ($got -eq $case.Expected) { Write-Host "  PASS  $($case.Name)" -ForegroundColor Green }
        else {
            Write-Host "  FAIL  $($case.Name) (expected '$($case.Expected)', got '$got')" -ForegroundColor Red
            $failures++
        }
    }

    # The configure-time guard (D6). Expected lists the entries it must name, none when it passes.
    $pinnedBin = 'C:\S\Toolchains\llvm-23.1.7\bin'
    $pinnedCache = @(
        '// comment line'
        'CMAKE_CXX_COMPILER:FILEPATH=C:/S/Toolchains/llvm-23.1.7/bin/clang-cl.exe'
        'CMAKE_LINKER:FILEPATH=c:/s/toolchains/llvm-23.1.7/bin/lld-link.exe'
        'CMAKE_AR:FILEPATH=C:/S/Toolchains/llvm-23.1.7/bin/llvm-lib.exe'
        'CMAKE_RC_COMPILER:UNINITIALIZED=C:/S/Toolchains/llvm-23.1.7/bin/llvm-rc.exe'
        'CMAKE_CXX_COMPILER_CLANG_SCAN_DEPS:FILEPATH=CMAKE_CXX_COMPILER_CLANG_SCAN_DEPS-NOTFOUND'
    )
    $guardCases = @(
        @{ Name = 'a tree using only pinned tools passes'; Lines = $pinnedCache; Expected = @() }
        @{ Name = 'FALSIFY: an llvm-ar from C:\Program Files\LLVM\bin fails and is named'
           Lines = $pinnedCache + 'CMAKE_CXX_COMPILER_AR:FILEPATH=C:/Program Files/LLVM/bin/llvm-ar.exe'
           Expected = @('CMAKE_CXX_COMPILER_AR=C:/Program Files/LLVM/bin/llvm-ar.exe') }
        @{ Name = 'FALSIFY: a bare tool name fails, since PATH would resolve it'
           Lines = $pinnedCache + 'CMAKE_RC_COMPILER:UNINITIALIZED=llvm-rc'
           Expected = @('CMAKE_RC_COMPILER=llvm-rc') }
        @{ Name = 'non-LLVM tools, flags and internal entries are ignored'
           Lines = $pinnedCache + @(
               'CMAKE_MAKE_PROGRAM:FILEPATH=C:/Program Files/CMake/bin/ninja.exe'
               'CMAKE_CXX_COMPILER_LAUNCHER:STRING=C:/S/Toolchains/sccache-0.22.0/sccache.exe'
               'CMAKE_CXX_FLAGS:STRING=/DWIN32 /clang:-Wall'
               'CMAKE_CXX_COMPILER_ID_RUN:INTERNAL=C:/Program Files/LLVM/bin/clang.exe')
           Expected = @() }
    )
    foreach ($case in $guardCases) {
        $got = @(Find-ForeignLlvmTool -CacheLines $case.Lines -PinnedBin $pinnedBin)
        if (($got -join '|') -ceq (@($case.Expected) -join '|')) { Write-Host "  PASS  $($case.Name)" -ForegroundColor Green }
        else {
            Write-Host "  FAIL  $($case.Name) (expected '$($case.Expected -join '; ')', got '$($got -join '; ')')" -ForegroundColor Red
            $failures++
        }
    }

    # The build PATH: the pin first, every other LLVM directory dropped, the rest in order.
    $pathRoot = Join-Path $scratch 'path-case'
    $vsLlvm = Join-Path $pathRoot 'vs-llvm'
    $imageLlvm = Join-Path $pathRoot 'image-llvm'
    $plainDir = Join-Path $pathRoot 'tools'
    foreach ($d in $vsLlvm, $imageLlvm, $plainDir) { New-Item -ItemType Directory -Path $d -Force | Out-Null }
    New-Item -ItemType File -Path (Join-Path $vsLlvm 'clang-cl.exe') | Out-Null
    New-Item -ItemType File -Path (Join-Path $imageLlvm 'clang.exe') | Out-Null
    New-Item -ItemType File -Path (Join-Path $plainDir 'ninja.exe') | Out-Null
    $gotPath = Get-PinnedToolchainPath -PathValue "$imageLlvm;$plainDir;;$vsLlvm" -Bin $pinnedBin
    if ($gotPath -ceq "$pinnedBin;$plainDir") { Write-Host '  PASS  the build PATH puts the pin first and drops every other LLVM directory' -ForegroundColor Green }
    else {
        Write-Host "  FAIL  the build PATH: got '$gotPath'" -ForegroundColor Red
        $failures++
    }

    Remove-Item -LiteralPath $scratch -Recurse -Force -ErrorAction SilentlyContinue
    # Exits here rather than returning a verdict: anything leaking into the return value
    # would make an array, which is truthy whatever it holds.
    if ($failures -gt 0) {
        Write-Host "FAIL: $failures self-test case(s) failed." -ForegroundColor Red
        exit 1
    }
    Write-Host 'PASS: all self-test cases.' -ForegroundColor Green
    exit 0
}

if ($SelfTest) { Invoke-SelfTest }

$repoRoot = Split-Path $PSScriptRoot -Parent
try {
    $pin = Get-LlvmPin
    $bin = Install-LlvmToolchain -RepoRoot $repoRoot -Pin $pin
    $versionLine = Assert-LlvmCompilerVersion -Bin $bin -Pin $pin
}
catch {
    Write-Host "FAIL: $_" -ForegroundColor Red
    exit 1
}

$clangCl = Join-Path $bin 'clang-cl.exe'
Write-Host "Compiler: $versionLine ($clangCl)" -ForegroundColor DarkGray
if ($GitHubOutput) {
    if (-not $env:GITHUB_OUTPUT) {
        Write-Host 'FAIL: -GitHubOutput given but GITHUB_OUTPUT is not set.' -ForegroundColor Red
        exit 1
    }
    Add-Content -LiteralPath $env:GITHUB_OUTPUT -Value "clang-cl=$clangCl"
}
exit 0
