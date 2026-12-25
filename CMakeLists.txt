# 3.30 is the lowest version where CMP0168 defaults to NEW: FetchContent populates in-process,
# so a dependency handed a source directory (cmake/DependencySources.cmake) skips population and
# shares nothing but sources. It also brings CMP0141, without which
# CMAKE_MSVC_DEBUG_INFORMATION_FORMAT below is inert.
cmake_minimum_required(VERSION 3.30)
# The only place the version number is written; UCI 'id name' reports it (see "Version identity").
project(StratChess VERSION 0.10.0 LANGUAGES CXX)

# Builds on Linux (GCC/Clang) and on Windows via clang-cl + Ninja, configured by
# the windows-clang-cl presets in CMakePresets.json.
#
# clang-cl is the only Windows toolchain; cl.exe is refused rather than built
# with flags nothing here was written for.
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    message(FATAL_ERROR
        "cl.exe is not supported. Build with clang-cl: the windows-clang-cl presets, "
        "or build.ps1.")
endif()

# Magic.h indexes the sliding-attack tables with _pext_u64, so the engine needs
# x86-64 with BMI2 (Intel Haswell 2013 / AMD Excavator 2015 onwards). There is
# no portable fallback path and none is planned -- issue #165. ARM, including
# Apple Silicon, is not supported.
#
# Reported here because the failure is otherwise obscure: an aarch64 compiler
# rejects the -mavx2/-mbmi2 set further down with a bare "unrecognized command
# line option", several hundred lines into a configure log.
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" strat_target_arch)
if(NOT strat_target_arch MATCHES "^(x86_64|amd64)$")
    message(FATAL_ERROR
        "StratChess requires x86-64 with BMI2 (Intel Haswell 2013 / AMD Excavator 2015 or newer).\n"
        "This toolchain targets '${CMAKE_SYSTEM_PROCESSOR}'.\n"
        "The engine's sliding-piece attacks use the PEXT instruction and have no "
        "portable fallback, so ARM -- including Apple Silicon -- cannot build or run "
        "it. See issue #165.")
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# No C++ modules here. Left on (CMP0155), Ninja adds an uncached scan step and dyndep edges to every
# C++23 source, dependencies included. Turn it back on only if modules are adopted.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

# Debug information goes in the object, not a side PDB. ccache cannot cache /Zi --
# a PDB is shared mutable state with nothing self-contained to store -- so this is
# what lets the Windows Debug CI leg use the compiler cache (#380).
#
# Measured before adopting, because the objection to it was that it costs something:
# build time, total object size and the linker-produced StratChessEvolved.pdb are
# all unchanged, and the suite is identical. Debugging is unaffected -- /Z7 moves
# debug info into the objects and the LINKER still emits the executable's PDB.
#
# Ignored by every non-MSVC-frontend toolchain, so the Linux builds do not see it.
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "$<$<CONFIG:Debug,RelWithDebInfo>:Embedded>")

# Static C++ runtime and vcruntime, so the exe needs no VC++ Redistributable; Release then takes the
# UCRT from Windows (the ucrt.lib link line below). Here, not in a preset, which never reaches an
# existing build tree. Must precede FetchContent_MakeAvailable: Catch2's runtime has to agree, and
# a mismatch fails the link with LNK2038. Ignored by non-MSVC-ABI toolchains.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Consumed by clangd, VS Code, Zed and coding agents. Costs nothing to emit.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Dependency records that survive a compiler-cache hit.
#
# CMake asks clang-cl for GCC-style depfiles (-clang:-MD -clang:-MF<path>). Neither cache
# writes that file on a hit: ccache does not decode the -clang: prefix, and sccache skips it
# on a direct-mode hit (`mozilla/sccache#3155`). The hit replays the object and leaves Ninja
# with an *empty* dependency record for it, and a later header edit then never rebuilds it.
# /showIncludes instead reports includes on the compiler's stdout, which a cache hit does
# replay -- so the msvc dependency path keeps the record intact either way.
#
# Scoped to a cache in front of clang-cl: ccache (CI) or sccache (local builds: build.ps1
# records the pinned sccache.exe by full path). Without a launcher CMake's own depfile path
# works and is the better-supported one. sccache does not hash /showIncludes
# (`mozilla/sccache#3156`), so one cache must never see both depfile modes: keying this on
# the launcher is what keeps every sccache compile in this one. Remove this, and the
# rule-shape check below, once the compiler cache records dependencies for -clang:-MF
# command lines -- or if this project ever compiles #embed, whose dependencies only the
# GCC-style path reports (today /WX rejects it as a C23 extension, so nothing here can use it).
#
# Only the CXX variables: this project enables no other language. Set before the dependencies
# are added so every target in the build agrees on one dependency mechanism.
if(CMAKE_GENERATOR MATCHES "Ninja"
   AND CMAKE_CXX_COMPILER_ID MATCHES "Clang"
   AND CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"
   AND CMAKE_CXX_COMPILER_LAUNCHER MATCHES "(^|;|[/\\])s?ccache(\\.exe)?$")
    set(CMAKE_DEPFILE_FLAGS_CXX "/showIncludes")
    set(CMAKE_CXX_DEPFILE_FORMAT "msvc")
    set(STRAT_CHECK_MSVC_DEPS TRUE)
    message(STATUS "Dependency records: /showIncludes (msvc) -- keeps deps across compiler-cache hits")
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# ---------------------------------------------------------------------------
# Dependencies
#
# Configured as real CMake subprojects and consumed through their imported
# targets, so each one carries its own include directories and usage
# requirements instead of this file restating them per consuming target.
#
# The dependencies' own extra targets need no suppression: Catch2 gates its
# tests, examples, fuzzers, benchmarks and -Werror behind CATCH_DEVELOPMENT_BUILD,
# which defaults OFF, and spdlog keys its example and install targets off
# SPDLOG_MASTER_PROJECT, which is OFF for a subproject. Only the settings below
# differ from what a top-level build of each project would want.
#
# Deliberately no FIND_PACKAGE_ARGS: a system or vcpkg copy at a different
# version would silently satisfy the pin -- and Catch2 is pinned exactly because
# behaviour differs across versions -- while every scripted and CI build reads
# the shared source cache, so there is no clone left to skip.
# ---------------------------------------------------------------------------

# Every tree builds its dependencies into its own _deps. A normal variable, so it
# also shadows a -D FETCHCONTENT_BASE_DIR, which scripts building older commits
# still pass for those commits' sake.
set(FETCHCONTENT_BASE_DIR "${CMAKE_BINARY_DIR}/_deps")
include(FetchContent)
include(cmake/DependencySources.cmake)

# This build is -Werror and /WX everywhere, and an imported target's include
# directories arrive as ordinary -I paths -- so every warning in a dependency's
# headers would become our build error. Both projects offer an opt-in; Catch2
# does not, and is handled after MakeAvailable below.
set(SPDLOG_SYSTEM_INCLUDES ON)
set(JSON_SystemInclude ON)

# EXCLUDE_FROM_ALL on spdlog: it is consumed header-only, but its CMakeLists defines
# the compiled library unconditionally. Left in the default target set it builds
# seven translation units -- one of them the bundled {fmt} -- that nothing links.
strat_declare_dependency(spdlog
    GIT_REPOSITORY https://github.com/gabime/spdlog
    GIT_TAG        v1.17.0
    GIT_SHALLOW    TRUE
    EXCLUDE_FROM_ALL)

strat_declare_dependency(nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json
    GIT_TAG        v3.12.0
    GIT_SHALLOW    TRUE)

strat_declare_dependency(catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2
    GIT_TAG        v3.16.1
    GIT_SHALLOW    TRUE)

# Objects that do not depend on where the tree lives, so a compiler cache can share them across
# worktrees. The prefix map and compilation dir turn every absolute path in debug info
# into a tree-relative one (the build tree sits under the source tree, so one map covers sources,
# generated files and _deps); the third flag drops CodeView's command-line record, which repeats
# them. Directory-scoped and ahead of MakeAvailable so the dependencies get them too.
# Side effect: __FILE__ reads ./StratEngine/...
#
# With relative paths in the objects, lld-link would resolve PDB source paths against the build
# directory, to files that do not exist; /pdbsourcepath re-roots them in this tree, so the
# debugger finds sources with no setup. Being per-tree, it makes Debug exes and PDBs differ
# between worktrees -- deliberately: a compiler cache shares compiles, not links, and Release
# links write no PDB.
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC" AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_compile_options(/clang:-ffile-prefix-map=${CMAKE_SOURCE_DIR}=.
                        /clang:-ffile-compilation-dir=.
                        /clang:-gno-codeview-command-line)
    add_link_options(/pdbsourcepath:${CMAKE_SOURCE_DIR})
endif()

FetchContent_MakeAvailable(spdlog nlohmann_json catch2)

# StratChessTests.cpp defines main(), so Catch2WithMain stays unbuilt: its catch_main.cpp sits in
# the shared dependency checkout, outside every worktree, and never hits a cache another worktree
# filled.
set_target_properties(Catch2WithMain PROPERTIES EXCLUDE_FROM_ALL ON)

# Catch2 is built outside strat_configure_target, so without this its objects carry a COFF
# timestamp and differ on every build, cached or not.
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options(Catch2 PRIVATE /Brepro)
endif()

# Catch2's 107 sources are compiled as one unit per 16, not one each. They are
# dominated by header parsing, not by their own code: the whole library as a
# single translation unit costs 7 s of clang-cl, while the 107 separate ones cost
# 232 s -- the same headers re-parsed 107 times. Batching recovers that without
# giving up the imported target, and 16 rather than 0 (a single unit) because
# seven units of ~6 s parallelise across a CI runner's cores where one 22 s unit
# cannot.
#
# The tripwire is a Catch2 upgrade: unity units merge anonymous namespaces, so a
# future version can collide on a name that was previously file-local. That is a
# hard compile error, never a silent miscompile, and lowering the batch size is
# the answer -- turning it off entirely gives back the 232 s.
set_target_properties(Catch2 PROPERTIES UNITY_BUILD ON UNITY_BUILD_BATCH_SIZE 16)

# Catch2 exposes its headers as plain PUBLIC include directories and has no
# option to mark them SYSTEM, so it is done here by copying the interface list
# onto the SYSTEM property.
get_target_property(strat_catch2_includes Catch2 INTERFACE_INCLUDE_DIRECTORIES)
set_target_properties(Catch2 PROPERTIES
    INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${strat_catch2_includes}")

# ---------------------------------------------------------------------------
# Engine sources
#
# Globbed rather than listed: a .cpp missing from a hand-maintained list is a
# silent failure -- it passes by not running. CONFIGURE_DEPENDS re-runs the
# glob when the directory contents change.
# ---------------------------------------------------------------------------
file(GLOB_RECURSE ENGINE_SOURCES CONFIGURE_DEPENDS
     ${CMAKE_SOURCE_DIR}/StratEngine/*.cpp)

file(GLOB TEST_SOURCES CONFIGURE_DEPENDS
     ${CMAKE_SOURCE_DIR}/StratChessTests/*.cpp)

# ---------------------------------------------------------------------------
# Shared compile settings
#
# -mavx2 -mbmi2: Magic.h's _pext_u64 needs BMI2.
# -mcx16, clang-cl only: under clang, MSVC STL's <atomic> marks every function
# target("cx16"), and clang 23 will not inline a callee that needs a feature its
# caller lacks. Without the flag, clang 23 makes every std::atomic load and store,
# and TT::probe with them, an out-of-line call on the search's hot path. Every
# AVX2 CPU has CMPXCHG16B.
# ---------------------------------------------------------------------------
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)   # std::jthread — Lazy SMP helpers in AIPerplex::GetMove

# ---------------------------------------------------------------------------
# Sanitizers
#
# Empty by default, and nothing below reaches a target while it is empty -- an
# ordinary build produces the same command lines and the same binary as if this
# section did not exist.
#
# Linux only, and refused rather than ignored elsewhere. The GNU -fsanitize=
# spelling does not survive the MSVC driver, and clang-cl is the compiler that
# accepts flags and drops them before the frontend sees them (#84), so a Windows
# build that quietly declined to instrument itself would look exactly like one
# that worked.
# ---------------------------------------------------------------------------
set(STRAT_SANITIZE "" CACHE STRING
    "Sanitizers to build with, passed through to -fsanitize= (e.g. address,undefined). Empty disables.")

# Sanitizers report and continue by default, which exits 0 -- a CI job would go
# green with findings on screen. OFF turns any finding into a failure. ON is for
# surveying an uninstrumented codebase for the first time, where stopping at the
# first report means one rebuild per finding.
option(STRAT_SANITIZE_RECOVER
       "Let sanitizers report and continue rather than abort (survey mode; CI must leave this OFF)" OFF)

if(STRAT_SANITIZE AND CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    message(FATAL_ERROR
            "STRAT_SANITIZE is not supported on clang-cl. Build on Linux -- "
            "the sanitize-extended job in .github/workflows/nightly.yml is the "
            "reference invocation.")
endif()

# libstdc++ debug mode: checked iterators and container preconditions, which is
# what MSVC gets from _ITERATOR_DEBUG_LEVEL=2 and _GLIBCXX_ASSERTIONS (bounds
# only) does not cover.
#
# It changes the ABI of the standard containers, so every translation unit in the
# link must agree -- see the Catch2 block below, which is what makes that hold.
option(STRAT_STDLIB_DEBUG
       "Build against libstdc++ debug mode (_GLIBCXX_DEBUG). GCC/libstdc++ only." OFF)

if(STRAT_STDLIB_DEBUG AND CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    message(FATAL_ERROR
            "STRAT_STDLIB_DEBUG is libstdc++-only and does nothing against the MSVC "
            "standard library, which enables the equivalent checks through "
            "_ITERATOR_DEBUG_LEVEL in Debug builds already.")
endif()

# LLVM source-based coverage of the test binary; Scripts/Get-Coverage.ps1 drives it
# through the windows-clang-cl-coverage preset. clang-cl only: it is the one
# toolchain the report was verified on, and a GNU driver would need its own spelling.
option(STRAT_COVERAGE
       "Instrument StratChessTests for LLVM source-based coverage. clang-cl only." OFF)

if(STRAT_COVERAGE AND NOT (CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
                           AND CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC"))
    message(FATAL_ERROR
            "STRAT_COVERAGE needs clang-cl. Use the windows-clang-cl-coverage preset, "
            "or Scripts/Get-Coverage.ps1.")
endif()

# spdlog and nlohmann/json are INTERFACE targets whose headers compile inside our
# own translation units, so they pick up these settings for free. Catch2 and Fathom
# are compiled libraries, and Catch2 passes std::string and std::vector across the
# link boundary.
#
# _GLIBCXX_DEBUG changes the layout of both, and -fsanitize= selects runtime
# libraries the link needs -- so a Catch2 built at the project's defaults linked
# against test TUs built with either one produces a binary that compiles, links,
# and then misbehaves inside Catch2's own string handling. The sanitize-extended job
# sets both at once, which is why this is not hypothetical. PRIVATE is the right
# visibility: Catch2's own sources need the settings, and ours already have them
# from strat_configure_target.
function(strat_instrument_dependency tgt)
    if(STRAT_STDLIB_DEBUG)
        target_compile_definitions(${tgt} PRIVATE _GLIBCXX_DEBUG _GLIBCXX_DEBUG_PEDANTIC)
    endif()
    if(STRAT_SANITIZE)
        set(dep_san_flags -fsanitize=${STRAT_SANITIZE} -fno-omit-frame-pointer)
        if(NOT STRAT_SANITIZE_RECOVER)
            list(APPEND dep_san_flags -fno-sanitize-recover=all)
        endif()
        target_compile_options(${tgt} PRIVATE ${dep_san_flags})
        target_link_options(${tgt} PRIVATE ${dep_san_flags})
        target_compile_definitions(${tgt} PRIVATE _GLIBCXX_ASSERTIONS)
    endif()
endfunction()
strat_instrument_dependency(Catch2)

# Fathom (Syzygy probing) is vendored: upstream has no release to pin, and a commit is something
# strat_clone_dependency cannot take. Its C sources are compiled as C++, which upstream supports,
# because everything above -- depfiles, compiler cache, rule check -- is set up for CXX only.
# Warnings are off here and its headers are SYSTEM for ours; its code is not ours to fix. It needs
# the engine's ISA flags: clang-cl rejects its popcnt intrinsic without them. No LTO: a probe is a
# table lookup and decompression, and only a node the tables may cover makes the call.
add_library(fathom STATIC ${CMAKE_SOURCE_DIR}/third_party/fathom/tbprobe.c)
set_source_files_properties(${CMAKE_SOURCE_DIR}/third_party/fathom/tbprobe.c PROPERTIES LANGUAGE CXX)
target_include_directories(fathom SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/third_party/fathom)
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_compile_options(fathom PRIVATE -mavx2 -mbmi2 -mcx16 /w /utf-8 /Brepro
        /FI${CMAKE_SOURCE_DIR}/StratEngine/FathomUtf8Paths.h)
else()
    target_compile_options(fathom PRIVATE -mavx2 -mbmi2 -w)
endif()
strat_instrument_dependency(fathom)

function(strat_configure_target tgt)
    # Magic.h builds its 64 x 4096 sliding-attack tables at compile time, which
    # costs on the order of 10-26 million constexpr operations -- past every
    # compiler's default budget, so each one has to be raised explicitly.
    #
    # Force-including Compat.h is how STRAT_FORCEINLINE and STRAT_LOCALTIME
    # reach the headers that never include Common.h themselves, without editing
    # any of them. Deliberately not target_precompile_headers: CMake's generated
    # PCH makes GCC process defines.h twice per TU (it does not carry #pragma once
    # state across the PCH boundary), which is ~60 redefinition errors.
    #
    # Two drivers, two spellings, and the wrong one is rarely a hard error.
    # clang-cl runs the same frontend as a Unix clang build but parses MSVC
    # driver syntax. -Wall is taken as MSVC /Wall, which clang maps to
    # -Weverything; -fconstexpr-steps= is accepted by the driver and dropped
    # before it reaches the frontend; -include has no equivalent at all and its
    # argument becomes a second input file, failing every TU on /Fo. A dropped
    # flag leaves the build green -- the reason the nps gate, not just a clean
    # compile, is what qualifies a change to this function.
    set(compat_header ${CMAKE_SOURCE_DIR}/StratEngine/Compat.h)

    if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
        # -falign-functions=64 starts every function on a cache line, so a cold-code
        # size change no longer moves the hot path within its line -- the smaller half
        # of the nps swing that makes two node-identical builds read differently. It
        # survives LTO because it lands in the IR as `align 64` per definition; the
        # loop-alignment spelling leaves no IR trace, so it would be inert here and
        # live only on the non-LTO targets.
        target_compile_options(${tgt} PRIVATE
            -mavx2 -mbmi2 -mcx16
            /clang:-Wall /clang:-Wextra /WX /utf-8
            /clang:-fconstexpr-steps=100000000
            /clang:-falign-functions=64
            /FI${compat_header})
    else()
        target_compile_options(${tgt} PRIVATE
            -mavx2 -mbmi2
            -Wall -Wextra -Werror
            -include ${compat_header})
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            target_compile_options(${tgt} PRIVATE -fconstexpr-steps=100000000)
        elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            target_compile_options(${tgt} PRIVATE -fconstexpr-ops-limit=100000000)
        endif()
    endif()

    # Windows reproducibility needs both flags: COFF objects and PE images each carry
    # timestamps. The compile flag settles the objects; the link flag settles the image.
    if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
        target_compile_options(${tgt} PRIVATE /Brepro)
        target_link_options(${tgt} PRIVATE /Brepro)
        # Recursive search needs headroom for retained frames and compiler-dependent scratch.
        # Reserve 8 MiB for executable and worker stacks; leave initial commitment unchanged.
        target_link_options(${tgt} PRIVATE /STACK:8388608)
        # Hybrid CRT: the UCRT comes from Windows 10+, where it is an OS component. Debug keeps the
        # static libucrtd, since the debug UCRT DLL ships with no Windows.
        target_link_options(${tgt} PRIVATE "$<$<NOT:$<CONFIG:Debug>>:/NODEFAULTLIB:libucrt.lib>"
            "$<$<NOT:$<CONFIG:Debug>>:/DEFAULTLIB:ucrt.lib>")
    endif()

    if(STRAT_STDLIB_DEBUG)
        target_compile_definitions(${tgt} PRIVATE _GLIBCXX_DEBUG _GLIBCXX_DEBUG_PEDANTIC)
    endif()

    # Outside the chain above because the clang-cl branch is already excluded by
    # the FATAL_ERROR guard, so this only ever runs for GCC or a Unix
    # clang. The same flags go on the compile and the link line: -fsanitize=
    # selects the runtime libraries the link needs, not just the instrumentation.
    if(STRAT_SANITIZE)
        set(san_flags -fsanitize=${STRAT_SANITIZE} -fno-omit-frame-pointer)
        if(NOT STRAT_SANITIZE_RECOVER)
            list(APPEND san_flags -fno-sanitize-recover=all)
        endif()
        target_compile_options(${tgt} PRIVATE ${san_flags})
        target_link_options(${tgt} PRIVATE ${san_flags})

        # ASan sees a container's heap block, not the elements inside it, so an
        # out-of-range std::vector::operator[] stays within an allocation it knows
        # about and is never reported. libstdc++'s own bounds assertions are what
        # catch that class of error.
        target_compile_definitions(${tgt} PRIVATE _GLIBCXX_ASSERTIONS)
    endif()

    target_include_directories(${tgt} PRIVATE
        ${CMAKE_SOURCE_DIR}/StratEngine)
    target_link_libraries(${tgt} PRIVATE
        Threads::Threads
        spdlog::spdlog_header_only
        nlohmann_json::nlohmann_json
        fathom)
endfunction()

# ---------------------------------------------------------------------------
# Startup CPU check
#
# These two translation units run the AVX2/BMI2 check, so they must contain neither: the
# per-source options are appended after the target's -mavx2 -mbmi2 and win. -mno-avx is as
# necessary as -mno-avx2 (AVX2 implies AVX, and VEX encodings fault on a pre-Sandy-Bridge CPU),
# and -mno-bmi as -mno-bmi2. -mno-cx16 keeps them at baseline x86-64 too. A flag clang-cl drops leaves a green build, so check the emitted
# object (llvm-objdump -d), not the exit code. Why the check is a pre-main hook:
# StratChessEvolved/StartupCpuCheck.cpp.
# ---------------------------------------------------------------------------
set(STRAT_CPU_CHECK_SOURCES
    ${CMAKE_SOURCE_DIR}/StratEngine/CpuCheck.cpp
    ${CMAKE_SOURCE_DIR}/StratChessEvolved/StartupCpuCheck.cpp)
set_source_files_properties(${STRAT_CPU_CHECK_SOURCES} PROPERTIES
    COMPILE_OPTIONS "-mno-avx;-mno-avx2;-mno-bmi;-mno-bmi2;-mno-cx16")

# ---------------------------------------------------------------------------
# Targets
#
# The engine is compiled into both executables. The test target compiles it with
# its own defines, so the two sets of objects differ and cannot be shared.
#
# Release links the engine with LTO; losing it costs cross-TU inlining silently.
# The test binary is deliberately left out: it is checked for correctness, not
# speed, so LTO would only cost build time.
# ---------------------------------------------------------------------------
# StartupCpuCheck.cpp is the engine exe's alone: the test exe has its own main and tests the
# decision logic directly. CpuCheck.cpp reaches both through ENGINE_SOURCES.
add_executable(StratChessEvolved
    ${ENGINE_SOURCES}
    ${CMAKE_SOURCE_DIR}/StratChessEvolved/StartupCpuCheck.cpp
    ${CMAKE_SOURCE_DIR}/StratChessEvolved/StratChessEvolved.cpp)
strat_configure_target(StratChessEvolved)

# The linker map is the only record of where a function landed, which makes it the
# only evidence that -falign-functions=64 reached the image: clang-cl accepts and
# silently drops flags it mistranslates, and the alignment additionally depends on
# link-time codegen honouring `align 64`. Both failures are silent -- a green build
# and a correct engine, with layout variance quietly back to what #555 found.
# Test-CodeAlignment.ps1 reads this file.
#
# Emitted on every link rather than reconstructed by a throwaway relink, because a
# map from a differently-configured build proves nothing about the shipping one.
# /MAP writes a side file only: the executable is byte-identical with it and
# without, which Test-ReleaseReproducibility.ps1 keeps true.
#
# Engine target only -- the map exists to describe what ships.
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    target_link_options(StratChessEvolved PRIVATE
        /MAP:$<TARGET_FILE_DIR:StratChessEvolved>/StratChessEvolved.map)
endif()

# TT probe/store counters. Measurement only and node-identical; at 0 no counting code runs.
# How to read them, and the workload that makes them meaningful: StratEngine/TTStats.h.
#   cmake --preset windows-clang-cl -DSTRAT_TT_STATS=1
set(STRAT_TT_STATS 0 CACHE STRING "TT probe/store counters: 0 off, 1 on")
set_property(CACHE STRAT_TT_STATS PROPERTY STRINGS 0 1)
if(NOT STRAT_TT_STATS STREQUAL "0")
    target_compile_definitions(StratChessEvolved PRIVATE STRAT_TT_STATS=${STRAT_TT_STATS})
    message(STATUS "TT stats: ON (measurement build)")
endif()

# Per-node search profile counters (ordering, LMR). Measurement only and node-identical; at 0 no
# counting code runs. Output lines: StratEngine/SearchTelemetry.h.
#   cmake --preset windows-clang-cl -DSTRAT_SEARCH_PROFILE=1
set(STRAT_SEARCH_PROFILE 0 CACHE STRING "Search profile counters: 0 off, 1 on")
set_property(CACHE STRAT_SEARCH_PROFILE PROPERTY STRINGS 0 1)
if(NOT STRAT_SEARCH_PROFILE STREQUAL "0")
    target_compile_definitions(StratChessEvolved PRIVATE STRAT_SEARCH_PROFILE=${STRAT_SEARCH_PROFILE})
    message(STATUS "Search profile: ON (measurement build)")
endif()

include(CheckIPOSupported)
check_ipo_supported(RESULT STRAT_IPO_SUPPORTED OUTPUT STRAT_IPO_ERROR)
if(STRAT_IPO_SUPPORTED)
    set_property(TARGET StratChessEvolved
                 PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
else()
    message(WARNING "LTO unavailable; Release will not be optimised across "
                    "translation units: ${STRAT_IPO_ERROR}")
endif()

add_executable(StratChessTests
    ${ENGINE_SOURCES}
    ${TEST_SOURCES})
strat_configure_target(StratChessTests)

# ---------------------------------------------------------------------------
# Version identity
#
# STRAT_RELEASE=ON reports PROJECT_VERSION alone and runs no Git. Every other build reports
# X.Y.Z+<short hash>, meaning "built from that commit, after X.Y.Z" -- no dirty marker, no tag
# detection, no pre-release segment.
#
# One generated TU carries the string, compiled into both executables (the test target builds
# the engine separately), and generated into the build tree rather than StratEngine/. Not a
# header: every includer would recompile on each commit and go cold in the compiler cache.
# The hash is captured at build time, not configure time -- why: cmake/GenerateVersion.cmake.
# ---------------------------------------------------------------------------
option(STRAT_RELEASE "Report the plain project version, with no commit hash (release builds)" OFF)

set(strat_version_cpp ${CMAKE_BINARY_DIR}/generated/Version.cpp)
if(STRAT_RELEASE)
    set(STRAT_VERSION_STRING "${PROJECT_VERSION}")
    configure_file(${CMAKE_SOURCE_DIR}/cmake/Version.cpp.in ${strat_version_cpp} @ONLY)
else()
    add_custom_target(strat_version ALL
        COMMAND ${CMAKE_COMMAND}
                -D SOURCE_DIR=${CMAKE_SOURCE_DIR}
                -D VERSION=${PROJECT_VERSION}
                -D TEMPLATE=${CMAKE_SOURCE_DIR}/cmake/Version.cpp.in
                -D OUTPUT=${strat_version_cpp}
                -P ${CMAKE_SOURCE_DIR}/cmake/GenerateVersion.cmake
        BYPRODUCTS ${strat_version_cpp}
        COMMENT "Reading the commit hash for the engine version"
        VERBATIM)
    add_dependencies(StratChessEvolved strat_version)
    add_dependencies(StratChessTests strat_version)
endif()
target_sources(StratChessEvolved PRIVATE ${strat_version_cpp})
target_sources(StratChessTests PRIVATE ${strat_version_cpp})

# The /clang: spelling is what reaches the frontend (see the clang-cl note in
# strat_configure_target); the driver then names the profile runtime in each object
# for lld-link, so no link option is needed.
if(STRAT_COVERAGE)
    target_compile_options(StratChessTests PRIVATE
        /clang:-fprofile-instr-generate /clang:-fcoverage-mapping)
endif()
# STRAT_TT_STATS and STRAT_SEARCH_PROFILE are unconditional here, so the tests exercise the
# counting; neither changes a search decision. STRAT_TESTS_DATA_DIR lets a test read Tests/*.json
# whatever its working directory: it is relative to the test exe's directory (CMAKE_BINARY_DIR,
# where it links), never absolute, so trees with the same build layout compile the same literal
# and a cache shared across worktrees cannot hand one tree another's path.
file(RELATIVE_PATH strat_tests_data_dir ${CMAKE_BINARY_DIR} ${CMAKE_SOURCE_DIR}/Tests)
target_compile_definitions(StratChessTests PRIVATE
    STRAT_ENABLE_TEST_ACCESS STRAT_TT_STATS=1 STRAT_SEARCH_PROFILE=1
    STRAT_TESTS_DATA_DIR="${strat_tests_data_dir}"
    STRAT_PROJECT_VERSION="${PROJECT_VERSION}")
target_link_libraries(StratChessTests PRIVATE Catch2::Catch2)

# The depfile override above sets CMake variables; this asserts what CMake generated from
# them. It sits in the build graph, ahead of both executables' object compiles, because
# `ninja` and `cmake --build` are exactly the invocations that bypass build.ps1's freshness
# assertion -- and a silent return to GCC-style depfiles is otherwise invisible until a stale
# object hands over a wrong binary. The stamp keeps it to once per rules.ninja change.
if(STRAT_CHECK_MSVC_DEPS)
    set(strat_deps_stamp ${CMAKE_BINARY_DIR}/CMakeFiles/strat_depfile_rules.stamp)
    add_custom_command(
        OUTPUT ${strat_deps_stamp}
        COMMAND ${CMAKE_COMMAND}
                -D RULES_FILE=${CMAKE_BINARY_DIR}/CMakeFiles/rules.ninja
                -D RULE_TARGETS=StratChessEvolved,StratChessTests,fathom
                -P ${CMAKE_SOURCE_DIR}/cmake/CheckNinjaDepsRules.cmake
        COMMAND ${CMAKE_COMMAND} -E touch ${strat_deps_stamp}
        DEPENDS ${CMAKE_BINARY_DIR}/CMakeFiles/rules.ninja
                ${CMAKE_SOURCE_DIR}/cmake/CheckNinjaDepsRules.cmake
        COMMENT "Checking clang-cl dependency rule shape"
        VERBATIM)
    add_custom_target(strat_check_depfile_rules DEPENDS ${strat_deps_stamp})
    add_dependencies(StratChessEvolved strat_check_depfile_rules)
    add_dependencies(StratChessTests strat_check_depfile_rules)
    add_dependencies(fathom strat_check_depfile_rules)
endif()
