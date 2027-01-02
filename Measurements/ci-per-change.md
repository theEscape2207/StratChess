# Linux CI — per-change measurements

Reference is the **merge base** — the commit the candidate forked from `main`, which is
`reference_ref`'s default — so each row is attributable to that change alone. One row measures an
**arc** of already-merged changes against their common fork point instead of a single change; it
says so, and it is attributable to that arc rather than to any one commit in it.

**Rows here are not comparable with each other, and must never be summed.** Each has a different
reference; errors compound, and Elo is not cleanly additive across changes that interact. For
cumulative progress use [`ci-anchor.md`](ci-anchor.md), which is what it exists for.

| Date | Candidate | Merge base | Games | TC | Elo +/- err | Verdict |
|---|---|---|---|---|---|---|
| 2027-01-02 | d6765645, `CorrectionHistoryNonPawnWeight=128`, arm 1: non-pawn correction weight halved from 256 with the network evaluating (#1237; option-only run on `main`, run `53299118661`, 16 of 18 shards favour it) | d6765645 (same commit, defaults: weight 256, grain 4) | 13284 | 10+0.1 | **+8.34 +/- 3.42** (at stop) | gain (SPRT H1 [0, 3], LLR +6.73 at the second wave); default set to 128 |
| 2027-01-02 | 1a63f1e1, `DeltaPruningMargin=250`, arm A: quiescence credits a capture with 50 cp more beyond its material before skipping it (#1220; option-only run on `main`, run `53214650754`, 6 of 10 shards favour it) | 1a63f1e1 (same commit, margin 200) | 18000 | 10+0.1 | **+1.72 +/- 2.97** | inconclusive (fixed batch, interval spans 0); fails Elo − err > 0, default stays 200 |
| 2027-01-02 | 1a63f1e1, `DeltaPruningMargin=300`, arm B: the same with 100 cp more (#1220; option-only run on `main`, run `53214650754`, 7 of 10 shards favour it) | 1a63f1e1 (same commit, margin 200) | 18000 | 10+0.1 | **+2.45 +/- 2.90** | inconclusive (fixed batch, interval spans 0); fails Elo − err > 0, default stays 200 |
| 2027-01-01 | 66dfb54f, `ReverseFutilityMargin=60`: reverse futility's margin per ply lowered from 75 with the network evaluating (#1230; option-only run on `main`, run `53197367238`, 4 of 18 shards favour it) | 66dfb54f (same commit, margin 75) | 6660 | 10+0.1 | **-4.85 +/- 4.80** (at stop) | no gain (SPRT H0 [0, 3], LLR -3.18 at the first wave); default stays 75 |
| 2027-01-01 | 142ad136, `MateDistancePruning=true`: lines too long to hold a faster mate are cut (#1231; PR #1232, run `53147997222`, 10 of 18 shards favour it) | 50c3ed48 | 26568 | 10+0.1 | **+1.35 +/- 2.35** | inconclusive (fixed batch, interval spans 0); strength unresolved, not neutral; ships as a mate-finding fix, the predeclared harm veto (Elo + err < 0) not met; default stays true |
| 2027-01-01 | 148339b9, the `semiotic` network replaces `artemis`, `NnueScale` 450 (#1217; run `53068698319`) | 732e1a3a (`artemis`, scale 460) | 36000 | 10+0.1 | **+51.97 +/- 2.16** | gain; `semiotic` becomes the default |
| 2026-12-31 | 35ccc863, `NnueScale=370`, arm A: the network's score scaled down by a fifth (#856; option-only run on `main`, run `52946020925`, 0 of 6 shards favour it) | 35ccc863 (same commit, scale 460) | 6696 | 10+0.1 | **-10.85 +/- 4.94** | regression (fixed batch, interval below 0); default stays 460 |
| 2026-12-31 | 35ccc863, `NnueScale=575`, arm B: the network's score scaled up by a quarter (#856; option-only run on `main`, run `52946020925`, 0 of 6 shards favour it) | 35ccc863 (same commit, scale 460) | 6696 | 10+0.1 | **-7.06 +/- 4.94** | regression (fixed batch, interval below 0); default stays 460 |
| 2026-12-31 | 35ccc863, `NnueScale=690`, arm C: the network's score scaled up by half (#856; option-only run on `main`, run `52946020925`, 0 of 6 shards favour it) | 35ccc863 (same commit, scale 460) | 6696 | 10+0.1 | **-47.83 +/- 5.15** | regression (fixed batch, interval below 0); default stays 460 |
| 2026-12-30 | 2f6bd891, `NnueEval=true`: the `artemis` network replaces the classical evaluation (#856; PR #1218, run `52850667689`) | 7aab8907 | 6660 | 10+0.1 | **+586.18 +/- 17.67** (at stop) | gain (SPRT H1 [0, 3], LLR +731.56 at the first wave); default set to true |
| 2026-12-29 | 35773b34, delta-pruned checking captures also searched before a razor cut (#1212; PR #1214, run `52557089983`, 8 of 18 shards favour it) | 89f9b586 | 26568 | 10+0.1 | **-1.50 +/- 3.06** | inconclusive (fixed batch, interval spans 0); strength unresolved, not neutral; ships as a tactical fix, the predeclared harm veto (Elo + err < 0) not met |
| 2026-12-29 | 98af9997, `LmrLogDivisor=175`: smaller log LMR reductions, now that PV nodes are reduced too (#1196; option-only run on `main`, run `52382923262`) | 98af9997 (same commit, divisor 150) | 26568 | 10+0.1 | **+1.45 +/- 3.07** | inconclusive @ 26568 (SPRT [0, 3], LLR -0.06); fails Elo − err > 0, default stays 150 |
| 2026-12-28 | a72b0b24, `ReverseFutilityMargin=75`: reverse futility's margin per ply lowered from 100 (#1198 arm 2; option-only run on `main`, run `52329003824`) | a72b0b24 (same commit, margin 100) | 19944 | 10+0.1 | **+4.84 +/- 3.53** (at stop) | gain (SPRT H1 [0, 3], LLR +3.09 at the third wave); default set to 75 |
| 2026-12-28 | fc625664, late quiets at PV nodes below the root reduced by the unchanged `lmr_reduction()` instead of one ply less (#1199; branch never merged, run `52291046408`, 5 of 18 shards favour it) | fa7fc608 | 19944 | 10+0.1 | **-4.34 +/- 3.55** (at stop) | no gain (SPRT H0 [0, 3], LLR -5.33 at the third wave); one ply less stays |
| 2026-12-27 | 0bad69ce, `ReverseFutilityMaxDepth=5`: reverse futility allowed two plies further from the leaves than 3 (#1198 arm 1; option-only run on the #1195 branch, run `52109856632`, 9 of 18 shards favour it) | 0bad69ce (same commit, max depth 3) | 26568 | 10+0.1 | **-1.11 +/- 3.07** | no gain (SPRT H0 [0, 3], LLR -3.19 at the fourth wave); default stays 3 |
| 2026-12-27 | 0bad69ce, `LmrPvNodes=true`: late quiets at PV nodes below the root reduced too, by one ply less than elsewhere (#1195; option-only run on the PR's branch, run `52014219446`) | 0bad69ce (same commit, option false, node-identical to main c13010cc) | 36000 | 10+0.1 | **+21.43 +/- 2.64** | gain; default set to true |
| 2026-12-26 | c3528304, `RazoringChecks=true`: safe quiet checks searched before a razor cut (#1187; PR #1189, run `51961651420`, 8 of 18 shards favour it) | bec33d55 | 19944 | 10+0.1 | **-2.04 +/- 3.52** (at stop) | no gain (SPRT H0 [0, 3], LLR -3.30 at the third wave); ships as a tactical fix, the predeclared harm veto (Elo + err < 0) not met; default set to true |
| 2026-12-25 | ba2f00ad, `StabilityTimeFloor=70` at **30+0.3**: stable moves keep more of the soft limit (#948; option-only run on `main`, run `51679452319`, 9 of 18 shards favour it) | ba2f00ad (same commit, floor 50 by option) | 9720 | 30+0.3 | **+0.82 +/- 4.70** | inconclusive (fixed batch, interval spans 0); default stays 50 |
| 2026-12-22 | f478a9c3, `RazoringMargin=150`: razoring's margin per ply lowered from 200 (#1130; option-only run on `main`, run `51014591041`, 14 of 18 shards favour it) | f478a9c3 (same commit, margin 200 by option) | 26568 | 10+0.1 | **+2.81 +/- 3.02** | inconclusive, does not pass at the cap (SPRT [0, 3] undecided after wave 4, LLR +1.65, interval spans 0); default stays 200 |
| 2026-12-22 | f478a9c3, `RazoringMargin=200`: razoring's margin per ply lowered from 250 (#1130; option-only run on `main`, run `50931692110`) | f478a9c3 (same commit, margin 250) | 36000 | 10+0.1 | **+5.40 +/- 2.58** | gain; default set to 200 |
| 2026-12-20 | 68f12b04, quiescence fail-low floored at a delta-pruned move's bound + 1 (#1138; PR #1141, run `50622618062`, 7 of 18 shards favour it) | 23620615 | 26568 | 10+0.1 | **-0.69 +/- 3.05** | does not pass at the cap (SPRT [0, 3] undecided after wave 4, LLR -2.72); ships as a correctness fix, the predeclared harm veto (Elo + err < 0) not met |
| 2026-12-16 | 12c378fb, `Razoring=true` arm A, depth 1-3, margin 250: a non-PV null-window frame far below alpha returns alpha when one quiescence search also fails low (#1014; PR #1128, run `49683687245`, 17 of 18 shards favour it) | ec64b6dc (`Razoring=false`, node-identical to main) | 6660 | 10+0.1 | **+14.72 +/- 6.06** (at stop) | gain (SPRT H1 [0, 3], LLR +4.17 at the first wave); default set to true, band 1-3 made a constant |
| 2026-12-16 | 12c378fb, `Razoring=true` arm C, depth 2-3, margin 150 (#1014; PR #1128, run `49683910818`, 13 of 18 shards favour it) | ec64b6dc (`Razoring=false`, node-identical to main) | 19944 | 10+0.1 | **+5.59 +/- 3.47** (at stop) | gain (SPRT H1 [0, 3], LLR +3.91 at the third wave); attribution only, arm A ships |
| 2026-12-15 | 44536f5a, `HistoryPruningMaxDepth=64`: history pruning at every depth instead of depth 1-2 (#1070; option-only run on the branch of PR #1124, closed unmerged, run `49418743663`, cancelled early, 0 of 20 shards favour it) | 44536f5a (same commit, max depth 2) | 15998 | 10+0.1 | **-20.83 +/- 3.95** (at stop) | regression (fixed Max batch cancelled at 15998 of 36000 games, interval below 0); the option's maximum stays 3 on main |
| 2026-12-15 | 742cf3a2, `TempoBonus=20`: a tapered side-to-move term, 20 cp at full phase down to 0 at phase 0 (#1025; option-only run on the branch of PR #1125, closed unmerged, run `49416388313`, 13 of 20 shards favour it) | 742cf3a2 (same commit, bonus 0) | 36000 | 10+0.1 | **+0.85 +/- 2.59** | inconclusive (fixed Max batch, interval spans 0); fails Elo − err > 0, the term and option never reached main |
| 2026-12-14 | 8ab6edb3, `AspirationWidenFactor=3`: the aspiration half-width triples after each miss instead of doubling (#1112; option-only run on the branch of PR #1113, closed unmerged, run `49180194727`) | 8ab6edb3 (same commit, factor 2) | 36000 | 10+0.1 | **+0.17 +/- 2.55** | inconclusive (fixed Max batch, interval spans 0); fails Elo − err > 0, factor stays 2 and the option never reached main |
| 2026-12-14 | ef745769, `CorrectionHistoryMinorWeight=128`: arm K, the table keyed on both colours' knights and bishops against the same extra loop speed on the existing keys (#1080; PR #1108, run `49143501583`, 15 of 18 shards favour it) | 305092b5 (not a merge base: ef745769 plus the loop-speed control, same option; never merged) | 26568 | 10+0.1 | **+4.17 +/- 3.05** | gain (SPRT H1 [0, 3], LLR +3.31 at the fourth wave); attribution only, the default was already 128 |
| 2026-12-13 | ef745769, `CorrectionHistoryMinorWeight=128`: arm A, a correction table keyed on both colours' knights and bishops added at the pawn table's weight (#1080; PR #1108, run `49116253883`, 13 of 18 shards favour it) | 6b725ed3 (main, no such table) | 19944 | 10+0.1 | **+5.91 +/- 3.53** (at stop) | gain (SPRT H1 [0, 3], LLR +4.07 at the third wave); default set to 128 |
| 2026-12-13 | 2855edaa, `AspirationInitialDelta=25`: initial aspiration half-width halved from 50 (#409; option-only run on PR #1110's branch, run `49142234036`) | 2855edaa (same commit, delta 50) | 19944 | 10+0.1 | **+7.27 +/- 3.48** (at stop) | gain (SPRT H1 [0, 3], LLR +5.49 at the third wave); default set to 25 |
| 2026-12-13 | 888fd457, `CorrectionHistoryContinuationWeight=128`: arm K, the table keyed on the last move against the same extra loop speed on the existing keys (#1080; run `49086373383`, 14 of 18 shards favour it) | f7a1c0fb (not a merge base: 888fd457 plus the loop-speed control, same option; never merged) | 6660 | 10+0.1 | **+12.21 +/- 6.12** (at stop) | gain (SPRT H1 [0, 3], LLR +3.30 at the first wave); attribution only, the default was already 128 |
| 2026-12-13 | 888fd457, `CorrectionHistoryContinuationWeight=128`: arm A, a correction table keyed on the last move's piece and destination added at the pawn table's weight (#1080; PR #1105, run `49043420396`, 14 of 18 shards favour it) | 9788de1b (main, no such table) | 6660 | 10+0.1 | **+14.51 +/- 6.03** (at stop) | gain (SPRT H1 [0, 3], LLR +4.14 at the first wave); default set to 128 |
| 2026-12-13 | 9788de1b, `ProbCutMargin=50`: ProbCut's margin lowered from 75 (#1101; option-only run on `main`, run `49033559880`) | 9788de1b (same commit, margin 75) | 36000 | 10+0.1 | **+0.81 +/- 2.61** | inconclusive (fixed Max batch, interval spans 0); fails Elo − err > 0, default stays 75 |
| 2026-12-12 | 0e04c84e, `CorrectionHistoryNonPawnWeight=512`: non-pawn correction weight doubled again, to a maximum raised on the branch (#1079; PR #1103 closed, run `49000220818`, 5 of 18 shards favour it) | 0de602bf (weight 256, grain 4) | 6660 | 10+0.1 | **-11.48 +/- 6.07** (at stop) | no gain (SPRT H0 [0, 3], LLR -4.06 at the first wave); default stays 256 |
| 2026-12-12 | ad2dcd4d, `ProbCutTtSkipProvenOnly=true`: ProbCut's TT skip needs an UPPER or EXACT entry, so a LOWER one no longer turns the attempt away (#1087; PR #1100 merged default-off, option-only run on `main`, run `48971527929`) | ad2dcd4d (same commit, flag false) | 6660 | 10+0.1 | **+19.06 +/- 6.10** (at stop) | gain (SPRT H1 [0, 3], LLR +5.46 at the first wave); default set to true |
| 2026-12-12 | 9705d979, `ProbCutMargin=75`: arm C re-run, ProbCut's margin lowered from 100 (#1088; option-only run on `main`, run `48895575352`) | 9705d979 (same commit, margin 100) | 36000 | 10+0.1 | **+3.29 +/- 2.62** | gain (fixed Max batch, Elo − err > 0); default set to 75 |
| 2026-12-12 | 02103285, `ProbCutMargin=75`: arm C, ProbCut's margin lowered from 100 (#1088; option-only run on `main`, run `48799070969`) | 02103285 (same commit, margin 100) | 26568 | 10+0.1 | **+2.98 +/- 3.03** | inconclusive @ 26568 (SPRT [0, 3], LLR +1.86); fails Elo − err > 0, re-run as Max |
| 2026-12-11 | 7a1e2d4f, `ProbCutMargin=100`: arm B, ProbCut's margin lowered from 150 (#1088; option-only run on `main`, run `48765608157`, 16 of 18 shards favour it) | 7a1e2d4f (same commit, margin 150) | 19944 | 10+0.1 | **+5.24 +/- 3.56** | gain (SPRT H1 [0, 3] at wave 3 of 4, LLR +3.40); default set to 100 |
| 2026-12-11 | 5425e8a1, `ProbCutMargin=150`: arm A, ProbCut's margin lowered from 200 (#1088; option-only run on `main`, run `48667408134`, 13 of 20 shards favour it) | 5425e8a1 (same commit, margin 200) | 36000 | 10+0.1 | **+3.36 +/- 2.63** | gain (fixed Max batch, Elo − err > 0); default set to 150 |
| 2026-12-10 | 6b56cc04, `ProbCut=true`: ProbCut at margin 200, a capture whose quiescence and depth − 4 search both clear `beta + 200` cuts a non-PV frame (#1013; PR #1085 merged default-off, option-only run on `main`, run `48598298777`, 14 of 18 shards favour it) | 6b56cc04 (same commit, flag false) | 26568 | 10+0.1 | **+3.90 +/- 3.07** | gain (SPRT [0, 3] undecided at the cap, LLR +2.93; Elo − err > 0); default set to true |
| 2026-12-10 | 850762d3, `HistoryPruningMaxDepth=3`: arm B, history pruning widened from depth 1-2 to depth 1-3 (#1068; option-only run on `main`, run `48293207125`, 7 of 20 shards favour it) | 850762d3 (same commit, max depth 2) | 36000 | 10+0.1 | **-3.18 +/- 2.64** | loss (fixed Night batch, interval below 0); fails Elo − err > 0, default stays 2 |
| 2026-12-09 | 850762d3, `HistoryPruningMaxDepth=1`: arm A, history pruning narrowed from depth 1-2 to depth 1 (#1068; option-only run on `main`, run `48178291351`, 6 of 20 shards favour it) | 850762d3 (same commit, max depth 2) | 36000 | 10+0.1 | **-1.46 +/- 2.64** | inconclusive (fixed Night batch, interval spans 0); fails Elo − err > 0, default stays 2 |
| 2026-12-08 | 9bbb9b49, `LmrMinDepth` 3 → 4: LMR starts at depth 4 under the `depth - 1` cap, so depth 3 keeps a main-tree ply (#1061; PR #1072, run `48126034788`, 3 of 18 shards favour it) | 455ecee0 (main, min depth 3) | 6660 | 10+0.1 | **-12.00 +/- 6.30** (at stop) | no gain (SPRT H0 [0, 3], LLR -3.92 at the first wave); default stays 3 |
| 2026-12-08 | 41ad53bf, `HistoryPruningMaxDepth=2` at **Threads=4**: Lazy SMP check of #1015's Threads=1 gain (#1069; option-only run on `main`, run `48015486827`, 17 of 18 shards favour it) | 41ad53bf (same commit, max depth 0) | 6660 | 10+0.1 | **+21.94 +/- 5.97** | gain holds under Lazy SMP (fixed-size, attribution only); within error of +23.65, no cross-thread bound fix |
| 2026-12-08 | b9efdc53, `HistoryPruningMaxDepth=2`: history pruning at depth 1-2, threshold 0, skips a non-PV quiet with a negative ordering score (#1015; PR #1067, run `47941642597`, 20 of 20 shards favour it) | c72f7ef0 (main, no history pruning) | 36000 | 10+0.1 | **+23.65 +/- 2.65** | gain (fixed Night batch, Elo − err > 0); default set to 2 |
| 2026-12-06 | 3941545f, `LmrCutNodeExtra=1`: one more LMR ply for a late quiet at an alternation-labelled cut node (#1059; PR #1064, run `47664089249`, 15 of 18 shards favour it) | 3941545f (same commit, extra 0) | 26568 | 10+0.1 | **+3.43 +/- 3.05** | gain (SPRT [0, 3] undecided at the cap, LLR +2.39; Elo − err > 0); default set to 1 |
| 2026-12-06 | 04e03b56, `LmrLogDivisor=125`: more aggressive log LMR base under the `depth - 1` cap (#1060; option-only run on `main`, run `47627961951`, 7 of 18 shards favour it) | 04e03b56 (same commit, divisor 150) | 26568 | 10+0.1 | **-0.47 +/- 3.06** | inconclusive @ 26568 (SPRT [0, 3], LLR -2.43); fails Elo − err > 0, default stays 150 |
| 2026-12-06 | a8be9910, `LmrCapSlack=1`: LMR cap raised from depth - 2 to depth - 1, so a capped quiet's reduced search drops into quiescence (#1016; option-only run on `main`, run `47582148145`, 13 of 20 shards favour it) | a8be9910 (same commit, slack 0) | 36000 | 10+0.1 | **+3.19 +/- 2.63** | gain (fixed Night batch, Elo − err > 0); default set to 1 |
| 2026-12-05 | 0939462, `CorrectionHistoryForceEval=false`: arm B, forced eval off; grain 4, non-pawn weight 256 and stand-pat correction kept (#1024; option-only run on `main`, run `47444816099`, 9 of 20 shards favour it) | 0939462 (same commit, defaults: forced eval on) | 36000 | 10+0.1 | **-0.67 +/- 2.61** | inconclusive (fixed Night batch, interval spans 0); attribution only, never ships; forced eval earns no measurable Elo |
| 2026-12-04 | 14cb234, `CorrectionHistoryGrain=2`: grain halved from 4 after the option's minimum was lowered to 2 (#1024; PR #1051, run `47378844992`, 5 of 18 shards favour it) | 14cb234 (same commit, defaults: grain 4) | 13284 | 10+0.1 | **-3.90 +/- 4.38** (at stop) | no gain (SPRT H0 [0, 3], LLR -3.25 at the second wave); default stays 4 |
| 2026-12-04 | 4c745ab, `CorrectionHistoryGrain=4`: grain halved from 8, to the option's minimum; non-pawn weight 256, stand-pat correction and forced eval kept (#1024; option-only run on `main`, run `47351340066`, 16 of 18 shards favour it) | 4c745ab (same commit, defaults: grain 8) | 13284 | 10+0.1 | **+12.51 +/- 4.29** (at stop) | gain (SPRT H1 [0, 3], LLR +6.91 at the second wave); default set to 4 |
| 2026-12-04 | 4c745ab, `CorrectionHistoryGrain=16`: arm C, grain 8 reverted to 16; non-pawn weight 256, stand-pat correction and forced eval kept (#1024, #1039; option-only run on `main`, run `47310184332`, 0 of 18 shards favour it) | 4c745ab (same commit, defaults: grain 8) | 26568 | 10+0.1 | **-20.54 +/- 3.04** | regression (fixed Full batch, interval below 0); attribution only, never ships; grain 8 earns its keep |
| 2026-12-04 | 26f9f8a, `CorrectionHistoryQsearch=false`: arm A, stand-pat correction off; non-pawn weight 256, grain 8 and forced eval kept (#1024; option-only run on `main`, run `47225453113`, 0 of 20 shards favour it) | 26f9f8a (same commit, defaults: stand-pat correction on) | 36000 | 10+0.1 | **-106.49 +/- 2.81** | regression (fixed Night batch, interval below 0); attribution only, never ships; stand-pat correction carries the gain |
| 2026-12-03 | f69d6b3, `CorrectionHistoryNonPawnWeight=256`: non-pawn correction weight doubled again, to the raised maximum (#1039; PR #1047, run `47150220759`, 15 of 18 shards favour it) | f69d6b3 (same commit, defaults: weight 128, grain 8) | 19944 | 10+0.1 | **+5.09 +/- 3.54** (at stop) | gain (SPRT H1 [0, 3], LLR +3.29 at the third wave); default set to 256 |
| 2026-12-03 | 95ab87c, `CorrectionHistoryNonPawnWeight=128`: non-pawn correction weight doubled again, to the option's maximum (#1039; option-only run on `main`, run `47112888436`, 13 of 18 shards favour it) | 95ab87c (same commit, defaults: weight 64, grain 8) | 13284 | 10+0.1 | **+10.70 +/- 4.31** (at stop) | gain (SPRT H1 [0, 3], LLR +5.71 at the second wave); default set to 128 |
| 2026-12-03 | 24ca2d9, `CorrectionHistoryNonPawnWeight=64`: arm C, non-pawn correction weight doubled (#1039; option-only run on `main`, run `47085844843`, 14 of 18 shards favour it) | 24ca2d9 (same commit, defaults: weight 32, grain 8) | 6660 | 10+0.1 | **+12.06 +/- 6.00** (at stop) | gain (SPRT H1 [0, 3], LLR +3.39 at the first wave); default set to 64 |
| 2026-12-03 | 6be8241, `CorrectionHistoryNonPawnWeight=0 CorrectionHistoryGrain=5`: arm B, pawn-only correction at roughly main's faster loop (#1039; option-only run on `main`, run `46998331779`, 1 of 20 shards favour it) | 6be8241 (same commit, defaults: weight 32, grain 8) | 36000 | 10+0.1 | **-8.41 +/- 2.67** | regression (fixed Night batch, interval below 0); attribution only, never ships; defaults stay |
| 2026-12-02 | d0cef3e, `CorrectionHistoryNonPawnWeight=32`: two non-pawn correction tables added at weight 32/128 to the pawn table (#1026; PR #1036, run `46958214628`, 17 of 18 shards favour it) | 412d633 (`CorrectionHistoryNonPawnWeight=0`, no non-pawn tables) | 6660 | 10+0.1 | **+15.50 +/- 6.19** (at stop) | gain (SPRT H1 [0, 3], LLR +4.22 at the first wave); default set to 32 |
| 2026-12-02 | 811acab, `NullMoveDepthDivisor=3` head-to-head against the shipped 4: null-move R = 3 + min(depth / 3, 3) (#1030; option-only run on `main`, run `46775941246`, 3 of 20 shards favour it) | 811acab (same commit, divisor 4) | 36000 | 10+0.1 | **-6.46 +/- 2.62** | loss (fixed Night batch, interval below 0); default stays 4 |
| 2026-12-01 | 8de70ab, `CaptureSeePruningMargin=200` head-to-head against the shipped 100 (#1006; run `46712168345`) | 8de70ab (same commit, margin 100) | 19944 | 10+0.1 | **-1.79 +/- 3.55** (at stop) | no gain (SPRT H0 [0, 3]); default stays 100 |
| 2026-12-01 | d636d04, `NullMoveEvalGate=true`: null move tried only where the corrected static eval reaches beta (#1031; PR #1032, never merged, run `46541861125`, 13 of 20 shards favour it) | d636d04 (same commit, flag false) | 36000 | 10+0.1 | **+1.78 +/- 2.64** | inconclusive @ 36000 (fixed Night batch); fails Elo − err > 0, PR closed unmerged |
| 2026-11-30 | 411278b, `NullMoveDepthDivisor=4`: null-move R = 3 + min(depth / 4, 3) (#1012; PR #1022 merged default-off, option-only run on `main`, run `46390624235`) | 411278b (same commit, divisor 0) | 6660 | 10+0.1 | **+17.18 +/- 6.13** (at stop) | gain (SPRT H1 [0, 3], LLR +4.82 at the first wave); default set to 4 |
| 2026-11-30 | affb8ff, `CorrectionHistory=true CorrectionHistoryQsearch=true CorrectionHistoryForceEval=true CorrectionHistoryGrain=8`: correction history arm 2, stand-pat, every-node eval, grain 8 (#1011; run `46321659604`; PR #1023) | affb8ff (same commit, `CorrectionHistory=false`) | 36000 | 10+0.1 | **+58.55 +/- 2.73** | gain (fixed Night batch, Elo − err > 0); defaults set to the candidate values |
| 2026-11-29 | d54e063, `CorrectionHistory=true`: pawn-keyed correction history read by reverse and frontier futility, arm 1 (#1011; run `46290859580`; PR #1021) | d54e063 (same commit, flag false) | 26568 | 10+0.1 | **-0.22 +/- 3.03** | inconclusive @ 26568 (SPRT [0, 3], LLR -2.16); default stays off, flag kept for arm 2 |
| 2026-11-24 | 25f419b, `CaptureSeePruning=true CaptureSeePruningMargin=200`, arm B (#944; run `45389189332`; PR #1004) | 25f419b (same commit, flag false) | 20088 | 10+0.1 | **+3.55 +/- 3.47** | pass (fixed batch, owner gate exception); lower point estimate than arm A |
| 2026-11-24 | 25f419b, `CaptureSeePruning=true CaptureSeePruningMargin=100`, arm A (#944; run `45298012345`; PR #1004) | 25f419b (same commit, flag false) | 20088 | 10+0.1 | **+5.50 +/- 3.54** | pass (fixed batch, owner gate exception); arm B (margin 200) picks the default |
| 2026-11-12 | 118d6ea, `ReverseFutilityTtRefine=true`: reverse futility compares `max(static eval, TT lower bound)` (#545; run `43297598872`; PR #982) | 7f16db4 | 19944 | 10+0.1 | **+5.07 +/- 3.49** (at stop) | gain (SPRT H1 [0, 3]); default set to true |
| 2026-11-12 | 23ed0a0, `FrontierFutilityMaxDepth=2` (#634; run `43231859344`; PR #980) | 0ec5048 | 19944 | 10+0.1 | **+4.77 +/- 3.47** (at stop) | gain (SPRT H1 [0, 3]); default set to 2 |
| 2026-11-10 | cae205d, `LateMovePruningDepth2StoreUpper=true` (#972; run `42849368403`; disposable PR #976) | cae205d (same commit, flag false) | 13284 | 10+0.1 | **+6.30 +/- 4.31** (at stop) | gain (SPRT H1 [0, 3]); advance to fresh production review, no default flip |
| 2026-11-07 | f864646d, `LateMovePruningDepth3MinIndex=12` (#970; run `42363219133`) | f864646d (same commit, index 8) | 26568 | 10+0.1 | **-0.25 +/- 3.06** | inconclusive @ 26568; fails keep rule, default stays 8 |
| 2026-11-06 | 4a29cd0b, `QuietPawnEscapeBonus=1024` for ordinary quiets leaving enemy pawn coverage (#960; run `42237625821`) | 64172f4e | 26568 | 10+0.1 | **-1.70 +/- 3.03** | inconclusive @ 26568; fails keep rule, experiment abandoned |
| 2026-11-06 | c1d8a9eb, `QuietPawnThreatPenalty=1024` for ordinary quiets onto enemy pawn coverage (#960; run `42130451831`) | 64172f4e | 36000 | 10+0.1 | **-2.11 +/- 2.63** | inconclusive @ 36000; fails keep rule, experiment abandoned |
| 2026-11-03 | b38fa3a, `LateMovePruningDepth3=true`: late move pruning at parent depth 3 from index 8, with UPPER stored at alpha on a fail-low that skipped a move (#895; PR #951 merged default-off, option-only run on `main`, runs `41631693815` + `41669865683` replaying lost shard 6, 18 of 18 shards favour it, zero forfeits) | b38fa3a (same commit, flag off) | 26640 | 10+0.1 | **+12.47 +/- 3.02** | gain; passes the rule, default flips on |
| 2026-11-03 | 2d9cce2, `QuietSeePruningMargin=10`: depth 3 threshold -90 cp instead of -180, so quiet moves losing a pawn are also pruned (#946; no PR, option-only run on `main`, run `41541183202`, 7 of 18 shards favour it, zero forfeits) | 2d9cce2 (same commit, margin 20) | 26640 | 10+0.1 | **-0.00 +/- 3.02** | inconclusive @ 26640; fails the rule, default stays 20 |
| 2026-11-02 | 2eb52f6, `QuietSeePruningMaxDepth=4`: quiet SEE pruning extended to depth 4, threshold -320 cp (#943; no PR, option-only run on `main`, run `41486305457`, 9 of 18 shards favour it, zero forfeits) | 2eb52f6 (same commit, `MaxDepth=3`) | 26640 | 10+0.1 | **+0.64 +/- 3.02** | inconclusive @ 26640; fails the rule, default stays 3 |
| 2026-11-02 | 352954f, `QuietSeePruning=true`, arm A, depths 1-3 at margin 20: skips a late quiet move SEE says loses more than 20*depth^2 (#399; PR #941 merged default-off, option-only run on `main`, run `41434576766`, 16 of 18 shards favour it, zero forfeits) | 352954f (same commit, flag off) | 26640 | 10+0.1 | **+8.84 +/- 3.02** | gain; passes the ship rule, default changed to true |
| 2026-10-28 | b5231a2, `StabilityTimeFloor=30`: the stability floor cut further, against explicit 50 (#904; no PR, option-only run on `main`, run `40593727213`, 2 of 18 shards favour it, zero forfeits) | b5231a2 (same commit, floor 50) | 26640 | 10+0.1 | **-10.20 +/- 3.01** | regression; fails the ship rule, default stays 50 |
| 2026-10-26 | a6063d2, `StabilityTimeFloor=50` at **30+0.3**: harm check for #103's default (#920; option-only run on `main`, reference `StabilityTimeFloor=100`, run `40242553786`, **19 of 20 shards**, pooled locally, 9 of 19 favour it, zero forfeits) | a6063d2 (same commit, floor 100) | 9500 | 30+0.3 | **+3.22 +/- 4.89** | inconclusive @ 9500; no harm shown, default stays 50 |
| 2026-10-25 | ea91b0b, `SoftTimePercent=78`: every clock search's soft stop cut to 78% on top of floor 50, run A (#908; PR #910, never merged, run `40184736357`, 5 of 18 shards favour it, zero forfeits) | f562abc | 26640 | 10+0.1 | **-2.92 +/- 3.02** | park: upper bound +0.10 below +3; default stays 100 |
| 2026-10-25 | 79cc6c3, uniform soft-limit cut at matched time, `StabilityTimeFloor=100 UniformSoftPercent=55`: the control for #103's floor 50 (#905; no PR, throwaway branch `lab-905-uniform-soft`, never merged, run `40142881571`, 11 of 20 shards favour it, zero forfeits) | 79cc6c3 (same commit, defaults: floor 50) | 33200 | 10+0.1 | **+0.92 +/- 2.72** | allocation carries the gain; signal adds nothing measurable |
| 2026-10-24 | cf6709d, `StabilityTimeFloor=50` at **Threads=4**: harm check for #103's default (#906; no PR, option-only run on `main`, reference `StabilityTimeFloor=100`, run `40123111726`, 13 of 18 shards favour it, zero forfeits) | cf6709d (same commit, floor 100) | 6660 | 10+0.1 | **+5.48 +/- 5.99** | inconclusive @ 6660; no harm shown, default stays 50 |
| 2026-10-23 | f1956c5, `StabilityTimeFloor=50`: under a clock, the soft limit shrinks to 50% as the root move holds across completed depths (#103; PR #898, run `39928078074`, 18 of 18 shards favour it, zero forfeits) | 866ced1 | 26640 | 10+0.1 | **+12.37 +/- 3.04** | gain; passes the ship rule, default changed to 50 |
| 2026-10-23 | 0c434b0, `LateMovePruningMinIndex=6`: LMP from the seventh legal move instead of the ninth (#888; no PR, option-only run on `main`, 5 of 18 shards favour it) | 0c434b0 (same commit, default 8) | 28800 | 10+0.1 | **-1.76 +/- 2.95** | inconclusive @ 28800; fails the ship rule, default stays 8 |
| 2026-10-22 | d865270, CONFIRM arm B: `InternalIterativeReduction=true IirMinDepth=4` (#96; PR #885; confirms the screen's arm B on openings 9,991-23,310, 16 of 18 shards favour it) | a9b4e60 | 26640 | 10+0.1 | **+9.18 +/- 3.10** | gain; passes the ship rule, default changed to on at 4 |
| 2026-10-22 | adb3267, SCREEN arm B: `InternalIterativeReduction=true IirMinDepth=4` (#96; PR #885; best of two by 3.0 sigma, confirmed by the CONFIRM row) | 34a4ab8 | 9990 | 10+0.1 | **+9.11 +/- 5.04** | gain |
| 2026-10-22 | adb3267, SCREEN arm A: `InternalIterativeReduction=true IirMinDepth=5` (#96; PR #885) | 34a4ab8 | 9990 | 10+0.1 | **+1.43 +/- 4.96** | inconclusive @ 9990 |
| 2026-10-22 | cd78e8d, `LateMovePruningMinIndex=8`: LMP from the ninth legal move instead of the thirteenth, at every node (#869; PR #883, run `39689240396`, 12 of 18 shards favour it, zero forfeits) | 1a36927 | 28800 | 10+0.1 | **+3.98 +/- 2.95** | gain; passes the ship rule, default changed to 8 |
| 2026-10-21 | d9ca256, capture history with `CaptureHistoryDivisor=16` set over UCI: the entry divided by 16, too little to reorder captures across victim classes (#871; PR #873, never merged) | a44e30e | 26640 | 10+0.1 | **-1.37 +/- 3.08** | inconclusive @ 26640; fails the ship rule |
| 2026-10-21 | d9ca256, capture history with `CaptureHistoryDivisor=8`: the entry divided by 8 before it joins the capture score (#871; PR #873, never merged) | a44e30e | 26640 | 10+0.1 | **+0.95 +/- 3.11** | inconclusive @ 26640; fails the ship rule |
| 2026-10-21 | 8908cbd, capture history: a per-thread `[piece, to][victim]` table read inside each SEE capture tier (#871; PR #873, never merged) | a44e30e | 26640 | 10+0.1 | **-1.66 +/- 3.09** | inconclusive @ 26640 |
| 2026-10-20 | 58224b9, `LateMovePruningNotImprovingCut=4`: LMP index 12 - 4 at not-improving nodes (#851; PR #862, never merged) | e11bbe4 | 32000 | 10+0.1 | **+1.79 +/- 2.82** | inconclusive @ 32000 |
| 2026-10-19 | e6cd42f, `ReverseFutilityImprovingRelief=50`: RFP slack `margin*depth - 50` at improving nodes, floored at 0 (#851; PR #854, never merged) | 03141cb | 19980 | 10+0.1 | **-2.75 +/- 3.54** | inconclusive @ 19980 |
| 2026-10-19 | 6b24787, `LmrImprovingRelief=1`: R - 1 at improving nodes, after the history clamp (#848; PR #849, never merged) | 719af11 | 19980 | 10+0.1 | **-13.71 +/- 3.56** | regression |
| 2026-10-18 | d7b7939, `LmrImprovingOffset=1`: R + 1 at non-improving nodes, before the `depth-2` cap (#848; PR #849, never merged) | 719af11 | 19980 | 10+0.1 | **-1.06 +/- 3.56** | inconclusive @ 19980 |
| 2026-10-17 | eac04e2, staged move generation in `pvs()` (#839; node-identical, a speed change only) | 12bf7d1 | 19980 | 10+0.1 | **+2.96 +/- 3.49** | inconclusive @ 19980 |
| 2026-10-17 | df34ce5, per-thread pawn-structure cache (#837; node-identical, a speed change only) | 295fa5f | 19980 | 10+0.1 | **+10.78 +/- 3.50** | gain |
| 2026-10-16 | 83b4cf9, static evaluation in the TT entry (#832; node-identical, a speed change only) | 0fb63d0 | 19980 | 10+0.1 | **+14.82 +/- 3.53** | gain |
| 2026-10-16 | cced4d1, legal-only move lists at in-check nodes (#823; node-identical, a speed change only) | 663e2c5 | 23976 | 10+0.1 | **+30.36 +/- 3.23** | gain |
| 2026-10-15 | 8218d61, early TT prefetch from the predicted child key (#825; 17 of 18 shards) | f551ad2 | 24548 | 10+0.1 | **-0.08 +/- 3.18** | discarded |
| 2026-10-13 | cd97a1f, SCREEN arm B: `LmrHistoryDivisor=32` (#816; best of three by 0.0 sigma, not confirmed) | cd97a1f (at the shipped default `LmrHistoryDivisor=64`; both sides are one binary, so the delta is a runtime option) | 6660 | 10+0.1 | **+0.52 +/- 6.18** | inconclusive @ 6660 |
| 2026-10-13 | cd97a1f, SCREEN arm C: `LmrHistoryDivisor=128` (#816) | cd97a1f (at the shipped default `LmrHistoryDivisor=64`; both sides are one binary, so the delta is a runtime option) | 6660 | 10+0.1 | **+0.42 +/- 6.27** | inconclusive @ 6660 |
| 2026-10-13 | cd97a1f, SCREEN arm A: `LmrHistoryDivisor=16` (#816) | cd97a1f (at the shipped default `LmrHistoryDivisor=64`; both sides are one binary, so the delta is a runtime option) | 6660 | 10+0.1 | **-0.78 +/- 6.23** | inconclusive @ 6660 |
| 2026-10-13 | cd97a1f, CONFIRM `LmrLogDivisor=175` (#816; selected by the screen below, fresh openings 50,000-63,319) | cd97a1f (at the shipped default `LmrLogDivisor=150`; both sides are one binary, so the delta is a runtime option) | 26640 | 10+0.1 | **+0.89 +/- 3.12** | inconclusive @ 26640 |
| 2026-10-12 | b41d23e, SCREEN arm C: `LmrLogDivisor=175` (#816; best of three by 2.6 sigma; not confirmed, see the CONFIRM row) | b41d23e (at the shipped default `LmrLogDivisor=150`; both sides are one binary, so the delta is a runtime option) | 6660 | 10+0.1 | **+3.65 +/- 6.31** | inconclusive @ 6660 |
| 2026-10-12 | b41d23e, SCREEN arm B: `LmrLogDivisor=125` (#816) | b41d23e (at the shipped default `LmrLogDivisor=150`; both sides are one binary, so the delta is a runtime option) | 6660 | 10+0.1 | **-4.59 +/- 6.19** | inconclusive @ 6660 |
| 2026-10-12 | b41d23e, SCREEN arm A: `LmrLogDivisor=100` (#816) | b41d23e (at the shipped default `LmrLogDivisor=150`; both sides are one binary, so the delta is a runtime option) | 6660 | 10+0.1 | **-5.90 +/- 6.40** | inconclusive @ 6660 |
| 2026-10-11 | 3c5faee, CONFIRM `LmrLogBase=100 LmrLogDivisor=150`, shipped as the default (#809; selected by the screen below, fresh openings 9,991-22,482) | f47da71 (sqrt base; 3c5faee at its default `LmrLogDivisor=0` is node-identical to it) | 24984 | 10+0.1 | **+15.14 +/- 3.23** | gain |
| 2026-10-11 | 6528d36 (3c5faee less a test fix), SCREEN arm C: `LmrLogBase=100 LmrLogDivisor=150` (#809; 5 of 6 shards) | f47da71 (sqrt base) | 5550 | 10+0.1 | **+15.16 +/- 6.92** | discarded |
| 2026-10-11 | 6528d36 (3c5faee less a test fix), SCREEN arm B: `LmrLogBase=100 LmrLogDivisor=175` (#809) | f47da71 (sqrt base) | 6660 | 10+0.1 | **+14.25 +/- 6.27** | discarded |
| 2026-10-11 | 6528d36 (3c5faee less a test fix), SCREEN arm A: `LmrLogBase=75 LmrLogDivisor=225` (#809) | f47da71 (sqrt base) | 6660 | 10+0.1 | **-4.07 +/- 6.15** | discarded |
| 2026-10-11 | f94ba49, probe: `SingularNegativeExtension=2 SingularNegativeExtensionMinDepth=8`, never merged (#806) | 21cc9ba (negative extension off; f94ba49 is 21cc9ba plus the gate option) | 26640 | 10+0.1 | **-0.65 +/- 3.00** | inconclusive @ 26640 |
| 2026-10-11 | 1d6d8a7, singular negative extension: `SingularNegativeExtension=2`, feature deleted (#803; one pre-registered run, ship iff lower bound > 0) | 1d6d8a7 (with `SingularNegativeExtension=0`; both sides are one binary, so the delta is a runtime option) | 26640 | 10+0.1 | **-2.87 +/- 3.06** | inconclusive @ 26640 |
| 2026-10-11 | 27fb2db, singular negative extension: `SingularNegativeExtension=1`, kept default-off (#798; one pre-registered run, ship iff lower bound > 0) | 27fb2db (with `SingularNegativeExtension=0`; both sides are one binary, so the delta is a runtime option) | 19980 | 10+0.1 | **-1.46 +/- 3.54** | inconclusive @ 19980 |
| 2026-10-10 | 81a7008, singular multi-cut: `SingularMultiCut=true`, shipped as the default (#795; one pre-registered run, ship iff lower bound > 0) | 81a7008 (with `SingularMultiCut=false`; both sides are one binary, so the delta is a runtime option) | 19980 | 10+0.1 | **+8.38 +/- 3.55** | gain |
| 2026-10-09 | c16e692, TT bucket prefetch in `DoMove` and `DoNullMove` (#776; the lab builds GCC, the shipping build is clang-cl) | f07859d | 26640 | 10+0.1 | **+16.58 +/- 3.07** | gain |
| 2026-10-09 | 98b2a07, SCREEN arm C: `SingularTtDepthMargin=3`, the null control (#722) | 98b2a07 (at the shipped singular defaults, TT depth margin 3; both sides are one binary, so the delta is a runtime option) | 8880 | 10+0.1 | **-0.55 +/- 5.29** | calibration |
| 2026-10-09 | 98b2a07, SCREEN arm B: `SingularTtDepthMargin=4` (#722) | 98b2a07 (at the shipped singular defaults, TT depth margin 3; both sides are one binary, so the delta is a runtime option) | 8880 | 10+0.1 | **-0.16 +/- 5.30** | inconclusive @ 8880 |
| 2026-10-09 | 98b2a07, SCREEN arm A: `SingularTtDepthMargin=2` (#722) | 98b2a07 (at the shipped singular defaults, TT depth margin 3; both sides are one binary, so the delta is a runtime option) | 8880 | 10+0.1 | **-3.09 +/- 5.26** | inconclusive @ 8880 |
| 2026-10-06 | c82dc6e (main after #748, the lock-free transposition table, #747) at `Threads=4` on both sides, concurrency 1 | 79c3217 (at `Threads=4`) | 6624 | 10+0.1 | **+25.06 +/- 6.23** | gain |
| 2026-10-06 | 994e288, lock-free transposition table (#747; the lab builds GCC, where the locks cost 32.9% of CPU against 9.4% on the shipping clang-cl) | 79c3217 | 19980 | 10+0.1 | **+18.31 +/- 3.54** | gain |
| 2026-10-06 | 16c938c, CONFIRM `LmrHistoryDivisor=16` (#735; selected by the 32/16/1 screen below, fresh openings 19,981-32,328) | 16c938c (at the shipped default `LmrHistoryDivisor=64`; both sides are one binary, so the delta is a runtime option) | 24696 | 10+0.1 | **+2.98 +/- 3.23** | inconclusive @ 24696 |
| 2026-10-06 | d1d6f9c, SCREEN arm B: `LmrHistoryDivisor=16` (#735; best of three, uncorrected; not confirmed, see the CONFIRM row) | d1d6f9c (at the shipped default `LmrHistoryDivisor=64`; both sides are one binary, so the delta is a runtime option) | 6660 | 10+0.1 | **+6.99 +/- 6.16** | gain |
| 2026-10-06 | d1d6f9c, SCREEN arm C: `LmrHistoryDivisor=1` (#735) | d1d6f9c (at the shipped default `LmrHistoryDivisor=64`; both sides are one binary, so the delta is a runtime option) | 6660 | 10+0.1 | **+5.22 +/- 6.27** | inconclusive @ 6660 |
| 2026-10-06 | d1d6f9c, SCREEN arm A: `LmrHistoryDivisor=32` (#735) | d1d6f9c (at the shipped default `LmrHistoryDivisor=64`; both sides are one binary, so the delta is a runtime option) | 6660 | 10+0.1 | **-0.89 +/- 6.17** | inconclusive @ 6660 |
| 2026-10-05 | 9ab1759, arm C: `LmrHistoryDivisor=64`, shipped as the default (#730; best of three, uncorrected) | 2201b87 | 6660 | 10+0.1 | **+10.23 +/- 6.25** | gain |
| 2026-10-05 | 9ab1759, arm B: `LmrHistoryDivisor=256` (#730) | 2201b87 | 6660 | 10+0.1 | **+3.60 +/- 6.31** | inconclusive @ 6660 |
| 2026-10-05 | 9ab1759, arm A: `LmrHistoryDivisor=512` (#730) | 2201b87 | 6660 | 10+0.1 | **+2.50 +/- 6.21** | inconclusive @ 6660 |
| 2026-10-05 | 08bc34c, SCREEN arm B: `ReverseFutilityMaxDepth=5` (#502) | 08bc34c (at the shipped default `ReverseFutilityMaxDepth=3`, margin 100; both sides are one binary, so the delta is a runtime option) | 9990 | 10+0.1 | **+3.23 +/- 5.00** | inconclusive @ 9990 |
| 2026-10-05 | 08bc34c, SCREEN arm A: `ReverseFutilityMaxDepth=1` (#502) | 08bc34c (at the shipped default `ReverseFutilityMaxDepth=3`, margin 100; both sides are one binary, so the delta is a runtime option) | 9990 | 10+0.1 | **-9.29 +/- 5.04** | screen, rejected |
| 2026-10-05 | 08bc34c, SCREEN arm C: `ReverseFutilityMargin=200` (#502) | 08bc34c (at the shipped default `ReverseFutilityMargin=100`, band <= 3; both sides are one binary, so the delta is a runtime option) | 8880 | 10+0.1 | **-8.65 +/- 5.45** | screen, rejected |
| 2026-10-05 | 08bc34c, SCREEN arm B: `ReverseFutilityMargin=150` (#502) | 08bc34c (at the shipped default `ReverseFutilityMargin=100`, band <= 3; both sides are one binary, so the delta is a runtime option) | 8880 | 10+0.1 | **-2.23 +/- 5.36** | inconclusive @ 8880 |
| 2026-10-05 | 08bc34c, SCREEN arm A: `ReverseFutilityMargin=75` (#502) | 08bc34c (at the shipped default `ReverseFutilityMargin=100`, band <= 3; both sides are one binary, so the delta is a runtime option) | 8880 | 10+0.1 | **+1.13 +/- 5.32** | inconclusive @ 8880 |
| 2026-10-04 | 55e68c4, SCREEN arm B: `SeePruningMargin=200` (#398) | 55e68c4 (at the shipped default `SeePruningMargin=0`; both sides are one binary, so the delta is a runtime option) | 9990 | 10+0.1 | **-17.19 +/- 5.19** | screen, rejected |
| 2026-10-04 | 55e68c4, SCREEN arm A: `SeePruningMargin=100` (#398) | 55e68c4 (at the shipped default `SeePruningMargin=0`; both sides are one binary, so the delta is a runtime option) | 9990 | 10+0.1 | **-1.25 +/- 5.05** | screen, rejected |
| 2026-10-04 | ff6f5cc, SCREEN arm C: min depth 6, the null control (#713) | ff6f5cc (at the shipped singular defaults, min depth 6 and margin factor 1; both sides are one binary, so the delta is a runtime option) | 8880 | 10+0.1 | **+0.39 +/- 5.35** | calibration |
| 2026-10-04 | ff6f5cc, SCREEN arm B: min depth 5 (#713) | ff6f5cc (at the shipped singular defaults, min depth 6 and margin factor 1; both sides are one binary, so the delta is a runtime option) | 8880 | 10+0.1 | **-1.92 +/- 5.42** | inconclusive @ 8880 |
| 2026-10-04 | ff6f5cc, SCREEN arm A: min depth 4 (#713) | ff6f5cc (at the shipped singular defaults, min depth 6 and margin factor 1; both sides are one binary, so the delta is a runtime option) | 8880 | 10+0.1 | **+1.13 +/- 5.31** | inconclusive @ 8880 |
| 2026-10-04 | ee45484 (engine source identical to 4dafbdd) with `SingularMinDepth=6 SingularMarginFactor=1` over UCI, CONFIRMATION on openings 26,641-36,630 (#702) | 4dafbdd (at the shipped singular defaults, min depth 8 and margin factor 2; the engine source is identical on both sides, so the delta is a runtime option) | 19980 | 10+0.1 | **+20.07 +/- 3.58** | gain |
| 2026-10-03 | a922cee (engine source identical to 4dafbdd), SCREEN 2 arm C: min depth 6, factor 1 (#702) | 4dafbdd (at the shipped singular defaults, min depth 8 and margin factor 2; the engine source is identical on both sides, so the delta is a runtime option) | 8880 | 10+0.1 | **+19.51 +/- 5.38** | screen, leader |
| 2026-10-03 | a922cee, SCREEN 2 arm B: min depth 8, factor 0 (#702) | 4dafbdd (at the shipped singular defaults, min depth 8 and margin factor 2; the engine source is identical on both sides, so the delta is a runtime option) | 8880 | 10+0.1 | **+8.61 +/- 5.43** | screen |
| 2026-10-03 | a922cee, SCREEN 2 arm A: min depth 8, factor 1 (#702) | 4dafbdd (at the shipped singular defaults, min depth 8 and margin factor 2; the engine source is identical on both sides, so the delta is a runtime option) | 8880 | 10+0.1 | **+7.00 +/- 5.27** | screen |
| 2026-10-03 | 4dafbdd, SCREEN 1 arm C: min depth 10, factor 2 (#702) | 4dafbdd (at the shipped singular defaults, min depth 8 and margin factor 2; the engine source is identical on both sides, so the delta is a runtime option) | 8880 | 10+0.1 | **-8.37 +/- 5.53** | screen, rejected |
| 2026-10-03 | 4dafbdd, SCREEN 1 arm B: min depth 8, factor 4 (#702) | 4dafbdd (at the shipped singular defaults, min depth 8 and margin factor 2; the engine source is identical on both sides, so the delta is a runtime option) | 8880 | 10+0.1 | **-10.45 +/- 5.45** | screen, rejected |
| 2026-10-03 | EXPLORATORY: arm A (min depth 8, factor 1) pooled over both screens (#702) | 4dafbdd (at the shipped singular defaults, min depth 8 and margin factor 2; the engine source is identical on both sides, so the delta is a runtime option) | 17760 | 10+0.1 | **+8.06 +/- 3.79** | screen, pooled |
| 2026-10-03 | 4dafbdd, SCREEN 1 arm A: min depth 8, factor 1 (#702) | 4dafbdd (at the shipped singular defaults, min depth 8 and margin factor 2; the engine source is identical on both sides, so the delta is a runtime option) | 8880 | 10+0.1 | **+9.12 +/- 5.44** | screen, leader |
| 2026-10-02 | 48a31ad built with `-DSTRAT_SINGULAR_EXTENSIONS=ON`, singular extensions on (min depth 8, TT depth margin 3, margin factor 2, #95) | 48a31ad (the same binary with `SingularExtensions=false`; the delta is a runtime option, not a code change) | 19980 | 10+0.1 | **+22.90 +/- 3.60** | gain |
| 2026-09-30 | 17cf5a3 (continuation history, 1-ply and 2-ply rows feeding quiet ordering, #664) | 481aa97 | 19980 | 10+0.1 | **+6.90 +/- 3.60** | gain |
| 2026-09-29 | 3cff801 (PROBE: continuation history with 1-ply rows only, #664; the branch is deleted, rebuild as 17cf5a3 with `continuation_history_plies` 1) | 481aa97 | 19980 | 10+0.1 | **+0.78 +/- 3.58** | non-regression |
| 2026-09-29 | 455352e (opposite-coloured bishops with 1-2 pawns against none scaled to 4/16 and 8/16, #599; engine code unchanged since the run, comments aside) | 0c01b00 | 19980 | 10+0.1 | **+1.23 +/- 3.54** | non-regression |
| 2026-09-28 | dc19de5 (history malus for searched quiets and gravity-bounded updates, #651; engine code unchanged since the run, comments aside) | 5205819 | 19980 | 10+0.1 | **+13.20 +/- 3.61** | gain |
| 2026-09-28 | e11a58a (deepening stops early only on a mate score, not on a short PV, #652) | f58f052 | 19980 | 10+0.1 | **+2.89 +/- 3.48** | non-regression |
| 2026-09-18 | e2ff7d2 with `Contempt=20` set over UCI on the candidate only, now tinting the draws the evaluator settles as well as those the search detects (#452) | e2ff7d2 (the same commit at its shipped default `Contempt=0`; the delta is a runtime option, not a code change) | 19980 | 10+0.1 | **-0.85 +/- 3.60** | no effect |
| 2026-09-18 | c117c7a with `Contempt=20` set over UCI on the candidate only (#452) | c117c7a (the same commit at its shipped default `Contempt=0`; the delta is a runtime option, not a code change) | 19980 | 10+0.1 | **+0.77 +/- 3.58** | non-regression |
| 2026-09-14 | a0e2a14 (depth-2 late move pruning, legal index 12, #547) | 30a5d46 | 19980 | 10+0.1 | **+16.48 +/- 3.50** | gain |
| 2026-09-14 | 0722ee5 (TT generation advances once per search; deeper same-key store beats the PV bonus, #544) | 19ff12b | 19980 | 10+0.1 | **+1.11 +/- 3.48** | non-regression |
| 2026-09-12 | ad7a422 (BUNDLED: compact TT + `Hash` default 192->256, #442) | c191d08 | 20000 | 18+0.18 | **+0.09 +/- 3.34** | no effect |
| 2026-09-11 | d7458e3 (compact TT: 16-byte packed entries, aligned 64-byte buckets, equal-capacity case, #442) | b53d457 | 19980 | 10+0.1 | **+5.69 +/- 3.42** | gain |
| 2026-09-11 | 91de4e7 (depth-1 frontier futility, level 2, #504) | 0d9ae52 | 19980 | 10+0.1 | **+23.39 +/- 3.46** | gain |
| 2026-09-09 | d51803a (reverse futility pruning enabled, #87) | 12d5e19 | 19980 | 10+0.1 | **+44.62 +/- 3.66** | gain |
| 2026-09-05 | 86877f7 (minor-piece outposts, #112) | 9708c65 | 19980 | 10+0.1 | **+8.05 +/- 3.63** | gain |
| 2026-09-03 | 0c64b7f (EXPERIMENT: middlegame `ISOLATED_PAWN_PENALTY` suppressed on the king's three files, #460) | 65e3f76 | 19980 | 10+0.1 | **+0.23 +/- 3.62** | no effect |
| 2026-09-03 | e73d3f2 (ABLATION: `eval_castling` zeroed, #460) | 65e3f76 | 19980 | 10+0.1 | **-9.98 +/- 3.73** | regression |
| 2026-09-03 | 40d62b1 (middlegame king PST flattened to zero, #97 PR 4) | 0eb981a (the #455 merge; the true merge base 41f6f2a differs from it by documentation only) | 19980 | 10+0.1 | **+18.54 +/- 3.62** | gain |
| 2026-09-03 | 62c12eb (king safety: shelter, storm, king-file openness and attack pressure, #97 PRs 1-3) | e0eb564 (`king-safety-pre`, fork point of the series, not of one change) | 19980 | 10+0.1 | **+32.81 +/- 3.79** | gain |
| 2026-09-02 | 0e5e9c3 (pawnless K+R vs K+R scaled to 4/16, #436) | 8fd70c3 | 19980 | 10+0.1 | **+1.32 +/- 3.54** | non-regression |
| 2026-09-01 | e792a81 (all of #128: exact-draw classes, scaled rook endings, the wrong-bishop fortress, the mop-up gate and the quiescence guard) | b3ab55a (fork point of the arc, not of one change) | 19980 | 10+0.1 | **+1.98 +/- 3.48** | non-regression |
| 2026-08-29 | ff5d2f5 (LMR depth clamp keeps one main-tree ply, #363) | be5ca11 | 19980 | 10+0.1 | **+9.64 +/- 3.63** | gain |
| 2026-08-28 | a7a49d4 (SEE pruning in quiescence, #86 PR 3) | 643dcd0 | 19980 | 10+0.1 | **+18.41 +/- 3.62** | gain |
| 2026-08-17 | d8f0f54 (officer captures in `ComputeCaptures()`, #306) | 6dcb9a1 | 1200 | 10+0.1 | **+340.03 +/- 26.10** | gain |
| 2026-08-17 | f253b3f (the whole #237 search-instability arc: #300, #304, #311, #316, #313, #318) | bda2cc4 (fork point of the arc, not of one change) | 19980 | 10+0.1 | **+360.84 +/- 6.38** | gain |
| 2026-08-09 | a6bd461 (passed + backwards pawns, RETUNED, #116) | eb8fcb9 | 19980 | 10+0.1 | **+31.58 +/- 4.28** | gain |
| 2026-08-09 | 412cd39 (passed + backwards pawns, FIRST version, #116) | eb8fcb9 | 19980 | 10+0.1 | **-11.52 +/- 4.36** | regression |
| 2026-08-07 | 95300b4 (mobility, #98 + #113) | fc5d4bd | 19980 | 10+0.1 | **+38.34 +/- 4.26** | gain |

## Row detail

Same order as the table above. A row with nothing to add beyond its verdict has no section here.

### 2027-01-02 -- d6765645, `CorrectionHistoryNonPawnWeight=128` (#1237) (13284 games)

Ptnml [143, 1499, 3045, 1806, 149]. The step from 128 to 256 had gained on the classical evaluation (2026-12-03 row), but at grain 8 and before the continuation and minor tables, so the reversal is not shown to come from the network. A lower weight also slows learning, which this run does not separate from the smaller correction. No weight below 128 has been played with the network.

### 2027-01-02 -- 1a63f1e1, `DeltaPruningMargin` 250 and 300 against 200 (#1220) (18000 games per arm)

Ptnml: 250 [210, 2180, 4141, 2249, 220], 300 [158, 2186, 4232, 2219, 205]. Two arms of one Max batch, openings 1-18000. 300 is the better of two arms 0.5 sigma apart, so its figure reads high by roughly 0.8 Elo. Depth hardly moved: -0.009 plies [-0.014, -0.004] at 250 and -0.020 [-0.025, -0.016] at 300 ([`lab-depth.md`](lab-depth.md) method). A gain of 1 or 2 Elo from a wider margin is not ruled out.

### 2027-01-01 -- 66dfb54f, `ReverseFutilityMargin=60` (#1230) (6660 games)

Ptnml [80, 843, 1563, 778, 66]. The value came from a wrong-cut count: at 60 the network's borderline cuts disagreed with a deeper search about as often as the classical evaluation's did at 75. That did not predict Elo. The lower margin read deeper, +0.108 plies [+0.100, +0.116] ([`lab-depth.md`](lab-depth.md)), and still did not gain. No margin above 75, or between 60 and 75, has been played with the network.

### 2027-01-01 -- 142ad136, `MateDistancePruning=true` (#1231) (26568 games)

Ptnml [266, 3099, 6455, 3194, 270]. Bench unresolved: -0.16% nps, 95% interval [-1.36%, +1.05%] (clang-cl).

### 2027-01-01 -- 148339b9, `semiotic` replaces `artemis` (#1217) (36000 games)

Ptnml [221, 2667, 7699, 6372, 1041]. Bench over different trees, pooled: -3.8% nps with GCC 15.2 in WSL, -14.2% with clang-cl on Windows (-17.5% with three engines running), so the shipping Windows build may gain less than this GCC run shows. The network and its fitted scale were changed together and not separated. Against the classical evaluation, not `artemis`, it also solves more tactics at equal nodes: at 2M nodes WAC-300 288 against 281 and ECM-183 135 against 101 (medians of seven runs, `measure_epd_solves.py`, clang-cl at 4d332b8f).

### 2026-12-31 -- 35ccc863, `NnueScale` 370, 575 and 690 against 460 (#856) (6696 games per arm)

Ptnml: 370 [100, 910, 1516, 743, 79], 575 [102, 864, 1529, 774, 79], 690 [218, 1120, 1414, 552, 44]. The best scale most likely lies between 370 and 575; the run does not show that it is 460. Delta pruning's fixed 200 cp margin was not moved with the scale, so part of the loss at 575 and 690 may be its doing. The engine's own score also decides when a game is resigned, so a larger scale resigns at a smaller real deficit; that was not separated.

### 2026-12-30 -- 2f6bd891, `NnueEval=true` (#856) (6660 games)

Ptnml [0, 1, 49, 340, 2940]. Bench about -34% nps with the network on, over different trees. At a 96.69% score the Elo scale is steep, so read the size as very large rather than as a precise figure. Tablebase-won bare-king endings (six had too many pieces for the tables and were counted as won): the network reached 96 and won all, the classical side 7 and won all; none was KBN-K or KBB-K for the network, so its low scores there stay untested in games.

### 2026-12-29 -- 35773b34, delta-pruned checking captures before a razor cut (#1212) (26568 games)

Ptnml [1023, 3096, 5146, 3011, 1008], interval [-4.56, +1.55]. The rule, fixed before dispatch, stops a true -2 only 25% of the time and a true -4 74% (simulated), so a small loss is not ruled out. What it buys is one known miss: WAC-004 at 4 threads and depth 5 went from 37 misses in 5000 searches to 0.

### 2026-12-29 -- 98af9997, `LmrLogDivisor=175` (#1196) (26568 games)

Ptnml [989, 3085, 5102, 3042, 1066]. Openings start at offset 99828, after #1198 arm 2's. The LLR stayed near zero after every wave (+0.10, +0.49, -0.27, -0.06), so more games would most likely be undecided too. The smaller reductions cost depth, -0.216 plies [-0.220, -0.212] ([`lab-depth.md`](lab-depth.md) method), without a resolved Elo change.

### 2026-12-28 -- a72b0b24, `ReverseFutilityMargin=75` (#1198) (19944 games)

Ptnml [714, 2280, 3787, 2396, 795]. Openings start at offset 86544, after arm 1's.

### 2026-12-28 -- fc625664, unchanged LMR reduction at PV nodes (#1199) (19944 games)

Ptnml [814, 2353, 3823, 2232, 750], interval [-7.89, -0.78]. It searched deeper and still did not gain: +0.194 plies [+0.189, +0.198] ([`lab-depth.md`](lab-depth.md) method), because the reduced moves are searched shallower at the same nominal depth. The screen had shown the same trade: 56.4% fewer nodes than no PV reduction against 48.6%, but 1.83% of reduced fail-lows beating alpha at full depth against 1.09%.

### 2026-12-27 -- 0bad69ce, `ReverseFutilityMaxDepth=5` (#1198) (26568 games)

Ptnml [1056, 3063, 5072, 3096, 997]. Both sides played with `LmrPvNodes=true`, not that commit's default: #1195 had passed its run (`52014219446`) but was not merged at dispatch. PR #1202 has since made it the default, with no other functional search change after 0bad69ce. Openings start at offset 73260. The deeper band bought no depth: +0.005 plies ([`lab-depth.md`](lab-depth.md) method).

### 2026-12-27 -- 0bad69ce, LMR at PV nodes below the root (#1195) (36000 games)

Ptnml [1093, 3672, 6870, 4654, 1711]. Bench +0.14% nps [-1.18, +1.47] with the option off, unresolved. The run compares one ply less than the non-PV reduction against no reduction; the unchanged non-PV reduction was played later and did not pass (#1199, the 2026-12-28 row).

### 2026-12-26 -- c3528304, safe quiet checks before a razor cut (#1187) (19944 games)

Ptnml [734, 2414, 3803, 2277, 744], interval [-5.55, +1.48]. Bench -1.05% nps [-1.41%, -0.68%] for finding the checks, on the design's probe build. A tactical fix, shipped on a rule fixed before dispatch: on H0 or a cap fail it ships unless Elo + err < 0 (here +1.48), so strength is unresolved, not shown neutral, and by simulation the rule stops a true -4 only about half the time. What it buys is tactics: at 2M nodes WAC-300 goes from 265 to 276 solved and ECM-183 from 79 to 88 (medians of seven runs), 10 positions reliably gained and none lost. The 6.0% of razor cuts that have a safe quiet check were wrong 2.37% of the time (2.41 / 2.30 / 1.61% at depth 1 / 2 / 3), against 0.45% over all cuts and 0.48% for a random sample of the same size.

### 2026-12-25 -- ba2f00ad, `StabilityTimeFloor=70` vs 50 at 30+0.3 (#948) (9720 games)

Ptnml [267, 1156, 2006, 1149, 282], interval [-3.88, +5.52]. The upper bound is just above the +5 below which #948 parks the route, so its rule reads inconclusive and stops there. Time per move was not compared between the sides.

### 2026-12-22 -- f478a9c3, razoring margin 150 (#1130) (26568 games)

Ptnml [921, 3091, 5116, 3164, 992], interval [-0.21, +5.83]. The run shows red because wave 2 lost shard 14 to its runner; the run replayed it, and the pool is complete. The tactical suite was not run at 150.

### 2026-12-22 -- f478a9c3, razoring margin 200 (#1130) (36000 games)

Ptnml [1194, 4111, 6984, 4363, 1348]. The exe tactical suite at 200 misses WAC-012 (mate in 2) at depths 5 and 6 and finds it from 7; at 250 it is found from 5.

### 2026-12-20 -- 68f12b04, qsearch delta-prune fail-low bound (#1138) (26568 games)

Ptnml [998, 3096, 5150, 3041, 999], interval [-3.74, +2.35]. A soundness fix, shipped on a rule fixed before dispatch: on H0 or a cap fail it ships unless Elo + err < 0 (here +2.36), so strength is unresolved, not shown neutral. What it buys is WAC-004's 4-thread hxg6#: GCC at depth 5 went from 86/100 misses to 0/100.

### 2026-12-15 -- 44536f5a, history pruning at every depth (#1070) (15998 games)

Ptnml [741, 2106, 2998, 1678, 476], pooled locally from each shard's last log line, because the cancelled run has no aggregate. **Stopped early because after ~16k games the average sat around -20 Elo:** passing would have needed the remaining ~20k games to average about +19. Stop a run early only when the result is far from the bar like this; a run at -5 with 80% of its games played can still turn around, or a small change to the algorithm could reverse it.

### 2026-12-15 -- 742cf3a2, tempo term 20 cp (#1025) (36000 games)

Ptnml [1271, 4230, 6958, 4222, 1319], interval [-1.75, +3.44]. At 20 the tree grew 14% in nodes (200 positions, depth 12) without more aspiration failures; the prior was 0 to +3 Elo, since correction history already learns most of the offset.

### 2026-12-14 -- 8ab6edb3, aspiration widening factor 3 (#1112) (36000 games)

Ptnml [1241, 4188, 7079, 4296, 1196]. Run although the node screen said park (+0.6% ± 2.0% nodes for both 3 and 4). Factor 4 was not played.

### 2026-12-14 -- ef745769, minor-piece correction history, arm K (#1080) (26568 games)

Ptnml [948, 3042, 5065, 3201, 1028], openings just past arm A's planned range (`opening_offset=13284`). Where a knight or bishop is on the board, the control drops the minor entry from the correction and scales the other tables' sum by 7/6 instead (6/5 without a last move), so both sides move a correction 1.75 cp per unit of bonus (1.50 without a last move), before gravity; it still loads the entry and teaches the table. The gain is therefore not just the faster loop, but the control was never measured against main, and the size of the two sides' corrections was not compared on these builds.

### 2026-12-13 -- ef745769, minor-piece correction history, arm A (#1080) (19944 games)

Ptnml [709, 2253, 3806, 2398, 806]. Bench -0.94% nps at weight 128 against weight 0 (clang-cl). The table also raises the correction step from 1.50 to 1.75 cp per unit of bonus, and this run does not separate the key from that faster loop.

### 2026-12-13 -- 2855edaa, aspiration half-width 25 (#409) (19944 games)

Ptnml [646, 2277, 3834, 2444, 771]. 25 was picked from several widths on a fixed-depth node screen; no other width has a lab run.

### 2026-12-13 -- 888fd457, continuation-keyed correction history, arm K (#1080) (6660 games)

Ptnml [228, 705, 1291, 817, 289], openings just past arm A's planned range (`opening_offset=13284`). The control drops the continuation entry from the read and, where a last move is recorded, scales the pawn and non-pawn sum by (128 + 2 * 256 + 128) / (128 + 2 * 256) = 6/5. Both sides then move a correction 1.50 cp per unit of bonus, before gravity, and the control still writes the key and teaches the table.

The gain is therefore not just the faster loop, but the two corrections also differ in size. Profile builds, 200 positions, depth 12, tables cleared per position, consumer reads only:

| | main | control | candidate |
|---|---|---|---|
| reads | 101.3M | 103.8M | 98.3M |
| mean \|correction\| after the clamp | 12.78 cp | 14.10 cp | 15.60 cp |
| added term after a quiet, mean \|.\| / rms | -- | 2.94 / 5.5 cp | 5.67 / 11.4 cp |
| added term after a capture, mean \|.\| / rms | -- | 1.96 / 4.0 cp | 6.60 / 15.2 cp |

So the run credits the key together with the denser correction it brings, not the key's specificity alone. The control was not measured against main.

### 2026-12-13 -- 888fd457, continuation-keyed correction history, arm A (#1080) (6660 games)

Ptnml [208, 698, 1314, 828, 282]. The table also raises the correction step from 1.25 to 1.50 cp per unit of bonus, and this run does not separate the key from that faster loop. Arm K above does.

### 2026-12-13 -- 9788de1b, ProbCut margin 50 (#1101) (36000 games)

Ptnml [1299, 4211, 6954, 4179, 1357]. Measured with `ProbCutTtSkipProvenOnly` on, unlike the earlier margin arms. Closes the downward bracket: 25 and 0 were conditional on 50 passing.

### 2026-12-12 -- 0e04c84e, non-pawn correction weight 512 (#1079) (6660 games)

Ptnml [276, 831, 1278, 727, 218], interval [-17.55, -5.41]. The weight also sets the step size: a warm update moves the correction 2.25 cp per unit of bonus, against 1.25 at 256. The run does not separate the two, so it does not show that the non-pawn keys have nothing left to give.

### 2026-12-12 -- ad2dcd4d, ProbCut TT skip on UPPER and EXACT only (#1087) (6660 games)

Ptnml [203, 692, 1279, 849, 307]. Measured at `ProbCutMargin=75`. Includes the singular verifications that the new cuts pre-empt, which the run does not separate.

### 2026-12-12 -- 9705d979, ProbCut margin 75, arm C re-run (#1088) (36000 games)

Ptnml [1305, 4152, 6817, 4349, 1377]. Dispatched after the Full run below missed the ship rule by 0.05 Elo, and read on its own, not pooled with it. Both start at book offset 0, so they share openings and this is not a fully independent confirmation.

### 2026-12-12 -- 02103285, ProbCut margin 75, arm C (#1088) (26568 games)

Ptnml [904, 3141, 5067, 3167, 1005], interval [-0.04, +6.01]. No crossing by the cap (LLR +0.68, +1.46, +1.72, +1.86). The re-run above decides the default.

### 2026-12-11 -- 7a1e2d4f, ProbCut margin 100, arm B (#1088) (19944 games)

Ptnml [739, 2256, 3768, 2383, 826], score 50.75%, interval [+1.68, +8.81]. About 3 h, 18 shards x 554 pairs, stopped by H1 at wave 3 of 4 (LLR +0.04, +2.77, +3.40). Replaces arm B as filed (250), dropped after arm A showed the gain runs toward smaller margins.

### 2026-12-11 -- 5425e8a1, ProbCut margin 150, arm A (#1088) (36000 games)

Ptnml [1299, 4169, 6837, 4275, 1420], score 50.48%, interval [+0.73, +5.99]. About 5 h, 20 shards x 900 pairs. Arm B as filed (250) would now run against 150, the opposite direction from the one that gained.

### 2026-12-10 -- 6b56cc04, ProbCut at margin 200 (#1013) (26568 games)

Ptnml [977, 3037, 5043, 3165, 1062], score 50.56%, interval [+0.83, +6.97]. Option off against the merge base, bench +0.70% [-1.83, +3.29], unresolved. The option's eval read also stores static evals in the TT and updates correction history at depth ≥ 5 frames, so the run measures those effects with ProbCut and cannot separate them. Arm 1 passed, so no second margin and no confirmation spike ran.

### 2026-12-10 -- 850762d3, history pruning max depth 3, arm B (#1068) (36000 games)

Ptnml [1418, 4271, 6882, 4080, 1349], score 49.54%, interval [-5.81, -0.54]. About 4 h 35 min, 20 shards x 900 pairs, no repairs. With arm A, depth 2 is the measured top of the band: depth 3 loses, depth 1 is within error.

### 2026-12-09 -- 850762d3, history pruning max depth 1, arm A (#1068) (36000 games)

Ptnml [1409, 4217, 6834, 4196, 1344], score 49.79%, interval [-4.09, +1.18]. About 4 h 35 min, 20 shards x 900 pairs, no repairs. Depth 2 is not measurably better than depth 1 either; the default stays because the arm fails the ship rule, not because depth 2 was shown to earn its cost.

### 2026-12-08 -- 9bbb9b49, LMR min depth 4 (#1061) (6660 games)

Ptnml [325, 788, 1265, 696, 256], interval [-18.31, -5.70]. `LmrMinDepth` has no UCI option, so the branch changed the default rather than running option-only.

### 2026-12-08 -- 41ad53bf, history pruning max depth 2 at Threads=4 (#1069) (6660 games)

**Close to the Threads=1 figure under the rule declared in #1069 before dispatch (+21.94 against +23.65; interval [+15.97, +27.91]), so #1069 closes and no fix for the cross-thread selective bound is opened.** [Run `48015486827`](https://github.com/theEscape2207/StratChess/actions/runs/48015486827), about 2 h 53 min, 18 shards x 185 pairs, `threads=4`, concurrency 1, both sides `main` `41ad53bf` (identical binary), reference options `HistoryPruningMaxDepth=0`. All 21 jobs are green, no shard lost. Pooled Ptnml(0-2) [170, 707, 1276, 887, 290], score 53.15%. The ±6 bar catches a collapse, not a modest shrink: a cross-thread cost up to about 8 Elo is not excluded. Lab runners are 2 physical cores x 2 SMT, so Threads=4 is about 2 physical cores and understates real 4-core scaling.

### 2026-12-08 -- b9efdc53, history pruning max depth 2 (#1015) (36000 games)

Ptnml [1091, 3613, 6812, 4726, 1758], interval [+21.01, +26.30]. Threads=1 only: history is per thread, so an SMP verdict needs its own run (plan A3). The depth-1-only arm and a non-zero threshold were not run.

### 2026-12-06 -- 3941545f, LMR cut-node ply (#1059) (26568 games)

Ptnml [937, 3076, 5122, 3086, 1063], interval [+0.38, +6.48]. LLR +0.37, +1.44, +2.62, +2.39 after waves 1-4. Reach probe (profile build, bench positions, depth 13, option-1 tree): the ply raised 2.95% of reductions; Knuth-Moore labels would have raised 2.76%.

### 2026-12-06 -- 04e03b56, LMR log divisor 125 under the depth - 1 cap (#1060) (26568 games)

Ptnml [976, 3196, 5020, 3072, 1020], interval [-3.53, +2.59]. LLR plateaued at -2.43 over waves 3-4. One arm only; 175 (#816's less aggressive control) was not re-run under the new cap.

### 2026-12-06 -- a8be9910, LMR cap slack 1 (#1016) (36000 games)

Ptnml [1327, 4110, 6884, 4263, 1416], interval [+0.56, +5.83]. Arm 1 of #1016 only; the cut-node arm was split out and the not-improving arm parked.

### 2026-12-05 -- 0939462, correction history forced eval off, arm B (#1024) (36000 games)

Ptnml [1375, 4135, 6992, 4180, 1318], interval [-3.28, +1.95]. The candidate also skips the forced eval's
cost, so the figure is net: the eval's extra table learning about pays for its nps and no more. With arm A
(-106.49) and grain (16 → 8 → 4), stand-pat correction and grain carry arm 2's +58.55.

### 2026-12-04 -- 14cb234, correction history grain 2 (#1024) (13284 games)

Ptnml [556, 1556, 2504, 1533, 493], interval [-8.27, +0.48]. Wave 1 continued at LLR -0.99. The grain's
monotone gain (16 → 8 → 4) stops at 4; at grain 2 the cap is 512 cp.

### 2026-12-04 -- 4c745ab, correction history grain 4 (#1024) (13284 games)

Ptnml [400, 1487, 2573, 1599, 583], interval [+8.22, +16.80]. Wave 1 stopped short at LLR +2.72. With arm C
(grain 16: -20.54) the grain is monotone over 16 → 8 → 4. 4 is the option's minimum: a finer grain needs the
range lowered first. At grain 4 the cap is 256 cp.

### 2026-12-03 -- f69d6b3, correction history non-pawn weight 256 (#1039) (19944 games)

Ptnml [746, 2213, 3807, 2415, 791], interval [+1.54, +8.63]. Waves 1 and 2 stopped short at LLR +1.02 and
+2.12. The step gain roughly halved (64 → 128: +10.70; 128 → 256: +5.09, both at stop). 256 is
`kMaxNonPawnWeight` again: going higher needs the cap raised first.

### 2026-12-03 -- 95ab87c, correction history non-pawn weight 128 (#1039) (13284 games)

Ptnml [445, 1461, 2517, 1678, 541], interval [+6.39, +15.01]. Wave 1 stopped short at LLR +2.03. A warm
three-slot update now moves up to 3× pawn-only's step, so this again does not separate the keys from
loop speed. 128 is `kMaxNonPawnWeight`: going higher needs the cap raised first.

### 2026-12-03 -- 24ca2d9, correction history non-pawn weight 64, arm C (#1039) (6660 games)

Ptnml [195, 749, 1290, 822, 274]. Weight 64 also speeds the loop (a warm three-slot update moves up to
2× pawn-only's step, 1.5× at 32), so like #1036 this does not separate the keys from loop speed; arm A
does.

### 2026-12-03 -- 6be8241, correction history pawn-only at grain 5, arm B (#1039) (36000 games)

Ptnml [1607, 4278, 6816, 3977, 1322], interval [-11.08, -5.74]. Pawn-only at main's loop speed loses
clearly, so the non-pawn keys, not the faster loop alone, earn #1036's gain. Grain 5 also raises the
cap to 204 cp and matches the step only where all three slots are warm; read beside arm A.

### 2026-12-02 -- d0cef3e, correction history non-pawn tables, weight 32 (#1026) (6660 games)

Ptnml [220, 708, 1280, 799, 323], interval [+9.31, +21.70]. The run stopped at its first wave, so
the point estimate is biased upward. The weight is also a gain knob: with all three slots warm, one
update moves the correction up to 1.5x as far as pawn-only, so the run does not separate the new keys
from the faster loop. The pre-lab profile probe (6 games, depth 12, w=64) saw mean |residual| at
update frames rise 25.86 -> 26.26 cp; the owner ran the lab at w=32 anyway (PR #1036).

### 2026-12-02 -- 811acab, null-move depth term, divisor 3 vs 4 (#1030) (36000 games)

Ptnml [1441, 4368, 6873, 4055, 1263], interval [-9.08, -3.83]. With divisor 4 at +17.18 over the
fixed R = 3, divisor 3 losing puts the optimum at 4 or just above. Divisor 5 differs from 4 only at
depths 8–9 and 12–14, so its effect would sit under a Night batch's ±2.6 error bar: not run.

### 2026-12-01 -- 8de70ab, capture SEE pruning, margin 200 vs 100 (#1006) (19944 games)

Ptnml [783, 2351, 3792, 2278, 768], LLR -3.01 at wave 3. The reference is margin 100 with capture SEE
pruning on, not the flag off, so this row compares the two #944 arms directly. Full run with
`opening_offset=10044`, past the openings the #944 arms played; the owner chose Full over the Night
batch the issue planned.

### 2026-11-30 -- 411278b, null-move depth term, divisor 4 (#1012) (6660 games)

Ptnml [218, 700, 1235, 889, 288], interval [+11.05, +23.32]. The run stopped at its first wave, so
the point estimate is biased upward; the bound that matters is the lower one. Both arms run with
correction history on (#1011, the row below). PR #1022's mechanism profile was taken before that, on
14632cf: at depth 16 the non-endgame nodes fell 51% and failed null-move attempts fell from 24.6% to
10.7% of nodes.

### 2026-11-30 -- affb8ff, correction history, arm 2 (#1011) (36000 games)

Ptnml [773, 2927, 6388, 5341, 2571], interval [+55.82, +61.28]. The four options ship as one
combination: the run does not attribute the gain among stand-pat correction, the forced eval and
grain 8. Arm 1 (the flag alone, row below) read -0.22 +/- 3.03.

### 2026-11-29 -- d54e063, correction history, arm 1 (#1011) (26568 games)

Ptnml [989, 3072, 5164, 3085, 974], interval [-3.26, +2.81]. The flag-on table read a mean +3.5 cp
correction, sd 8.5 cp, zero on 57% of reads (PR #1021), so few pruning decisions moved. The owner kept
the code for arm 2 (stand-pat, every-node eval, grain 8; design doc → Arm 2) instead of deleting it.

### 2026-11-24 -- 25f419b, capture SEE pruning, margin 200, arm B (#944) (20088 games)

Ptnml [708, 2247, 3982, 2346, 761], interval [+0.08, +7.01]; 13 of 18 shards favour the candidate.
Same binary on both sides; rules as arm A. Both arms pass, and A's higher point estimate picks it.
A - B = +1.95 is well inside the noise, so the pick is weak.

### 2026-11-24 -- 25f419b, capture SEE pruning, margin 100, arm A (#944) (20088 games)

Ptnml [729, 2280, 3814, 2386, 835], interval [+1.96, +9.04]; 16 of 18 shards favour the candidate.
Both sides the same binary (SHA-256 equal), so the option alone separates the arms. Fixed Normal
batch, no SPRT: the owner's gate exception for this experiment. Rules stated before dispatch
(design doc → Validation): pass if Elo - err > 0; if both arms pass, the higher point estimate picks.
Arm B: run `45389189332`.

### 2026-11-12 -- 118d6ea, TT-refined reverse futility (#545) (19944 games)

Ptnml [675, 2294, 3839, 2393, 771], interval [+1.58, +8.56]. Default-off build is node-identical to
the reference, so the candidate option alone separates the arms; stopped at wave 3, LLR +3.37.
Keep rule stated before dispatch: the lab's standard ship rule.

### 2026-11-12 -- 23ed0a0, depth-2 frontier futility (#634) (19944 games)

Ptnml [676, 2258, 3894, 2404, 740]. Default-off build at max depth 1 is node-identical to the
reference, so the candidate option alone separates the arms; stopped at wave 3, LLR +3.14.

### 2026-11-10 -- cae205d, depth-2 LMP fail-low UPPER stores (#972) (13284 games)

Ptnml [447, 1533, 2535, 1586, 541]. Both sides pinned
`cae205d82db6acb7f3963761e6c47f2b455e9a99`, candidate flag `true` versus explicit reference
`false`, with identical staged binary bytes; Full waved SPRT stopped at wave 2, LLR +2.98,
so the at-stop figure supports a decision rather than an Elo magnitude or attribution to IIR avoidance.
The separate flag-off vehicle versus main bench reported -0.32% nps, 95% t-interval
[-0.57%, -0.07%], as built with placement unruled; this overhead is excluded by the same-commit
lab comparison and remains evidence for production review, with metadata at
`StratChessSupport/Bench/972-lmp-depth2-store-upper-20261110-depth14/metadata.json`.
The [archived final experiment design](https://github.com/theEscape2207/StratChess/blob/a9b31f72ce755b2703140acf822e51f580619e10/.claude/plans/retained/lmp-depth2-store-upper.md)
preserves D4, the exact inputs and evidence links. Production PR #978 shipped the selected policy
with `LateMovePruningDepth2StoreUpper` retained and default true; #976 closed without merging.

[Lab report](https://github.com/theEscape2207/StratChess/pull/976#issuecomment-6775041009),
[run](https://github.com/theEscape2207/StratChess/actions/runs/42849368403),
[comparison artifact](https://github.com/theEscape2207/StratChess/actions/runs/42849368403/artifacts/13778464696),
[joined logs and PGNs](https://github.com/theEscape2207/StratChess/actions/runs/42849368403/artifacts/13788373337).

### 2026-11-07 -- f864646d, `LateMovePruningDepth3MinIndex=12` (#970) (26568 games)

Ptnml [995, 3139, 5045, 3100, 1005]. Full waved SPRT [0, 3] reached the cap at LLR -2.15,
without crossing either boundary. Comparison preflight verified the intended option difference;
no independent runtime readback was inspected for this near-zero result.
[Lab report](https://github.com/theEscape2207/StratChess/actions/runs/42363219133/job/128428388161)

### 2026-11-06 -- 4a29cd0b, `QuietPawnEscapeBonus=1024` (#960) (26568 games)

Ptnml [978, 3179, 5044, 3161, 922]. Opening offset 18,000 uses a disjoint slice from the
destination-penalty arm. The replay of the escape-only rule gained +0.199 ranks per observed
ordinary quiet cutoff, with a 95% root-cluster interval [+0.021, +0.427].
[Lab report](https://github.com/theEscape2207/StratChess/actions/runs/42237625821/job/128086374627)

### 2026-11-06 -- c1d8a9eb, `QuietPawnThreatPenalty=1024` (#960) (36000 games)

Ptnml [1381, 4302, 6821, 4147, 1349]. Opening offset 0. The predeclared arm used one
1024-history-unit penalty for ordinary knight, bishop, rook and queen quiets onto geometric
enemy pawn coverage.
[Lab report](https://github.com/theEscape2207/StratChess/actions/runs/42130451831/job/127710732880)

### 2026-11-03 -- b38fa3a, `LateMovePruningDepth3=true` (#895) (26640 games)

**Passes the rule declared in the #895 design doc before dispatch (Elo minus its error bar above 0; the interval is [+9.45, +15.50]), so the default flips on.** Assembled from two runs and pooled locally, the first row built this way: in [run `41631693815`](https://github.com/theEscape2207/StratChess/actions/runs/41631693815), about 4 h, 18 shards x 740 pairs, opening offset 0, `match (6)` lost its hosted runner, so the batch never aggregated. [Run `41669865683`](https://github.com/theEscape2207/StratChess/actions/runs/41669865683), 29 min, replayed exactly shard 6's 740 pairs as 10 shards x 74 at opening offset 4440, from a temporary branch at the same commit. Threads=1, concurrency 3, both sides `b38fa3a`; both runs' resolved comparisons are byte-identical, binary SHA-256 included: [`strength-41631693815-comparison`](https://github.com/theEscape2207/StratChess/actions/runs/41631693815/artifacts/13227784883), [`strength-41669865683-comparison`](https://github.com/theEscape2207/StratChess/actions/runs/41669865683/artifacts/13247382610). Every shard's openings were verified against its assignment and the pool is exactly the designed 13320 pairs. No time loss, illegal move or disconnect in any finished shard; the 3134 PV warnings across both runs are reported-PV only (#310). Pooled Ptnml(0-2) [829, 2927, 5137, 3313, 1114], score 51.79%. The 17 surviving shards alone gave +12.97 +/- 3.11; the replay alone gave +3.99 +/- 12.78. Shards: 17 of 17 favour the candidate, and so does the replay taken as shard 6; the pool's own "23 of 27" counts the 10 small repair shards as if they were full ones. **The option reached the candidate:** the staged binaries are byte-identical and only `LateMovePruningDepth3` differs, so nothing else can move the interval off zero. The default-off PR's `Compare-Bench` found no slowdown, +0.58% [-0.40%, +1.56%], so this gain carries no separate cost of the new branch. Not settled: Threads=1 at 10+0.1 only; index 12 and the no-store variant were never lab-tested, and the row measures the pruning and the UPPER store together.

### 2026-11-03 -- 2d9cce2, `QuietSeePruningMargin=10` (#946) (26640 games)

**Fails the rule declared in [#946](https://github.com/theEscape2207/StratChess/issues/946) before dispatch (Elo minus its error bar above 0; the interval is [-3.02, +3.02]), so the default stays 20.** [Run `41541183202`](https://github.com/theEscape2207/StratChess/actions/runs/41541183202), about 4 h, 18 shards x 740 pairs, Threads=1, concurrency 3, opening offset 0, both sides `main` `2d9cce2`; resolved comparison: [`strength-41541183202-comparison`](https://github.com/theEscape2207/StratChess/actions/runs/41541183202/artifacts/13186931750). All 21 jobs are green, so no shard hit a time loss, illegal move or disconnect; the 3145 PV-compliance warnings across the 18 shards are reported-PV only (#310). Pooled Ptnml(0-2) [952, 3169, 5077, 3171, 951], score 50.00%; shards split 7 candidate, 11 reference. **The option changes the search:** the staged binaries are byte-identical, shard 0's environment carries the override (the other shards were not read), and #946's local probe at depth 14 counted 21% more `quietsee skips` than margin 20. That makes a never-applied option unlikely but does not exclude it: no PGN scores or protocol trace were read to prove `setoption` took effect. Not settled: Threads=1 at 10+0.1 only, and a gain smaller than the interval. `QuietSeePruningMargin=50` was dropped without a run, as #946 declared.

### 2026-11-02 -- 2eb52f6, `QuietSeePruningMaxDepth=4` (#943) (26640 games)

**Fails the rule declared in [#943](https://github.com/theEscape2207/StratChess/issues/943) before dispatch (Elo minus its error bar above 0; the interval is [-2.38, +3.66]), so the default stays 3 and depth 5 is not tried.** [Run `41486305457`](https://github.com/theEscape2207/StratChess/actions/runs/41486305457), about 4 h 5 min, 18 shards x 740 pairs, Threads=1, concurrency 3, opening offset 0, both sides `main` `2eb52f6`; resolved comparison: [`strength-41486305457-comparison`](https://github.com/theEscape2207/StratChess/actions/runs/41486305457/artifacts/13161629042). All 21 jobs are green, so no shard hit a time loss, illegal move or disconnect. Pooled Ptnml(0-2) [943, 3136, 5156, 3099, 986], score 50.09%; shards split 9 candidate, 8 reference, 1 even. **The option changes the search:** the staged binaries are byte-identical, the shard received the override, and a local clang-cl build at `go depth 16` on three positions counted 8-10% more `quietsee skips` with the option than without. Not settled: Threads=1 at 10+0.1 only, a gain smaller than the interval, and the unscheduled `QuietSeePruningMargin=10` and `50`.

### 2026-11-02 -- 352954f, `QuietSeePruning=true`, arm A (#399) (26640 games)

**Passes rule 1 declared in [#399](https://github.com/theEscape2207/StratChess/issues/399) before dispatch (Elo minus its error bar above 0; the interval is [+5.82, +11.87]), so the default flips and arm B (depths 2-3) is not run.** [Run `41434576766`](https://github.com/theEscape2207/StratChess/actions/runs/41434576766), about 4 h, 18 shards x 740 pairs, Threads=1, concurrency 3, both sides `main` `352954f`; resolved comparison: [`strength-41434576766-comparison`](https://github.com/theEscape2207/StratChess/actions/runs/41434576766/artifacts/13136436049). All 21 jobs are green, so no shard hit a time loss, illegal move or disconnect. Pooled Ptnml(0-2) [883, 2960, 5125, 3300, 1052], score 51.27%. **The option reached the candidate:** the staged binaries are byte-identical and only `QuietSeePruning` differs, so nothing else can move the interval off zero. A screen arm chosen before dispatch and run first, so no selection across arms shrinks it. Not settled: Threads=1 at 10+0.1 only; margin 50, depth 4+ and whether the UPPER store at alpha helps more than it harms were never lab-tested.

### 2026-10-28 -- b5231a2, `StabilityTimeFloor=30` vs 50 (#904) (26640 games)

**Fails the ship rule declared in #904 before dispatch (promote only if Elo minus its error bar is above 0; the interval is [-13.21, -7.19]), so the default stays 50 and the portability checks are not run.** [Run `40593727213`](https://github.com/theEscape2207/StratChess/actions/runs/40593727213), about 3 h 47 min, 18 shards x 740 pairs, Threads=1, concurrency 3, both sides `main` `b5231a2` (identical binary), candidate options `StabilityTimeFloor=30`, reference `StabilityTimeFloor=50`; resolved comparison: [`strength-40593727213-comparison`](https://github.com/theEscape2207/StratChess/actions/runs/40593727213/artifacts/12775093053). All 21 jobs are green and the PGNs carry 26,640 games ending only by adjudication or normally, so no time loss, illegal move or disconnect. Pooled Ptnml(0-2) [1054, 3311, 5176, 2921, 858], score 48.53%. **The option reached the candidate:** its mean time per move over moves 9-40 is 0.85x the reference's (0.82x over 9-20, 0.86x over 21-30, 0.90x over 31-40). Against #908's uniform cut to 0.90x at -2.92, a further ~15% cut through the stability schedule costs about 10 Elo, consistent with #908: floor 50 already holds the time gain.

### 2026-10-26 -- a6063d2, `StabilityTimeFloor=50` at 30+0.3 (#920) (9500 games)

**Passes the harm rule declared in #920 before dispatch (a regression only if the whole interval is below 0; it is [-1.67, +8.10]), and the declared non-inferiority reading at -8 holds, so the default stays 50 and no TC-aware floor issue is opened.** [Run `40242553786`](https://github.com/theEscape2207/StratChess/actions/runs/40242553786), about 4 h 15 min, 20 shards x 250 pairs, Threads=1, concurrency 3, both sides `main` `a6063d2` (identical binary), reference options `StabilityTimeFloor=100`; resolved comparison: [`strength-40242553786-comparison`](https://github.com/theEscape2207/StratChess/actions/runs/40242553786/artifacts/12618090035). **Shard 6 was lost to an infrastructure failure** ("The hosted runner lost communication with the server", after 1 h 36 min, log unrecoverable), so `aggregate` refused the partial batch and the 19 surviving shards were pooled locally with `pool_pentanomial.py`. The owner waived the re-run: to move the upper bound below 0 the missing 250 pairs would have to score about 27%, against a worst observed shard of 47.8%, so no result could change the call. The 19 shards are a survivor subset; the figure is a direction, not a full-batch size. The PGNs carry 9500 games ending only by adjudication or normally, so no time loss, illegal move or disconnect. Pooled Ptnml(0-2) [275, 1138, 1877, 1144, 316], score 50.46%. **The option reached the reference:** the candidate's mean time per move over moves 9-40 is 0.83x the reference's [0.827, 0.828] (0.76x over 9-20, 0.86x over 21-30, 0.95x over 31-40), against 0.91x at 10+0.1. **Clock bands** (#908's `clock_band.py`, read only as the difference between the sides, since the bands are absolute seconds): the reference plays 27.3% of its moves under 2 s against the candidate's 0.6% (difference -26.8% [-27.4%, -26.2%]) and ends games with 2.5 s on average against 7.1 s, so floor 100 runs low on the clock at this TC without losing on time.

### 2026-10-25 -- ea91b0b, `SoftTimePercent=78` vs floor 50, run A (#908) (26640 games)

**Parks under the reading rule declared in #908 before dispatch: interval [-5.95, +0.10], upper bound below +3.** A further uniform soft-limit cut on top of floor 50 shows no headroom; the gain #905 found is used up at floor 50. [Run `40184736357`](https://github.com/theEscape2207/StratChess/actions/runs/40184736357), about 3 h 50 min, 18 shards x 740 pairs, candidate `ea91b0b` with `SoftTimePercent=78`, reference the merge base `f562abc` at the defaults. All 21 jobs are green and the PGNs carry 26,640 games ending only by adjudication or normally, so no time loss, illegal move or disconnect; PV-compliance warnings (#310) are reporting-only. Pooled Ptnml(0-2) [1001, 3139, 5231, 2981, 968], score 49.58%. **Validity: time matched** — candidate mean time per move over moves 9-40 is 0.902x the reference's [0.902, 0.903] (game bootstrap), inside the declared 0.90 +/- 0.03; 0.875x over 9-20, 0.913x over 21-30, 0.945x over 31-40. **Low-clock band passes:** share of moves started under 2 s, candidate 5.9% vs reference 22.2%, difference -16.3 points [-16.5, -16.1]. Reported only: over 8 s 14.4% vs 11.6%; mean clock at game end 3.18 s vs 2.25 s; contested blunders (>= 150 cp, |score| <= 150 cp before the move) 1,495 vs 1,496. The candidate banks clock it never spends and plays no better for it. Threads=1, 10+0.1 only. Run B and the 30+0.3 check were not run.

### 2026-10-25 -- 79cc6c3, uniform soft-limit cut vs floor 50 (#905) (33200 games)

**The allocation reading declared in #905 before dispatch holds (lower bound -1.80, above -6); the signal reading does not (upper bound +3.64, not below 0).** A uniform 55% soft-limit cut at matched time plays level with floor 50: its +12.37 comes from spending less time per move, not from the stability signal choosing which moves to cut. [Run `40142881571`](https://github.com/theEscape2207/StratChess/actions/runs/40142881571), about 4 h 27 min, 20 shards x 830 pairs, both sides `79cc6c3` (identical binary), candidate options `StabilityTimeFloor=100 UniformSoftPercent=55`, reference at the defaults. All 23 jobs are green and the PGNs carry 33,200 games ending only by adjudication or normally, so no time loss, illegal move or disconnect; PV-compliance warnings (#310) are reporting-only. Pooled Ptnml(0-2) [1215, 3835, 6454, 3839, 1257], score 50.13%. **Validity: the time was matched** — the candidate's mean time per move over moves 9-40 is 0.992x the reference's [0.991, 0.993] (game bootstrap), inside the declared 1.00 +/- 0.03; 0.98x over 9-20, 1.00x over 21-30, 1.01x over 31-40, flatter than floor 50's profile as predicted. The interval spans 0, so this does not show the two equal; it shows the signal is worth less than about +2 here. Threads=1, 10+0.1 only. Follow-up: #908 (`compute_budget` tuning).

### 2026-10-24 -- cf6709d, `StabilityTimeFloor=50` at Threads=4 (#906) (6660 games)

**Passes the harm rule declared in #906 before dispatch (a regression only if the whole interval is below 0; it is [-0.52, +11.47]), so the default stays 50 at every thread count and no multi-thread schedule issue is opened.** [Run `40123111726`](https://github.com/theEscape2207/StratChess/actions/runs/40123111726), about 3 h 10 min, 18 shards x 185 pairs, `threads=4`, concurrency 1, both sides `main` `cf6709d` (identical binary), reference options `StabilityTimeFloor=100`. All 21 jobs are green and the PGNs carry 6660 games ending only by adjudication or normally, so no time loss, illegal move or disconnect. Pooled Ptnml(0-2) [210, 791, 1258, 826, 245], score 50.79%. Lab runners are 2 cores x SMT, so Threads=4 is about 2 physical cores. **The option reached the reference:** the candidate's mean time per move over moves 9-40 is 0.85x the reference's (0.79x over 9-20, 0.95x over 31-40), against 0.91x at Threads=1, so the soft limit does bite harder with helpers (design assumption A4) without showing harm. The interval cannot resolve a gain this small; the point estimate is not one.

### 2026-10-23 -- f1956c5, `StabilityTimeFloor=50` (#103) (26640 games)

**Passes the ship rule declared in the PR #898 design doc before dispatch (interval [+9.33, +15.41], above 0), so the default flips to 50.** [Run `39928078074`](https://github.com/theEscape2207/StratChess/actions/runs/39928078074), about 4 h 10 min, 18 shards x 740 pairs, reference the merge base `866ced1`, candidate `f1956c5` with the option set over UCI. All 21 jobs are green, so no shard hit a time loss, illegal move or disconnect; PV-compliance warnings (#310) are reporting-only. Pooled Ptnml(0-2) [879, 2846, 5157, 3324, 1114], score 51.78%. **The option reached the engine:** the candidate's mean time per move over moves 9-40 is 0.91x the reference's (0.85x over 9-20, 1.00x over 31-40), inside the predicted 0.75-0.95x, and its share of moves played under 2 s fell from 48.8% to 20.9% ([`move-quality-tier1.md`](move-quality-tier1.md)). The pass shows the policy gains Elo, not that the stability signal beats a uniform soft-limit cut of the same size; that control and F = 70 are untested. Threads=1 only.

### 2026-10-23 -- 0c434b0, `LateMovePruningMinIndex=6` (#888) (28800 games)

**Fails the ship rule declared in #888's triage before dispatch (Elo minus its error bar above 0); default stays 8, no rerun.** [Run `39856572387`](https://github.com/theEscape2207/StratChess/actions/runs/39856572387), about 4 h 40 min, 18 shards x 800 pairs, both sides `main` `0c434b0` (post-IIR), candidate options `LateMovePruningMinIndex=6`. Pooled Ptnml(0-2) [1101, 3459, 5394, 3377, 1069], score 49.75%, interval [-4.71, +1.18]. The option reached the engine: on shard 0's colour-swapped first moves where both sides reported the same depth, 39 of 40 lab scores (candidate and reference) reproduce exactly with a local `go depth` at index 6 and 8 respectively. The 8-position node probe's -7.6% from 8 to 6 bought nothing measurable; index 8 (#869, +3.98) stays the default.

### 2026-10-22 -- internal iterative reduction confirmation (#96) (26640 games)

**Confirmation for PR #885 of the screen below, declared in the PR body before dispatch; passes the ship rule (interval [+6.09, +12.28], above 0), so the default flips to `InternalIterativeReduction=true`, `IirMinDepth=4`.** [Run `39737797949`](https://github.com/theEscape2207/StratChess/actions/runs/39737797949), about 4 h 20 min, 18 shards x 740 pairs, openings 9,991-23,310 (offset 9,990, past the screen's), reference the merge base `a9b4e60`, candidate `d865270` with the options set over UCI. All 21 jobs are green, so no shard hit a time loss, illegal move or disconnect; every shard logs PV-compliance warnings (#310), which are reporting-only. Resolved options: the run's `strength-39737797949-comparison` artifact. Pooled Ptnml(0-2) [965, 2929, 5042, 3205, 1179], score 51.32%. **The options reached the engine:** over the first 40 plies of shards 0 and 1, the candidate's reported depth exceeds the reference's by +0.29 / +0.30 plies. The estimate matches the screen's +9.11, so the screen-winner shrink did not show. The design-doc check for 4: none needed. #96 reserved one for a default below 4; 4 against 5 is settled by measurement, with the reverse-futility overlap inside what was measured, and `SearchTuning.def` says to re-measure both on a change to `ReverseFutilityMaxDepth`.

### 2026-10-22 -- internal iterative reduction screen (#96) (9990 games per arm)

**Screen for PR #885, declared in the PR body before dispatch: the winning arm gets a confirmation run on its own openings; on a pass the default flips, otherwise the knob goes.** [Run `39694191888`](https://github.com/theEscape2207/StratChess/actions/runs/39694191888), about 3 h 13 min, 18 shards x 555 pairs, openings 1-9,990, arm A on the even shards, arm B on the odd, reference the merge base `34a4ab8`, which advertises neither option. All 21 jobs are green, so no shard hit a time loss, illegal move or disconnect; every shard logs PV-compliance warnings (#310), which are reporting-only. Resolved options: the run's `strength-39694191888-comparison` artifact. Ptnml(0-2): A (5) [358, 1170, 1918, 1171, 378], 4 of 9 shards favour it; B (4) [356, 1111, 1865, 1241, 422], 7 of 9. **The options reached the engine:** over the first 40 plies of shards 0 and 2 (A) and 1 and 3 (B), the candidate's reported depth exceeds the reference's by +0.15 / +0.17 plies under A and +0.24 / +0.24 under B. B's lead over A is partly reverse futility, not IIR alone: a reduced depth-4 node lands at depth 3, inside `ReverseFutilityMaxDepth`, whereas 5 lands above every pruning band. #96 settled that overlap by defaulting to 5, so shipping 4 needs its design-doc check.

### 2026-10-21 -- d9ca256, capture history, divisor 16 (#871) (26640 games)

**Fails the ship rule; PR #873 closed unmerged** (head `ffc6d79` at `refs/pull/873/head`). Same rule, budget and reference as the divisor-8 row (design record `871 - capture-history`, Validation v2), the second and last arm it allowed. [Run `39607266189`](https://github.com/theEscape2207/StratChess/actions/runs/39607266189), about 4 h 20 min, 18 shards x 740 pairs, reference the merge base `a44e30e`, candidate the divisor-8 binary with `candidate_uci_options=CaptureHistoryDivisor=16` (validated against the binary's option table by the setup job; resolved options: the run's `strength-39607266189-comparison` artifact). Pooled Ptnml(0-2) [1041, 3142, 5054, 3047, 1036], score 49.80%, interval [-4.45, +1.71]; 6 of 18 shards favour the candidate by score, 12 the reference. Every shard logs PV-compliance warnings, which are reporting-only. Across the three weights (divisor 1, 8, 16: -1.66, +0.95, -1.37) no trend in weight is visible within the noise, which fits D7's alternative reading: the table learns too little to help at any weight. The next idea (D3's update rule or the aging) is a separate issue.

### 2026-10-21 -- d9ca256, capture history, divisor 8 (#871) (26640 games)

**Fails the ship rule declared before dispatch** (design record `871 - capture-history`, Validation v2: merge if Elo minus its error bar is above 0). [Run `39568512988`](https://github.com/theEscape2207/StratChess/actions/runs/39568512988), about 3 h 55 min, 20 shards x 666 pairs, reference the merge base `a44e30e`, no options. Pooled Ptnml(0-2) [1068, 3086, 4946, 3145, 1075], score 50.14%, interval [-2.16, +4.06]; 10 of 20 shards favour the candidate by score, 9 the reference. Every shard logs PV-compliance warnings, which are reporting-only. Its estimate beats the divisor-1 row's -1.66 by 2.61, past the rule's predeclared 1.6, so one more arm at divisor 16 was the owner's call; the owner ran it. A gap of 2.61 sits about 1.2 SE from zero. Informational and flat: screen late-cut work 0.0% +/- 2.6, nodes +0.3% +/- 1.8; wall clock d14 geomean 1.014 [0.968, 1.062]; the division costs -0.22% [-0.81, +0.38] nps, below bench resolution.

### 2026-10-21 -- 8908cbd, capture history (#871) (26640 games)

**Lab vehicle for PR #873; no ship rule was declared before dispatch.** [Run `39508612158`](https://github.com/theEscape2207/StratChess/actions/runs/39508612158), about 4 h, 20 shards x 666 pairs, reference the merge base `a44e30e`, candidate at its default `CaptureHistory=true`. Pooled Ptnml(0-2) [1047, 3174, 4999, 3059, 1041], score 49.76%, interval [-4.74, +1.43]; 7 of 20 shards favour the candidate by score. Holding -1.66 would take about 92,500 games to exclude zero. An earlier 20k / 18-shard run (`39507198939`) was cancelled at the owner's request and replaced by this one. Beforehand, all flat: profile screen (`-Seeds 8 -Depth 12`, 200 positions) late-cut work -0.3% +/- 2.6, nodes +0.6% +/- 1.8, captures' share of late cuts 28.6% -> 27.4%; bench nps geomean -0.7%, within run spread; wall clock d14 per-position geomean 1.006 [0.958, 1.056]. At its bound an entry is worth about ten pawns of victim, so the next arm is a smaller weight (a divisor on the entry), not removal.

### 2026-10-20 -- 58224b9, `LateMovePruningNotImprovingCut=4` (#851) (32000 games)

**Gating run for PR #862, ship rule "Elo minus its error bar above 0", declared in design D7 before dispatch.** [Run `39310694260`](https://github.com/theEscape2207/StratChess/actions/runs/39310694260), about 4 h 40 min, 20 shards x 800 pairs, reference the merge base `e11bbe4`, candidate options `LateMovePruningNotImprovingCut=4`. Sized above the usual 20k to narrow the bar, since no follow-up run could be dispatched unattended. Pooled Ptnml(0-2) [1262, 3641, 6050, 3764, 1283], score 50.26%, interval [-1.03, +4.61]; 13 of 20 shards favour the candidate by score. Holding +1.79 would take about 79,400 games to exclude zero; the owner judged that not worth pursuing. The candidate carries the eval stack's cost as well as the cut: an ordered-pair probe with tracking forced on and no reader read a median -1.47%, unresolved, with endgames -4.1% / -3.7% resolved (`local.md`, 2026-10-19). Profile screen beforehand (`Compare-SearchProfile.ps1 -Seeds 8 -Depth 12`, PR build at 0 vs 4): nodes -2.8% +/- 1.8, late-cut work -2.2% +/- 2.6, LMP skips +16.3%; endgame nodes -6.5% (skips +36.7%), others -2.8%; best-move changes and score swing unchanged. The option passed the build job's advertised-option check and was set in every shard; no PGN check was made.

### 2026-10-19 -- e6cd42f, `ReverseFutilityImprovingRelief=50` (#851) (19980 games)

**Gating run for PR #854, ship rule "Elo minus its error bar above 0", declared in design D7 before dispatch.** [Run `39249308747`](https://github.com/theEscape2207/StratChess/actions/runs/39249308747), 18 shards x 555 pairs, reference the merge base `03141cb`, candidate options `ReverseFutilityImprovingRelief=50`. Pooled Ptnml(0-2) [789, 2359, 3813, 2279, 750], score 49.60%, interval [-6.29, +0.79]; 6 of 18 shards favour the candidate by score (11 the reference, 1 even). The run is the first with the eval stack on, which evaluates every non-check frame, PV and depth >= 4 included, so it carries the stack's unmeasured nps cost as well as the relief. The option reached the candidate's fastchess command line; no PGN check was made. No screen or wall clock was run. The negative point estimate rules out the design's sweep, which applies only to a positive run that spans zero.

### 2026-10-19 -- 6b24787, `LmrImprovingRelief=1` (#848) (19980 games)

**Gating run for the second #848 variant, design D6 (design record `848 - lmr-improving.md`), declared before dispatch with the same ship rule as the offset run below.** [Run `39208302248`](https://github.com/theEscape2207/StratChess/actions/runs/39208302248), about 3 h 19 min, 18 shards x 555 pairs, reference the merge base `719af11`, candidate options `LmrImprovingRelief=1` (offset 0). Pooled Ptnml(0-2) [900, 2475, 3819, 2105, 691], score 48.03%, interval [-17.27, -10.15]; 2 of 18 shards favour the candidate by score. The relief comes off R after the history clamp, so it reaches nearly every reduction at an improving node with R > 1. The screen below puts 94% of bases at the cap, and history moves only about 5% of them. The result says the capped reductions at improving nodes are worth keeping. No screen or wall clock was run for this arm.

### 2026-10-18 -- d7b7939, `LmrImprovingOffset=1` (#848) (19980 games)

**Gating run for PR #849, ship rule "Elo minus its error bar above 0", declared in the design doc before dispatch.** [Run `39162362280`](https://github.com/theEscape2207/StratChess/actions/runs/39162362280), about 3 h 18 min, 18 shards x 555 pairs, reference the merge base `719af11`, candidate options `LmrImprovingOffset=1`. Pooled Ptnml(0-2) [772, 2370, 3792, 2259, 797], score 49.85%, interval [-4.62, +2.50]; 9 of 18 shards favour the candidate by score. Inputs, both on the local clang-cl build:
- **Profile screen** (offset 0 vs 1, 8 seeds, depth 12, `Tests/profile-screen.fen`): nodes -3.0% +/- 1.8%, late-cut work -1.7% +/- 2.6%, endgame group -8.4%. Reduced-search node share fell from 42.5% to 40.5%, and re-searches stayed at 0.3% of reductions. Already 93.7% of reduced quiets had their base at the `depth-2` cap at offset 0, so a pre-cap +1 changed R for few moves.
- **Fixed-depth 14 wall clock** (`Compare-WallClock.ps1`, merge base vs a default-1 build): 1.01 +/- 0.05, 427 s to 414 s in total.
- **Cost at offset 0:** an ordered-pair bench measured -0.35% [-0.46%, -0.25%] nps, with the search node-identical.

### 2026-10-17 -- eac04e2, staged move generation in `pvs()` (#839) (19980 games)

**Informational run for PR #840 at the owner's request; the ship gate was the local bench.** [Run `39035597892`](https://github.com/theEscape2207/StratChess/actions/runs/39035597892), about 3 h 17 min, 18 shards x 555 pairs, reference the merge base `12bf7d1`, resolved before the PR merged. The aggregate passed its integrity checks (18 shards, 555 pairs each). Pooled Ptnml(0-2) [718, 2254, 3921, 2334, 763], score 50.43%, interval [-0.54, +6.45]; 13 of 18 shards favour the candidate by score. The search is node-identical (`Compare-SearchEquivalence.ps1`), so any gain is speed: local clang-cl nps +3.10% [+2.86%, +3.34%] on an ordered pair. The point estimate fits that speed-up, but the interval spans zero; about 27,900 games would be needed to exclude it if the estimate holds. On the lab's GCC build the speed-up is unmeasured.

### 2026-10-17 -- df34ce5, per-thread pawn-structure cache (#837) (19980 games)

**Informational run for PR #838 at the owner's request, dispatched once CI was green.** [Run `38981207653`](https://github.com/theEscape2207/StratChess/actions/runs/38981207653), about 3 h 15 min, 18 shards x 555 pairs, reference the merge base `295fa5f`. All jobs are green and the aggregate passed its integrity checks (18 shards, 555 pairs each); the logs show PV-compliance warnings (#310), which are reporting-only. Pooled Ptnml(0-2) [656, 2161, 3912, 2429, 832], score 51.55%, interval [+7.29, +14.28]; 16 of 18 shards favour the candidate by score. The search is node-identical (`Compare-SearchEquivalence.ps1`), so the whole gain is speed: local clang-cl nps +4.60% [+4.29%, +4.90%] on an ordered pair at 1,024 entries. On the lab's GCC build the speed-up is unmeasured.

### 2026-10-16 -- 83b4cf9, static evaluation in the TT entry (#832) (19980 games)

**Gating run for PR #834, dispatched once CI was green.** [Run `38906169058`](https://github.com/theEscape2207/StratChess/actions/runs/38906169058), about 3 h 16 min, 18 shards x 555 pairs, reference the merge base `0fb63d0`. The aggregate passed its integrity checks (18 shards, 555 pairs each). Pooled Ptnml(0-2) [671, 2091, 3801, 2569, 858], score 52.13%, interval [+11.29, +18.36]; 18 of 18 shards favour the candidate by score. The search is node-identical (`Compare-SearchEquivalence.ps1`), so the whole gain is speed: local clang-cl nps +5.73% [+5.65%, +5.82%] on an ordered pair, with 24.7% of evaluations served from the table under game load. On the lab's GCC build the speed-up is unmeasured.

### 2026-10-16 -- cced4d1, legal-only move lists at in-check nodes (#823) (23976 games)

**Shipped with #830 before this run; non-gating, run to size what a pure speed-up buys.** [Run `38825283241`](https://github.com/theEscape2207/StratChess/actions/runs/38825283241), about 3 h 55 min after queueing behind #825's run, 18 shards x 666 pairs, openings 1-11,988, reference the pre-merge `main`. All 21 jobs are green and the aggregate passed its integrity checks; the logs show PV-compliance warnings (#310), which are reporting-only. Resolved options: the run's `strength-38825283241-comparison` artifact. Pooled Ptnml(0-2) [681, 2213, 4665, 3193, 1236], score 54.36%, interval [+27.14, +33.59]; 18 of 18 shards favour the candidate by score. The search is node-identical (`Compare-SearchEquivalence.ps1`), so the whole gain is speed: local clang-cl nps +16.12% [+15.59%, +16.65%] on an ordered pair. On the lab's GCC build the speed-up is unmeasured.
### 2026-10-15 -- 8218d61, early TT prefetch from the predicted child key (#825) (24548 of 25992 games)

**Discarded: shard 15 lost its runner; informational only, #828 had already merged.** [Run `38798612654`](https://github.com/theEscape2207/StratChess/actions/runs/38798612654), 18 shards x 722 pairs. Shard 15 died after 3 h 30 min with "The hosted runner lost communication with the server", uploading nothing, so the aggregate refused the batch. Not re-run, because the run gated nothing. The figure pools the 17 surviving shards locally and is a biased subset: Ptnml(0-2) [917, 2848, 4802, 2738, 969], interval [-3.26, +3.09], 9 of 17 shards favour the candidate by score; the surviving logs show no time losses, illegal moves or disconnects.
### 2026-10-13 -- `LmrHistoryDivisor` re-screen under the log base (#816) (6660 games per arm)

**Nothing to confirm; the default stays 64.** [Run `38312922668`](https://github.com/theEscape2207/StratChess/actions/runs/38312922668), about 3 h 15 min of matches after queueing behind the confirmation, 18 shards x 555 pairs, openings 70,000-79,989, each arm on 6 shards. All 21 jobs are green; the logs show no time losses, illegal moves or disconnects, only the PV-compliance warnings (#310), which are reporting-only. Resolved options: the run's `strength-38312922668-comparison` artifact. Ptnml(0-2): A (16) [274, 776, 1238, 775, 267], B (32) [272, 745, 1274, 779, 260], C (128) [276, 770, 1231, 776, 277]. All three sit within 1.3 Elo of each other and of 64, on both sides of it, so the history shift is flat across 16-128 under base 1.00 / 1.50. Under the sqrt base 16 had read +6.99 on the screen and +2.98 ± 3.23 on confirmation (#735).

### 2026-10-13 -- `LmrLogDivisor=175` confirmation (#816) (26640 games)

**Not shipped; the default stays 150.** [Run `38307956532`](https://github.com/theEscape2207/StratChess/actions/runs/38307956532), 4 h 20 min, 18 shards x 740 pairs, openings 50,000-63,319, after both screens' ranges. All 21 jobs are green; the logs show no time losses, illegal moves or disconnects, only the PV-compliance warnings (#310), which are reporting-only. Resolved options: the run's `strength-38307956532-comparison` artifact. Pooled Ptnml(0-2) [1101, 3026, 4998, 3094, 1101], score 50.13%, interval [-2.24, +4.01]; 9 of 18 shards favour the candidate by score. Both sides are cd97a1f, the screen's b41d23e plus #824 (an `InCheck` speed-up). The screen's +3.65 shrank to +0.89 despite its 2.6-sigma lead over the runner-up, so 1.00 / 1.75 and 1.00 / 1.50 are indistinguishable at this resolution.

### 2026-10-12 -- log LMR divisor screen (#816) (6660 games per arm)

[Run `38283125311`](https://github.com/theEscape2207/StratChess/actions/runs/38283125311), 3 h 17 min, 18 shards x 555 pairs, openings 19,980-29,969, each arm on 6 shards. All 21 jobs are green; the logs show no time losses, illegal moves or disconnects, only the PV-compliance warnings (#310), which are reporting-only. Resolved options: the run's `strength-38283125311-comparison` artifact. Ptnml(0-2): A (100) [310, 809, 1172, 762, 277], 2 of 6 shards favour it; B (125) [279, 791, 1249, 761, 250], 2 of 6; C (175) [268, 770, 1209, 790, 293], 4 of 6. #809's screen had Elo rising with aggressiveness up to 1.00 / 1.50; here the two more aggressive divisors both read negative, so 150 sits at or past the turn.

### 2026-10-11 -- log LMR base 1.00 / 1.50, confirmation (#809) (24984 games)

**Ships as the default.** [Run `38166360171`](https://github.com/theEscape2207/StratChess/actions/runs/38166360171), 4 h 05 min, 18 shards x 694 pairs, openings 9,991-22,482, after the screen's range. All 21 jobs are green, and the logs show zero time losses, illegal moves or disconnects; every shard logs PV-compliance warnings (#310), which are reporting-only. Resolved options: the run's `strength-38166360171-comparison` artifact. Pooled Ptnml(0-2) [871, 2709, 4547, 3191, 1174], score 52.18%, interval [+11.91, +18.37]; 18 of 18 shards favour the candidate by score. D3 of the reviewed plan (design record `809 - lmr-log-table`) set the rule before dispatch: ship if Elo minus its error bar is above 0. The screen's +15.2 did not shrink. The owner picked C over B without waiting for the screen's missing shard, because the two sat 0.9 Elo apart; B (1.00 / 1.75) is unconfirmed.

**Screens beside the lab (#636 Method).** The 8-seed depth-12 profile screen on `Tests/profile-screen.fen` puts nodes at +9.3% ± 1.8% and late-cut work at +5.1% ± 2.7%; base reductions sat on their cap 99.1% of the time under the sqrt base and 93.7% under 1.00 / 1.50. Its Before side was 3c5faee at defaults, node-identical to f47da71. Fixed-depth 14 wall clock over the same 200 positions against f9fcf8a (engine sources identical to f47da71), in chunks of 10 with the order alternated: after/before **1.24 ± 0.07** (mean per-position ratio, 2 SE), 483 s → 548 s in total. The bigger fixed-depth tree did not cost Elo in timed games.

### 2026-10-11 -- log LMR base screen (#809) (6660 games per arm)

**Discarded: shard 17 (arm C) lost its runner.** [Run `38149928440`](https://github.com/theEscape2207/StratChess/actions/runs/38149928440), 18 shards x 555 pairs, openings 1-9,990, each arm on 6 shards against the merge base. Shard 17 died after 2 h 38 min with "The hosted runner lost communication with the server", uploading nothing, so the aggregate refused the batch. A re-run of that shard was cancelled to free the lab's single concurrency slot for the confirmation. The figures pool the 17 surviving shards locally and are a biased subset, read only to pick the confirmation arm: A [273, 782, 1270, 760, 245], 3 of 6 shards favour it; B [235, 717, 1247, 802, 329], 6 of 6; C [195, 602, 1030, 662, 286], 5 of 5. Reach at depth 12, arm A: base reductions on their cap fell from 99.1% to 79.2%, nodes +29.0%. The arms rank by aggressiveness: the one reducing least lost.

### 2026-10-11 -- f94ba49, singular negative extension at 2 plies gated at depth >= 8 (#806) (26640 games)

**Not shipped; the feature stays deleted and #806 is closed.** [Run `38128669874`](https://github.com/theEscape2207/StratChess/actions/runs/38128669874), 4 h 22 min, 18 shards x 740 pairs, reference `merge-base`; the run's `strength-38128669874-comparison` artifact holds the resolved settings. All 21 jobs are green. Every shard logs PV-compliance warnings (#310); they are reporting-only. Pooled Ptnml(0-2) [963, 3107, 5194, 3129, 927], score 49.91%, interval [-3.65, +2.35]; 9 of 18 shards favour the candidate by score. The gate came from #806's diagnostic: depths 6-7 held 80% of negext false cuts, and gating at 8 kept 36% of negext nodes. At depth 13 on one position, the default gate of 1 reproduced the ungated build node for node, and gate 8 cut negext nodes 573 to 205 and total nodes 3.20M to 2.26M. It recovered most of the 2-ply loss (-2.87, row below) but found no gain. Gate 10 was not run: depths 10 and up hold about 11% of negext nodes, too few for a resolvable effect.

### 2026-10-11 -- 1d6d8a7, singular negative extension at 2 plies (#803) (26640 games)

**Not shipped; the feature is deleted.** [Run `38093323606`](https://github.com/theEscape2207/StratChess/actions/runs/38093323606), 4 h 22 min, 18 shards x 740 pairs (26,640 rather than the issue's 19,980, as stated at dispatch), multi-cut and singular on both sides. All 21 jobs are green. Pooled Ptnml(0-2) [1046, 3171, 5039, 3085, 979], score 49.59%, interval [-5.93, +0.19]; 5 of 18 shards favour the candidate by score. Bench nodes were -12.5% and wall clock -9.3% at fixed depth, nps -3.5%. With 1 ply also negative (-1.46), neither size bought Elo, so the pre-registered rule removes the option, helper and telemetry.

### 2026-10-11 -- 27fb2db, singular negative extension at 1 ply (#798) (19980 games)

**Not shipped; the default stays 0.** [Run `38079265803`](https://github.com/theEscape2207/StratChess/actions/runs/38079265803), 3 h 17 min, multi-cut on both sides. Pooled Ptnml(0-2) [756, 2420, 3704, 2372, 738], score 49.79%, interval [-5.00, +2.08]; 5 of 18 shards favour the candidate by score (12 the reference, 1 even). Bench nodes were -7.3% and wall clock -7.0% at fixed depth, nps flat, so the saved work bought no measurable Elo. 2 plies is #803.

### 2026-10-09 -- c16e692, TT bucket prefetch in DoMove and DoNullMove (#776) (26640 games)

**Ships with #776.** [Run `37964064691`](https://github.com/theEscape2207/StratChess/actions/runs/37964064691), 4 h 20 min, 18 shards x 740 pairs, reference `merge-base`. All 21 jobs are green and the aggregate passed its integrity checks. Pooled Ptnml(0-2) [860, 2812, 5078, 3338, 1232], score 52.38%, interval [+13.50, +19.65]; 18 of 18 shards favour the candidate by score. Local clang-cl nps was +3.19% [+3.03%, +3.35%] against the baseline on an ordered pair (the A/A failed, and the owner accepted the baseline comparison; #787). The Elo is larger than a ~3% speedup usually buys; the lab builds GCC, where the prefetch's effect is not measured locally.

### 2026-10-09 -- singular TT depth margin screen (#722) (8880 games per arm)

**Margin 3 stays; no confirmation run.** [Run `37859812206`](https://github.com/theEscape2207/StratChess/actions/runs/37859812206), 4 h 21 min, openings 49,951-63,270. #502's margin screen also used that range; it was an unrelated experiment, and the triage accepted the reuse. Each arm took 6 of 18 shards against main at margin 3. Both sides set `SingularExtensions=true SingularMinDepth=6 SingularMarginFactor=1`, and the run's `strength-37859812206-comparison` artifact shows only `SingularTtDepthMargin` differing. All 18 shards are green, and their logs show 26,640 games with zero time losses, illegal moves or disconnects. Every shard logs PV-compliance warnings (#310); they are reporting-only. Arm Ptnml(0-2): A [350, 1036, 1705, 1041, 308], B [342, 1041, 1655, 1083, 319], C [328, 1058, 1694, 1020, 340]. Shards favouring the candidate by score: A 1 of 6, B 1 of 6, C 4 of 6. The [declaration in #722](https://github.com/theEscape2207/StratChess/issues/722#issuecomment-6071095282) set the rule before dispatch: confirm the A/B leader only if it beats C by at least +3. B led C by +0.4. Before dispatch, a depth-14 preflight on the eight bench FENs found total nodes at 0.84x (margin 2) and 0.91x (margin 4) of margin 3. Per-position ratios ran from 0.45x to 2.03x, so fixed-depth tree size says nothing here. Margins 0-1 and 5+ are unmeasured.

### 2026-10-06 -- c82dc6e, lock-free transposition table at Threads=4 (#747) (6624 games)

**Item 11 of #747's validation, gating nothing; the plan's question was how the change reads with Lazy SMP contending for the table.** [Run `37518249596`](https://github.com/theEscape2207/StratChess/actions/runs/37518249596), 3 h 17 min wall-clock, 18 shards x 184 pairs, both sides `Threads=4` with one game per runner; resolved settings in the run's `strength-37518249596-comparison` artifact. Pooled Ptnml(0-2) [199, 681, 1213, 882, 337], score 53.60%, 95% interval [+18.8, +31.3]; 18 of 18 shards favour the candidate by score. All 18 shards are green, with zero time losses, illegal moves or disconnects. **The runners' 4 vCPU are 2 physical cores with SMT**, so each engine's 4 threads share 2 cores: runner CPU sampled on all 18 shards read 99.4% busy (99.3-99.5), 0.0% steal, 1-minute load 5.0 (4.9-5.0). Not read against the `Threads=1` row below (+18.31 +/- 3.54): thread count and game count both differ, and the intervals overlap.

### 2026-10-06 -- LMR history divisor 16, confirmation (#735) (24696 games)

**The default stays at 64; Slice A of #735 closes.** [Run `37455930663`](https://github.com/theEscape2207/StratChess/actions/runs/37455930663), openings 19,981-32,328, after the screen's range, so none of the screen's openings recur. The candidate is 16c938c, whose engine sources are identical to the screen's d1d6f9c. All 18 shards are green, and their logs show 24,696 games with zero time losses, illegal moves or disconnects; PV-compliance warnings (#310) appear and are reporting-only. Pooled Ptnml(0-2): [964, 2812, 4652, 2888, 1032]; 13 of 18 shards favour 16 by score. The [stopping rule in #735](https://github.com/theEscape2207/StratChess/issues/735#issuecomment-6011562291) moves the default only if the confirmation's lower bound is above 0; it is -0.25 ([-0.25, +6.21]), so it fails by a hair. The screen's +6.99 shrank to +2.98 on fresh openings, as winner's curse predicts; both intervals sit above -1, so 16 is not shown to be worse, only not shown to be better.

### 2026-10-06 -- LMR history divisor below 64 (#735) (6660 games per arm)

**Arm B goes to a held-out confirmation; the default stays at 64 until it passes.** [Run `37430163815`](https://github.com/theEscape2207/StratChess/actions/runs/37430163815), openings 9,991-19,980, after #730's range; each arm took 6 of 18 shards against `main` at the default 64, so each arm's Elo is its delta over 64. All 18 shards are green, and their logs show 19,980 games with zero time losses, illegal moves or disconnects; PV-compliance warnings (#310) appear on every shard and are reporting-only. Resolved options are in the run's `strength-37430163815-comparison` artifact. Arm Ptnml(0-2): A [266, 770, 1269, 765, 260], B [256, 697, 1316, 779, 282], C [268, 734, 1248, 790, 290]. The [stopping rule in #735](https://github.com/theEscape2207/StratChess/issues/735#issuecomment-6011562291), set before dispatch: confirm the best arm on fresh openings if its Elo minus its error bar is above 0, and move the default only if the confirmation's lower bound is also above 0. B clears it by +0.8 ([+0.8, +13.2]), as best of three, so the screen alone does not move the default; 5 of 6 B shards favour it by score. The arms are not monotone in the divisor (32 at -0.9 between 64 and 16), so the screen does not locate an optimum.

### 2026-10-05 -- history-adjusted LMR, three divisor arms (#730) (6660 games per arm)

**Arm C shipped without a confirmation run, under a rule set before dispatch in [PR #731](https://github.com/theEscape2207/StratChess/pull/731): take the best arm if its Elo minus its error bar is above 0, uncorrected for selection.** [Run `37289918389`](https://github.com/theEscape2207/StratChess/actions/runs/37289918389), openings 1-9,990, 3 h 15 min; each arm took 6 of 18 shards against the merge base. All 18 shards are green, and their logs show 19,980 games with zero time losses, illegal moves or disconnects. The run's `strength-37289918389-comparison` artifact resolved each arm's value, and the shard logs name it (`Shard 2: arm C, options LmrHistoryDivisor=64`). Arm Ptnml(0-2): A [268, 751, 1242, 803, 266], B [264, 791, 1175, 812, 288], C [252, 709, 1267, 795, 307]. C's interval is [+4.0, +16.5]. Because C is the best of three, that interval sits high; no held-out run has tested how far.

**Screens at 64, beside the lab.** The 8-seed depth-12 profile screen on `Tests/profile-screen.fen` puts nodes at +23.7% ± 1.9% and late-cut work at +23.9% ± 2.9%. The adjustment reduced less on 5.7% of reductions and practically never reduced more; base reductions sat on their cap 99.0% of the time with the shift off and 99.1% at 64. Fixed-depth 14 wall clock over the same 200 positions, in chunks of 10 with the order alternated: after/before **1.65 ± 0.13** (mean per-position ratio, 2 SE), 422 s → 637 s in total. Like singular extensions, the bigger fixed-depth tree did not cost Elo in timed games. Divisors below 64 are unmeasured.

### 2026-10-05 -- reverse futility band screen (#502) (9990 games per arm)

**Band <= 3 stays; no confirmation run; #502 closed with no parameter change.** Run `37269554261`, openings 63,271-73,260, after the margin screen's range; each arm took 9 of 18 shards against the shipped default, at margin 100. Arm Ptnml(0-2): A [443, 1201, 1867, 1148, 336], B [372, 1138, 1900, 1195, 390]. Same rule as the margin screen: confirm only an interval excluding zero on the positive side. Arm A is a measured loss. Arm B's interval spans zero; a held-out confirmation with even odds of clearing zero would take about 24,000 games, which was judged not worth a gain of at most about 3 Elo. Re-screen band 4-5 once an improving flag changes the pruning condition.

### 2026-10-05 -- reverse futility margin screen (#502) (8880 games per arm)

**Margin 100 stays; no confirmation run.** Run `37237805089`, openings 49,951-63,270, after every range #702, #713 and #398 used; each arm took 6 of 18 shards against the shipped default. Arm Ptnml(0-2): A [350, 1002, 1696, 1053, 339], B [359, 1049, 1667, 1020, 345], C [408, 1081, 1605, 1016, 330]. The [triage in #502](https://github.com/theEscape2207/StratChess/issues/502) set the rule before dispatch: confirm the best arm only if its interval excludes zero on the positive side. None does. Arm C is a measured loss, although 200 is the smallest tested margin at which WAC-001 passes at depths 4-5: the tactical-suite gain does not carry to games.

### 2026-10-04 -- SEE pruning margin screen (#398) (9990 games per arm)

**Margin 0 stays; no confirmation run.** Run `37216973769`, openings 1-9,990; each arm took 9 of 18 shards against the shipped default. Arm Ptnml(0-2): A [407, 1162, 1869, 1174, 383], B [508, 1261, 1809, 1051, 366]. The [slice plan in #398](https://github.com/theEscape2207/StratChess/issues/398) set the rule before dispatch: advance at most the best arm, and only on a gain. Arm B is a measured loss; arm A's interval spans zero. Both margins let more losing captures through quiescence (+11% and +55% qsearch nodes at depth 12, `Docs/Changelog.md`), and the extra tree bought nothing at this time control.

### 2026-10-04 -- singular min depth screen (#713) (8880 games per arm)

**Min depth 6 stays; no confirmation run.** Run `37196251742`, openings 36,631-49,950, after every range #702 used; each arm took 6 of 18 shards against the shipped defaults. Arm Ptnml(0-2): A [325, 1068, 1644, 1059, 344], B [374, 1042, 1639, 1029, 356], C [338, 1057, 1658, 1031, 356]. The [declaration in #713](https://github.com/theEscape2207/StratChess/issues/713) set the rule before dispatch: confirm the leader only if it beat arm C by at least +3. Arm A led C by +0.7. The run's `aggregate` job rejected a valid shard on an en-passant field, so it wrote no comparison summary. These figures were pooled locally from the run's shard artifacts with `pool_pentanomial.py`, after the shard check passed on all 18. The resolved options are in the [run's](https://github.com/theEscape2207/StratChess/actions/runs/37196251742) `strength-37196251742-comparison` artifact. Discarded: run `37188130009`, which stopped at build before any game because arm C matched the reference without `calibration` declared.

### 2026-10-04 -- 4dafbdd, singular min depth 6 and margin factor 1 (#702) (19980 games)

**The default change, confirmed on openings no screen played.** 18 shards x 555 pairs, pooled Ptnml(0-2) [634, 2083, 3742, 2558, 973], score 52.89%, run `37154126192`, opening offset 26,640. 95% interval **[+16.5, +23.7]**. Both sides set all four `Singular*` options; only `SingularMinDepth` and `SingularMarginFactor` differed. The screen's +19.5 for this arm was a best-of-three value, yet the held-out run reproduced it, so the winner's curse was small here.

### 2026-10-03 -- singular tuning screens (#702) (8880 games per arm)

**Two three-arm screens; exploratory, chosen arm confirmed above.** Runs `37109041385` (openings 1-13,320) and `37125713346` (13,321-26,640); with the confirmation's 26,641-36,630 the three ranges are disjoint; each arm took 6 of 18 shards against the shared reference. Arm Ptnml(0-2), screen 1: A [350, 963, 1621, 1116, 390], B [423, 1046, 1697, 923, 351], C [424, 1071, 1605, 975, 365]; screen 2: A [317, 970, 1724, 1075, 354], B [342, 968, 1664, 1060, 406], C [277, 955, 1638, 1133, 437]. Arm A (factor 1) ran in both: pooled +8.1 +/- 3.8. Raising min depth (10) or factor (4) lost; lowering min depth to 6 gained beyond factor 1 alone. Min depth below 6 is unmeasured.

### 2026-10-02 -- 48a31ad (singular extensions on vs off, #95) (19980 games)

**The gate for the feature, and it ships default-on.** 18 shards x 555 pairs, pooled Ptnml(0-2) [636, 2023, 3753, 2546, 1032], score 53.29%, run `37020636422`, 3 h 15 min wall-clock, all 18 green. 95% interval **[+19.3, +26.5]**. Both sides ran the one experimental binary, the candidate with the feature on and the reference with `SingularExtensions=false`, so the delta is the feature alone. Its fixed-depth cost of about +50% did not carry over to timed games: that cost model put break-even at 35-85 Elo.

### 2026-09-30 -- 17cf5a3 (continuation history, 2 plies, #664) (19980 games)

**A gain the screen did not predict, decided by the lab.** 18 shards x 555 pairs, pooled Ptnml(0-2) [771, 2204, 3733, 2421, 861], score 50.99%, run `36599205249`, 3 h 11 min wall-clock, all 18 green, so zero time losses, illegal moves and disconnects. 95% interval [+3.3, +10.5]. Engine sources are unchanged since the run.

**Read it against the screens.** At depth 12 on the 200-position `Tests/profile-screen.fen`, late-cut work fell 1.9% +/- 2.7% and nodes 0.5% +/- 1.6%: neither significant. Over the same 200 positions at depth 14, fixed-depth time rose 6.2% +/- 4.9% and nodes 2.7% +/- 4.8%. On the 8 `Run-Bench.ps1` positions at depth 14 it was 5.2% faster, in 9 of 9 rounds, at 4.1% lower nps. None of the three points toward +7 Elo; the gain is likely in move choice rather than depth per second, which no screen here measures.

### 2026-09-29 -- 3cff801 (continuation history, 1 ply only, #664 probe) (19980 games)

**The one-ply variant, run in parallel to settle it without waiting on a screen.** The probe differed from the 2-ply candidate only in the default of `continuation_history_plies`, so its branch was deleted: to rebuild it, set that field to 1 on `17cf5a3`. Pooled Ptnml(0-2) [787, 2346, 3694, 2361, 802], score 50.11%, run `36575158853`, 3 h 12 min wall-clock, all 18 green. 95% interval [-2.8, +4.4]. Its depth-12 screen was the stronger of the two (late-cut work -2.8% +/- 2.6%, nodes -1.0% +/- 1.6%), and its 200-position depth-14 time was +1.3% +/- 4.7%. **The screen ranked the two variants the wrong way round.**

### 2026-09-29 -- 455352e (opposite-coloured bishop scale, #599) (19980 games)

**The expected outcome for a change that touches a few dozen games in 20,000.** The lab was never going
to show a gain, so it was run to bound a regression; the decision evidence is the replay and the
mechanism read below. 18 shards x 555 pairs, pooled Ptnml(0-2) [776, 2239, 3907, 2274, 794], score
50.18%, run `36495197163`, 3 h 12 min wall-clock, all 18 green. 95% interval [-2.31, +4.77]. 10 of 18
shards favour the candidate on score, 8 the reference (48.15% to 52.75%). Zero time losses, illegal
moves or disconnects.

**The mechanism is visible in the games.** Counting each game once, at its first entry into K+B+1-2P
vs K+B on opposite colours (`EvalDatasets/2026-09-28_drawish-move-choice-618/lab599.py`):

- **Candidate as the side with the pawns: 4 games.** All had one pawn, and none was entered by the
  candidate's own move.
- **Reference as the side with the pawns: 35 games, 21 of them drawn.** 20 of the 35 were two pawns
  against none at >= 100 cp, and the reference entered 13 of the 35 itself.

The scale works from both chairs: it steers the attacker away from the ending, and it steers the
defender toward it.

**Replay, before the run.** At depth 18, all 4 in-scope #618 decisions now choose the move the oracle
prefers (>= 150 cp, and >= 150 cp better than the entering move). The scale decides 3 of them; the
baseline already avoids the 4th at that depth. All 17 won in-scope games keep a winning move: 14
are unchanged, and 3 change in both builds alike.

### 2026-09-28 -- dc19de5 (history malus and gravity, #651) (19980 games)

**A gain that the tree and wall-clock screens did not predict, decided by the lab.** 18 shards x 555 pairs, pooled Ptnml(0-2) [720, 2135, 3734, 2468, 933], score 51.90%, run `36426547304`, 3 h 10 min wall-clock, all 18 green. 95% interval [+9.6, +16.8]. 17 of 18 shards favour the candidate on score and one is exactly even (50.00% to 53.29%). Zero time losses, zero illegal moves, zero disconnects. The candidate is this branch merged into `main` `5205819`. Since the run the engine sources changed only in comments; later `main` merges and review commits changed documents, the profile corpus and a test fixture.

**Read it against the screens.** At depth 12 on the 200-position `Tests/profile-screen.fen`, nodes fell 2.2% +/- 1.6% and late-cut work 4.0% +/- 2.7%; at depth 16 neither moved significantly. Speed per node fell 2.5% +/- 0.3%, so wall clock at fixed depth was about neutral, and the design's gate (median at least 3% faster in 8 of 9 rounds) failed on the built-in 8 (total +5.7%, faster in 0 of 9). The gate was waived by agreement, with the lab deciding. The share of cutoffs made by the first move tried did not change (89.0% to 88.9%), so **the run does not say why the change gains**: the ordering mechanism the design named is not visible in the first-move rate, and late-cut work rose by 1.8% at remaining depth 7 and deeper at depth 16.

**Not separated:** gravity, the malus and the aging change ship together, so the row credits the combination. A gravity-only or malus-only run would each need its own dispatch.

### 2026-09-28 -- e11a58a (deepening stops early only on a mate score, #652) (19980 games)

**A correctness fix, judged by a rule agreed before the run: keep unless the interval lies wholly below 0.** 18 shards x 555 pairs, pooled Ptnml(0-2) [675, 2339, 3900, 2297, 779], score 50.42%, run `36354288096`, 3 h 11 min wall-clock, all 18 green. 95% interval [-0.59, +6.37], which bounds any regression below 0.6 Elo. 12 of 18 shards favour the candidate on score, 5 the reference, 1 exactly even (49.10% to 51.94%). Zero time losses, zero illegal moves.

**The fast-draw proxy fell.** The PGNs record neither PV length nor why a search stopped, and a fast 0.00 move has other causes, so this supports the mechanism rather than observing it. A move scored 0.00 in under a quarter of the side's median time, from move 5 on, was 2.10% of the reference's moves (22847 of 1085500, median depth 9) and 0.36% of the candidate's (3860 of 1085618, median depth 20). The candidate's remainder, at a median depth of 20, is consistent with reaching depth cheaply rather than stopping early.

**What it does not settle.** Whether the time spent searching dead positions to the soft limit could be better spent elsewhere; that is a time-allocation question.

### 2026-09-18 -- e2ff7d2 with `Contempt=20` covering the evaluator's draws (#452) (19980 games)

**The second contempt row, with the confound named in advance removed.** Both engines are `e2ff7d2`; the candidate was handed `Contempt=20` through `candidate_uci_options`. Read it as what the option is worth, not as what any commit is worth. 18 shards x 555 pairs, pooled Ptnml(0-2) [858, 2222, 3830, 2271, 809], score 49.88%, run `35336326192`, 3 h 16 min wall-clock, all 18 green. 95% interval [-4.45, +2.75]. Zero time losses, zero illegal moves.

**Both halves of the mechanism demonstrably reached the engine.** Of the 3685 threefold games the candidate reported the draw at `-0.20` in 3641 (98.8%) against the reference's `0.00`; of the 871 insufficient-material games -- the class this change added -- it did so in 853 (97.9%), where the row below reported `0.00`. Fifty-move (723) and stalemate (17) are `-0.20` against `0.00` in every game.

**The behaviour moved a long way and the Elo did not.** The two runs are comparable on class composition, which is unusual and holds only because the openings are identical: `order=sequential` with each shard's start computed from its index, the same book and the same 18 x 555 layout, against the same reference binary. Insufficient-material draws fell 1988 -> 871 (-56%), threefold rose 3076 -> 3685, fifty-move 554 -> 723 and adjudicated draws 1369 -> 1735, while total draws stayed flat at 7004 -> 7031 (35.1% -> 35.2%). The engine now declines the dead ending it used to liquidate into and plays on to a repetition or the clock instead. That is exactly what the change was for, and against a peer it is worth nothing.

**Pre-registered outcome 2, for the second time**: the interval contains zero, so the default stays `Contempt=0`. The bar named `Eval.cpp:1088` as the most likely way a flat contempt term misfires; that gradient is now closed and the measurement did not move, so it was not what was holding contempt to zero. Untested still: the magnitude (20 cp, held fixed), the time control, and contempt against a weaker field -- the one setting in which the term is defined to pay.

**One asymmetry to know before reading any contempt row.** The lab adjudicates a draw only while *both* engines report |score| <= 10 cp, and a tinted drawn score of -20 sits outside that band, so the candidate arm cannot contribute to a draw-adjudication streak where the reference arm can. This run widened that asymmetry to the eval-settled classes, which the row below still reported at `0.00`. It does not explain the composition shift above: blocking adjudication pushes *more* games through to a real insufficient-material finish, not 56% fewer, and adjudicated draws rose rather than fell. A mechanism-level post-pass of the same corpus is in [#452](https://github.com/theEscape2207/StratChess/issues/452#issuecomment-5731842936) -- its paired test, repeat rate restricted to games where exactly one engine peaked at >= +100 cp after move 20, puts the candidate 0.73 pp lower at z = -1.41: the intended direction, inside the noise.

### 2026-09-18 -- c117c7a with `Contempt=20` (#452) (19980 games)

**The only row here whose two sides are the same commit.** Both engines are `c117c7a`; the candidate was handed `Contempt=20` through `candidate_uci_options`, which is how a default-off runtime option is measured without a probe branch. Read it as what that option is worth, not as what any commit is worth -- and not against the other rows, which have real merge bases. 18 shards x 555 pairs, pooled Ptnml(0-2) [827, 2179, 3928, 2235, 821], score 50.11%, run `35309731763`, 3 h 17 min wall-clock, all 18 green. 95% interval [-2.81, +4.35]. Zero time losses, zero illegal moves, shard slices verified disjoint.

**The option demonstrably reached the engine**, which matters because "no effect" and "never applied" pool to the same number. On the 3076 games ending in threefold repetition, the side playing the final repeating move reported the draw score at `-0.20` in 1496 of the candidate's 1506 (99.3%) and at `0.00` in 1558 of the reference's 1570 (99.2%).

**Contempt re-priced the draw without changing how often one is reached.** 7004 draws (35.1%): 1369 adjudicated, 5635 by rule -- 3076 threefold, 1988 insufficient material, 554 fifty-move, 17 stalemate. Splitting the rules draws by which side played the final move, every Wilson interval covers 0.5: threefold 1506/3076 = 0.4896 [0.4720, 0.5073] (z = -1.15, the direction contempt predicts), insufficient material 1003/1988 = 0.5045 (z = +0.40), fifty-move 289/554 = 0.5217. So in the positions this engine repeats in, every alternative is already worse than -20 cp.

**What it does not settle.** The value (20) and the time control, both held fixed. Nor the `Eval.cpp:1088` gradient named as a confound in advance: 1988 of the rules draws were insufficient-material, a class contempt does not tint at all, so at `Contempt=20` liquidating into a dead ending scores 0 against a repetition's -20. The candidate closed those 0.40 sigma more often, inside the noise -- consistent with the confound, and not evidence for it.

### 2026-09-14 -- a0e2a14 (depth-2 late move pruning, legal index 12, #547) (19980 games)

**The gate for the feature, and it ships.** 18 shards x 555 pairs, pooled Ptnml(0-2) [595, 2151, 3843, 2514, 887], score 52.37%, run `34885584175`, 3 h 06 min wall-clock, all 18 green. 95% interval **[+12.98, +19.98]**. 17 of 18 shards favour the candidate on score (49.91% to 54.91%).

**The comparison rests on `cmake_defines`.** The PR compiled the feature out by default, so the run passed `-DSTRAT_LATE_MOVE_PRUNING=ON` to both builds. The reference `30a5d46` predates the option and CMake listed it as unused, so the reference ran without the feature. The same PR then removed the gate; the shipped clang-cl engine is byte-identical to the local ON build of the measured source.

**Local screen before the run** (clang-cl, Threads=1, Run-Bench's 8 positions, 9 interleaved paired rounds): median wall time to fixed depth −29.0% at depth 12 and −18.7% at depth 14, faster in 9/9 rounds at each; nps −3.4% at both. Not uniform: at depth 14 `closed-mid` was +47% and `tactical-5` +12% slower. A 12-position quality set (near-rule-50, sparse, quiet-defense, accepted moves fixed by Stockfish depth 26) showed no candidate loss at 250 and 2000 ms, but 11 of 12 were easy for both builds, so it is weak evidence.

**What it does not settle.** The depth (2) and legal-index threshold (12), held fixed so the result is attributable to the feature; index 8 was not measured. Nor the undetected quiet stalemating move, which LMP can skip -- no position exercising it was found.

### 2026-09-14 -- 0722ee5 (TT generation per search + deeper same-key wins, #544) (19980 games)

**A correctness fix, gated for non-regression, and it passes.** 18 shards x 555 pairs, pooled Ptnml(0-2) [723, 2287, 3900, 2363, 717], score 50.16%, run `34788035846`, 3 h 06 min wall-clock, all 18 green. 95% interval [-2.37, +4.59], which bounds any regression below 2.5 Elo. 11 of 18 shards favour the candidate on score (48.20% to 52.34%), which is what a zero effect looks like.

**Two changes in one candidate.** The age change dominates. A capacity replay split declined stores by cause and found the PV-bonus case that deeper-wins fixes in 0.01% of stores, so this row does not measure deeper-wins on its own.

**What it does not settle.** The age still wraps after 256 searches without a `clear()`. Nothing at 10+0.1 exercises that, so the row says nothing about long games without `ucinewgame`.

### 2026-09-12 -- ad7a422 (BUNDLED: compact TT + `Hash` default 192->256, #442) (20000 games)

**Two variables at once, so attributable to neither.** 20 shards, pooled Ptnml(0-2) [627, 2293, 4173, 2262, 645], score 50.01%, run `34657777302`, all green. 95% interval [-3.25, +3.43] -- about as centred on zero as this instrument produces. The candidate carried a throwaway commit raising `DEFAULT_AIPERPLEX_HASH_MB` to 256 and patching the two UCI tests that pin that default; it was never merged.

**What it settles, and what it does not.** "Compact layout configured at Hash=256" does not beat current `main` at Hash=192 by anything this instrument can see. It does **not** isolate the capacity effect -- that needs compact-at-256 vs compact-at-192 -- and the longer TC shrinks a speed-type gain independently of capacity. Kept here despite being bundled because 20,000 games otherwise leave no trace.

### 2026-09-11 -- d7458e3 (compact TT: 16-byte packed entries, aligned 64-byte buckets, #442) (19980 games)

**The gate for the equal-capacity case, and it ships.** 18 shards x 555 pairs, pooled Ptnml(0-2) [641, 2210, 4059, 2341, 739], score 50.82%, run `34637995614`, 3 h 06 min wall-clock. 95% interval **[+2.27, +9.11]**, excluding zero by about 3.3 standard errors -- the +/- 3.42 is the 95% half-width, so the standard error behind it is ~1.75. The winning buckets (3080) outnumber the losing buckets (2851) by 229 pairs; a modest but real edge, not the shard-by-shard landslide a bigger effect would show. All 18 shards green -- no time loss, illegal move, disconnect or stall.

**`strength.yml` never sets a UCI `Hash` option, so both sides ran at the default 192 MB** -- 2,097,152 buckets under either the old and new layouts, the equal-capacity case and the best-evidenced part of the design (E1-E4 covered portability, equivalence, timing and lifecycle; this is the first strength evidence). Reference is the merge base `b53d457`, isolating the packed-entry/bucket-alignment change from whatever else has landed on `main` since.

**What it settles.** That the compact layout is not merely equivalent (E2) but a small measured gain at matched capacity -- most plausibly better cache behaviour from the smaller, aligned buckets rather than any search-behaviour change, since E2 already established identical node counts. #442 is ready to ship for the equal-capacity case on this evidence.

**What it does not settle.** Whether +5.69 holds at other time controls or thread counts, and the doubled-capacity case the layout was partly motivated by -- the row above tried that and came back null, bundled. Isolating capacity needs compact-at-256 vs compact-at-192, or the probe counters of #532 for far less.

**Superseded in one respect: this was measured before frontier futility pruning (#504).** The merge base `b53d457` predates it, and futility pruning cuts the TT's share of total work, so the shipping state is worth less than +5.69. Re-measured post-rebase with `Run-Bench.ps1` at depth 13, four alternating reps per build, clang-cl both sides: **+1.59% nps** (3.153M vs 3.103M), non-overlapping spreads, node counts identical (16,694,735 main / 4,824,635 qs), so the layout is still behaviour-preserving and still faster. At this project's ~1.7 Elo per 1% nps that is roughly +2.7 Elo -- below what a 20,000-game lab run resolves, which is why no second run was bought.

### 2026-09-11 -- 91de4e7 (depth-1 frontier futility, level 2, #504) (19980 games)

**The gate for the feature, and it passes.** 18 shards x 555 pairs, pooled Ptnml(0-2) [547, 1998, 3898, 2659, 888], score 53.36%, run `34596140552`, 3 h 07 min wall-clock. 95% interval **[+19.9, +26.9]** -- standard error ~1.77, so the estimate stands about 13 standard errors clear of zero. **All 18 shards favour the candidate on score**, from 51.53% to 55.50%. All 18 green, so the fatal check found no time loss, illegal move played, disconnect or stall.

**The comparison rests on `cmake_defines`, not on the branch default.** The PR compiles the feature out (`STRAT_FRONTIER_FUTILITY` defaults to 0), so the run passed `-DSTRAT_FRONTIER_FUTILITY=2` to both builds. The candidate log shows `Frontier futility: LEVEL 2`; the reference `0d9ae52` predates the option and CMake lists it as an unused variable, so the reference ran without the feature. The same PR then removed the gate, so the shipped guard is unconditional and matches this candidate's level 2.

**What it does not settle.** The 200 cp margin and the D4 fail-low floor, held fixed so the result is attributable to the feature. Nor depth-2 ("extended") futility, which stays a separate experiment in #504.

### 2026-09-09 -- d51803a (reverse futility pruning enabled, #87) (19980 games)

**The gate for the feature, and it ships.** 18 shards x 555 pairs, pooled Ptnml(0-2) [531, 1757, 3614, 2805, 1283], score 56.39%, run `34288048348`, 3 h 05 min wall-clock. 95% interval **[+40.96, +48.28]** -- the +/- 3.66 is the 95% half-width, so the standard error behind it is ~1.87 and the estimate stands about 24 standard errors clear of zero. **All 18 shards favour the candidate on score**, from 53.96% to 58.56%; there is no shard-level disagreement to weigh. All 18 green, so the workflow's fatal check found no time loss, illegal move played, disconnect or stall in any batch.

**Both sides were built from a plain `cmake -DCMAKE_BUILD_TYPE=Release`, so the comparison rests on the compile-time gate.** The candidate branch's only commit flipped `STRAT_REVERSE_FUTILITY` to 2; the build log confirms `Reverse futility pruning: LEVEL 2` on the candidate and no such line on `12d5e19`, which is the merge base and therefore level 0. A run dispatched on `main` would have compiled the feature out of both binaries and returned a null test.

**What it settles.** That the candidate parameters -- margin `100 * depth`, band `depth <= 3` -- are worth shipping as they stand, which is what PR #500 deliberately left open. It also converts the earlier -38.5% wall clock at fixed depth 12 from a precondition into a paid-off one: the smaller tree buys real strength rather than trading accuracy for speed.

**What it does not settle.** The margin and the depth band, held fixed here so the result would be attributable to the feature rather than to a sweep. Nor whether the zugzwang floor inherited from null move is right for this guard, which hands the opponent no free move -- a softer floor is its own experiment. And the figure includes the duplicated `has_two_non_pawn_pieces()` call on nodes eligible for both guards, so a later hoist can only move it upward.

**Correction (2026-09-09).** That last sentence is directionally right and practically wrong: the hoist landed and the saving is not measurable. An interleaved 5-round bench at depth 13, `Threads=1`, over the 6 bench positions gives identical node counts both sides and a median 2.843 Mnps before against 2.832 Mnps after -- a 0.4% gap inside a ~2% round-to-round spread. Nothing about this row's Elo figure should be read as understated on that account.

### 2026-09-05 -- 86877f7 (minor-piece outposts, #112) (19980 games)

**The gate for the term, and it ships.** 18 shards x 555 pairs, pooled Ptnml(0-2) [772, 2225, 3665, 2424, 904], score 51.16%, run `33989392373`, 3 h 06 min wall-clock. 95% interval **[+4.4, +11.7]**, excluding zero by about 4.4 standard errors -- the +/- 3.63 is the 95% half-width, so the standard error behind it is ~1.85. **14 of the 18 shards** score above 50%; shards 3, 4, 12 and 17 land negative, which is what a real effect of this size looks like at 555 pairs rather than a defect. Counting outer-bucket wins against losses is a different test and overstates the agreement -- it puts shards 4 and 12 on the positive side, where their scores are not. Zero illegal moves, zero time losses, zero disconnects, zero stalls; all 18 shards green.

**What it settles.** That an explicit outpost term is worth shipping at all -- the question the epic's 5-20 Elo sketch could only guess at -- and that the phase-neutral first-cut weights (knight 15/20/25, bishop 8/12/16 by relative rank 4/5/6) are already net positive before any tuning. The nps cost measured at or below the local bench's +/-0.4% run-to-run spread, so essentially none of the gain is paid back in speed.

**What it does not settle.** The split between the knight and bishop halves, measured together here: the bishop table has no colour-complex or own-pawn-blocking condition behind it and is the least-supported part of the payload, but separating it needs a knight-only ablation and its own 3 h. Nor the weights themselves, nor the `mg == eg` choice -- the detector's condition gets *easier* to satisfy as pawns leave the board, so a phase-neutral bonus fires most often in endings where an outpost is worth least, and an `eg` taper is the first retune to try (#117).

### 2026-09-03 -- 0c64b7f (EXPERIMENT: middlegame isolated penalty off the king's files, #460) (19980 games)

**A null, and the sign is not inverted -- this is a candidate change, not an ablation, so nothing here says a shipped term is worth anything. It says the suppression buys nothing.** 18 shards x 555 pairs, pooled Ptnml(0-2) [824, 2301, 3750, 2268, 847], score 50.03%, run `33802622783`, 3 h 06 min wall-clock. 95% interval **[-3.4, +3.9]**, centred on zero about as exactly as this instrument can manage. Not uniform, and at this effect size it could not be: 10 shards favour the candidate, 7 the reference and shard 7 is an exact 0.00. The pooled buckets sit the same way -- the two winning buckets total 3115 against 3125 losing, 10 pairs behind, while the score is 50.03% because the candidate's whole edge is in the outer 2-0 bucket (847 v 824) against a deficit in the 1.5 bucket. **The candidate branch is a measurement artefact and was never merged**; it is deleted, and this row plus the run link are the only record.

**What it settles.** #460 item 1 argued that three terms independently price one missing shield pawn -- `KING_SHELTER`, king-file openness and `ISOLATED_PAWN_PENALTY` newly applying to the pawn beside the hole -- stacking to ~50 cp typical at the shipped halved magnitudes, with the isolated penalty the largest single residual piece at 20 against shelter's 24. The candidate suppresses that penalty on the king's own file and the two beside it at the middlegame endpoint only, tapering back to full as the endgame approaches, since the other two terms are middlegame-only and the claimed overlap exists only there. Removing the largest disputed piece of the stack changes nothing measurable, so **the overlap is real but is not a mispricing**: the three terms together are pricing a shattered castled king about right. The issue's own reading was pre-registered -- at or below zero means leave it alone -- so this closes item 1 without opening the #117 tuning question a positive result would have.

**What it does not settle.** Any effect below about 3.4 Elo, which is what the instrument can see at this game count; and nothing about the corner case where a second pawn goes isolated (~40 cp), which is rare enough that no affordable match isolates it. Interval width 3.62 against the instrument's calibrated 4.15 at the same game count -- narrower because a near-null result produces fewer decisive pairs, not because resolution was gained. Zero illegal moves, zero time losses, zero disconnects, zero illegal-PV warnings (#310); all 18 shards green.

### 2026-09-03 -- e73d3f2 (ABLATION: `eval_castling` zeroed, #460) (19980 games)

**An ablation, so the sign is inverted: removing the term costs ~10 Elo, therefore `eval_castling` is worth about +10 and stays.** 18 shards x 555 pairs, pooled Ptnml(0-2) [1040, 2299, 3716, 2065, 870], score 48.56%, run `33781814837`, 3 h 04 min wall-clock. 95% interval **[-13.7, -6.3]**, excluding zero on the negative side by about 2.7 standard errors. The candidate is `main` with `CASTLING_DONE_BONUS` and `CASTLING_LOST_PENALTY` set to 0 -- the function and its call site are untouched, so the ablation changes the term's value and nothing about the code path. **The candidate branch is a measurement artefact and was never merged**; it is deleted, and this row plus the run link are the only record.

**What it settles.** #97 PR 4's row above flattened the middlegame king PST to zero and left `eval_castling` in place, which made it the only square-based signal for the middlegame king. The open question was whether a term derived from castling rights and king file is still paying for itself once the table is flat. It is, decisively, and #460's proposal to drop it on match evidence is answered in the negative. Together with that row this discharges the design document's three-configuration ablation. Zero illegal moves, zero time losses, zero disconnects; all 18 shards green.

**What it does not settle.** The term's *magnitude*: 25/20 was measured against 0/0, not against any other pair of values, so nothing here says the current weights are the best ones -- that is #117's tuning question. Nor does it separate the bonus from the penalty; both were zeroed together.

### 2026-09-03 -- 40d62b1 (middlegame king PST flattened, #97 PR 4) (19980 games)

**The ablation, and the old table was costing Elo.** 18 shards x 555 pairs, pooled Ptnml(0-2) [711, 1997, 3789, 2502, 991], score 52.67%, run `33752507529`, 3 h 06 min wall-clock. 95% interval **[+14.9, +22.2]**, excluding zero by about five standard errors. The middlegame king table was rank-only -- -40 on ranks 3-8, -20 on the second, 0 on the back rank -- and is now zero everywhere, so middlegame king placement is priced solely by the terms that read the pawns actually in front of the king. `reference_ref` was pinned to `0eb981a` rather than left to resolve the merge base, because the two differ only in `.claude/plans` and `Docs/Workflow.md`; the figure is attributable to the flattening alone. **What it does not separate**: the table is one knob with two readings -- the rank penalty is gone, and with the middlegame endpoint flat the endgame table's centralization is no longer opposed as the phase tapers. No run distinguishes them, and none was bought; the same games cannot. `eval_castling` was left in place and is therefore unmeasured, so the design document's three-configuration ablation is only partly discharged. Zero illegal moves, zero time losses, zero disconnects; all 18 shards green

### 2026-09-03 -- 62c12eb (king safety, #97 PRs 1-3) (19980 games)

**The sizing for the whole king-safety feature, and it is a gain.** 18 shards x 555 pairs, pooled Ptnml(0-2) [726, 1823, 3592, 2542, 1307], score 54.71%, run `33708253431`, 3 h 05 min wall-clock. 95% interval **[+29.0, +36.6]**, excluding zero by about nine standard errors. Uniform: in **every one of the 18 shards** the two winning buckets outnumber the two losing ones (200-235 against 124-152), so no slice carries the result. Reference is the pre-series tag rather than a merge base, so the row covers PR 1 (#453, the attack-aggregate refactor, behaviour-preserving), PR 2 (#454, shelter/storm/king-file openness at half the literature magnitude) and PR 3 (#455, attack pressure) against their common fork point. It is attributable to that arc, not to any one of the three.

**What it settles.** The local instrument spent about 5,900 games across four SPRTs on this feature and returned four inconclusive rows (local table); this run answers in one dispatch what none of them could. It also discharges the revised gate in the design doc's D9, which made PR 2's merge conditional on this result and said PRs 2 and 3 revert together if it came back negative. They do not.

**It settles two arguments the local rows could only gesture at.** The halved shelter/storm tables were shipped on a balance argument after a full-magnitude configuration measured -10.9 and a halved one +9.4, both inconclusive at 700 games -- the pre-registered response to a failing SPRT rather than a fit chosen after seeing the numbers. And PR 3's attack term shipped with `KING_DANGER_CAP` at 120 rather than the literature's 300-500, deliberately sized to stay commensurate with those halved tables. Neither choice can be separated from the other by this row, but the combination is worth +32.8.

**What it does not settle.** The split between the three PRs, and the value of any individual sub-term: that is what PR 4's ablation is for, and this row is the baseline it will measure against. Nor does it settle the -8% nps the feature costs against this same reference -- an Elo run measures a term net of its own speed cost, so about 14 Elo of speed is already subtracted here, and a pawn/king-square cache (#131) that recovered it would be worth roughly that much again on top.

For scale, the closest comparable row is mobility (#98 + #113) at **+38.34 +/- 4.26** -- the row the design doc's +10 to +40 planning band was extrapolated from. King safety lands at the top of that band, which is the hypothesis holding rather than a surprise.

Interval width 3.79 against the instrument's calibrated 4.15 at the same game count. Zero illegal moves, zero time losses, zero disconnects; all 18 shards green and the opening slices verified disjoint

### 2026-09-02 — 0e5e9c3 (pawnless K+R vs K+R scaled to 4/16, #436) (19980 games)

18 shards x 555 pairs, pooled Ptnml(0-2) [780, 2237, 3878, 2317, 778], score 50.19%, run `33568346899`, 3 h 05 min wall-clock. 95% interval **[-2.2, +4.9]**. Not uniform, and at this effect size it could not be: 10 shards favour the candidate, 7 the reference and shard 12 is an exact tie, with the pooled winning buckets ahead by 78 pairs of 9990. **What it settles**: scaling a class reached in 4.5% of games costs nothing measurable — any regression is bounded at about 2.2 Elo, which is the question the run was dispatched to answer, since the class boundary was established from the corpus (`move-quality-tier1.md`: 0 of 592 games entering below +100 were decisive, 309 of 309 entering at >= +250 were won) rather than from a match. **What it does not settle**: the value of the constant. Post-scale magnitudes top out at 16 cp, so `ROOK_VS_ROOK_SCALE = 4` and an exact zero are not separable by this instrument at any affordable game count; the choice between them rests on the ordering argument in `Eval.h`. Bench found identical node counts and best moves on all 8 positions, so no part of this is a search-speed effect. Interval width 3.54 against the instrument's calibrated 4.15 at the same game count — narrower because a near-null result produces fewer decisive pairs. Zero illegal moves, zero time losses, zero disconnects, zero illegal-PV warnings (#310); all 18 shards green

### 2026-09-01 — e792a81 (all of #128: exact-draw classes, scaled rook endings, the wrong-bishop fortress, the mop-up gate and the quiescence guard) (19980 games)

**The sizing for the whole issue, and it is a non-regression rather than a gain.** 18 shards x 555 pairs, pooled Ptnml(0-2) [725, 2236, 3976, 2306, 747], score 50.29%, run `33429454765`, 3 h 03 min wall-clock. 95% interval **[-1.5, +5.5]**, which contains zero. Reference is the last commit before any #128 work rather than a merge base, so the row covers all three PRs (#433 the white-POV assembly, #434 the exact-draw classes, #438 the rest) against their common fork point. **What it settles**: recognising drawish material, scaling two rook endings, narrowing the mop-up gate and switching off two quiescence pruners near a scaled class together cost nothing measurable -- any regression is bounded at about 1.5 Elo, which is the question that mattered, since the exact-draw classes ship on the rules of chess and were never conditional on a favourable match. **What it does not settle**: the gain the defect suggested. 3.3% of games reach K+minor vs K scored >= +250 and every one is drawn (`Docs/MoveQuality.md#findings`, counted in `move-quality-tier1.md`), but a correct score at a leaf is worth only what the search does with it, and at 10+0.1 those endings are mostly reached rather than steered into. Interval width 3.48 against the instrument's calibrated 4.15 at the same game count -- narrower because a near-null result produces fewer decisive pairs, not because resolution was gained. The local SPRT on part 3 alone was inconclusive at its 700-game cap (local table); this supersedes it and is the reason no larger local match was run. Zero illegal moves, zero time losses, zero disconnects and zero illegal-PV warnings (#310); all 18 shards green

### 2026-08-29 — ff5d2f5 (LMR depth clamp keeps one main-tree ply, #363) (19980 games)

18 shards x 555 pairs, pooled Ptnml(0-2) [763, 2175, 3723, 2403, 926], score 51.39%, run `33215162562`, 3 h 04 min wall-clock. 95% interval **[+6.0, +13.3]**, excluding zero by about five standard errors. The reduced null-window search is clamped to `max(1, depth - 2)` instead of `depth - 1`, so it always keeps a main-tree ply rather than dropping straight into quiescence. **The clamp is not the corner case #363 described**: `R_raw = floor(sqrt((depth - 1) * (move_number - 1)))` saturates the old bound whenever `move_number >= depth`, which at depth 3 is every LMR-eligible move and at depth 8 the 9th onward -- so the reduced tree changes shape at nearly every node, and the figure is a search-shape result, not a corner-case patch. Not uniform the way the larger rows are: **15 of 18 shards** score above 50%, shards 1, 11 and 12 landing marginally negative (1095, 1108 and 1107 points against the 1110 neutral) -- expected at this effect size, since a 9.6 Elo edge is about 1.2 standard errors within a single 555-pair shard. Interval width 3.63 against the instrument's calibrated 4.15 at the same game count. **Node counts could not have settled this**: the sign flips between depth 10 (+4.9%) and depth 12 (-9.7%) with per-position spread -45.7% to +133.0%, which is why no bench figure is quoted here. Zero illegal moves, zero time losses, zero disconnects -- the shard guard fails the job on any of them and all 18 were green

### 2026-08-28 — a7a49d4 (SEE pruning in quiescence, #86 PR 3) (19980 games)

**The first properly-sized figure in the #86 arc.** 18 shards x 555 pairs, pooled Ptnml(0-2) [694, 2073, 3696, 2535, 992], score 52.65%, run `33125469689`, 3 h 03 min wall-clock. 95% interval **[+14.8, +22.0]**, excluding zero by five standard errors. Uniform: in **every one of the 18 shards** the two winning buckets outnumber the two losing ones, so no slice carries the result. The change prunes a capture with SEE < 0 in quiescence, out of check only, at threshold exactly zero -- no margin, which #398 owns. Interval width 3.62 against the instrument's calibrated 4.15 at the same game count, so no resolution lost. **Do not read the depth-12 bench row as this change's cost**: at fixed depth the two builds sit at different points on the same convergence curve and return different scores, so the +3.8% there is an artifact; by depth 14-16 they agree on move, score and PV and the candidate is 35-40% cheaper. A concurrent local SPRT was **interrupted at 946 of 2000 games** when the machine ended the session (+12.20 +/- 16.56, LLR 1.01 of 2.94) -- a stopped test, not a second measurement, recorded only because its interval contains this row. Zero illegal moves, zero time losses, all 18 shards green

### 2026-08-17 — d8f0f54 (officer captures in `ComputeCaptures()`, #306) (1200 games)

**One PR, and it accounts for the arc row below on its own.** 6 shards x 100 pairs, pooled Ptnml(0-2) [6, 4, 74, 113, 403], score 87.62%, run `31999263223`, 29 min per shard. Dispatched to test whether the arc's `+360.84` was #306 or the five PRs around it: subtracting leaves **+20.8 +/- 26.9 for everything else**, indistinguishable from zero and consistent with what those PRs measured individually (stage 1 changed no decision on either corpus; stage 3's local SPRT was `+9.90 +/- 11.88`, inconclusive). The reference's `GenerateOfficerMoves()` masks the capture set with the mover's **own** pieces, so `ComputeCaptures()` returns no knight, bishop, rook, queen or king capture at all and quiescence resolves only pawn captures and promotions — it evaluates a hanging piece or a pending recapture statically, at every leaf. Engine diff against the reference is 4 lines of `MoveGenerator.cpp`, 10 of `AIPerplex.cpp` and 9 of `MoveHelper.h`. **The candidate was built from `probe-316-officer-captures`, which is `d8f0f54` plus one workflow-only commit**: `workflow_dispatch` runs the workflow file from the dispatched ref, and `d8f0f54` predates the shard-guard fix, so parked there every shard would have failed on #310. `git diff d8f0f54 aa47e66` touches `.github/workflows/strength.yml` and nothing else, so the binary is `d8f0f54`'s. First run under the reworked guard: 76-105 illegal-PV warnings per shard, reported and non-fatal; zero illegal moves played, zero time losses, zero disconnects, all 6 shards green

### 2026-08-17 — f253b3f (the whole #237 search-instability arc: #300, #304, #311, #316, #313, #318) (19980 games)

**The arc's cumulative worth, and #306 dominates it.** 18 shards x 555 pairs, pooled Ptnml(0-2) [23, 102, 1062, 1927, 6876], score 88.87%, run `31975941562`. 95% interval **[+354.5, +367.2]**, and uniform: every shard lands between +328.58 and +377.39. A figure this size is not a search-tuning result — #306 found that `GenerateOfficerMoves()` masked the capture set with the mover's own pieces, so quiescence had only ever resolved pawn captures and promotions. The reference plays with that defect; the candidate does not. **CI marked this run failed and reported no pooled figure.** Every shard tripped the shard guard's `illegal` grep on `Warning; Illegal PV move` (#310) — a defect in the reported `pv` field that fastchess warns about and plays through, since the game continues from `bestmove`. The games themselves are sound: **zero illegal moves played, zero time losses, zero disconnects, zero stalls**, `fastchess exit: 0` on all 18 shards, all 555 pairs complete in each, and the opening slices verified disjoint (18 unique first FENs). The figure above was pooled from the shard artifacts with this repository's own `.github/scripts/pool_pentanomial.py`, i.e. the same arithmetic the `aggregate` job would have run. The guard now distinguishes a reported-PV defect from a game-affecting one, so a re-run of this dispatch would report natively. All 4780 PV warnings came from the candidate and none from the reference, which is **not** evidence that the arc introduced them: `bda2cc4` predates #300 and emits only `pv <bestmove>`, a single always-legal move, so its zero is the absence of a PV rather than a healthy one

### 2026-08-09 — a6bd461 (passed + backwards pawns, RETUNED, #116) (19980 games)

**The version to keep.** 18 shards x 555 pairs, pooled Ptnml(0-2) [1217, 1391, 3703, 1722, 1957], score 54.53%, run `31311549549`. 95% interval **[+27.3, +35.9]**, and uniform across shards -- every one of the 18 has more WW than LL (97-122 against 54-82), so no single slice carries it. Same terms, same masks and same tests as the row below; **only the valuation changed** -- `PASSED_PAWN_RANK_SCALE` halved (10/22 cp on the starting rank up to 40/90 at the 7th) plus a half-value discount for a passer whose stop square holds an enemy piece. That is a **43 Elo swing from magnitudes alone**, and it is the whole story of the row below: the detection was never at fault. The two changes were deliberately measured together -- one run instead of two -- so the split between halving and the blockade discount is **unknown** and is not claimed here. Bench is not quotable for this row: the two builds search different trees, so the aggregate nps is weighted by tree shape rather than by per-node cost (see `Docs/Workflow.md` -> Speed and nps). Zero illegal moves, zero time losses

### 2026-08-09 — 412cd39 (passed + backwards pawns, FIRST version, #116) (19980 games)

**A measured regression, kept because it is the evidence that found the row above.** 18 shards x 555 pairs, pooled Ptnml(0-2) [1869, 1349, 3911, 1297, 1564], score 48.34%, run `31300861562`. 95% interval [-15.9, -7.2] -- decisively negative rather than inconclusive; losing pairs outnumber winning ones. The terms themselves were correct: the span masks were verified exhaustively over all 64 squares and the unit tests pin every property. What was wrong was the **valuation** -- 20/45 cp on the starting rank up to 80/180 at the 7th, paid in full to a passer with the enemy king parked on its stop square, on top of a PST that already rewards advancement. `eval-reviewer` flagged both of those *before* any measurement existed, filed as #117 observations rather than blockers. Zero illegal moves, zero time losses. An earlier attempt at this same measurement (run `31281221815`) was **voided**: two games were forfeited to #245's illegal-move race, which is fixed in this row's reference

### 2026-08-07 — 95300b4 (mobility, #98 + #113) (19980 games)

**Mobility evaluation for knight, bishop, rook and queen — the first per-change row in this table.** 18 shards x 555 pairs, pooled Ptnml(0-2) [1155, 1307, 3706, 1831, 1991], score 55.50%, run `31191858114`. 95% interval **[+34.08, +42.60]**, excluding zero by eight standard errors — decisive, not suggestive. Reference resolved automatically as the merge base (#226's first production use), so the delta is attributable to this change alone rather than to everything landed since a tag. **Read this as the NET of two opposing effects**: the term costs **-6.2% nps** (`Run-Bench.ps1` depth 12, per-position -8.1% to +3.2%), i.e. roughly 10 Elo of search speed at the project's ~1.7 Elo per 1% conversion, so the evaluation improvement is worth about +48 gross. Weights are deliberately untuned literature-standard values with a per-piece baseline offset (counts measured relative to typical mobility, not absolute) — #117 owns tuning, and this row is the pre-tuning figure. Interval width ±4.26 against the instrument's calibrated ±4.15 at the same game count, so no loss of resolution. Not comparable with any other row in this table: each has its own merge base
