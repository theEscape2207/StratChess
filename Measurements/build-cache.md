# Build cache

How much the local compiler cache saves a Windows build, measured on the dev machine with
`build.ps1`. Machine-relative and toolchain-relative: a row is only read against rows whose detail
names the same sccache and LLVM pins. **Uncached** is no launcher (`STRAT_NO_COMPILER_CACHE=1`). Not
a strength measurement, so no `Verdict`.

| Date | Commit | Scenario | Config | Uncached | Cached | Hits |
|---|---|---|---|---|---|---|
| 2026-12-21 | `77956c11` | B2: new worktree, cache filled by another tree at the same commit | Release | 50.9 s (46.5–57.5) | **20.7 s** (19.5–20.9) | 155/156 |
| 2026-12-21 | `77956c11` | B2: same | Debug | 42.7 s (40.4–47.2) | **19.2 s** (18.2–22.1) | 155/156 |
| 2026-12-21 | `77956c11` | B3: cache filled from `a21e2d84`'s engine sources (1 file differs) | both | — | — | 154/156 |
| 2026-12-21 | `77956c11` | B3: from `23620615` (3 files) | both | — | — | 151/156 |
| 2026-12-21 | `77956c11` | B3: from `50d67988` (9 files) | both | — | — | 138/156 |

## Row detail

### 2026-12-21 -- `77956c11`, `SCCACHE_BASEDIRS_GIT_ROOT=true` per build (#1140 slice 4)

sccache 0.22.0, LLVM 23.1.7, private cache and port, two detached worktrees at different path
lengths. Times are the wall clock of `build.ps1 all -Config <cfg>` from a deleted `build/`:
configure, server start, link and the ThinLTO link included, so they read higher than the
2026-12-21 probe's Ninja-only figures (#1140, "Probe results" comment) (~9.5 / ~7.9 s cached) while the saving is about the same:
**~30 s Release, ~24 s Debug per new worktree**. Median of 5 interleaved rounds (min–max), each
cached run against a fresh copy of the cache as tree A left it, quiet window 16:02–16:14 CET. B3
keeps HEAD's build configuration and checks out only the older engine sources in tree A, so it
measures source churn alone, each point built in both configurations with equal hits; older points (24–32 files) don't build under the current
configuration. The one B2 miss is `catch_main.cpp` (#1151).
