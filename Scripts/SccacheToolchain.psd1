# The pinned sccache for Windows builds, read through Get-SccachePin in
# Scripts/CompilerCache.ps1. A data file, so reading it runs nothing. Bump it
# deliberately, in its own PR: a new version starts a new server (Sync-SccacheServer)
# and, when the release changes the cache format or the hashed inputs, a cold cache.
@{
    Version = '0.23.0'
    Url     = 'https://github.com/mozilla/sccache/releases/download/v0.23.0/sccache-v0.23.0-x86_64-pc-windows-msvc.zip'
    Sha256  = '7c206a459043cedd80071427ab405001db4dc839fef9eb39989f24246d3d201e'
    Exe     = 'sccache-v0.23.0-x86_64-pc-windows-msvc/sccache.exe'   # its path inside the zip
}
