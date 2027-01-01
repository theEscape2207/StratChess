# Dependency Handling

The engine has four external dependencies: spdlog, nlohmann/json and Catch2, which CMake fetches, and
[Fathom](#fathom), which is vendored. **Adding another needs the project owner's approval**
(`CLAUDE.md`). This file covers keeping them current, the
[Windows toolchain](#the-windows-toolchain) pin, and the [Python packages](#python-packages) the
scripts use. The [evaluation network](#the-evaluation-network) is third-party data compiled into the engine.

## Where they are pinned

`CMakeLists.txt` fetches the first three with `FetchContent` at an exact `GIT_TAG`, deliberately without
`FIND_PACKAGE_ARGS`. A system or vcpkg copy at another version would otherwise satisfy the pin
silently. The comments around those declarations explain each consumption setting.

The **Dependency releases** workflow (`.github/workflows/dependency-releases.yml`) checks these
three pins and the strength lab's fastchess pin every Monday at 07:37 UTC. Dependabot
(`.github/dependabot.yml`) separately bumps workflow actions and `requirements.txt`; it cannot
read `FetchContent` pins.
To check for library releases by hand:

```bash
for r in gabime/spdlog nlohmann/json catchorg/Catch2; do
  gh release view -R $r --json tagName,publishedAt -q '"\(.tagName) \(.publishedAt)"' </dev/null
done
```

Read the release notes for every version you skip, not only the newest one.

## Automated release checks

The checker reads the three library pins from `CMakeLists.txt` and `FASTCHESS_VERSION` from
`.github/workflows/strength.yml`. It compares versions numerically across published GitHub
releases, ignoring drafts and library prereleases. fastchess's normal releases use `-alpha`
tags, so its established alpha channel is included along with final releases. Tags without a
release are not checked. This checks the committed fastchess pin, not the locally installed tool.

Newer releases create one **Dependency releases available** issue with `dependencies`,
`category:build-tooling`, `category:test` and `ready-for-human` labels. The lookup filters by
`dependencies` across open and closed issues, then checks a hidden body marker. Keep that label and
marker intact; the issue title and other labels may be changed. Later runs compare the dependency
rows, ignoring line endings, surrounding whitespace
and prose edits; they add no weekly comments or timestamps. When everything is current, no issue
is created, and an existing open report is updated
to say so. Close the issue when addressed or deferred. An unchanged closed report stays closed;
different findings with pending updates reopen the same issue. Put discussion in comments because
the generated body is replaced. Duplicate marked issues fail the check rather than creating more.

Every dependency lookup must succeed before the checker can write an issue. API errors, missing
pins and feeds without an eligible release fail the workflow, leaving the report alone. The run summary
contains the current report. Updates remain manual and follow the validation below; fastchess
updates follow [Measurements/README.md](../Measurements/README.md), including output-parser checks.

Run **Dependency releases → Run workflow** on `main`, or use:

```bash
gh workflow run dependency-releases.yml --ref main
```

For a read-only local preview, with Python 3 and authenticated `gh` on PATH:

```bash
python .github/scripts/check_dependency_releases.py --repo theEscape2207/StratChess
python .github/scripts/test_dependency_releases.py --self-test
```

The workflow uses only `contents: read` and `issues: write` from `GITHUB_TOKEN`; it needs no
additional secret or service. Publication runs only on this repository's `main` branch, including
manual dispatches. GitHub can delay schedules and disables scheduled workflows in public
repositories after 60 days without activity; re-enable it in Actions if that happens.

## Bumping a version

1. Build the current pin from the task branch before copying a baseline; an existing executable
   may be from another revision. For Catch2, use the capture commands below and record the fast
   tier's test-case and assertion counts.
2. Change the `GIT_TAG` in `CMakeLists.txt`. The first configure afterwards clones the new tag into
   its own `<name>-<tag>` directory of the shared source cache, so it needs network once; other
   worktrees still on the old pin keep using the old directory
   ([`Workflow.md` → Dependency cache](Workflow.md#dependency-cache)).
3. Change the CI cache keys. The `dep-sources-` keys spell every version literally, across
   `build-and-test.yml`, `nightly.yml` and `strength.yml`. Caches are immutable: under an unchanged
   key every job clones the new tag and nothing saves it. Find every occurrence with
   `rg -n 'catch2-v' .github/workflows` and check that the old tag is gone.
4. Run `build.ps1 all`.
5. Validate according to what the dependency reaches (next section).
6. Add a `Docs/Changelog.md` entry that names the versions and the evidence. This is a Build-tier
   PR. Use skill `open-pull-request`; `New-PullRequest.ps1` runs the Build-tier gates before
   pushing. Confirm the required `build-and-test-result` check is green before merge.

## What a bump must prove

**Catch2 links only `StratChessTests`.** Compare the baseline `StratChessEvolved.exe` byte for byte
with the one built afterwards. Release builds are reproducible, so the two must be identical. That
proves more than a search-equivalence or nps run could. Then run the fast tier and compare its
test-case and assertion counts. Investigate any difference: fewer test cases can mean lost
registration; assertion counts can also change with sections, generators or runtime-dependent
paths. Do not accept a green exit alone as evidence that the same tests ran.

**spdlog and nlohmann/json compile inside the engine's own translation units**, so a bump can change
the engine binary. Run `Compare-SearchEquivalence.ps1` and a bench pass (skill `measure-strength`),
and build on Linux/GCC: spdlog bundles `{fmt}`, and a `{fmt}` major-version jump is where the real
risk sits.

### Catch2 capture and verification

Run these PowerShell commands from the repository root, **before editing the pin**. Keep the
compiler, configuration, source revision and test filter the same on both sides. Stop if a build
or test command fails. `build/dependency-update/` is ignored and keeps the baseline in this
worktree.

```powershell
$repo = (Get-Location).Path
pwsh -ExecutionPolicy Bypass -File "$repo/build.ps1" all
if ($LASTEXITCODE -ne 0) { throw 'Baseline build failed' }
New-Item -ItemType Directory -Force build/dependency-update | Out-Null
Copy-Item build/windows-clang-cl/StratChessEvolved.exe build/dependency-update/engine-before.exe
pwsh -ExecutionPolicy Bypass -File "$repo/Scripts/Run-Tests.ps1" |
    Tee-Object build/dependency-update/tests-before.txt
if ($LASTEXITCODE -ne 0) { throw 'Baseline tests failed' }
```

After changing the pin and every dependency cache key, rebuild and verify the version actually
consumed. Read the source path from the build's cache rather than assuming a shared-cache location;
a tree configured without `STRAT_DEPS_SOURCE_CACHE` fetches into its own `_deps`. Replace `<new-tag>` with the intended tag.

```powershell
$expectedTag = '<new-tag>'
pwsh -ExecutionPolicy Bypass -File "$repo/build.ps1" all
if ($LASTEXITCODE -ne 0) { throw 'Updated build failed' }
$catchSource = ((Select-String -Path build/windows-clang-cl/CMakeCache.txt `
    -Pattern '^Catch2_SOURCE_DIR:STATIC=').Line -split '=', 2)[1]
$resolvedTag = git -C "$catchSource" describe --tags --exact-match
if ($LASTEXITCODE -ne 0 -or $resolvedTag -ne $expectedTag) { throw 'Unexpected Catch2 checkout' }
# The test runner's help must report the same version.
& ./build/windows-clang-cl/StratChessTests.exe --help
pwsh -ExecutionPolicy Bypass -File "$repo/Scripts/Run-Tests.ps1" |
    Tee-Object build/dependency-update/tests-after.txt
if ($LASTEXITCODE -ne 0) { throw 'Updated tests failed' }
$before = (Get-FileHash build/dependency-update/engine-before.exe -Algorithm SHA256).Hash
$after = (Get-FileHash build/windows-clang-cl/StratChessEvolved.exe -Algorithm SHA256).Hash
if ($before -ne $after) { throw 'Catch2-only update changed the engine binary' }
Select-String -Path build/dependency-update/tests-*.txt -Pattern 'All tests passed'
```

Record the resolved tag, test totals and identical engine hashes in the PR. A hash mismatch needs
investigation before claiming the engine is unchanged. Local Release checks cover unity batches
and warning handling; CI's Linux Debug and Windows Release and Debug builds cover the remaining
compatibility settings on the pull request. The ASan/UBSan and libstdc++ debug-mode build runs only in
Nightly's `sanitize-extended`, after merge — for a Catch2 bump, run it locally first
([`Workflow.md` → Reproducing a sanitizer finding](Workflow.md#reproducing-a-sanitizer-finding)).

## Fathom

`third_party/fathom/` holds unmodified copies of five source files and the licence from `jdart1/Fathom`
at commit `c9c6fef0dddc05d2e242c183acf5833149ab676d`. Upstream has no release to pin, so it is
copied rather than fetched, and **no workflow reports a newer commit**. `CMakeLists.txt` explains why it
is compiled as C++ and with which flags.

Bump it for a fix the engine needs:

1. Read the upstream commits since the pinned one. Copy the same six files over ours byte for byte
   (`.gitattributes` keeps their line endings) and put the new commit in `third_party/fathom/README.md` and above.
2. Re-check what `StratEngine/Syzygy.cpp` relies on: the rank constants, the 8-bit clock, how `tb_init`
   splits its path, that `TB_LARGEST` is 0 when it indexed nothing, the `TbMove` encoding, the five WDL results, and that `tb_probe_wdl` may run on several
   threads at once. On Windows, `StratEngine/FathomUtf8Paths.h` is force-included and replaces the `CreateFile`
   macro so that paths are UTF-8: check that `tbprobe.c` still opens every file through it, without `_UNICODE`.
3. Run the `[syzygy]` tests, `Scripts/check_syzygy_root.py` on the full 3-4-5 tables, and
   `Compare-SearchEquivalence.ps1`, which must be IDENTICAL: without tables nothing is probed. Build on
   Linux/GCC.

## The evaluation network

`StratEngine/nnue/semiotic-4515e89a.nnue` is the `semiotic` network by the author of Viridithas, unmodified:

- **Source:** `cosmobobak/viridithas-networks`, release `v86`. **Licence:** CC0, per that repository's README.
- **SHA-256:** `4515e89acef55ec36ddbb855b24feefd4f2fa26dfd891f35333571ee65230d66`, 21,285,952 bytes.
- **Layout:** the comment above `#embed` in `Nnue.cpp`, read from Viridithas' `network.rs` and `feature.rs` at `1214daba`.

It is committed as an ordinary file: loading it at runtime or downloading it at configure time adds ways to fail, and
Git LFS would ask every clone and CI job for another tool to save about 10 MB compressed.

`Nnue.cpp` compiles it in with `#embed`. **Never edit or replace a network file under its name**: with a
compiler cache in front of clang-cl the build does not record `#embed` as a dependency, so nothing rebuilds and the
old network stays in the binary. The name carries the first eight digits of the hash, and a new network is a new file:

1. Add the new file under its own name, remove the old one, and change the `#embed` line in `Nnue.cpp`.
2. Run the `[nnue]` tests. The weight bounds must hold, or `forward()` overflows; the known scores are the old network's
   and need replacing from a separate reading of the new file.
3. A different layout, activation, quantisation or bucket map needs new inference code, not just a new file.
4. Refit `NnueScale` and measure strength (skill `measure-strength`).

## The Windows toolchain

`Scripts/LlvmToolchain.psd1` pins the LLVM release every Windows build compiles with, and the
`zstd.exe` that unpacks it; both were approved by the owner on 2026-12-20 (#1143). How the pin is
installed and enforced: [`Workflow.md` → Pinned LLVM toolchain](Workflow.md#pinned-llvm-toolchain).
The Dependency releases workflow does not check it: **bumps are deliberate**, made for a fix or a
feature the build needs, never to stay current.

A bump is one Build-tier PR that edits the manifest: `Version`, `Archive`, `Url`, `Sha256`, the
`ZstdWindowLog` read from the new archive's first frame header, and the `lib/clang/<major>` members.
The installer puts the new version beside the old one. It must prove:

1. Release and Debug pass the full suite, `[slow]` included (`build.ps1 extended-tests`, both
   configurations).
2. `Compare-SearchEquivalence.ps1 -BaselineRef origin/main` is IDENTICAL on the built-in set at depth
   12 and on `Tests/profile-screen.fen` at depth 13. The baseline builds with its own manifest, so this
   compares the old pin with the new one.
3. `Compare-Bench.ps1` shows no slowdown, in a quiet window (skill `measure-strength`).
4. `Test-ReleaseReproducibility.ps1` passes in both modes.
5. CI is green, which includes the alignment and inlined-atomics checks.

A search-identical bump keeps `elo-reference-v2` as the reference; one that is not reopens that
question (`Measurements/README.md` → The two anchors). Add a Changelog entry naming the versions and
the evidence.

### sccache

`Scripts/SccacheToolchain.psd1` pins the sccache that `build.ps1` puts in front of clang-cl,
approved by the owner on 2026-12-21 (#1140). It caches compiles and never changes what they
produce, so a bump needs less proof than an LLVM one: edit `Version`, `Url`, `Sha256` and
`Exe`, then show that `Test-ReleaseReproducibility.ps1 -Mode Cache` passes and PR #521's
header edit → revert → edit sequence still rebuilds every includer. `build.ps1` stops a server
left over from the old version by itself. Read the release notes for changes to
`mozilla/sccache#3155`, the bug the depfile override works around
([`Workflow.md` → Compiler cache](Workflow.md#compiler-cache)). The pin is temporary: once winget
ships 0.23 or later, it moves to a winget install that keeps up with upstream (outside #1140).

## Python packages

`requirements.txt` pins what the Python scripts import; `nightly.yml` and local installs both use
it. Dependabot opens the bump, but **no pull request job runs the Python fixture suite**, so a green
PR says nothing about the new version. Before merging, check out the PR's branch and run from the
repository root, in a fresh venv:

```powershell
python -m venv build/py-bump
build/py-bump/Scripts/python -m pip install -r requirements.txt
build/py-bump/Scripts/python -m unittest discover -s Scripts -p "test_*.py"
```

With the same venv Python, also run `--self-test` on the changed package's importers that have one
(`git grep -l "import chess" -- "*.py"`). After the merge, update the local install and check the
next Nightly.

Pin `chess`, never the old `python-chess` package: that is a wrapper requiring `chess<2`, and it
blocks every later release. Where it is installed, `python -m pip uninstall python-chess` first.

## Tripwires per dependency

Each consumption setting is explained in a comment at its place in `CMakeLists.txt`. These are the
ones a new version can break:

- **Catch2 unity batches.** A name collision between files in one unit is a compile error. Lower
  `UNITY_BUILD_BATCH_SIZE`.
- **Catch2 SYSTEM includes.** They are copied from the `Catch2` target. If a new version declares
  its include directories on another target, warnings in its headers break the `/WX` build.
- **Catch2 sanitizer and libstdc++-debug settings.** They are applied to `Catch2` by name.
  Nightly's `sanitize-extended` shows whether they still apply, or a local run of it before merge.
- **Catch2 `main()`.** `StratChessTests/StratChessTests.cpp` copies `catch_main.cpp`, including its
  internal `catch_leak_detector.hpp`. Diff the new `catch_main.cpp` against it.
- **Catch2 reporter/listener callbacks.** `StratChessTests/StratChessTests.cpp` registers
  `QuietConsoleLogListener`. Check reporter API changes and deprecations; exceptions must not
  escape callbacks (reporter constructors may throw).
- **spdlog and nlohmann/json system-include options** (`SPDLOG_SYSTEM_INCLUDES`,
  `JSON_SystemInclude`). If an option is renamed, the old name does nothing without any message.
