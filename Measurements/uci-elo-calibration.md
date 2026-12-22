# UCI_Elo calibration against Stockfish 19

What each `UCI_LimitStrength` level scores against Stockfish 19 at its own `UCI_LimitStrength`. The
instrument is `Scripts/Run-UciEloCalibration.ps1` (the gauntlet) and
`Scripts/fit_uci_elo_calibration.py` (the fit); the table in `StratEngine/StrengthLimit.cpp` takes
its anchors from the run it names. Like the move-quality ledgers, this file carries a table per run
and no `Verdict`: a calibration is a scale, not a decision about a change.

A label reads "scores 50% against SF19 set to this `UCI_Elo`, both at the run's TC on the run's
machine": parity with weakened SF19, not a CCRL rating. SF19's `UCI_Elo` was fitted in 2023 at
120+1 and is not refitted per release; at a shorter TC it likely plays below its label. Intervals
are match sampling only and do not cover that drift.

## 2026-12-20 -- candidate caf3ceed (#1133) (900 games, levels 10-19 only)

| Level | `UCI_Elo` set | Played | Pick depth | SF `UCI_Elo` (stage 1/2) | W-D-L | Score | **Elo** | 95% CI | Next - this, 95% CI | Depth median (p10-p90) | Reached pick depth | Mate-scored moves | Missing comments |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 10 | 1767 | 10.0047 | 11 | 1767/1720 | 154-18-128 | 54.3% | **1760** | [1724, 1798] | [+333, +437] | 11 (11-11) | 100% | 207 | 0 |
| 14 | 2126 | 14.0014 | 15 | 2126/2160 | 132-28-140 | 48.7% | **2144** | [2105, 2183] | [+185, +286] | 13 (12-15) | 16%, clock-bound | 240 | 0 |
| 19 | 2355 | 19.0000 | 20 | 2355/2360 | 142-34-124 | 53.0% | **2380** | [2343, 2415] | - | 13 (12-15) | 2%, clock-bound | 223 | 0 |

### Row detail

Why: main gained a lot of search since 3af9bbe2 (#1018's checkpoint, +185 in self-play at 10+0.1),
and #1132 turned ProbCut off under `UCI_LimitStrength`. The clock-bound levels were expected to sit
well above their labels. They don't: all three estimates fall inside the 2026-11-22 intervals
(-7, +17, +25). That means no detectable shift, not no shift: the 95% interval on each shift is
about ±55, so a rise of around +50 at level 19 is not ruled out. Level 14's median depth rose from 12 to 13, and level 19's stayed at 13.

Conditions as on 2026-11-22: 60+0.6, `Threads=1`, `Hash=64`, default `MultiPV`, concurrency 8 on
POMELO24, `openings-large.pgn`, Stockfish `sf_19`. Candidate
`build/windows-clang-cl/StratChessEvolved.exe` at caf3ceed (sha256 03cbd9f01296…). Its engine
source is main at 541476c1, with #1132 included; caf3ceed only adds the fit's `--keep`. Levels were
reached through the shipped table (`UCI_Elo` 1767/2126/2355). Stage 1: 60 games a level at the
level's own label (openings 1-30, 61 min). Stage 2: 240 games at the stage-1 estimate rounded to 10
(openings 31-150, 219 min). One stage-2 attempt (level 14) was killed partway through by the
driving session's own shell timeout: no engine fault, no `run.json`, set aside, and the pair rerun
clean. No attempt had a time loss, illegal move, disconnect or stall.

Splice: levels 0, 2, 4 and 7 keep their 2026-11-22 anchors. They play to a fixed depth, so the clock
can't move them, eval is unchanged since 3af9bbe2, and #1132's fixed-depth screen found today's
limited search within noise of the calibration-time one. The direct check is level 10 in this run:
it also plays to a fixed depth (100% of moves reached pick depth 11), and it moved -7, inside its
old interval. The fit gates (G1-G4) pass on the spliced
table. Reproduce with `fit_uci_elo_calibration.py <the 6 attempt dirs> --levels 10,14,19 --keep
907:0,1103:2.00390625,1315:4.0078125,1535:7.00625 --table 907:0,1103:2.00390625,1315:4.0078125,1535:7.00625,1767:10.0046875,2127:14.0125,2355:19`.

## 2026-11-22 -- candidate 3af9bbe2 (#985) (2100 games)

| Level | `UCI_Elo` set | Played | Pick depth | SF `UCI_Elo` (stage 1/2) | W-D-L | Score | **Elo** | 95% CI | Next - this, 95% CI | Depth median (p10-p90) | Reached pick depth | Mate-scored moves | Missing comments |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 0 | 1320 | 0.0000 | 1 | 1320/1320 | 25-1-274 | 8.5% | **907** | [826, 971] | [+115, +286] | 1 (1-1) | 100% | 65 | 0 |
| 2 | 1455 | 2.0039 | 3 | 1455/1320 | 60-1-239 | 20.2% | **1103** | [1049, 1149] | [+153, +274] | 3 (3-3) | 100% | 181 | 0 |
| 4 | 1590 | 4.0078 | 5 | 1590/1320 | 126-5-169 | 42.8% | **1315** | [1271, 1357] | [+167, +276] | 5 (5-5) | 100% | 252 | 0 |
| 7 | 1792 | 7.0063 | 8 | 1792/1430 | 164-5-131 | 55.5% | **1535** | [1498, 1574] | [+172, +290] | 8 (8-8) | 100% | 304 | 0 |
| 10 | 1994 | 10.0047 | 11 | 1994/1820 | 111-7-182 | 38.2% | **1767** | [1726, 1808] | [+307, +415] | 11 (11-11) | 98% | 329 | 0 |
| 14 | 2264 | 14.0125 | 15 | 2264/2150 | 121-20-159 | 43.7% | **2127** | [2090, 2165] | [+175, +281] | 12 (11-15) | 15%, clock-bound | 277 | 0 |
| 19 | 2600 | 19.0000 | 20 | 2600/2410 | 96-34-170 | 37.7% | **2355** | [2317, 2391] | - | 13 (11-15) | 2%, clock-bound | 290 | 0 |

### Row detail

Conditions: 60+0.6 on both sides, `Threads=1`, `Hash=64`, StratChess at the default `MultiPV`;
concurrency 8 on the 12-core dev machine (POMELO24); fastchess v1.8.2-alpha with Run-EloMatch's
adjudication; `openings-large.pgn` sequential, colour-swapped pairs. Candidate
`build/windows-clang-cl/StratChessEvolved.exe` at 3af9bbe2 (sha256 551353954549…), engine source
identical to the merged option slice (PR #992); Stockfish `sf_19`. Each level reached through
`UCI_Elo = ceil(provisional inverse(L))` under the old 1320..2600 linear table. Stage 1: 60 games a
level against SF at the level's own label (openings 1-30, 108 min); stage 2: 240 games against SF at
the stage-1 estimate rounded to 10, clamped to SF's 1320 floor (openings 31-150, 397 min). Smoke
attempt before stage 1: 20 games at level 0, every StratChess move at depth 1, so the options
reached the engine; its 363 "bestmove does not match PV" warnings were all Stockfish's own weakened
pick, none StratChess's. No attempt had a time loss, illegal move, disconnect or stall; none discarded.

Fit: per-level fractional-Bernoulli MLE over both stages, SF's `UCI_Elo` taken as exact; 95%
percentile intervals from 10 000 opening-pair resamples (seed 985), stratified by stage and shared
across levels, so the difference intervals carry the shared openings. No pooling: every adjacent
difference excludes zero, so the table is the rounded estimates with the levels played. Reproduce
with `fit_uci_elo_calibration.py <the 14 attempt dirs> --accept-floor --table 1320:0,2600:19`.

The floor is extrapolated. Level 0 scored 8.5% against SF's 1320 floor in both stages, below the
10% the fit requires of an extrapolated floor. Levels 0, 2 and 4 played stage 2 against the clamped
1320; 0 and 2, scoring far from 50% there, miss the fit's ±50 precision gate. The owner accepted both on 2026-11-22 (`--accept-floor`);
extending the scale below level 0 stays a separate decision.

Levels 14 and 19 are clock-bound at 60+0.6 here: median depth 12-13 against pick depths 15 and 20.
Between them the median depth rises only from 12 to 13, so their +175..+281 gap comes mainly from the
pick rather than the search, and a faster or slower clock or
machine moves the top of the scale. Level 19 at 2355 is the scale's top, not full strength: the 2026-11-20 scouting bracketed uncapped play at about 2600-2700 on this scale
(newer runs: [`absolute-strength.md`](absolute-strength.md)).
