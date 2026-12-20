# The pinned LLVM toolchain that builds StratChessEvolved on Windows (#1143).
#
# The single place that names the compiler: Scripts/LlvmToolchain.ps1 reads this file
# for build.ps1, the measurement scripts and CI alike. A data file, so reading it runs
# nothing. Bump deliberately, in one PR, through the gates in Docs/Dependencies.md.
@{
    Version       = '23.1.7'
    Archive       = 'clang+llvm-23.1.7-x86_64-pc-windows-msvc.tar.zst'
    Url           = 'https://github.com/llvm/llvm-project/releases/download/llvmorg-23.1.7/clang+llvm-23.1.7-x86_64-pc-windows-msvc.tar.zst'
    Sha256        = '525654af41500b4ead89a02f1657d23fc1351ffb3950a936155fd19bf77c5322'

    # The archive's frame header declares a 2^30 window (Window_Descriptor 0xa0). zstd
    # refuses to decode beyond 2^27 unless told the window it may use, so this is passed
    # as --long. Windows tar.exe's own libzstd cannot be told, which is why zstd decodes.
    ZstdWindowLog = 30

    # Paths below the archive's top-level directory; nothing else is extracted (~285 MB).
    Members       = @(
        # The compiler, linker and resource compiler build every target.
        'bin/clang-cl.exe'
        'bin/lld-link.exe'
        'bin/llvm-rc.exe'
        # CMake records these in CMakeCache.txt. Without them it would find VS's or the
        # runner image's copies, a second LLVM in one tree.
        'bin/llvm-lib.exe'
        'bin/llvm-mt.exe'
        'bin/llvm-ar.exe'
        'bin/llvm-nm.exe'
        # Get-Coverage.ps1 finds these beside clang-cl.
        'bin/llvm-profdata.exe'
        'bin/llvm-cov.exe'
        # The compiler's own headers (intrinsics) and runtime libraries: coverage
        # instrumentation needs the profile runtime, and builtins backs the rest.
        'lib/clang/23/include'
        'lib/clang/23/lib/windows/clang_rt.profile-x86_64.lib'
        'lib/clang/23/lib/windows/clang_rt.builtins-x86_64.lib'
        # clang-format and clang-tidy are left out on purpose: lint stays on major 22,
        # and Run-Lint.ps1 resolves tools PATH-first, where this bin directory comes first.
    )

    # The decoder for Archive, installed beside it and pinned the same way.
    Zstd          = @{
        Version = '1.6.0'
        Url     = 'https://github.com/facebook/zstd/releases/download/v1.6.0/zstd-v1.6.0-win64.zip'
        Sha256  = 'd1b4337932739f4dca65c9e98517d1dc6724d6f378dfff2ebb0ead81b9e6d4f2'
        Exe     = 'zstd-v1.6.0-win64/zstd.exe'      # its path inside the zip
    }
}
