<#
.SYNOPSIS
    The pinned LLVM toolchain: reads Scripts/LlvmToolchain.psd1 and installs
    exactly that release into the shared support folder. Dot-sourced by
    Install-LlvmToolchain.ps1, whose -SelfTest covers it.

.DESCRIPTION
    One install per pin, shared by every worktree on the machine, at
    <repos>\StratChessSupport\Toolchains\llvm-<Version>, beside the main checkout like
    DepSources and Sccache. CI computes the same path from its workspace.

    There is no fallback compiler. Every failure throws and names its step, because a
    build that quietly used another clang-cl would ship an exe nothing identifies.

    An install is valid when its stamp file names the manifest's archive digest and
    member list and every member exists. The stamp is written last, before the staging
    tree is renamed into place, so a partial install can never carry a valid one.
    Re-hashing ~271 MB per build was rejected: the threat model has no attacker, and the
    stamp plus the clang-cl version check catch a half-finished or swapped install.
#>

Set-StrictMode -Version Latest

$script:LlvmStampName = '.strat-llvm-pin'
$script:ZstdStampName = '.strat-zstd-pin'
# By full path: Git for Windows puts GNU tar on PATH, which handles neither the
# Windows paths nor the member patterns the same way.
$script:WindowsTar = Join-Path $env:SystemRoot 'System32\tar.exe'

# The manifest as a hashtable, validated. Throws on a missing key or a malformed value,
# so a bad edit fails at the first build rather than as a confusing download error.
function Get-LlvmPin {
    param([string]$ManifestPath = (Join-Path $PSScriptRoot 'LlvmToolchain.psd1'))

    $pin = Import-PowerShellDataFile -LiteralPath $ManifestPath
    $problems = @()
    foreach ($key in @('Version', 'Archive', 'Url', 'Sha256', 'ZstdWindowLog', 'Members', 'Zstd')) {
        if (-not $pin.ContainsKey($key)) { $problems += "missing key '$key'" }
    }
    if ($problems.Count -eq 0) {
        if ($pin.Version -notmatch '^\d+\.\d+\.\d+$') { $problems += "Version '$($pin.Version)' is not N.N.N" }
        if ($pin.Archive -notlike '*.tar.zst') { $problems += "Archive '$($pin.Archive)' is not a .tar.zst" }
        if ($pin.Sha256 -notmatch '^[0-9a-fA-F]{64}$') { $problems += 'Sha256 is not 64 hex characters' }
        if ($pin.ZstdWindowLog -isnot [int] -or $pin.ZstdWindowLog -lt 10 -or $pin.ZstdWindowLog -gt 31) {
            $problems += 'ZstdWindowLog is not an integer in 10..31'
        }
        if (@($pin.Members) -notcontains 'bin/clang-cl.exe') { $problems += "Members lacks 'bin/clang-cl.exe'" }
        if ($pin.Zstd -isnot [hashtable]) {
            $problems += 'Zstd is not a table'
        }
        else {
            foreach ($key in @('Version', 'Url', 'Sha256', 'Exe')) {
                if (-not $pin.Zstd.ContainsKey($key)) { $problems += "missing key 'Zstd.$key'" }
            }
            if ($pin.Zstd.ContainsKey('Sha256') -and $pin.Zstd.Sha256 -notmatch '^[0-9a-fA-F]{64}$') {
                $problems += 'Zstd.Sha256 is not 64 hex characters'
            }
        }
    }
    if ($problems.Count -gt 0) {
        throw "LLVM manifest $ManifestPath is malformed: $($problems -join '; ')"
    }
    return $pin
}

# <repos>\StratChessSupport\Toolchains, from the main checkout behind this worktree.
function Get-LlvmToolchainsDir {
    param([Parameter(Mandatory)][string]$RepoRoot)

    $commonDir = & git -C $RepoRoot rev-parse --path-format=absolute --git-common-dir 2>$null
    if ($LASTEXITCODE -ne 0 -or -not $commonDir) {
        throw "LLVM toolchain: cannot resolve the main checkout of $RepoRoot (git rev-parse --git-common-dir failed)."
    }
    $mainCheckout = $commonDir -replace '[\\/]\.git[\\/]?$', ''
    return (Join-Path (Split-Path $mainCheckout -Parent) 'StratChessSupport\Toolchains')
}

function Get-LlvmToolchainRoot {
    param(
        [Parameter(Mandatory)][string]$RepoRoot,
        [hashtable]$Pin = (Get-LlvmPin)
    )
    return (Join-Path (Get-LlvmToolchainsDir -RepoRoot $RepoRoot) "llvm-$($Pin.Version)")
}

# What a valid install's stamp holds: the archive digest, then one member per line.
function Get-LlvmStampLine {
    param([Parameter(Mandatory)][hashtable]$Pin)
    return @($Pin.Sha256.ToLowerInvariant()) + @($Pin.Members)
}

# Is the install at $Root complete and from this pin? Cheap: one small file and a
# Test-Path per member.
function Test-LlvmToolchain {
    param(
        [Parameter(Mandatory)][string]$Root,
        [Parameter(Mandatory)][hashtable]$Pin
    )

    $stampPath = Join-Path $Root $script:LlvmStampName
    if (-not (Test-Path -LiteralPath $stampPath -PathType Leaf)) { return $false }
    # '|' cannot occur in a digest or a member path, so joining compares line for line.
    $stamp = @(Get-Content -LiteralPath $stampPath) -join '|'
    if ($stamp -cne (@(Get-LlvmStampLine -Pin $Pin) -join '|')) { return $false }
    foreach ($member in $Pin.Members) {
        if (-not (Test-Path -LiteralPath (Join-Path $Root $member))) { return $false }
    }
    return $true
}

# Throws unless the file's SHA-256 is the pinned one. Runs before anything reads the file.
function Assert-FileDigest {
    param(
        [Parameter(Mandatory)][string]$Path,
        [Parameter(Mandatory)][string]$Sha256,
        [Parameter(Mandatory)][string]$What,
        # The error's prefix: Scripts/CompilerCache.ps1 installs sccache through this too.
        [string]$Tool = 'LLVM toolchain'
    )
    $actual = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash
    if ($actual -ine $Sha256) {
        throw "$($Tool): $What digest mismatch: expected $($Sha256.ToLowerInvariant()), got $($actual.ToLowerInvariant())."
    }
}

# The default download: Invoke-WebRequest with its progress bar off, which otherwise
# slows the archive download several-fold.
$script:DefaultLlvmDownloader = {
    param([string]$Url, [string]$Destination)
    $ProgressPreference = 'SilentlyContinue'
    Invoke-WebRequest -Uri $Url -OutFile $Destination -UseBasicParsing
}

# Renames $Staging to $Target, returning $false when it adopts a valid install that
# another worktree's installer renamed into place first. $Validator is Test-LlvmToolchain
# or Test-ZstdInstall, called with -Root and -Pin. Anything invalid at $Target (the same
# version from another digest or member list, or a damaged install) is replaced; no
# installer leaves a partial one behind. [IO.Directory]::Move, not Move-Item: Move-Item
# onto an existing directory moves the source *into* it instead of failing.
function Move-StagedInstall {
    param(
        [Parameter(Mandatory)][string]$Staging,
        [Parameter(Mandatory)][string]$Target,
        [Parameter(Mandatory)][hashtable]$Pin,
        [Parameter(Mandatory)][scriptblock]$Validator,
        [string]$Tool = 'LLVM toolchain'
    )
    if (Test-Path -LiteralPath $Target) {
        if (& $Validator -Root $Target -Pin $Pin) { return $false }
        Remove-Item -LiteralPath $Target -Recurse -Force
    }
    try {
        [System.IO.Directory]::Move($Staging, $Target)
    }
    catch {
        # The other installer's rename can also land between the check above and this one.
        if ((Test-Path -LiteralPath $Target) -and (& $Validator -Root $Target -Pin $Pin)) { return $false }
        throw "$($Tool): moving the staged install to $Target failed: $($_.Exception.Message)"
    }
    return $true
}

function Test-ZstdInstall {
    param(
        [Parameter(Mandatory)][string]$Root,
        [Parameter(Mandatory)][hashtable]$Pin
    )
    $stampFile = Join-Path $Root $script:ZstdStampName
    return ((Test-Path -LiteralPath (Join-Path $Root 'zstd.exe') -PathType Leaf) -and
        (Test-Path -LiteralPath $stampFile -PathType Leaf) -and
        ((Get-Content -LiteralPath $stampFile -Raw).Trim() -ieq $Pin.Zstd.Sha256))
}

# The pinned zstd.exe, installed to Toolchains\zstd-<Version> on first use. Returns its path.
function Install-PinnedZstd {
    param(
        [Parameter(Mandatory)][string]$ToolchainsDir,
        [Parameter(Mandatory)][hashtable]$Pin,
        [scriptblock]$Downloader = $script:DefaultLlvmDownloader
    )

    $zstdPin = $Pin.Zstd
    $target = Join-Path $ToolchainsDir "zstd-$($zstdPin.Version)"
    if (Test-ZstdInstall -Root $target -Pin $Pin) { return (Join-Path $target 'zstd.exe') }

    $staging = Join-Path $ToolchainsDir "_staging-$([guid]::NewGuid().ToString('N'))"
    New-Item -ItemType Directory -Path $staging -Force | Out-Null
    try {
        $zip = Join-Path $staging 'zstd.zip'
        try { & $Downloader $zstdPin.Url $zip | Out-Null }
        catch { throw "LLVM toolchain: downloading zstd $($zstdPin.Version) from $($zstdPin.Url) failed: $_" }
        Assert-FileDigest -Path $zip -Sha256 $zstdPin.Sha256 -What "zstd $($zstdPin.Version) archive"

        $unpacked = Join-Path $staging 'unpacked'
        Expand-Archive -LiteralPath $zip -DestinationPath $unpacked
        $exe = Join-Path $unpacked $zstdPin.Exe
        if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) {
            throw "LLVM toolchain: the zstd archive has no '$($zstdPin.Exe)'."
        }
        $tree = Join-Path $staging 'tree'
        New-Item -ItemType Directory -Path $tree | Out-Null
        Copy-Item -LiteralPath $exe -Destination (Join-Path $tree 'zstd.exe')
        Set-Content -LiteralPath (Join-Path $tree $script:ZstdStampName) -Value $zstdPin.Sha256.ToLowerInvariant()
        Move-StagedInstall -Staging $tree -Target $target -Pin $Pin -Validator ${function:Test-ZstdInstall} | Out-Null
    }
    finally {
        Remove-Item -LiteralPath $staging -Recurse -Force -ErrorAction SilentlyContinue
    }
    return (Join-Path $target 'zstd.exe')
}

# The default extraction: zstd decodes, Windows tar.exe extracts only the members.
# A native-to-native pipe passes raw bytes in PowerShell 7.4+. A corrupted stream
# cannot pass silently: the member check after extraction fails it.
$script:DefaultLlvmExtractor = {
    param([string]$ArchivePath, [string]$Destination, [hashtable]$Pin, [string]$ToolchainsDir)

    $zstd = Install-PinnedZstd -ToolchainsDir $ToolchainsDir -Pin $Pin
    # tar matches member patterns against the path *before* --strip-components, so
    # each carries the archive's top-level directory, named like the archive.
    $top = $Pin.Archive -replace '\.tar\.zst$', ''
    $patterns = @($Pin.Members | ForEach-Object { "$top/$_" })
    $PSNativeCommandUseErrorActionPreference = $false
    & $zstd -d -q "--long=$($Pin.ZstdWindowLog)" -c $ArchivePath |
        & $script:WindowsTar -xf - -C $Destination --strip-components=1 @patterns
    if ($LASTEXITCODE -ne 0) {
        throw "LLVM toolchain: extracting $($Pin.Archive) failed (tar exited $LASTEXITCODE)."
    }
}

# Installs the pin into <ToolchainsDir>\llvm-<Version> unless a valid install is there,
# and returns its bin directory. Idempotent; throws on any failure, naming the step, and
# leaves no staging directory behind. -Downloader and -Extractor exist for the self-test,
# which runs with neither the network nor zstd.
function Install-LlvmToolchain {
    param(
        [string]$RepoRoot,
        [string]$ToolchainsDir,
        [hashtable]$Pin = (Get-LlvmPin),
        [scriptblock]$Downloader = $script:DefaultLlvmDownloader,
        [scriptblock]$Extractor = $script:DefaultLlvmExtractor
    )

    if (-not $ToolchainsDir) {
        if (-not $RepoRoot) { throw 'Install-LlvmToolchain: pass -RepoRoot or -ToolchainsDir.' }
        $ToolchainsDir = Get-LlvmToolchainsDir -RepoRoot $RepoRoot
    }
    $target = Join-Path $ToolchainsDir "llvm-$($Pin.Version)"
    if (Test-LlvmToolchain -Root $target -Pin $Pin) { return (Join-Path $target 'bin') }

    Write-Host "LLVM toolchain: installing $($Pin.Version) into $target" -ForegroundColor Cyan
    $staging = Join-Path $ToolchainsDir "_staging-$([guid]::NewGuid().ToString('N'))"
    New-Item -ItemType Directory -Path $staging -Force | Out-Null
    try {
        $archivePath = Join-Path $staging $Pin.Archive
        try { & $Downloader $Pin.Url $archivePath | Out-Null }
        catch { throw "LLVM toolchain: downloading $($Pin.Url) failed: $_" }
        Assert-FileDigest -Path $archivePath -Sha256 $Pin.Sha256 -What $Pin.Archive

        $tree = Join-Path $staging 'tree'
        New-Item -ItemType Directory -Path $tree | Out-Null
        & $Extractor $archivePath $tree $Pin $ToolchainsDir | Out-Null

        $missing = @($Pin.Members | Where-Object { -not (Test-Path -LiteralPath (Join-Path $tree $_)) })
        if ($missing.Count -gt 0) {
            throw "LLVM toolchain: extraction of $($Pin.Archive) is missing $($missing -join ', ')."
        }
        Set-Content -LiteralPath (Join-Path $tree $script:LlvmStampName) -Value @(Get-LlvmStampLine -Pin $Pin)

        if (-not (Move-StagedInstall -Staging $tree -Target $target -Pin $Pin -Validator ${function:Test-LlvmToolchain})) {
            Write-Host "LLVM toolchain: another installer finished first; using $target" -ForegroundColor DarkGray
        }
    }
    finally {
        Remove-Item -LiteralPath $staging -Recurse -Force -ErrorAction SilentlyContinue
    }
    return (Join-Path $target 'bin')
}

# Throws unless $Bin's clang-cl reports the pinned version. Returns its version line.
function Assert-LlvmCompilerVersion {
    param(
        [Parameter(Mandatory)][string]$Bin,
        [Parameter(Mandatory)][hashtable]$Pin
    )
    $clangCl = Join-Path $Bin 'clang-cl.exe'
    if (-not (Test-Path -LiteralPath $clangCl -PathType Leaf)) {
        throw "LLVM toolchain: no clang-cl at $clangCl."
    }
    # Captured whole: Select-Object -First stops a native command early and leaves
    # $LASTEXITCODE at whatever the previous native call set.
    $versionOutput = @(& $clangCl --version 2>$null)
    $versionLine = if ($versionOutput.Count -gt 0) { $versionOutput[0] } else { '' }
    $expected = "clang version $($Pin.Version)"
    if ($LASTEXITCODE -ne 0 -or "$versionLine" -notmatch "^$([regex]::Escape($expected))(\s|$)") {
        throw "LLVM toolchain: $clangCl reports '$versionLine', expected '$expected'."
    }
    return "$versionLine"
}

# The cmake -D pair that names the pinned compiler and resource compiler. CMake wants
# forward slashes in a cache value.
function Get-LlvmConfigureArgs {
    param([Parameter(Mandatory)][string]$Bin)
    $cmakeBin = $Bin -replace '\\', '/'
    return @(
        "-DCMAKE_CXX_COMPILER=$cmakeBin/clang-cl.exe"
        "-DCMAKE_RC_COMPILER=$cmakeBin/llvm-rc.exe"
    )
}


# A path as CMake and PowerShell may each spell it, reduced for comparison: forward
# slashes, no trailing slash, lower case. Windows paths are case-insensitive.
function ConvertTo-ComparableToolPath {
    param([string]$Path)
    return (($Path.Trim().Trim('"') -replace '\\', '/') -replace '/+$', '').ToLowerInvariant()
}

# What an already-configured build tree needs before it builds with the pin: 'none' when it
# was configured with exactly the pinned clang-cl, 'reset' for anything else -- a bare
# 'clang-cl', VS's copy, another pin. CMake cannot switch compilers
# in place, so a reset deletes the cache and configures afresh.
function Get-ToolchainTreeAction {
    param(
        [string]$CachedCompiler,
        [Parameter(Mandatory)][string]$PinnedCompiler
    )
    if ($CachedCompiler -and
        (ConvertTo-ComparableToolPath $CachedCompiler) -eq (ConvertTo-ComparableToolPath $PinnedCompiler)) {
        return 'none'
    }
    return 'reset'
}

# Every cache entry naming a clang*, lld* or llvm-* executable outside the pinned bin, as
# 'ENTRY=value'. A bare tool name counts as outside: PATH, not the pin, would resolve it.
# The leaf must be a plain tool name, so a flag value such as '/clang:-Wall' is not read
# as a path.
function Find-ForeignLlvmTool {
    param(
        [string[]]$CacheLines,
        [Parameter(Mandatory)][string]$PinnedBin
    )
    $pinned = ConvertTo-ComparableToolPath $PinnedBin
    $foreign = @()
    foreach ($line in $CacheLines) {
        if ($line -notmatch '^([A-Za-z_][\w.+-]*):(FILEPATH|STRING|UNINITIALIZED)=(.+)$') { continue }
        $entry = $Matches[1]
        $value = $Matches[3].Trim()
        $path = ConvertTo-ComparableToolPath $value
        $slash = $path.LastIndexOf('/')
        $leaf = $path.Substring($slash + 1)
        if ($leaf -notmatch '^(clang|lld|ld\.lld|llvm-)[a-z0-9+_.-]*$') { continue }
        $dir = if ($slash -ge 0) { $path.Substring(0, $slash) } else { '' }
        if ($dir -ne $pinned) { $foreign += "$entry=$value" }
    }
    return $foreign
}

# Deletes a build tree's CMake cache when Get-ToolchainTreeAction says 'reset', and says so.
# A tree with no cache is left to the caller's fresh configure.
function Reset-ForeignToolchainTree {
    param(
        [Parameter(Mandatory)][string]$BuildDir,
        [Parameter(Mandatory)][string]$Bin
    )
    $cachePath = Join-Path $BuildDir 'CMakeCache.txt'
    if (-not (Test-Path -LiteralPath $cachePath)) { return }
    $match = Select-String -LiteralPath $cachePath -Pattern '^CMAKE_CXX_COMPILER:\w+=(.*)$' | Select-Object -First 1
    $cached = if ($match) { $match.Matches[0].Groups[1].Value.Trim() } else { '' }
    if ((Get-ToolchainTreeAction -CachedCompiler $cached -PinnedCompiler (Join-Path $Bin 'clang-cl.exe')) -eq 'none') {
        return
    }
    Write-Host "LLVM toolchain: $BuildDir was configured with '$cached', not the pinned clang-cl; configuring it afresh (one full rebuild)." -ForegroundColor Cyan
    Remove-Item -LiteralPath $cachePath -Force
    $cmakeFiles = Join-Path $BuildDir 'CMakeFiles'
    if (Test-Path -LiteralPath $cmakeFiles) { Remove-Item -LiteralPath $cmakeFiles -Recurse -Force }
}

# Throws, naming each entry, when a configured tree records an LLVM tool from anywhere but
# the pin. One file read; run after every configure.
function Assert-PinnedToolchainTree {
    param(
        [Parameter(Mandatory)][string]$BuildDir,
        [Parameter(Mandatory)][string]$Bin
    )
    $cachePath = Join-Path $BuildDir 'CMakeCache.txt'
    $foreign = @(Find-ForeignLlvmTool -CacheLines @(Get-Content -LiteralPath $cachePath) -PinnedBin $Bin)
    if ($foreign.Count -gt 0) {
        throw "LLVM toolchain: $cachePath names LLVM tools outside the pin ($Bin): $($foreign -join '; '). Delete the build tree and build again."
    }
}

# $PathValue with the pinned bin first and every other directory holding clang-cl, clang or
# lld-link dropped: VS's VC\Tools\Llvm\x64\bin, which vcvars64 appends, and the runner
# image's C:\Program Files\LLVM\bin. CMake searches PATH for optional tools the pin does
# not carry (clang-scan-deps, llvm-ranlib); with no other LLVM to find they stay NOTFOUND
# instead of mixing a second LLVM into the tree.
function Get-PinnedToolchainPath {
    param(
        [string]$PathValue,
        [Parameter(Mandatory)][string]$Bin
    )
    $kept = @($Bin)
    foreach ($dir in ($PathValue -split ';')) {
        if (-not $dir) { continue }
        $isLlvmDir = $false
        foreach ($tool in 'clang-cl.exe', 'clang.exe', 'lld-link.exe') {
            if (Test-Path -LiteralPath (Join-Path $dir $tool) -PathType Leaf) { $isLlvmDir = $true; break }
        }
        if (-not $isLlvmDir) { $kept += $dir }
    }
    return ($kept -join ';')
}

# Everything a build process does before configuring: install the pin if needed, check its
# clang-cl version, and put its bin first on this process's PATH with every other LLVM
# directory dropped. Throws on any failure. Returns the bin and clang-cl's version line.
function Initialize-PinnedLlvm {
    param([Parameter(Mandatory)][string]$RepoRoot)
    $pin = Get-LlvmPin
    $bin = Install-LlvmToolchain -RepoRoot $RepoRoot -Pin $pin
    $versionLine = Assert-LlvmCompilerVersion -Bin $bin -Pin $pin
    $env:PATH = Get-PinnedToolchainPath -PathValue $env:PATH -Bin $bin
    return [pscustomobject]@{ Bin = $bin; VersionLine = $versionLine }
}
