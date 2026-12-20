<#
.SYNOPSIS
    Install the pinned LLVM toolchain (Scripts/LlvmToolchain.psd1) into the shared
    support folder, unless a valid install is already there, and verify clang-cl's version.

.DESCRIPTION
    The CI entry point (#1143); build.ps1 calls the same library on its own. The install
    lands in <repos>\StratChessSupport\Toolchains\llvm-<Version>, beside the main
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
        $dir = Join-Path $scratch ([guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Path $dir | Out-Null
        $problems = @()
        $bin = $null
        try {
            if ($case.ContainsKey('Setup')) { & $case.Setup $dir }
            try {
                $bin = Install-LlvmToolchain -ToolchainsDir $dir -Pin $fixturePin -Downloader $case.Downloader -Extractor $case.Extractor
                if ($case.ExpectThrow) { $problems += "expected a throw containing '$($case.ExpectThrow)'" }
            }
            catch {
                if (-not $case.ExpectThrow) { $problems += "threw: $_" }
                elseif ("$_" -notlike "*$($case.ExpectThrow)*") { $problems += "threw the wrong error: $_" }
            }
            $problems += @(& $case.Check $dir $bin)
            if (Get-ChildItem -LiteralPath $dir -Filter '_staging-*' -Directory) { $problems += 'staging directory left behind' }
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

    Remove-Item -LiteralPath $scratch -Recurse -Force -ErrorAction SilentlyContinue
    if ($failures -gt 0) {
        Write-Host "FAIL: $failures self-test case(s) failed." -ForegroundColor Red
        return $false
    }
    Write-Host 'PASS: all self-test cases.' -ForegroundColor Green
    return $true
}

if ($SelfTest) {
    if (Invoke-SelfTest) { exit 0 }
    exit 1
}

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
