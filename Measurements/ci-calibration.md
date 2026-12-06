# Linux CI — instrument calibration

Produced by `.github/workflows/strength.yml`. **Nothing here is a strength measurement of
anything** — these rows measure the instrument, which is why they sit apart from the two ledgers
that carry results.

**Calibrated 2026-08-05.** Both required runs passed, so results from this instrument may now be
recorded and read. Why its rows are never comparable with the local ledger: [`README.md`](README.md).

| Date | Candidate | Reference | Games | TC | Elo +/- err | Verdict |
|---|---|---|---|---|---|---|
| 2026-08-05 | c2a9f78 | c2a9f78 (same commit) | 200 | 10+0.1 vs **5+0.1** | 75.88 +/- 42.56 | calibration |
| 2026-08-05 | c2a9f78 | c2a9f78 (same commit) | 1000 | 10+0.1 | -3.47 +/- 18.21 | calibration |
| 2026-08-06 | 0e0fc94 | 0e0fc94 (same commit) | 20000 | 10+0.1 | **-2.17 +/- 4.18** | calibration |
| 2026-08-06 | c52d1a6 | c52d1a6 (same commit) | 19980 | 10+0.1 | **-1.51 +/- 4.15** | calibration |
| 2026-10-01 | 05fc0d5 | 7f72225 (same engine source) | 28400 | 10+0.1 | **+0.38 +/- 2.95** | calibration |
| 2026-11-04 | ec7e83c, ordinary path (#956; run `41836943865`) | ec7e83c (same commit) | 432 | 10+0.1 | -16.90 +/- 23.63 | calibration |
| 2026-11-04 | 7e528b6, forced runner loss (#956; run `41837456562`, shard 1 replayed) | 7e528b6 (same commit) | 432 | 10+0.1 | +10.46 +/- 23.87 | calibration |
| 2026-12-05 | f8f60d3 (#1019; run `47581234102`) | f8f60d3 (same commit) | 6660 | **15+0.15** vs 10+0.1 | **+83.31 +/- 6.12** | calibration |

## Row detail

Same order as the table above. A row with nothing to add beyond its verdict has no section here.

### 2026-08-05 — c2a9f78 (200 games)

**Known-sign control — PASS.** 100W/57L/43D (60.75%), LOS 99.99%, DrawRatio 31.00%, PairsRatio 2.29, Ptnml(0-2) [7, 14, 31, 25, 23]. Same binary both sides; the reference gets half the base time and the same increment. The interval [+33, +118] excludes zero, so the harness demonstrably detects a real strength difference — which is all this run claims. It does **not** measure what a 2x time handicap is worth, since there is no independent expectation to compare against. The base is halved and the increment left alone deliberately: at 5+0.05 the engine forfeits on `compute_budget()`'s 100 ms floor (#204), which would test the time manager rather than the harness. **Zero time losses**

### 2026-08-05 — c2a9f78 (1000 games)

**Null test — PASS.** 388W/398L/214D (49.50%), nElo -4.11 +/- 21.53, Ptnml(0-2) [71, 83, 197, 83, 66], 162 min at concurrency 3. Identical commit and identical time control on both sides, so the true difference is zero by construction; the interval [-21.7, +14.7] contains it comfortably. Zero measurable bias in the CI instrument, matching what the local instrument showed at the same game count (-1.4 Elo pooled, 2026-07-03). **Zero time losses**, which also establishes that a shared 4-vCPU runner holds 10+0.1 at concurrency 3 — the open question #204 raised

### 2026-08-06 — 0e0fc94 (20000 games)

**Sharded null test — PASS. Calibrates the 20-way instrument; carries no strength information.** 20 shards x 500 pairs, pooled Ptnml(0-2) [1495, 1665, 3754, 1642, 1444], score 49.69%, 2 h 47 min wall-clock. Identical commit and time control on both sides, so the true difference is zero by construction and [-6.35, +2.01] contains it. **Agrees with the single-job row above** (-3.47 +/- 18.21), which is the check that matters: sharding did not introduce bias. Resolution **±4.18** against ±18 single-job and ±26 locally — the first interval this project has had that can resolve a single-digit eval term. Shard slices verified disjoint (20 opening positions, 20 unique). Error bar pooled **pentanomially over pairs**, not per-game; see `.github/scripts/pool_pentanomial.py`. **Zero time losses** across all 20 shards, at concurrency 3 per shard

### 2026-08-06 — c52d1a6 (19980 games)

**Shard-count experiment (#217 Experiment A) — PASS. Measures the instrument, not the engine.** 18 shards x 555 pairs, pooled Ptnml(0-2) [1461, 1649, 3828, 1620, 1432], score 49.78%, 3 h 04 min wall-clock. Run to decide whether dropping from 20 shards to 18 costs anything, since 20 consumes the entire 20-job concurrency allowance and blocks every other PR's required check for the duration. **The interval is the result: ±4.15 against the 20-shard row's ±4.18.** At ~10,000 pairs a spread estimate is itself known to about ±0.03, so a 0.03 difference is one standard error — the two are indistinguishable, and the split costs no resolution. Point estimate contains the guaranteed zero, [-5.66, +2.64]. **Cost is 17 minutes** (3 h 04 against 2 h 47), matching the estimate in #217. **Zero time losses** across all 18 shards at concurrency 3. Shard slices verified disjoint (18 opening positions, 18 unique). Comparable with the row above: shard count changes how many runners are used, not the CPU each engine gets, so the effective time control is unchanged — unlike a change to per-shard concurrency, which would not be comparable. Measured while an unrelated Build-tier PR ran on the two freed slots: its first job started 5 s after dispatch and the run finished in 10 min against a 4.5-5 min uncontended baseline, i.e. a delay rather than a block

### 2026-10-01 — 05fc0d5 (28400 games)

**Toolchain-change null test (#476) — PASS. First row on GCC 15 / `ubuntu-26.04`; every row above is GCC 13 / `ubuntu-24.04`.** 20 shards x 710 pairs, pooled Ptnml(0-2) [1095, 3157, 5699, 3120, 1129], score 50.05%, 4 h 03 min wall-clock (shards 235-240 min). The candidate only moves the lab's runners and docs, so both sides build the same engine source and the true difference is zero by construction; [-2.57, +3.33] contains it. Resolution matches the 24.04 instrument as it stood just before (run 36599205249: ±3.60 at 19,980 games, ±3.03 scaled to this count); the wider August rows predate the current setup. Shard slices verified disjoint (20 opening positions, 20 unique). **Zero time losses**: every shard's fatal-pattern check passed. Run 36782774432

### 2026-11-04 — ec7e83c, ordinary path (#956) (432 games)

Ptnml [17, 58, 84, 43, 14]. 6 shards x 36 pairs on the repair PR's head. `repair-plan` and `repair` were skipped and the batch pooled as before, so the moved play script works on a real runner.

### 2026-11-04 — 7e528b6, forced runner loss (#956) (432 games)

Ptnml [13, 51, 80, 54, 18]. A temporary commit, never merged, ran `sudo -n poweroff -f` on shard 1's runner 3 min in, which produced GitHub's real annotation. GitHub took about 45 min to declare the runner lost, ending the job at 14:24:56; the planner found the annotation 3 s after that, with the job token, as the last job to finish. 6 replay jobs of 6 pairs took about 2.5 min, and the assembled shard passed verify and pool as 1 of 6 shards.

### 2026-12-05 — f8f60d3, 1.5x clock (#1019) (6660 games)

**Time-odds point — what 1.5x clock is worth at this TC.** Ptnml(0-2) [79, 431, 1179, 1126, 515], score 61.76%, interval [+77.19, +89.43]; 18 of 18 shards favour the longer clock. 18 shards x 185 pairs, 1 h 16 min wall-clock. Base and increment both scaled, unlike the 2026-08-05 known-sign row, which halved only the base and so is no slope point. Read log-linearly: **≈ 142 Elo per doubling, ≈ 2 Elo per 1% of time** — a prior for converting an nps gain, not a substitute for a same-clock run. **Zero time losses**: 4479 adjudicated and 2181 normal terminations
