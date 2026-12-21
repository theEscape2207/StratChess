# The pinned sccache for Windows builds, read through Get-SccachePin in
# Scripts/CompilerCache.ps1. A data file, so reading it runs nothing. Bump it
# deliberately, in its own PR: a new version starts a new server (Sync-SccacheServer)
# and, on a cache-format change, a cold cache.
@{
    Version = '0.22.0'
    Url     = 'https://github.com/mozilla/sccache/releases/download/v0.22.0/sccache-v0.22.0-x86_64-pc-windows-msvc.zip'
    Sha256  = '4a66f4175d9492f1b8912113713a4656521f90b9b3cd0189e2ce0f5ccd16ce7d'
    Exe     = 'sccache-v0.22.0-x86_64-pc-windows-msvc/sccache.exe'   # its path inside the zip
}
