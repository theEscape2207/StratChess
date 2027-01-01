# Lab depth

Mean search depth each side of a CI strength-lab run reached, read from the PGN move comments
(`{score/depth time}`) by `Scripts/compare_lab_depth.py`. The PGNs are kept in
`StratChessSupport\StrengthLabPgn\<date>_strength-<run>`.

**Δ is the instrument; the means are context.** Δ pairs the candidate's and the reference's own
move k from the same opening, same colour, and its 95% interval clusters by opening pair. Mean depth
across runs measures the search's shape as much as its speed: the same reference (`719af11`) read
12.01 and 12.14 in consecutive runs, so a cross-run difference under about 0.15 plies is noise.
Δ reads as speed only when the change keeps the tree: an eval change with no speed effect read
+0.02 (run 36495197163), and a change that reshapes the tree moves Δ for that reason alone. The
Elo of each run is in [`ci-per-change.md`](ci-per-change.md).

10+0.1 and `Threads=1` unless the row says otherwise. Runs before 2026-10-06 built with GCC 13 on
`ubuntu-24.04`, later ones with GCC 15 on `ubuntu-26.04` (#476).

**Effective branching factor, for the script's speed conversion:** 1.88 on #776's tree (depths 11-16),
1.57 on f91eb7e1, after #1195 (depths 13-17, 200 openings from each of runs 52014219446 and
52109856632: 1.58 and 1.56; the old 11-16 window reads 1.61).

**A row is for a change that reached `main`.** Take the gating run of a merged change whose diff
alters `StratEngine/` search or evaluation (head SHA an ancestor of `origin/main`:
`git merge-base --is-ancestor <sha> origin/main`). Screens, docs, test and script commits (Δ ≈ 0)
and rejected variants get none, unless the run shows something worth keeping, as the unmerged #848
pair below does. Every successful run's PGNs are copied regardless (#791), so a row can be added
later.

| Run date | Run | Candidate | Reference | Games | Cand. mean | Ref. mean | Δ [95%] |
|---|---|---|---|---|---|---|---|
| 2026-08-07 | 31191858114 | 95300b4, mobility (#98, #113) | fc5d4bd | 19980 | 10.12 | 10.27 | −0.127 [−0.130, −0.123] |
| 2026-08-09 | 31311549549 | a6bd461, passed and backwards pawns, retuned (#116) | eb8fcb9 | 19980 | 10.12 | 10.16 | −0.059 [−0.062, −0.056] |
| 2026-08-27 | 33125469689 | a7a49d4, SEE pruning in quiescence (#86) | 643dcd0 | 19980 | 11.73 | 11.51 | +0.304 [+0.300, +0.308] |
| 2026-08-28 | 33215162562 | ff5d2f5, LMR depth clamp keeps one ply (#363) | be5ca11 | 19980 | 11.60 | 11.67 | −0.081 [−0.085, −0.078] |
| 2026-08-31 | 33429454765 | e792a81, drawish-ending scaling (#128) | b3ab55a | 19980 | 11.65 | 11.67 | −0.011 [−0.014, −0.008] |
| 2026-09-01 | 33568346899 | 0e5e9c3, KR vs KR scaled (#436) | 8fd70c3 | 19980 | 11.69 | 11.68 | +0.003 [−0.000, +0.006] |
| 2026-09-03 | 33708253431 | 62c12eb, king safety (#97 PRs 1-3) | e0eb564, the series' fork point | 19980 | 11.40 | 11.47 | −0.068 [−0.071, −0.064] |
| 2026-09-03 | 33752507529 | 40d62b1, middlegame king PST flattened (#97 PR 4) | 0eb981a | 19980 | 11.60 | 11.59 | +0.006 [+0.003, +0.009] |
| 2026-09-05 | 33989392373 | 86877f7, minor-piece outposts (#112) | 9708c65 | 19980 | 11.53 | 11.54 | −0.017 [−0.020, −0.014] |
| 2026-09-08 | 34288048348 | d51803a, reverse futility pruning on (#87) | 12d5e19 | 19980 | 12.05 | 11.54 | +0.652 [+0.648, +0.656] |
| 2026-09-11 | 34596140552 | 91de4e7, depth-1 frontier futility (#504) | 0d9ae52 | 19980 | 12.24 | 12.04 | +0.240 [+0.236, +0.243] |
| 2026-09-11 | 34637995614 | d7458e3, compact TT (#442) | b53d457 | 19980 | 12.08 | 12.04 | +0.042 [+0.039, +0.046] |
| 2026-09-11 | 34657777302 | ad7a422, compact TT + `Hash` 256 (#442), **18+0.18** | c191d08 | 20000 | 13.33 | 13.32 | +0.013 [+0.010, +0.017] |
| 2026-09-13 | 34788035846 | 0722ee5, TT generation per search (#544) | 19ff12b | 19980 | 12.28 | 12.20 | +0.012 [+0.008, +0.015] |
| 2026-09-14 | 34885584175 | a0e2a14, depth-2 late move pruning (#547) | 30a5d46 | 19980 | 12.55 | 12.35 | +0.240 [+0.236, +0.244] |
| 2026-09-18 | 35336326192 | e2ff7d2 at `Contempt=20` (#452) | e2ff7d2 | 19980 | 12.62 | 12.63 | −0.004 [−0.008, −0.001] |
| 2026-09-27 | 36354288096 | e11a58a, deepening stops early only on mate (#652) | f58f052 | 19980 | 12.69 | 12.54 | +0.163 [+0.155, +0.170] |
| 2026-09-28 | 36426547304 | dc19de5, history malus for searched quiets (#651) | 5205819 | 19980 | 12.82 | 12.82 | −0.008 [−0.011, −0.005] |
| 2026-09-29 | 36495197163 | 455352e, opposite-bishop scale (#599) | 0c01b00 | 19980 | 12.86 | 12.85 | +0.020 [+0.017, +0.024] |
| 2026-09-29 | 36599205249 | 17cf5a3, continuation history 2 plies (#664) | 481aa97 | 19980 | 12.72 | 12.66 | +0.005 [+0.001, +0.008] |
| 2026-09-30 | 36782774432 | 05fc0d5, toolchain null: GCC 15 / `ubuntu-26.04` (#476) | 7f72225 | 28400 | 12.76 | 12.76 | +0.001 [−0.002, +0.003] |
| 2026-10-02 | 37020636422 | 48a31ad, singular extensions on (#95) | 48a31ad, `SingularExtensions=false` | 19980 | 12.23 | 12.83 | −0.579 [−0.583, −0.575] |
| 2026-10-03 | 37154126192 | ee45484, singular min depth 6, margin factor 1 (#702) | 4dafbdd, previous singular defaults | 19980 | 11.68 | 12.16 | −0.526 [−0.529, −0.522] |
| 2026-10-06 | 37488006226 | 994e288, lock-free TT (#747) | 79c3217 | 19980 | 11.70 | 11.54 | +0.142 [+0.139, +0.146] |
| 2026-10-06 | 37518249596 | c82dc6e, lock-free TT (#747), **`Threads=4`** | 79c3217 | 6624 | 12.51 | 12.30 | +0.199 [+0.192, +0.205] |
| 2026-10-09 | 37964064691 | c16e692, TT prefetch (#776) | f07859d | 26640 | 11.74 | 11.60 | +0.133 [+0.130, +0.136] |
| 2026-10-10 | 38061055145 | 81a7008, singular multi-cut on (#795) | 81a7008, `SingularMultiCut=false` | 19980 | 12.07 | 11.87 | +0.169 [+0.165, +0.173] |
| 2026-10-11 | 38166360171 | 3c5faee, `LmrLogBase=100 LmrLogDivisor=150` (#809) | f47da71, sqrt base | 24984 | 11.73 | 11.95 | −0.179 [−0.182, −0.176] |
| 2026-10-12 | 38312922668 | cd97a1f, `LmrHistoryDivisor` screen, arms A/B/C (#816) | cd97a1f | 19980 | 11.75 / 12.13 / 11.90 | 11.95 | pooled −0.021 [−0.025, −0.018] |
| 2026-10-15 | 38825283241 | cced4d1, legal-only in-check move lists (#823) | 663e2c5 | 23976 | 11.97 | 11.79 | +0.194 [+0.191, +0.198] |
| 2026-10-16 | 38906169058 | 83b4cf9, static eval in the TT entry (#832) | 0fb63d0 | 19980 | 12.04 | 11.92 | +0.120 [+0.117, +0.124] |
| 2026-10-16 | 38981207653 | df34ce5, pawn-structure cache (#837) | 295fa5f | 19980 | 12.13 | 12.05 | +0.095 [+0.092, +0.099] |
| 2026-10-17 | 39035597892 | eac04e2, staged move generation (#839) | 12bf7d1 | 19980 | 12.19 | 12.17 | +0.030 [+0.027, +0.034] |
| 2026-10-18 | 39128458652 | 3d0e053, staged killer stage (#839) | 9b3d416 | 19980 | 12.24 | 12.22 | +0.018 [+0.014, +0.021] |
| 2026-10-18 | 39162362280 | d7b7939, `LmrImprovingOffset=1` (#848) | 719af11 | 19980 | 12.11 | 12.01 | +0.080 [+0.077, +0.084] |
| 2026-10-19 | 39208302248 | 6b24787, `LmrImprovingRelief=1` (#848) | 719af11 | 19980 | 11.93 | 12.14 | −0.225 [−0.229, −0.221] |
| 2026-10-21 | 39689240396 | cd78e8d, `LateMovePruningMinIndex=8` (#869) | 1a36927 | 28800 | 12.19 | 12.14 | +0.047 [+0.044, +0.050] |
| 2026-10-22 | 39737797949 | d865270, internal iterative reduction at depth 4 (#96) | a9b4e60 | 26640 | 12.43 | 12.21 | +0.251 [+0.248, +0.254] |
| 2026-10-23 | 39928078074 | f1956c5, `StabilityTimeFloor=50` (#103) | 866ced1 | 26640 | 12.24 | 12.31 | −0.175 [−0.178, −0.171] |
| 2026-11-02 | 41434576766 | 352954f, quiet SEE pruning on (#399) | 352954f, flag off | 26640 | 12.50 | 12.43 | +0.088 [+0.085, +0.091] |
| 2026-11-03 | 41631693815 + 41669865683 | b38fa3a, depth-3 late move pruning (#895) | b38fa3a, flag off | 26640 | 12.54 | 12.41 | +0.147 [+0.144, +0.150] |
| 2026-11-10 | 42849368403 | cae205d, depth-2 LMP fail-lows store UPPER (#972) | cae205d, flag false | 13284 | 12.49 | 12.52 | −0.031 [−0.035, −0.027] |
| 2026-11-12 | 43231859344 | 23ed0a0, `FrontierFutilityMaxDepth=2` (#634) | 0ec5048 | 19944 | 12.54 | 12.49 | +0.039 [+0.035, +0.042] |
| 2026-11-12 | 43297598872 | 118d6ea, reverse futility refined by the TT bound (#545) | 7f16db4 | 19944 | 12.56 | 12.52 | +0.048 [+0.044, +0.051] |
| 2026-11-24 | 45298012345 | 25f419b, capture SEE pruning, margin 100 (#944) | 25f419b, flag off | 20088 | 12.68 | 12.63 | +0.065 [+0.062, +0.068] |
| 2026-11-29 | 46321659604 | affb8ff, correction history with stand-pat, every-node eval, grain 8 (#1011) | affb8ff, `CorrectionHistory=false` | 36000 | 12.46 | 12.49 | +0.015 [+0.012, +0.018] |
| 2026-11-30 | 46390624235 | 411278b, `NullMoveDepthDivisor=4` (#1012) | 411278b, divisor 0 | 6660 | 12.86 | 12.50 | +0.445 [+0.437, +0.453] |
| 2026-12-02 | 46958214628 | d0cef3e, non-pawn correction tables, weight 32 (#1026) | 412d633, weight 0 | 6660 | 12.75 | 12.76 | +0.000 [−0.007, +0.007] |
| 2026-12-03 | 47085844843 | 24ca2d9, non-pawn correction weight 64 (#1039) | 24ca2d9, weight 32 | 6660 | 12.79 | 12.78 | +0.013 [+0.007, +0.020] |
| 2026-12-03 | 47112888436 | 95ab87c, non-pawn correction weight 128 (#1039) | 95ab87c, weight 64 | 13284 | 12.84 | 12.83 | +0.007 [+0.003, +0.012] |
| 2026-12-03 | 47150220759 | f69d6b3, non-pawn correction weight 256 (#1039) | f69d6b3, weight 128 | 19944 | 12.82 | 12.83 | −0.012 [−0.016, −0.008] |
| 2026-12-04 | 47351340066 | 4c745ab, correction-history grain 4 (#1024) | 4c745ab, grain 8 | 13284 | 12.82 | 12.89 | −0.067 [−0.072, −0.062] |
| 2026-12-04 | 47444816099 | 0939462, correction-history forced eval off (#1024, #1054) | 0939462, forced eval on | 36000 | 12.65 | 12.64 | +0.009 [+0.006, +0.011] |
| 2026-12-05 | 47582148145 | a8be991, `LmrCapSlack=1` (#1016) | a8be991, slack 0 | 36000 | 12.73 | 12.67 | +0.076 [+0.073, +0.079] |
| 2026-12-06 | 47664089249 | 3941545, `LmrCutNodeExtra=1` (#1059) | 3941545, extra 0 | 26568 | 12.80 | 12.80 | −0.000 [−0.004, +0.003] |
| 2026-12-07 | 47941642597 | b9efdc5, history pruning at depth 1-2 (#1015) | c72f7ef | 36000 | 13.02 | 12.89 | +0.157 [+0.154, +0.160] |
| 2026-12-08 | 48015486827 | 41ad53b, history pruning at depth 1-2 (#1069), **`Threads=4`** | 41ad53b, max depth 0 | 6660 | 13.74 | 13.66 | +0.094 [+0.086, +0.102] |
| 2026-12-10 | 48598298777 | 6b56cc0, ProbCut on, margin 200 (#1013) | 6b56cc0, flag false | 26568 | 12.96 | 12.91 | +0.047 [+0.044, +0.050] |
| 2026-12-10 | 48667408134 | 5425e8a, `ProbCutMargin=150` (#1088) | 5425e8a, margin 200 | 36000 | 12.90 | 12.87 | +0.023 [+0.020, +0.026] |
| 2026-12-11 | 48765608157 | 7a1e2d4, `ProbCutMargin=100` (#1088) | 7a1e2d4, margin 150 | 19944 | 13.11 | 13.07 | +0.040 [+0.036, +0.044] |
| 2026-12-12 | 48895575352 | 9705d97, `ProbCutMargin=75` (#1088) | 9705d97, margin 100 | 36000 | 13.09 | 13.06 | +0.029 [+0.026, +0.032] |
| 2026-12-12 | 48971527929 | ad2dcd4, ProbCut's TT skip needs a proven bound (#1087) | ad2dcd4, flag false | 6660 | 13.27 | 13.00 | +0.239 [+0.232, +0.246] |
| 2026-12-13 | 49043420396 | 888fd45, continuation correction table, weight 128 (#1080) | 9788de1, no such table | 6660 | 13.43 | 13.43 | −0.003 [−0.010, +0.004] |
| 2026-12-13 | 49116253883 | ef74576, minor-piece correction table, weight 128 (#1080) | 6b725ed, no such table | 19944 | 13.19 | 13.23 | −0.044 [−0.048, −0.040] |
| 2026-12-13 | 49142234036 | 2855eda, `AspirationInitialDelta=25` (#409) | 2855eda, delta 50 | 19944 | 13.37 | 13.30 | +0.098 [+0.094, +0.102] |
| 2026-12-16 | 49683687245 | 12c378f, razoring at depth 1-3, margin 250 (#1014) | ec64b6d, flag false | 6660 | 13.67 | 13.43 | +0.271 [+0.263, +0.278] |
| 2026-12-20 | 50622618062 | 68f12b0, quiescence fail-low floored at the delta-pruning bound (#1138) | 2362061 | 26568 | 13.51 | 13.51 | +0.004 [−0.000, +0.007] |
| 2026-12-22 | 50931692110 | f478a9c, `RazoringMargin=200` (#1130) | f478a9c, margin 250 | 36000 | 13.56 | 13.50 | +0.067 [+0.064, +0.070] |
| 2026-12-26 | 51961651420 | c352830, safe quiet checks searched before a razor cut (#1187) | bec33d5 | 19944 | 13.50 | 13.56 | −0.067 [−0.071, −0.062] |
| 2026-12-27 | 52014219446 | 0bad69c, LMR at PV nodes below the root (#1195) | 0bad69c, `LmrPvNodes=false` | 36000 | 14.69 | 13.62 | +1.185 [+1.181, +1.189] |
| 2026-12-28 | 52329003824 | a72b0b2, `ReverseFutilityMargin=75` (#1198) | a72b0b2, margin 100 | 19944 | 14.61 | 14.52 | +0.121 [+0.116, +0.126] |
| 2026-12-30 | 52850667689 | 2f6bd891 at `NnueEval=true`, network evaluation (#856) | 7aab8907 | 6660 | 13.71 | 14.09 | −0.443 [−0.453, −0.433] |
| 2027-01-01 | 53068698319 | 148339b9, `semiotic` network (#1217) | 732e1a3a, `artemis` | 36000 | 13.99 | 13.95 | +0.058 [+0.054, +0.061] |
| 2027-01-01 | 53197367238 | 66dfb54, `ReverseFutilityMargin=60` (#1230), **rejected** | 66dfb54, margin 75 | 6660 | 14.01 | 13.93 | +0.108 [+0.100, +0.116] |

## Row detail

**Trend, 2026-08-28 to 2026-09-29.** At 10+0.1, reference depth went from 11.5-11.7 (08-28 to
09-05) to 12.2-12.9 (09-13 to 09-29). Then it fell to 11.60 by 2026-10-09, and singular extensions account for all of it: about
−1.1 plies from two steps, −0.58 for turning them on (#95) and −0.53 for the #702 retune, which
extends more. The toolchain did not move depth: 36782774432 runs GCC 15 / `ubuntu-26.04` at 12.76,
against 12.66-12.72 on GCC 13 the day before. 09-11 (18+0.18) and 10-06 (`Threads=4`) are not on
the 10+0.1 single-thread scale.

**36354288096 changes the tree:** deepening that no longer stops early on a large score completes
more iterations, so +0.16 is search policy, not speed.

**Trend, 2026-10-09 to 2026-10-19.** Reference mean depth rose from 11.60 to 12.0-12.2, about
+0.5 plies, mostly the speed changes #776, #823, #832 and #837 landing on `main`.

**The node-identical speed changes order the same way by Δ as by Elo:** #823 +0.19 / +30.4,
#776 +0.13 / +16.6, #832 +0.12 / +14.8, #837 +0.10 / +10.8, #839 +0.03 / +3.0 (inconclusive).

**38312922668** pools three arms into one Δ, so its pooled figure answers nothing; the arm means
against the reference are A (16) −0.20, B (32) +0.18, C (128) −0.05. Depth moved both ways with no
Elo difference between the arms.

**39128458652** has no `ci-per-change.md` row; the #839 progress record gives +2.30 ± 3.54,
inconclusive.

**39162362280 and 39208302248 change the tree, so Δ is not speed.** The offset reduces more and
reads deeper (+0.08). Relief (R − 1 at improving nodes) reduces less, so the tree is larger and the
same clock completes fewer plies: −0.225,
flat across game phase (−0.23 at own moves 0-9, −0.20 at 40+). The script's −13% speed / −22 Elo
conversion does not apply; the run's measured −13.7 Elo is the variant's own cost.

**Back-filled 2026-10-22: the merged changes without a row.** Δ / lab Elo from
[`ci-per-change.md`](ci-per-change.md). Pruning reads deeper: #87 +0.65 / +44.6, #86 +0.30 / +18.4,
#504 +0.24 / +23.4, #547 +0.24 / +16.5. Evaluation work costs depth: mobility −0.13 / +38.3,
passers −0.06 / +31.6, king safety −0.07 / +32.8; each is a gain despite it. The speed-only changes
agree with the node-identical ordering above: the lock-free TT (#747) +0.14 / +18.3, the compact TT
(#442) +0.04 / +5.7. **Not speed:** #809 reads −0.18 at +15.1, since less reduction searches a
larger tree to a shallower depth, and multi-cut (#795) reads +0.17 at +8.4. The history malus
(#651) and the king PST (#97 PR 4) are −0.01 and +0.01. The 2026-08-07 and 2026-08-09 runs are on
an older engine, 10.1-10.3 plies against 11.5 and up from 2026-08-27, so compare them only to
their own reference.

**Trend, 2026-10-19 to 2026-12-03.** Reference mean depth rose from 12.14 to 12.83, about +0.7
plies, which wins back the singular-extension cost: 12.8 was last read on 2026-09-29. Pruning and
reduction carry it: null-move divisor (#1012) +0.45 / +17.2, IIR (#96) +0.25 / +9.2, depth-3 LMP
(#895) +0.15 / +12.5, quiet SEE (#399) +0.09 / +8.8, capture SEE (#944) +0.07 / +5.5. The stability
time floor (#103) is the one step back.

**The correction-history gain is not depth.** #1011 arm 2 read +0.015 at +58.6 Elo, and the four
non-pawn steps (#1026, #1039), each an SPRT H1, read −0.01 to +0.01. The tree it reshapes, through
the corrected eval feeding reverse and frontier futility, comes out the same size; the Elo comes
from better evaluation and pruning decisions at the same depth.

**39928078074 is time, not speed:** the floor shortens the search once the root move holds, so early
moves read shallower (−0.42 at own moves 0-9) and the banked clock buys depth later (+0.13 at 40+).

**41631693815** lost shard 6 and failed; the row pools its 17 shards with the replay
41669865683. **46390624235, 46958214628 and 47085844843** stopped at the first SPRT wave, 6660
games, so their intervals are the widest in the table.

**Trend, 2026-12-03 to 2026-12-11.** Reference mean depth rose from 12.83 to 13.07, the first
reading above 13 at 10+0.1. Pruning and reduction carry it again: history pruning (#1015) +0.16 /
+23.65, LMR cap slack (#1016) +0.08 / +3.19, and ProbCut's three steps (#1013, #1088) +0.05 / +3.90,
+0.02 / +3.36 and +0.04 / +5.24. Correction-history grain 4 (#1024) is the one step back, −0.07 at
+12.51: like the evaluation terms, a gain despite the depth it costs.

**47664089249 reduces more at cut nodes and reads no deeper** (−0.000 at +3.43), so its gain is not
depth. Forced eval off (47444816099, +0.009 at −0.67) is the expected null.

**48015486827 is `Threads=4`,** not on the single-thread scale: history pruning reads +0.09 there
against +0.16 at `Threads=1`, for the same Elo (+21.94 against +23.65). **47351340066 and
48015486827** stopped at 13284 and 6660 games, so their intervals are wider.

**Trend, 2026-12-11 to 2026-12-27.** Reference mean depth rose from 13.06 to 13.62, and LMR at PV nodes
(#1195) then took the candidate to 14.69. That is about 3 plies above the 11.6-11.7 of 2026-08-28 to
2026-09-01. Before #1195, pruning carried the rise: razoring (#1014) +0.27 / +14.7 and its lower margin
(#1130) +0.07 / +5.4, ProbCut's stricter TT skip (#1087) +0.24 / +19.1 and margin 75 (#1088) +0.03 /
+3.3. The narrower aspiration window (#409) added +0.10 / +7.3, all of it before own move 40.

**Correction history again gains without depth.** The continuation table (#1080) read −0.00 at +14.5
Elo and the minor-piece table −0.04 at +5.9, as #1011 and the non-pawn steps did.

**The two tactical and correctness fixes cost little.** Safe checks before a razor cut (#1187) read
−0.07 at −2.0 Elo, since those checks are searched where the cut used to be free. The quiescence floor
(#1138) read +0.00 at −0.7. Both Elo intervals span zero.

**52014219446 is the largest Δ in the table, and mostly not speed.** At PV nodes the reduced moves are
searched shallower at the same nominal depth, so the script's speed conversion does not apply; the
run measured +21.43 Elo. The gain in depth shrinks through the game, from +1.35 at own moves 0-9 to
+0.78 at 40+.

**Trend, 2026-12-27 to 2026-12-31: the network evaluation costs about 0.45 plies.** Reference mean depth was
14.65 in the last classical run (52557089983, 89f9b586) and **14.19** in the first run with the network on both
sides (52946020925, 35ccc863 at `NnueScale` 460). Compare later runs with 14.19. The paired Δ of
52850667689 agrees, −0.44 at +586 Elo.

**52850667689 is not a pure speed reading.** The network runs at about 34% fewer nodes per second, which at a
branching factor of 1.57 would cost about 0.9 plies. It lost half that, so its tree is probably smaller at equal
depth; the factor was measured on the classical tree. The loss shrinks through the game, from −0.63 at own moves
0-9 to −0.09 at 40+, where few of these lopsided games arrived.

**52946020925 has no row, being a screen without a winner:** `NnueScale` 370, 575 and 690 read 14.06, 14.30 and
14.30 against 14.19. The larger scales read deeper and lost Elo.

**53068698319: the `semiotic` gain is not depth.** +0.06 plies at +51.97 Elo, although bench showed 3.8% fewer nodes
per second with GCC, so its tree is probably slightly smaller at equal depth. The lead is all early: +0.14 at own moves
0-9, −0.02 from move 30. The script's speed conversion does not apply.

**On Windows the same change loses depth.** The 1,000 local clang-cl games of 2027-01-01 (`local.md`), paired the same
way by a scratch script because their reference side is not named `reference-`, read −0.19 plies [−0.22, −0.17],
13.81 against 14.00. That fits the larger speed loss there (#1225).

**The reference read 13.95, not the 14.19 above, with the same engine source.** Shard means within one run spread from
13.3 to 14.6, so the runners drawn can explain a shift of this size. Compare later runs with the paired Δ, not with either mean.

**53197367238 is a rejected variant, kept because it read deeper without gaining.** The margin step from 100 to 75
(52329003824) read +0.12 and passed; the step from 75 to 60, with the network, read +0.11 and stopped at SPRT H0. The
extra depth comes from cutting more nodes, so the script's speed conversion does not apply.
