# Absolute strength against Stockfish 19

Where full-strength StratChess (`UCI_LimitStrength` off) sits on Stockfish 19's `UCI_Elo` scale. The
instrument is `Scripts/Run-UciEloCalibration.ps1 -FullStrength` (one gauntlet against several
limited Stockfish levels) and `Scripts/fit_full_strength.py` (one rating over all games, intervals
from a bootstrap over openings). The file carries a table per run and no `Verdict`: a rating is a
position on a scale, not a decision about a change.

Read a rating with these limits:

- It is on SF19's scale, not a CCRL rating. SF's `UCI_Elo` was fitted in 2023 at 120+1; at 60+0.6 it
  likely plays below its label. The intervals are match sampling only and do not cover that.
- It depends on the opponents chosen: lopsided opponents pull it down. Compare two runs through the
  shift at shared opponents, never by subtracting their overall ratings.

**2026-12-31: the network became the default evaluation (#856).** Runs dated before then measured the classical
evaluation.

## 2026-12-31 -- candidate e37cbb23 (#856) (240 games)

| SF `UCI_Elo` | Games | Openings | W-D-L | Score | Elo | 95% CI | Depth median (p10-p90) | Missing comments |
|---|---|---|---|---|---|---|---|---|
| 2800 | 60 | 15 | 53-5-2 | 92.5% | 3236 | [3125, 3436] | 17 (15-20) | 0 |
| 3000 | 60 | 15 | 36-23-1 | 79.2% | 3232 | [3176, 3301] | 17 (15-20) | 0 |
| 3100 | 60 | 15 | 18-36-6 | 60.0% | 3170 | [3112, 3234] | 18 (15-20) | 0 |
| 3190 | 60 | 15 | 8-43-9 | 49.2% | 3184 | [3132, 3237] | 17 (15-20) | 0 |
| **all** | 240 | 30 | 115-107-18 | 70.2% | **3197** | [3166, 3226] | 17 (15-20) | 0 |

| Shift vs 2026-12-22 (3bcc16fa), same openings | Elo | 95% CI |
|---|---|---|
| SF 2800 | +354 | [+241, +532] |
| SF 3000 | +408 | [+332, +503] |
| **mean** | **+381** | [+296, +493] |

### Row detail

Why: the first rating with the network evaluation. The shift covers every engine change since 3bcc16fa, the
search changes included, so it is not the network's gain alone.

3190 is the highest level Stockfish's `UCI_Elo` offers, and StratChess scored level with it. A stronger
StratChess will need another instrument, since every opponent left would be weaker than it.

Conditions: 60+0.6, `Threads=1`, `Hash=64`, `SyzygyPath=none`, concurrency 8 on POMELO24, `openings-250.pgn`,
Stockfish `sf_19` (the same executable as the 2026-12-22 run). Candidate
`build/windows-clang-cl/StratChessEvolved.exe` at e37cbb23 (sha256 02007ff24a23…); its engine source is main at
35ccc863. 96.4 min. No time loss, illegal move, disconnect or stall.

The run repeats the 2026-12-22 opening order and seed. 3100 was added to the planned 2800, 3000 and 3190 so
that 2800 and 3000 fall in opponent slots that replay their own openings from that run. Pairs of opponents
share a set again (2800 with 3000, 3100 with 3190), so the run holds 30 distinct openings.

Reproduce with `fit_full_strength.py <logs/elo/calibration/20261231-141527-full> --baseline
<logs/elo/calibration/20261222-115346-full>` (local only).

## 2026-12-22 -- candidate 3bcc16fa (#1136) (240 games)

| SF `UCI_Elo` | Games | Openings | W-D-L | Score | Elo | 95% CI | Depth median (p10-p90) | Missing comments |
|---|---|---|---|---|---|---|---|---|
| 2400 | 60 | 15 | 51-1-8 | 85.8% | 2713 | [2623, 2858] | 17 (15-19) | 0 |
| 2600 | 60 | 15 | 40-8-12 | 73.3% | 2776 | [2708, 2860] | 17 (15-20) | 0 |
| 2800 | 60 | 15 | 28-18-14 | 61.7% | 2883 | [2806, 2961] | 17 (15-20) | 0 |
| 3000 | 60 | 15 | 3-26-31 | 26.7% | 2824 | [2768, 2873] | 17 (15-20) | 0 |
| **all** | 240 | 30 | 122-53-65 | 61.9% | **2816** | [2771, 2861] | 17 (15-20) | 0 |

| Shift vs 2026-11-20 (6c99376a), same openings | Elo | 95% CI |
|---|---|---|
| SF 2400 | +98 | [+9, +200] |
| SF 2800 | +165 | [+76, +274] |
| **mean** | **+132** | [+69, +206] |

### Row detail

Why: main gained a lot of search since 2026-11-20, but only self-play had measured it, and self-play
overstates gains against other engines. This run shows a clear gain against an outside opponent; its
interval is too wide to size the gain closely.

Conditions: 60+0.6, `Threads=1`, `Hash=64`, concurrency 8 on POMELO24, `openings-250.pgn`, Stockfish
`sf_19`. Candidate `build/windows-clang-cl/StratChessEvolved.exe` at 3bcc16fa (sha256 08357e13af14…);
its engine source is main at 1126bf45. 83 min. No time loss, illegal move, disconnect or stall.

The run repeats the scouting run's random opening order and seed. Fastchess deals openings by
opponent slot, so 2400 and 2800 replayed the scout's openings exactly, and 2600 and 3000 took the
openings of the saturated 1600 and 2000. Each opponent met only 15 distinct openings, two colour
pairs on each, and pairs of opponents share a set (2400 with 2600, 2800 with 3000), so the run holds
30 distinct openings; the intervals resample whole openings to account for it.

Reproduce with `fit_full_strength.py <logs/elo/calibration/20261222-115346-full> --baseline
<logs/elo/scout-20261120-165923>` (local only).

## 2026-11-20 -- candidate 6c99376a (#985 scouting) (240 games)

Refitted on 2026-12-22 with the method above; the original statement was "about 2600-2700".

| SF `UCI_Elo` | Games | Openings | W-D-L | Score | Elo | 95% CI | Depth median (p10-p90) | Missing comments |
|---|---|---|---|---|---|---|---|---|
| 1600 | 60 | 15 | 59-0-1 | 98.3% | 2308 | [2112, saturated] | 14 (13-16) | 0 |
| 2000 | 60 | 15 | 55-2-3 | 93.3% | 2458 | [2352, 2708] | 15 (13-17) | 0 |
| 2400 | 60 | 15 | 46-1-13 | 77.5% | 2615 | [2520, 2738] | 15 (13-17) | 0 |
| 2800 | 60 | 15 | 16-14-30 | 38.3% | 2717 | [2617, 2800] | 16 (14-20) | 0 |
| **all** | 240 | 30 | 176-17-47 | 76.9% | **2648** | [2568, 2728] | 15 (13-18) | 0 |
