# Path-independent Windows build outputs (#1140 slice 1) — Design

**Issue:** #1140, slice 1 of 4. Prerequisite #1143 (pinned LLVM 23.1.7, merged in #1148).

## Goal

A clang-cl object compiled in one worktree differs from the same object compiled in another, because
the tree's absolute path lands in debug info, in the CodeView command-line record and, for the test
target, in a string literal (`STRAT_TESTS_DATA_DIR`). Until objects stop depending on where the tree
lives, a compiler cache shared across worktrees (#1140 slices 3–4) either misses on every object or,
with `SCCACHE_BASEDIRS_GIT_ROOT`, hands one tree a literal naming another (#1140 B2: a wrong hit with
nothing to detect it). Clang 23 removed the last compiler-side cause (anonymous-namespace mangling,
#1143 row 7), so the remaining causes are all ours to fix.

## Review focus

- **D2, the PDB source root.** #1143 slice A left it to this slice: a fixed virtual root makes the
  Debug exe and PDB identical across trees but breaks source lookup in the debugger; a per-tree root
  keeps the debugger working and gives up only cross-tree identity of the Debug link outputs. This
  doc picks per-tree.
- **D3, how the tests find `Tests/`.** Resolving against the test exe's own directory adds a small
  per-platform helper; the spike searched upward from the working directory instead.

## Scope

**This change will:**

- add the three path-independence compile flags for clang-cl, directory-wide so the dependencies get
  them too (D1);
- add `/pdbsourcepath:${CMAKE_SOURCE_DIR}` to clang-cl links (D2);
- replace the absolute `STRAT_TESTS_DATA_DIR` with a path relative to the test exe (D3);
- add `/Brepro` to Catch2 and Catch2WithMain (D4);
- give `Scripts/Get-Coverage.ps1`'s `llvm-cov` calls `-compilation-dir=$RepoRoot` (D5).

**This change will not:**

- add a cross-path gate (`Test-ReleaseReproducibility.ps1 -Mode CrossPath`). That is slice 2, and
  this slice's cross-tree check is run by hand once (Validation);
- switch `build.ps1` to sccache or touch the depfile override (slices 3–4);
- touch the GCC/clang (non-MSVC-frontend) branch. Linux CI uses ccache in one tree per run, and no
  slice of #1140 shares a cache there;
- remove the absolute `source_filename` in the engine's ThinLTO bitcode objects. CMake's Ninja
  generator passes absolute source paths and no clang option remaps it; it never reaches the exe
  (#1143 row 7), so slice 2 compares the Release engine exe rather than its objects;
- take the spike's relative `/MAP` and `/pdbaltpath:%_PDB%`. Both only served Debug link-output
  identity, which D2 gives up; the Release links have no `/debug`, so no PDB exists for them to
  affect.

## Decisions

### D1: Compile flags, directory-scoped, unconditional

In the MSVC-frontend clang branch, before `FetchContent_MakeAvailable`:
`/clang:-ffile-prefix-map=${CMAKE_SOURCE_DIR}=.`, `/clang:-ffile-compilation-dir=.`,
`/clang:-gno-codeview-command-line`. `add_compile_options` rather than `strat_configure_target`, so
spdlog and Catch2 objects are path-independent too (they would otherwise be the cache's permanent
misses). The build tree lives under the source tree (`build/<preset>`), so one map covers sources,
generated files and the private `_deps` build outputs. Dependency *sources* come from the shared
source cache outside the tree (`cmake/DependencySources.cmake`); that location is the same for every
worktree, so it needs no map.

D1 makes the engine and test-source objects path-independent; D3 removes the test literal and D4
the Catch2 timestamps. Together, under equal build layout, toolchain pin and dependency-source
location, every object except the engine's ThinLTO bitcode is identical across trees.

Unconditional, not behind an option: the spike's `STRAT_SPIKE_PATHMAP` toggle has no use once the
flags are on, and a compile gate is a temporary state (feedback: end state is on or deleted).
Rejected: per-target flags in `strat_configure_target` (misses the dependencies).

Side effect: `__FILE__` becomes `./StratEngine/…`. Nothing in the tree uses `__FILE__` or
`std::source_location`; Catch2 and `assert` messages show the relative form.

### D2: Per-tree `/pdbsourcepath:${CMAKE_SOURCE_DIR}`

With `-ffile-compilation-dir=.`, lld-link resolves the PDB's relative source paths against the
build directory, giving paths that don't exist (#1140 B5). `/pdbsourcepath` re-roots them.

- **Chosen: the linking tree's own source dir.** PDB source paths point at real files, so the VS
  debugger and VSDiagnostics find sources with no setup. Cost: the Debug exe and its PDB differ
  between trees (the RSDS record's absolute PDB path, and the `/Brepro` GUID and timestamp derived
  from the PDB; the byte count depends on the path lengths).
- **Rejected: a fixed virtual root (`C:/strat`) plus `/pdbaltpath:%_PDB%` and a relative `/MAP`**
  (#1143 slice A). Makes the Debug link outputs identical across trees, but every debugging session
  then needs a source-path mapping or a `C:\strat` junction: a manual step on every machine and tree.

Why giving up Debug link identity costs nothing: sccache caches compiles, not links, so what a
shared cache needs is identical *objects*, which D1 alone delivers. The Release links pass no
`/debug`, so the shipping exe carries no PDB reference and stays identical across trees either way.
Slice 2's gate therefore compares Debug objects and Release exes; Debug exes and PDBs are out of its
scope by this decision.

### D3: Test data resolved against the test exe's directory

`STRAT_TESTS_DATA_DIR` becomes the path from the test exe's directory to `Tests/`, computed at
configure time with `file(RELATIVE_PATH …)` (`../../Tests` under a preset, `../Tests` for the Linux
`build/` layout). A test helper joins it to the running exe's directory (`GetModuleFileNameW` on
Windows, `/proc/self/exe` elsewhere). Two trees with the same build layout compile the same literal.

- **Rejected: search `Tests/<name>` upward from the working directory** (the spike). No platform code,
  but the answer depends on where the runner happens to stand: run from outside the tree it fails,
  or finds another tree's copy. The exe always lives in its own build tree.
- **Rejected: keep the absolute literal and exclude it from sharing.** No mechanism excludes one
  literal; this is exactly B2's wrong hit.

One consumer today (`EvalPawnCacheTests.cpp`); the helper sits beside it until a second one appears.

### D5: Coverage reads paths against the repo root

Under the coverage preset D1's driver flags also pass `-fcoverage-prefix-map=<tree>=.` and
`-fcoverage-compilation-dir=.`, so coverage file names become `StratChessTests\…` with no leading
separator. `Get-Coverage.ps1`'s `[\\/](_deps|StratChessTests)[\\/]` filter then lets the tests into
the engine totals, and HTML from the build dir finds no sources (codex review 1, reproduced on a
fixture). Adding `"-compilation-dir=$RepoRoot"` to the shared `$covArgs` re-roots every name, so
the existing filter and HTML work unchanged. Rejected: loosening the regex to match a leading
component — it fixes the totals but not the missing HTML sources. Rejected: excluding the coverage
preset from D1 — a second flag set to keep apart, for a build no cache shares.

### D4: `/Brepro` on Catch2 and Catch2WithMain

Catch2 is built outside `strat_configure_target`, so its objects carry a COFF timestamp and differ in
every build, cached or not (#1140 A5). Two `target_compile_options` lines after
`FetchContent_MakeAvailable`. Needed so slice 2 can compare every object without an exclusion list.
spdlog is header-only here and nlohmann_json has no sources, so Catch2 is the only one.

## Assumptions I cannot verify from the code

- **Clang 23 with D1 makes every object path-independent except ThinLTO `source_filename`.**
  Verified in #1143 row 7 (two worktrees, 0/179 Debug and 36/167 Release differences, all 36 bitcode
  objects). Re-checked by this PR's cross-tree build (Validation).
- **The VS debugger finds sources from a `/pdbsourcepath`-rooted PDB.** `llvm-pdbutil dump -files`
  showed absolute in-tree paths (#1140 B5); the GUI was not exercised. Same path shape as today's
  PDBs, so low risk. Not verified; would be settled by stepping into `Board.cpp` in VS on a Debug
  build.
- **The Release engine exe is unchanged by D1.** Release objects carry no CodeView; the flags should
  only touch debug info and `__FILE__`. Verified by hashing the exe against `origin/main`'s
  (Validation); if it differs, `Compare-SearchEquivalence` and a bench pass are required.

## Invariants

- A Debug object, and the Release engine and test exes, are byte-identical between two worktrees of
  the same commit at different path lengths.
- Debug PDB source paths point at files in the linking tree.
- The test suite finds `Tests/` from any working directory.
- The depfile override and `CheckNinjaDepsRules` are untouched.
- Coverage totals cover engine sources only, and the HTML report annotates them.

## Validation

Engine tier, full validation (`Get-ChangeTier.ps1` classes the test file as Engine).

- Fast tier green, Release and Debug, local and CI (Linux exercises the `/proc/self/exe` branch).
- Test exe run from `C:\` (outside the tree): the perft-FEN test passes.
- Release engine exe SHA-256 equal to `origin/main` `a21e2d84`'s, both built with
  `build.ps1 main -Publish` (an ordinary build embeds the commit hash, so it always differs). If
  equal, no equivalence or bench run is needed: same bytes. If not, `Compare-SearchEquivalence.ps1`
  with those two files as `-Before`/`-After`, then a bench pass.
- `Test-ReleaseReproducibility.ps1 -Mode Determinism` and `-Mode Cache` pass.
- One-off cross-tree check: a second worktree at a different path length, same commit, same layout,
  pin and dependency-source location, no launcher, Release and Debug, CMake probes excluded. Debug:
  all objects (Catch2's included), Catch2 libs identical. Release: both exes identical. Slice 2
  turns this into the script mode.
- `llvm-pdbutil dump -files` on the Debug engine PDB names `<tree>\StratEngine\…`.
- `Get-Coverage.ps1 -Html -Markdown` run from outside the checkout: no test or dependency rows in
  the totals, and an annotated engine source page exists. Exit status alone misses both failures.
- Windows CI goes cold (every compile line changes): Release and Debug keys on the first PR run,
  and again on main after merge, since a merge push cannot restore a PR's entries.

No Elo match: the shipping exe is expected byte-identical; if not, the equivalence gate decides.

## Cost

- **Size:** under 50 lines; `CMakeLists.txt`, `EvalPawnCacheTests.cpp`, `Scripts/Get-Coverage.ps1`,
  `Docs/Changelog.md`.
- **Blast radius:** Engine tier (full validation). Cold Windows CI caches on the PR and on main.
- **Review:** one code review.
- **Optional part:** D4, 4 lines. Without it slice 2 needs a Catch2 exclusion list.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1 flags, why directory-scoped, `__FILE__` side effect | `CMakeLists.txt` comment |
| D2 per-tree root; Debug link outputs out of cross-tree scope | `CMakeLists.txt` comment, `Docs/Changelog.md` |
| D3 exe-relative data dir, why not cwd | comment at the helper |
| D4 Catch2 `/Brepro` | `CMakeLists.txt` comment |
| D5 why coverage needs `-compilation-dir` | `Get-Coverage.ps1` comment |
| cross-tree check result | `Docs/Changelog.md`, PR body |
