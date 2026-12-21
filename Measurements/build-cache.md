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
| 2026-12-21 | `a580f058` | A2: cold cache, no hits (#1157) | Release | 45.2 s (44.5–45.9) | 55.5 s (53.8–56.8) | 0/155 |
| 2026-12-21 | `a580f058` | A2: same | Debug | 38.0 s (36.3–38.4) | 48.3 s (48.2–49.2) | 0/155 |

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

### 2026-12-21 -- `a580f058`, cold-cache overhead (#1157)

sccache 0.22.0, LLVM 23.1.7, `build.ps1 all` from a deleted build tree, each cached run against an
empty private cache on its own port with the server restarted. Median of 5 interleaved rounds
(min–max), quiet window 17:11–17:37 CET. Both configurations pay the same ~10 s, +23% Release and
+27% Debug. **Where it goes:** summed object-edge time rises 896 → 1143 s Release and 730 → 984 s
Debug, while sccache's own compile time (924 s Release) matches the uncached edges and its cache
writes total 0.3 s. Alone, one TU's preprocessing pass takes 0.31–0.36 s and a cold sccache
compile adds 0.39–0.52 s (PlayerFactory, SearchControl, Eval; median of 3). `SCCACHE_DIRECT=false`
(3 rounds, Release) saves ~1 s and ~30 s of edge time; it is ruled out by #1140 A4.
