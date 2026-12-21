<#
.SYNOPSIS
    The pinned sccache that fronts clang-cl in local Windows builds: reads
    Scripts/SccacheToolchain.psd1, installs exactly that release into the shared
    support folder and keeps its server in line with the pin. Dot-sourced by build.ps1
    and Test-ReleaseReproducibility.ps1 after LlvmToolchain.ps1, whose download, digest
    and staging helpers it reuses. build.ps1's -SelfTest covers it.

.DESCRIPTION
    One install per pin at <repos>\StratChessSupport\Toolchains\sccache-<Version>, one
    cache at <repos>\StratChessSupport\Sccache, shared by every worktree.

    sccache is a long-lived server that reads SCCACHE_DIR and SCCACHE_CACHE_SIZE once, at
    start, and a client talks to whatever server holds its port. So a server left over from
    an older pin, or one started with another directory, keeps serving with no warning.
    This project's builds use their own port, and Sync-SccacheServer stops a server on it
    whose version, directory or size cap is not this build's.

    No check of the clang-cl version is needed: sccache keys on the compiler's content,
    memoised per server by path and mtime, and every LLVM pin lives in its own versioned
    directory, so a new compiler is a new path.
#>

Set-StrictMode -Version Latest

$script:SccacheStampName = '.strat-sccache-pin'
# Not sccache's default 4226: a developer's own sccache (say for Rust) on the default port,
# with its own directory, would otherwise serve these compiles, mixing depfile modes in one
# cache (`mozilla/sccache#3156`).
$script:SccacheDefaultPort = '4227'
# Objects are capped at this, and direct-mode manifests are a second LRU with the same cap,
# so the directory holds about twice it. Must be a value sccache parses: an
# invalid one refuses to start the server.
$script:SccacheCacheSize = '512M'

function Get-SccachePin {
    param([string]$ManifestPath = (Join-Path $PSScriptRoot 'SccacheToolchain.psd1'))

    $pin = Import-PowerShellDataFile -LiteralPath $ManifestPath
    $problems = @()
    foreach ($key in @('Version', 'Url', 'Sha256', 'Exe')) {
        if (-not $pin.ContainsKey($key)) { $problems += "missing key '$key'" }
    }
    if ($problems.Count -eq 0) {
        if ($pin.Version -notmatch '^\d+\.\d+\.\d+$') { $problems += "Version '$($pin.Version)' is not N.N.N" }
        if ($pin.Sha256 -notmatch '^[0-9a-fA-F]{64}$') { $problems += 'Sha256 is not 64 hex characters' }
        if ($pin.Exe -notlike '*/sccache.exe') { $problems += "Exe '$($pin.Exe)' does not name sccache.exe" }
    }
    if ($problems.Count -gt 0) {
        throw "sccache manifest $ManifestPath is malformed: $($problems -join '; ')"
    }
    return $pin
}

# <repos>\StratChessSupport\Sccache. The cache is new with sccache on purpose: no build with
# GCC-style depfiles has ever written to it, and `mozilla/sccache#3156` (`/showIncludes`
# is not hashed) would replay an entry from one depfile mode into the other with no
# include lines. CMakeLists.txt gives every sccache tree `/showIncludes`.
function Get-SccacheCacheDir {
    param([Parameter(Mandatory)][string]$RepoRoot)
    return (Join-Path (Split-Path (Get-LlvmToolchainsDir -RepoRoot $RepoRoot) -Parent) 'Sccache')
}

function Test-SccacheInstall {
    param(
        [Parameter(Mandatory)][string]$Root,
        [Parameter(Mandatory)][hashtable]$Pin
    )
    $stampFile = Join-Path $Root $script:SccacheStampName
    return ((Test-Path -LiteralPath (Join-Path $Root 'sccache.exe') -PathType Leaf) -and
        (Test-Path -LiteralPath $stampFile -PathType Leaf) -and
        ((Get-Content -LiteralPath $stampFile -Raw).Trim() -ieq $Pin.Sha256))
}

# The pinned sccache.exe, installed to <ToolchainsDir>\sccache-<Version> on first use.
# Returns its path. Idempotent; throws on any failure, naming the step, and leaves no
# staging directory behind. -Downloader exists for the self-test.
function Install-PinnedSccache {
    param(
        [Parameter(Mandatory)][string]$ToolchainsDir,
        [hashtable]$Pin = (Get-SccachePin),
        [scriptblock]$Downloader = $script:DefaultLlvmDownloader
    )

    $target = Join-Path $ToolchainsDir "sccache-$($Pin.Version)"
    if (Test-SccacheInstall -Root $target -Pin $Pin) { return (Join-Path $target 'sccache.exe') }

    Write-Host "sccache: installing $($Pin.Version) into $target" -ForegroundColor Cyan
    New-Item -ItemType Directory -Path $ToolchainsDir -Force | Out-Null
    $staging = Join-Path $ToolchainsDir "_staging-$([guid]::NewGuid().ToString('N'))"
    New-Item -ItemType Directory -Path $staging -Force | Out-Null
    try {
        $zip = Join-Path $staging 'sccache.zip'
        try { & $Downloader $Pin.Url $zip | Out-Null }
        catch { throw "sccache: downloading $($Pin.Url) failed: $_" }
        Assert-FileDigest -Path $zip -Sha256 $Pin.Sha256 -What "sccache $($Pin.Version) archive" -Tool 'sccache'

        $unpacked = Join-Path $staging 'unpacked'
        Expand-Archive -LiteralPath $zip -DestinationPath $unpacked
        $exe = Join-Path $unpacked $Pin.Exe
        if (-not (Test-Path -LiteralPath $exe -PathType Leaf)) {
            throw "sccache: the archive has no '$($Pin.Exe)'."
        }
        $tree = Join-Path $staging 'tree'
        New-Item -ItemType Directory -Path $tree | Out-Null
        Copy-Item -LiteralPath $exe -Destination (Join-Path $tree 'sccache.exe')
        Set-Content -LiteralPath (Join-Path $tree $script:SccacheStampName) -Value $Pin.Sha256.ToLowerInvariant()
        Move-StagedInstall -Staging $tree -Target $target -Pin $Pin -Validator ${function:Test-SccacheInstall} -Tool 'sccache' | Out-Null
    }
    finally {
        Remove-Item -LiteralPath $staging -Recurse -Force -ErrorAction SilentlyContinue
    }
    return (Join-Path $target 'sccache.exe')
}

# The server settings, exported to this process so Ninja's compiles inherit them. The
# directory and port go together: a running server keeps the directory it started with. A
# caller that sets both keeps both (Test-ReleaseReproducibility.ps1 -Mode Cache uses a
# private pair). One set alone is a developer's own sccache setting, say for Rust, and is
# replaced: honouring a lone port would stop and take over that developer's server, and a
# lone directory would never reach the server already running on this project's port.
function Set-SccacheEnvironment {
    param([Parameter(Mandatory)][string]$CacheDir)

    if (-not ($env:SCCACHE_DIR -and $env:SCCACHE_SERVER_PORT)) {
        $env:SCCACHE_DIR = $CacheDir
        $env:SCCACHE_SERVER_PORT = $script:SccacheDefaultPort
    }
    $env:SCCACHE_CACHE_SIZE = $script:SccacheCacheSize
    # A server that dies mid-build falls back to local compiles instead of failing edges.
    $env:SCCACHE_IGNORE_SERVER_IO_ERROR = '1'
    # Strips each compile's own worktree root from the hash, so a new worktree's first build
    # hits what another one stored. sccache reads it per compile, so this build's process
    # environment is enough; a user-wide value would reach every other sccache user too.
    # Sound only while objects don't depend on the tree's path: the cross-path gate.
    $env:SCCACHE_BASEDIRS_GIT_ROOT = 'true'
}

# Why a running server does not match this build, or '' when it does. $Stats is the parsed
# `--show-stats --stats-format=json`.
function Get-SccacheServerMismatch {
    param(
        [Parameter(Mandatory)][object]$Stats,
        [Parameter(Mandatory)][string]$Version,
        [Parameter(Mandatory)][string]$CacheDir,
        [Parameter(Mandatory)][long]$MaxSize
    )
    # Read through PSObject so a reply missing a field reads as a mismatch, not a StrictMode throw.
    $field = @{}
    foreach ($name in 'version', 'cache_location', 'max_cache_size') {
        $property = $Stats.PSObject.Properties[$name]
        $field[$name] = if ($property) { "$($property.Value)" } else { '' }
    }
    $reasons = @()
    if ($field.version -ne $Version) { $reasons += "version $($field.version), not $Version" }
    # cache_location reads 'Local disk: "<dir>"' with the path JSON-escaped once more.
    $location = ($field.cache_location -replace '\\\\', '\') -replace '/', '\'
    $wanted = ($CacheDir -replace '/', '\').TrimEnd('\')
    if ($location -notmatch "^Local disk: `"$([regex]::Escape($wanted))\\?`"$") {
        $reasons += "cache $($field.cache_location), not $wanted"
    }
    if ($field.max_cache_size -ne "$MaxSize") { $reasons += "cap $($field.max_cache_size), not $MaxSize" }
    return ($reasons -join '; ')
}

# Is anything listening on 127.0.0.1:$Port? A refused connect returns at once; asking
# sccache itself instead costs ~2 s when no server runs.
function Test-SccacheServerListening {
    param([Parameter(Mandatory)][int]$Port)
    $client = [System.Net.Sockets.TcpClient]::new()
    try {
        return $client.ConnectAsync('127.0.0.1', $Port).Wait(500)
    }
    catch { return $false }
    finally { $client.Dispose() }
}

# Stops the server on this build's port when it is not the one this build would start.
# The next compile auto-starts the right one. A server for another worktree's older pin is
# stopped too; its compiles fall back to local ones (SCCACHE_IGNORE_SERVER_IO_ERROR).
function Sync-SccacheServer {
    param(
        [Parameter(Mandatory)][string]$Exe,
        [Parameter(Mandatory)][hashtable]$Pin
    )
    if (-not (Test-SccacheServerListening -Port ([int]$env:SCCACHE_SERVER_PORT))) { return }

    $json = @(& $Exe --show-stats --stats-format=json 2>$null) -join ''
    $stats = $null
    if ($LASTEXITCODE -eq 0 -and $json) {
        try { $stats = $json | ConvertFrom-Json } catch { $stats = $null }
    }
    $reason = if ($null -eq $stats) { 'its stats could not be read' }
              else {
                  Get-SccacheServerMismatch -Stats $stats -Version $Pin.Version -CacheDir $env:SCCACHE_DIR -MaxSize (Get-SccacheSizeBytes $env:SCCACHE_CACHE_SIZE)
              }
    if (-not $reason) { return }
    Write-Host "sccache: restarting the server on port $env:SCCACHE_SERVER_PORT ($reason)" -ForegroundColor Cyan
    & $Exe --stop-server 2>&1 | Out-Null
    if ($LASTEXITCODE -ne 0) {
        # Something that is not an sccache server holds the port. Compiles still succeed, as
        # local ones (SCCACHE_IGNORE_SERVER_IO_ERROR), but nothing is cached.
        Write-Warning "sccache: could not stop what listens on port $env:SCCACHE_SERVER_PORT; this build compiles uncached until that port is free."
    }
}

# sccache's size syntax, as bytes: a number with an optional K/M/G/T suffix, powers of 1024.
function Get-SccacheSizeBytes {
    param([Parameter(Mandatory)][string]$Size)
    if ($Size -notmatch '^(\d+)([KMGT]?)$') { throw "sccache: cannot read size '$Size'." }
    $shift = @{ '' = 0; 'K' = 10; 'M' = 20; 'G' = 30; 'T' = 40 }[$Matches[2]]
    return [long]$Matches[1] * [math]::Pow(2, $shift)
}

# Does a recorded CMAKE_CXX_COMPILER_LAUNCHER belong to this repository's builds? The bare
# 'ccache' build.ps1 recorded before sccache, or any pinned sccache under a Toolchains
# directory. Anything else is a developer's own launcher, and build.ps1 never touches it.
function Test-OwnedCompilerLauncher {
    param([AllowEmptyString()][string]$Launcher)
    if ($Launcher -eq 'ccache') { return $true }
    return ($Launcher -match '[\\/]Toolchains[\\/]sccache-[^\\/]+[\\/]sccache\.exe$')
}

# Everything a local build does before configuring: install the pin if needed, export the
# server settings and stop a server that does not match. Returns the launcher, with forward
# slashes as CMake wants it in a cache value.
function Initialize-CompilerCache {
    param([Parameter(Mandatory)][string]$RepoRoot)
    $pin = Get-SccachePin
    $exe = Install-PinnedSccache -ToolchainsDir (Get-LlvmToolchainsDir -RepoRoot $RepoRoot) -Pin $pin
    Set-SccacheEnvironment -CacheDir (Get-SccacheCacheDir -RepoRoot $RepoRoot)
    Sync-SccacheServer -Exe $exe -Pin $pin
    return ($exe -replace '\\', '/')
}
