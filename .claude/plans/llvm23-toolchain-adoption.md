# Pinned LLVM/Clang 23 as the Windows toolchain — Design

**Issue:** #1143 (adoption approved by the owner 2026-12-20). Consumer: #1140 slices 1–4.
**Baseline:** `origin/main` `03c99c67`, which already carries `-mcx16` (#1145).

## Goal

Every shipping, CI and measurement build on Windows uses whatever `clang-cl` the newest Visual Studio
install bundles (22.1.3 today). That version puts the absolute source path into MS-ABI
anonymous-namespace names. Objects therefore depend on where the tree lives, and that blocks #1140's
cross-worktree compiler cache. Clang 23 fixes this (`llvm/llvm-project#194542`). The #1143 spike
showed that 23.1.7 with `-mcx16` builds green under `/WX` in Release and Debug, searches the
identical tree (135/135 and 4770/4770 lines), runs at nps parity (+1.14% [+0.72, +1.56], inside the
A/A offset), stays reproducible (150/150 in both modes) and produces byte-identical exes across tree
paths. What remains is to make a **pinned** LLVM the toolchain everywhere. It must be deterministic,
need no manual step, and never fall back silently to the VS compiler.

## Review focus

- **D2 + D6, the switch itself.** `build.ps1` installs the pin on first use and has no VS fallback.
  The compiler moves out of `CMakePresets.json` into the configure call, existing trees are
  reconciled, and a configure-time guard rejects any LLVM tool outside the pin. The question is
  whether any route still builds with a different compiler silently: an old tree, the VS IDE, the
  pre-commit hook, `Measure-CpuProfile.ps1`, or a CI job.
- **D3, a second downloaded tool** (`zstd.exe`, pinned), chosen over Python or the runner image's
  copy. It needs the owner's approval as an external dependency (Open questions).
- **I4, nps parity on the final build.** The spike measured an older tree. Slice 3 re-measures.

## Scope

**This change will:**

- pin one LLVM release (23.1.7) in a single manifest that every consumer reads;
- install a verified subset of it into a shared support folder on first use, locally and in CI;
- make `build.ps1`, `Measure-CpuProfile.ps1` and every Windows CI job build with it, and nothing else;
- point the CI ccache `compiler_check` at the pinned `clang-cl`;
- add a map check that the MSVC STL atomics stay inlined (deferred here from #1145);
- update CLAUDE.md, `Docs/Workflow.md` Part 3, `Docs/CI.md`, `Docs/Dependencies.md` and the Changelog.

**This change will not:**

- move clang-format or clang-tidy off major 22 (D11);
- touch the path-independence flags, `/pdbsourcepath`, `STRAT_TESTS_DATA_DIR` or sccache. Those are
  #1140's slices, and this only unblocks them;
- cut a new Elo reference (D10);
- make the VS IDE build with the pin on a tree that `build.ps1` has never configured (A3);
- change Linux legs, the strength lab (GCC 15) or `Test-StandaloneExe.ps1`'s use of VS's
  `llvm-objdump` (it reads imports, so the compiler version is irrelevant);
- remove Visual Studio as a prerequisite. It still supplies vcvars, the Windows SDK, the MSVC STL,
  CMake, Ninja and the 22 lint tools, and it builds commits older than the adoption.

## Decisions

### D1: One manifest, `Scripts/LlvmToolchain.psd1`

A PowerShell data file. `Import-PowerShellDataFile` reads it and cannot execute it:

```powershell
@{
    Version       = '23.1.7'
    Archive       = 'clang+llvm-23.1.7-x86_64-pc-windows-msvc.tar.zst'
    Url           = 'https://github.com/llvm/llvm-project/releases/download/llvmorg-23.1.7/clang+llvm-23.1.7-x86_64-pc-windows-msvc.tar.zst'
    Sha256        = '525654af41500b4ead89a02f1657d23fc1351ffb3950a936155fd19bf77c5322'
    ZstdWindowLog = 30          # from the frame header; see D3
    Members       = @(          # D4 says why each is here
        'bin/clang-cl.exe', 'bin/lld-link.exe', 'bin/llvm-rc.exe', 'bin/llvm-lib.exe', 'bin/llvm-mt.exe',
        'bin/llvm-profdata.exe', 'bin/llvm-cov.exe', 'bin/llvm-ar.exe', 'bin/llvm-nm.exe',
        'lib/clang/23/include', 'lib/clang/23/lib/windows/clang_rt.profile-x86_64.lib',
        'lib/clang/23/lib/windows/clang_rt.builtins-x86_64.lib')
    Zstd          = @{
        Version = '1.6.0'
        Url     = 'https://github.com/facebook/zstd/releases/download/v1.6.0/zstd-v1.6.0-win64.zip'
        Sha256  = 'd1b4337932739f4dca65c9e98517d1dc6724d6f378dfff2ebb0ead81b9e6d4f2'
        Exe     = 'zstd-v1.6.0-win64/zstd.exe'
    }
}
```

**Rejected:** constants in `build.ps1` with a second copy in the workflow. That leaves two copies
that can drift, the failure `setup-ccache` already avoids by keeping its pin in one place. JSON was
rejected because it allows no comments, and the member list needs its reasons beside it.

### D2: Locally, `build.ps1` installs the pin on first use and fails hard otherwise

The install lives at `<repos>\StratChessSupport\Toolchains\llvm-<Version>`, the support folder beside
the main checkout that `DepSources` and `Ccache` already use. Every worktree shares it, and a new
worktree costs nothing. When the directory is missing or its stamp does not match the manifest,
`build.ps1` runs the installer (D5) before configuring. A failed download, digest, extraction or
version check **fails the build** and names the step. There is no fallback to VS's `clang-cl`.

| Option | Verdict |
|---|---|
| Auto-install on first use, fail hard | **Chosen.** No manual step. The pin is the only input |
| A separate install script; `build.ps1` refuses until it has run | Rejected: a manual step on every machine and every bump |
| Fall back to VS clang 22 when the pin is absent | Rejected: two compilers can produce a shipping exe and nothing says which did. This is the silent-mix failure the spike hit |
| A copy per worktree under `build/`, named in the presets | Rejected: the linker path then differs per tree. lld's PDB environment block records the linker's own path (from lld's source, not checked here), which risks the cross-path exe identity #1140 depends on. It also costs ~285 MB per worktree |
| The MSI, installed system-wide | Rejected: needs admin, is a manual step, and lands in `C:\Program Files\LLVM`, exactly where the runner image's clang 20 sits |

The first build of a new pin needs the network once. That is accepted on a single dev machine.
Install directories of older pins stay where they are, because a baseline build of an older commit
(D12) needs them. Deleting them is always safe, since they are reinstalled on demand.

### D3: `.tar.zst` with a pinned `zstd.exe`, selective extraction by Windows `tar.exe`

The A and D slices disagreed about the zstd window. **Checked:** the archive's first frame header
has Window_Descriptor `0xa0` (exponent 20, mantissa 0), so the window is 2^30 = 1 GiB. That makes
`--long=30` sufficient, as slice D ran it. Slice A's `window_log_max=31` was merely generous.
Windows `tar.exe` (bsdtar 3.8.9, libzstd 1.5.7) refuses that window. The decode form slice D
verified on the runner is `zstd -d --long=30 -c <archive> | C:\Windows\System32\tar.exe -xf - -C
<staging> --strip-components=1 <members>`. `tar.exe` is called by full path so that Git's GNU tar
can never win a PATH lookup.

| Decoder | Verdict |
|---|---|
| Pinned `zstd.exe` 1.6.0 (1.5 MB, SHA-256 pinned, installed to `Toolchains\zstd-1.6.0`) | **Chosen.** The same binary locally and in CI. Layout and digest checked: `zstd-v1.6.0-win64/zstd.exe`, `d1b43379…` |
| The runner's `C:\tools\zstd` | Rejected: unpinned and image-dependent, and absent on the dev machine |
| Python 3.14's `compression.zstd` | Rejected: the Windows build legs would need `setup-python`, a second runtime on the critical path |
| `.tar.xz` with `tar.exe` alone | Rejected: a 901 MB download, and xz decodes the whole stream even for selective extraction. Unmeasured, but expected to be well above zst's 2.4–4.1 s |

### D4: A lean member subset, without the lint tools

`bin/`: `clang-cl`, `lld-link`, `llvm-rc`, `llvm-lib`, `llvm-mt`, `llvm-profdata`, `llvm-cov`,
`llvm-ar`, `llvm-nm` (`.exe`). Also `lib/clang/23/include/`,
`lib/clang/23/lib/windows/clang_rt.profile-x86_64.lib` and `clang_rt.builtins-x86_64.lib`. That
comes to ~285 MB on disk, measured from the unpacked 23.1.7 tree.

- Slice D's v2 subset ran green on CI without any DLLs. **`llvm-ar` and `llvm-nm` are added**
  because CMake records both in `CMakeCache.txt` (slice A). Without them CMake would pick up VS's or
  the image's copies, and D6's guard would reject the configure.
- **`clang-format` and `clang-tidy` are left out on purpose.** `Run-Lint.ps1` resolves tools PATH
  first. In a process where `build.ps1` has put the pin first on PATH, a 23 `clang-format` would
  otherwise win over the pinned major 22 (D11).

### D5: Installer mechanics

1. Download the archive to a staging directory, `Toolchains\_staging-<guid>`. **Check its SHA-256
   before anything reads it.** Install the pinned `zstd.exe` the same way (its own digest, its own
   folder).
2. Extract the members (D3). Check that every member exists, then write the stamp file
   `.strat-llvm-pin`: the archive digest and the member list, one per line.
3. Rename the staging tree to `llvm-<Version>` and delete the archive. If the target appeared
   meanwhile (another worktree installed it concurrently) and its stamp is valid, discard the
   staging tree and use the target. A partial install can never carry a valid stamp.

On every build, `build.ps1` checks the stamp and compares `clang-cl --version` against
`clang version <Version>`. **Rejected:** re-hashing ~285 MB on every build. There is no attacker in
the threat model, and the stamp and version check catch a half-finished or swapped install.

### D6: `build.ps1`'s shape: the compiler is named at configure, not found on PATH

- **No override variable.** The spike's `STRAT_LLVM_ROOT` and its ccache bypass are dropped. An
  opt-in variable means two compilers, plus the "tree configured with it, built without it" trap
  slice A hit. To try a new pin, edit the manifest on a branch (D12).
- `Import-VsDevEnvironment` keeps vcvars (SDK, STL, CMake, Ninja) but puts the **pinned `bin`**
  first on PATH instead of `VC\Tools\Llvm\x64\bin`. `Get-Coverage.ps1` finds `llvm-profdata` and
  `llvm-cov` beside `clang-cl` that way, with no change.
- A fresh configure passes `-D CMAKE_CXX_COMPILER=<pin>\bin\clang-cl.exe` and
  `-D CMAKE_RC_COMPILER=<pin>\bin\llvm-rc.exe`. **Both entries are removed from `CMakePresets.json`**,
  so the manifest is the only place that names the compiler. A tree configured outside `build.ps1`
  then fails loudly rather than silently using VS's compiler: CMake picks `cl.exe`, which
  `CMakeLists.txt` refuses. Rejected: keeping a bare `clang-cl` in the preset. A VS IDE configure
  of an existing tree would resolve it through VS's PATH, wipe the cache and switch to 22.
- **Tree reconcile**, beside the launcher reconcile: `Get-ToolchainTreeAction -CachedCompiler
  <CMakeCache value> -PinnedCompiler <path>` returns `none` (paths equal, ignoring case and
  slashes) or `reset` (anything else: the bare `clang-cl` existing trees hold, a VS path, an older
  pin). A reset deletes `CMakeCache.txt` and `CMakeFiles/` and configures fresh. CMake cannot switch
  compilers in place. Ninja then rebuilds the tree once.
- **Configure-time guard**, `Find-ForeignLlvmTool -CacheLines <CMakeCache.txt> -PinnedBin <path>`:
  any `FILEPATH` or `STRING` cache value that names a `clang*`, `lld*` or `llvm-*` executable
  outside the pinned `bin` fails the build and names the entry. It runs after every configure and
  costs one file read. It is also what keeps the image's clang 20 and VS's 22 out for good.
- **`build.ps1 -SelfTest` cases:** the reconcile (equal; case or slash variant; bare `clang-cl`; VS
  path; older pin) and the guard (all pinned passes; **FALSIFY:** an `llvm-ar` from
  `C:\Program Files\LLVM\bin` fails and is named; non-LLVM tools are ignored).
- `Measure-CpuProfile.ps1` drops its own copy of the VS-LLVM PATH lines and uses the shared library
  (D7), including the `-D` pair on its `cmake --preset` call.

### D7: The shared library and the CI install step

- `Scripts/LlvmToolchain.ps1` is dot-sourced like `BuildFreshness.ps1` and has no param block. It
  exports `Get-LlvmPin`, `Get-LlvmToolchainRoot -RepoRoot`, `Test-LlvmToolchain -Root -Pin`,
  `Install-LlvmToolchain -RepoRoot -Pin [-Extractor <scriptblock>]` (idempotent, returns the `bin`
  path, throws on any failure) and `Get-LlvmConfigureArgs -Bin`, which returns the D6 `-D` pair.
  `-Extractor` lets the self-test run without the network or zstd.
- `Scripts/Install-LlvmToolchain.ps1 [-GitHubOutput] [-SelfTest]` is the CI entry point. It writes
  `clang-cl=<path>` to `$GITHUB_OUTPUT`. **Self-test**, all offline in a temp directory:
  - **FALSIFY:** a digest mismatch throws and leaves neither a target nor a staging directory.
  - **FALSIFY:** an extraction missing one member throws and leaves no install (no target, no
    staging). `Test-LlvmToolchain` also requires every member, so no stamp order can validate a
    partial tree.
  - A stamp for another digest reinstalls.
  - A valid target appearing before the rename is adopted, and staging is removed.
  - A malformed manifest (digest not 64 hex characters) throws.
- **CI:** a composite action, `.github/actions/setup-llvm`, runs the installer and outputs
  `clang-cl`. It **fails the job** on any error, unlike `setup-ccache`, because there is no fallback
  compiler. It runs in every Windows job: `build-and-test` (Release and Debug), Nightly
  `lint-deep-windows` and `coverage`, and `release.yml`'s `build`. It downloads on every run and
  uses no Actions cache, as slice D recommended: the same ~5 s, nothing added to a store at its 10 GB
  limit, and no eviction to reason about. `build.ps1` would install on its own anyway. The step
  exists so that `setup-ccache` can hash the compiler before the build, and so that an install
  failure is attributed to a named step. CI installs to the same computed path,
  `<workspace parent>\StratChessSupport\Toolchains` (A7).

### D8: ccache identity

- **CI:** `setup-ccache` gains a Windows input, `compiler`, set to setup-llvm's `clang-cl`. It
  hashes that file into `CCACHE_COMPILERCHECK=string:<sha>` and drops its `vswhere` lookup of VS's
  `clang-cl`. That lookup would let 22 objects serve a 23 build, the wrong-hit hazard slice D
  found. If hashing fails, the current warning and mtime fallback stay: a miss, never a wrong hit.
  **The keys stay as they are.** Old entries miss on `compiler_check` and age out under LRU at the
  same 600M cap. Rejected: new key names, which churn two workflows and `Docs/CI.md` for a
  transition that lasts one run.
- **Local:** no change. `CCACHE_COMPILERCHECK=content` already hashes whichever `clang-cl` the tree
  runs. Slice B measured ccache with 23: 156 warm hits, and 150/150 byte-identical against an
  uncached build.

### D9: Guard that the atomics stay inlined

`Scripts/Test-CodeAlignment.ps1` also fails when any code symbol in the linker map names an MSVC STL
atomic template (`?$_Atomic_`: `_Atomic_storage` for load/store, `_Atomic_integral` and
`_Atomic_integral_facade` for the fetch-ops), naming the symbols it found. **Evidence** from existing
maps: 23.1.7 without `-mcx16` (`llvm23-gate-1143`) has **14** (11 `_Atomic_storage`, 3 fetch-ops);
23.1.7 with `-mcx16` has **0**; VS 22.1.3 has **0**. It
runs wherever alignment runs: the CI Release leg on every trigger, `release.yml` and
`Validate-PrePR.ps1`. A toolchain upgrade that drops `-mcx16`'s effect therefore goes red with no
diff behind it, which is exactly what the alignment check exists for (#513). The self-test gains a
**FALSIFY** fixture: a map with one `_Atomic_storage` and one `_Atomic_integral` symbol fails, naming both. It lands first (slice 1), on
VS 22, where it passes. That also defuses VS's own future clang 23.

**Rejected:** relying on `Compare-SearchEquivalence`'s INLINING list, which runs only when someone
compares. Also rejected: a wider list of functions that must be inlined, `TT::probe` included. The
inliner may legitimately change what it inlines, and that churn would erode trust in the check. The
target-feature mechanism is the one silent failure no source edit can fix, so it alone is guarded.

### D10: `elo-reference-v2` stays the reference

v2's cached exe is a VS-22 binary and remains the reference. Against it, the 23 build searches the
identical tree at nps parity, so a v3 cut at the adoption commit would be search-identical to v2.
That is pure churn, and it would break the series. The Changelog entry and the `Measurements/` row
(Harvest) mark the toolchain boundary. A future toolchain change that is **not** search-identical
re-opens the question. Rebuilding v2 from its tag on a cache miss still uses that tag's
`build.ps1`, and so VS's compiler. That reproduces the original only while VS ships 22.1.3, which is
a pre-existing property this change neither causes nor fixes.

### D11: clang-format and clang-tidy stay on major 22

Locally from VS, on Linux CI as `clang-*-22` from the ubuntu-26.04 image, and in Nightly
`lint-deep-windows` as VS's `clang-tidy` (`Run-Lint.ps1`'s `$PinnedMajor = 22` is unchanged).
Moving to 23 would remove `hicpp-*`, change check defaults and raise new findings, and it needs a
byte-identical format check. It would also need a pinned **Linux** LLVM 23: apt.llvm.org's
`noble-23` is a branch nightly, and the image ships only 20–22. That is a separate decision, best
made when the image packages 23. D4 keeps the 23 lint binaries off PATH. A4 covers `clang-tidy` 22
reading a 23 compile database.

### D12: Bumping the pin

Bumps are deliberate only, for a needed fix or feature. There is no automated release check, in
keeping with "pin one, stay on it" (#1143 risks). One PR edits `LlvmToolchain.psd1`, and the
installer places the new version beside the old one. The gates are the ones this adoption runs
(Validation, slice 3):

1. Release and Debug, full suite including `[slow]`.
2. `Compare-SearchEquivalence.ps1` against the merge-base. Its baseline builds with its own manifest,
   so it compares the old pin with the new one automatically.
3. `Compare-Bench.ps1` paired nps, in a quiet window.
4. Both modes of `Test-ReleaseReproducibility.ps1`.
5. CI green, which includes the alignment and atomics checks.

It is a Build-tier PR with a Changelog entry. The procedure goes in `Docs/Dependencies.md`.

### D13: Docs

- **CLAUDE.md** → Build: "clang-cl is the only Windows toolchain and what ships" becomes clang-cl
  **from the pinned LLVM** (`Scripts/LlvmToolchain.psd1`; `build.ps1` installs it). VS supplies the
  SDK, STL, CMake/Ninja and the 22 lint tools. Edit it under skill `writing-for-agents`.
- **`Docs/Workflow.md` Part 3:**
  - a new "Pinned LLVM toolchain" section (D2–D6), with a `Toolchains` row in Support folders;
  - "Raw CMake invocation" gains the `-D` pair;
  - "Working in Visual Studio" says to run `build.ps1` once first (A3).
- **`Docs/CI.md`:** the `compiler_check` paragraph (D8), the Windows job, Nightly and release
  descriptions (setup-llvm, fail-hard), and the lint-pin paragraph, still 22.
- **`Docs/Dependencies.md`:** the toolchain pin and D12's bump procedure.
- **`Docs/Changelog.md`:** the toolchain boundary and the slice B and slice 3 numbers.
- Comment text in `CMakePresets.json`, `build-and-test.yml` ("If a runner image ever lacks the VS
  Clang component…"), `setup-ccache` and `Get-Coverage.ps1`.

## Assumptions I cannot verify from the code

- **A1. The pipe form preserves bytes under PowerShell 7.4+.** Slice D ran it on the runner. The dev
  machine runs pwsh 7.6.11. *Verified by* slice 2 installing locally through the same code. A
  corrupted stream fails the member check (D5), so a failure cannot pass silently.
- **A2. Only the first zstd frame was read.** A later frame declaring a larger window would make the
  decode fail. *Verified by* slice 2's install succeeding. A failure would be loud.
- **A3. VS IDE behaviour without a preset compiler.** On a tree `build.ps1` configured, the IDE keeps
  the cached compiler. On a fresh tree it configures with `cl.exe` and is refused. *Partly verified
  by* slice 3: from a VS dev shell, `cmake --preset windows-clang-cl` on an existing tree leaves
  `CMAKE_CXX_COMPILER` unchanged, and on an empty directory it fails at the refusal. The GUI itself
  is not exercised.
- **A4. `clang-tidy` 22 parses the compile database clang-cl 23 configured** (the flags are
  identical). *Verified by* slice 3 running `Run-Lint.ps1 -Check Tidy -Profile Deep -All
  -BuildDirectory build/windows-clang-cl` locally, the same command as Nightly
  `lint-deep-windows`.
- **A5. GitHub release assets stay available at their URLs.** An outage turns the Windows legs red
  until a rerun. This is accepted: `actions/checkout` has the same exposure. Not verifiable ahead
  of time.
- **A6. CMake records no LLVM tool beyond D4's list.** Slice A's `CMakeCache.txt` named exactly
  `clang-cl`, `lld-link`, `llvm-lib`, `llvm-ar`, `llvm-mt` and `llvm-nm`, plus `llvm-rc` through
  the preset. *Verified by* D6's guard on the first configure, which fails loudly if not.
- **A7. The runner workspace's parent directory is writable.** *Verified by* slice 3's CI run.

## Invariants

1. Every Windows build through `build.ps1` (local builds, the hook, CI, release, the measurement
   scripts) compiles, links and resource-compiles with tools from the pinned install only.
2. A missing, partial or mismatched install fails the build, naming the step. Nothing falls back.
3. Search is unchanged against the VS-22 build at the merge-base.
4. Speed: no nps slowdown beyond the paired A/A spread.
5. The MSVC STL atomics stay inlined: 0 `?$_Atomic_` code symbols in the shipping map.
6. Release stays reproducible, uncached and through ccache.
7. ccache never serves a 22 object to a 23 compile, in CI or locally.
8. Lint still runs on major 22.
9. `pvs` and `quiescence` stay 64-aligned.

## Validation

Tier: **Build**, since `build.ps1`, `.github/*` and `CMakePresets.json` all change. No Elo match is
needed. The engine sources are unchanged, Invariant 3 proves the tree identical, and Invariant 4
bounds speed. A match between search-identical binaries can only re-measure Invariant 4 (#1143
slice C). The strength lab builds with GCC, so it cannot see this change at all. Fixed-depth
`UCI_LimitStrength` play is unchanged by Invariant 3.

| Invariant | Evidence that closes it | Slice |
|---|---|---|
| 1 | D6 guard and version check on every build. CMakeCache shows only pin paths. CI logs `Compiler: clang version 23.1.7 (<pin>)` on every Windows job. Self-test FALSIFY cases | 3 |
| 2 | Installer self-test FALSIFY cases (digest, member). A build with the manifest digest altered by one character fails at install | 2, 3 |
| 3 | `Compare-SearchEquivalence.ps1` against the merge-base: **IDENTICAL** on the built-in set at depth 12 and `Tests/profile-screen.fen` at depth 13 | 3 |
| 4 | `Compare-Bench.ps1 -Control -Rounds 60 -Affinity 4` on a `New-OrderedBuildPair` pair: the candidate is no slower than the A/A offset. **Needs a quiet window and the owner's go** | 3 |
| 5 | D9 check in CI and `release.yml`. FALSIFY fixture in its self-test | 1 |
| 6 | `Test-ReleaseReproducibility.ps1 -Mode Determinism` and `-Mode Cache`: 150/150, with warm hits > 0 | 3 |
| 7 | The CI log shows `compiler_check = string:<sha of pin clang-cl>`. The first CI run after the switch has 0 hits, and the run after it is warm | 3 |
| 8 | `Run-Lint.ps1` reports major 22 from a process that has just run `build.ps1`. A4's Deep run is clean | 3 |
| 9 | `Test-CodeAlignment.ps1` passes (CI) | 1, 3 |
| — | Release and Debug, full suite including `[slow]` (`build.ps1 extended-tests`, both configurations) | 3 |

## Slices

Each slice starts from this document alone, on a fresh branch from `origin/main`. Each depends only
on the contracts named here: file names, function signatures, the manifest keys in D1 and the stamp
format in D5.

1. **Atomics guard** (D9). Edit `Test-CodeAlignment.ps1` and its self-test, and add a line to
   `Docs/CI.md`. Done when the self-test passes with its FALSIFY case and CI is green on VS 22. It is
   independent of the rest and defuses VS's own clang 23. *Size: under 50 lines, Scripts tier.*
2. **Installer** (D1, D3–D5, D7's library and entry point). Add `LlvmToolchain.psd1`,
   `LlvmToolchain.ps1` and `Install-LlvmToolchain.ps1` with their self-tests. Nothing calls them
   yet. Done when the self-tests pass and a local run installs 23.1.7 into
   `Toolchains\llvm-23.1.7` with a valid stamp and a `clang-cl --version` match. *Size: 200–300
   lines, Scripts tier.*
3. **Switch** (D2, D6–D8, D13). Edit `build.ps1`, `Measure-CpuProfile.ps1` and `CMakePresets.json`;
   add `setup-llvm` and the `setup-ccache` input; update the three workflows and the docs. Done when
   every row of Validation is closed and CI is green. Also delete the spike's
   `StratChessSupport\Llvm` folder (4 GB) and the spike branches `worktree-llvm23-gate-1143` and
   `worktree-llvm23-equiv-1143`, after checking with `git merge-base --is-ancestor` that nothing
   there needs keeping. *Size: 200–300 lines across ~12 files, Build tier. Needs one quiet window.*

## Cost

- **Size:** ~450–650 lines over three PRs, most of it self-tests and docs.
- **Blast radius:** Build tier. Every Windows build and CI job, `build.ps1`, two composite actions,
  three workflows, CLAUDE.md and three docs. `Validate-PrePR.ps1` picks up both new self-tests.
- **Runtime:** +~5 s per Windows CI job, off the PR critical path (slice D). Locally, a one-off
  ~5 s install per pin, and one cold rebuild per existing tree at the switch.
- **Disk:** ~285 MB shared locally, which frees 4 GB once the spike folder is deleted. 0 MB of
  Actions cache.
- **Review:** three code reviews. Slice 3 is the substantive one.
- **Optional parts:** none. D9 was requested (#1145). The D6 guard is what makes Invariant 1 hold
  without anyone watching for it.

## Open questions for the owner

Both answered by the owner on 2026-12-20: `zstd.exe` is approved, and the quiet-window go for slice 3
is given.

1. **Approve `zstd.exe` (`facebook/zstd` 1.6.0, SHA-256 pinned) as a downloaded build tool** (D3),
   under CLAUDE.md → Dependencies. The fallback without it is the 901 MB `.tar.xz`, which needs no
   extra tool but extracts more slowly (unmeasured).
2. **A quiet-window go for slice 3's `Compare-Bench`** (Invariant 4), ~25 min.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| Pin, digest, window log, why each member is there | comments in `Scripts/LlvmToolchain.psd1` |
| Auto-install, no fallback, shared location, IDE consequence (D2, D6) | `Docs/Workflow.md` → Pinned LLVM toolchain |
| Why the compiler left the presets; the reconcile; the guard | source comments in `build.ps1` and the `CMakePresets.json` description |
| CI install fails hard, no cache; ccache `compiler_check` on the pin (D7, D8) | `setup-llvm` and `setup-ccache` comments; `Docs/CI.md` |
| Atomics guard and its evidence (D9) | `Test-CodeAlignment.ps1` comment; `Docs/CI.md` |
| Bump procedure (D12) | `Docs/Dependencies.md` |
| Lint stays on 22 and why (D11) | `Docs/CI.md` lint paragraph |
| v2 kept across the toolchain boundary (D10) | `Docs/Changelog.md`; `Measurements/README.md` note |
| Slice B and slice 3 equivalence and nps results | `Measurements/` nps ledger, with a Changelog headline |
| "What ships" | CLAUDE.md → Build |
