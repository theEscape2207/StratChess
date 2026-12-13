# Correction history: minor-piece key — Design

**Issue:** #1080, slice 2

## Goal

Slice 1's table, keyed on the last move, earned +14.51 ±6.03 at stop against main and beat a control with the same loop speed. #1080's remaining candidates are keys on the minor pieces and on the major pieces of both colours together. The non-pawn tables already see all of these pieces, but per colour, so they cannot learn error that depends on how the two sides' pieces stand against each other. This slice adds one such table, keyed on the knights and bishops of both colours, and measures whether it earns Elo. Every added table also speeds the learning loop, and the loop is moving towards a speed that lost, so the plan must tell the key from the speed.

## Review focus

- **A1, is it worth a lab run at all?** The prototype's screen picked out slice 1's key clearly. For this key its answer depends on how the positions are weighted, and on warm tables it sees nothing.
- **D1, minor before major.** The evidence between them is thin, and only on cold tables.
- **D4, the order of the arms.** Does each outcome lead to the right next step, and does the fallback arm give a useless key too many chances?

## Scope

**This change will:**

- Add a minor-piece table to `CorrectionHistory`, read and taught beside the others.
- Add the UCI option `CorrectionHistoryMinorWeight` (spin, 0–256, default 0).
- Run two lab arms: the candidate against main, then one that depends on its result (D4).

**This change will not:**

- Add a major-piece key. D4 says when that slice starts.
- Change the grain, the cap, the bonus, the update gate, the other weights or which consumers read the corrected eval.
- Keep piece keys incrementally in `Board`.
- Merge the control, or any option that exists only for it. The loop-neutral form (D4) merges only if its arm passes.

## Decisions

### D1: The minor key first, without kings, and one key per arm

`minor_key(boards)` hashes both colours' knights and bishops into 16,384 slots per side to move, like the other position tables.

**With no knight or bishop on the board the table is neither read nor taught**, like the continuation table without a last move. The key would be 0, and every such ending would share one slot. Over 18 lab games with warm tables these positions are 8% of the reads and 17% of the updates. Unskipped, that one slot supplied 37% of everything the table added, and raised the mean |correction| there from 98 to 127 cp. The skip took the RMS residual from 1.067 ±0.026 times main's to 0.990 ±0.014 (geometric mean over the games; the two arms' updates differ). Unskipped, a hash built like D2's gave 1.028 ±0.017.

A prototype of main (`6b725ed3`) ran each variant in the search at weight 128. The first three columns are over stand-pat and futility reads, on `Tests/profile-screen.fen`, 200 positions, depth 12, tables cleared for each position. "Added term" is the new table's share before the clamp, and its mean is of absolute values. Node ratios are geometric means over the positions, ± one standard error.

Every row uses the prototype's own hash, not D2's, and its control also scaled the positions D1 skips. So D2's hash together with the skip, and D4's exact control, have not been run. The unit tests check their formulas.

| | reads that find a non-zero entry | mean / rms of the added term | mean \|correction\| | nodes against main |
|---|---|---|---|---|
| main | — | — | 15.66 cp | 1 |
| loop-speed control, scaled everywhere | — | — | 16.43 cp | 1.023 ±0.029 |
| **knights, bishops, skipped with none** | 33% | 1.74 / 5.4 cp | 15.76 cp | 1.022 ±0.027 |
| knights, bishops, unskipped | 35% | 2.91 / 12.8 cp | 16.51 cp | 1.019 ±0.027 |
| knights, bishops, kings | 29% | 1.37 / 6.4 cp | 15.82 cp | 1.008 ±0.029 |
| rooks, queens | 63% | 4.98 / 10.6 cp | 17.83 cp | 1.040 ±0.029 |
| rooks, queens, kings | 58% | 3.72 / 8.0 cp | 16.86 cp | 1.049 ±0.026 |

Minor goes first on the screen in A1: with each position weighted equally, it scores 0.024 ±0.004 above major on cold tables. Pooled, or on warm tables, the two do not separate. The major key would also need a skip of its own, for positions without rooks and queens.

Rejected:
- **Both keys in one arm.** It takes the loop to 2.00 cp per unit of bonus (D3), close to the 2.25 that lost, and a result would not say which key earned it.
- **Adding the kings.** Each king move then starts a cold slot, and the non-pawn keys already hold each king. On cold tables the screen puts this key 0.009 ±0.002 below the one chosen. On warm ones it is 0.009 ±0.009 above, part of which may be that kings split the shared slot the skip now removes.
- **One key over all non-pawn pieces of both colours.** It scored best on the screen, +0.050 ±0.020 above the pawn copy, pooled. But it found a non-zero entry at only 13% of cold reads and added 0.31 cp on average. It probably recognises positions it has already seen, which the screen rewards and play does not.

### D2: One weight, default 0, first arm at 128

`correction = clamp((128·pawn + w_np·(np_white + np_black) + w_m·minor + w_c·cont) / (128·grain), ±1024/grain)`

`CorrectionWeights` gains `int minor`. The signatures of `correction()` and `update()` do not change. The minor term is 0 where D1 skips the table. At weight 0 no minor key is computed and no entry is read or written, so the engine is node-identical to main. The maximum is 256, like the other weights. The `static_assert` covers the sum: 1024 · (128 + 2·256 + 256 + 256) = 1,179,648, far inside int32.

The table adds 64 KiB per thread, to about 258 KiB.

The key is recomputed at each read and update, like the non-pawn keys. It uses their knight and bishop constants and rotates black's products left by 29 bits before the final multiply, so that the key tells the colours apart. The rotation must be odd: at 32, swapping white's and black's pieces can leave the whole key unchanged, and does for some real placements. At 29 that needs the two colours' products to be equal or exact complements. Whether the table is skipped (D1) is decided from the four piece bitboards, not from the key. The compiler can then reuse the products the non-pawn keys need anyway. Rejected: an incremental key in `Board`, which adds work to every make and unmake.

### D3: Keep the shared bonus, and state the loop speed

Every table still takes the same bonus from the same residual. With `S` the sum of the weights over 128, one unit of bonus moves the correction of the position that taught it by `S / grain` cp, before gravity:

| Setting | S | grain | cp per unit of bonus | Against its reference |
|---|---|---|---|---|
| before slice 1 | 5 | 4 | 1.25 | — |
| main | 6 | 4 | 1.50 | +14.51 ±6.03 at stop, with a new key |
| **this arm, w_m = 128** | 7 | 4 | **1.75** | to measure |
| non-pawn weight 512, before slice 1 | 9 | 4 | 2.25 | -11.48 ±6.07 at stop |
| grain 2, before slice 1 | 5 | 2 | 2.50 | -3.90 ±4.38 at stop, with twice the cap |

At the root and after a null move there is no last-move key, so S is one lower there, for main and the arm alike. With no minor pieces on the board the arm's S is main's.

### D4: Two arms, the second chosen by the first

Both use the ship rule's Full run, and "pass" means passing it. **Arm A** is the candidate at weight 128 against the merge base. It is the ship gate.

| A | Second arm | Second arm's result | Next step |
|---|---|---|---|
| pass | **K:** the candidate against the loop-speed control | pass | Default 128. The major key is the next slice. Its design must settle the loop speed first: another table at 128 makes 2.00 cp, which D1 rejects here. |
| pass | K | no pass | Default 128, because A is the ship gate. Record the gain as **not attributed to the key**. The major key is not started. If K stopped at H0, file an arm for the control against main: it could replace the table at no hash or memory cost. |
| no pass | **N:** the loop-neutral candidate against main | pass | Ship the loop-neutral form at 128. The major key is the owner's call. |
| no pass | N | no pass | Delete the table and the option. The major key is not started, and #1080 closes. If A or N reached the cap undecided, keeping the table is the owner's call instead. |

A pass in A ships without waiting for K.

Let `W` be main's active weight: 128 + 2·w_np, plus w_c where there is a last-move key. That is 768 with the key and 640 without.

- **Control (K's reference):** main's sum · (W + w_m) / W, in place of the minor term. It has the candidate's nominal S and cap with main's keys. It still computes the key, loads the entry and teaches the table. The load goes through an empty `asm` statement, because the compiler would otherwise drop it and the control would run faster than the candidate.
- **Loop-neutral (N):** the candidate's whole sum · W / (W + w_m). It has main's nominal S at every node.

Where D1 skips the table, both leave the sum unscaled.

Both products stay below 1.06e9 at maximum weights, inside int32.

From cleared tables, taught and read at one position and key, the control returns exactly the candidate's correction, and the loop-neutral form returns main's. In play the slots differ, so "loop-neutral" is nominal. The prototype's candidate also had larger corrections than its control: on warm tables they added 4.0 and 2.8 cp to main's mean |correction| of 44.2.

**What each arm can say.** A says whether the change gains, and a pass ships it whatever K says. K ranks two builds: a pass means the candidate beats the scaled old keys, and no pass means no evidence that it does. It does not say what the faster loop is worth by itself, which only the control against main would. N tests one scaled configuration against main, and a pass credits that configuration.

**Why this order.** If A passes, the open question is whether the key is worth more than the same speed on the old keys, and K bears on that. If A fails, K cannot help: the candidate would beat the control even with a useless key, if the faster loop loses. The question is then whether the key works without the extra speed, and N asks that directly.

**If N ships**, its commit goes through the normal PR gates, with its own weight-0 equivalence run and bench.

**Running them.** Every side is pinned. `C` is the frozen candidate commit and `M` its merge base with main, both fixed when A is dispatched:

| Arm | Dispatch from | `candidate_uci_options` | `reference_ref` | `reference_uci_options` | `opening_offset` |
|---|---|---|---|---|---|
| A | `lab-candidate-1080-minor` = `C` | `CorrectionHistoryMinorWeight=128` | `M`, by SHA | none | 0 |
| K | `lab-candidate-1080-minor` = `C` | the same | the control, one commit on `C`, by SHA | the same | 13284 |
| N | `lab-neutral-1080-minor`, one commit on `C` | the same | `M`, by SHA | none | 13284 |

`M` does not have the option, so its side sets none. N must be dispatched from its own branch: from `C` it would play A again and pass an untested build. Before a result is read, and again after any retry, the resolved SHAs and options in the run are checked against this table. The second arm starts when A has ended, past A's 13,284 pairs. The lab branches are not merged themselves, and stay until both rows are recorded.

Rejected:
- **Both K and N up front.** Each is needed on only one side of A's result.
- **Loop-neutral as arm A.** It shrinks every existing term by a seventh, so a loss could come from that. Main's own weights are the ones that earned their Elo.
- **A higher grain, or non-pawn weight 320, to match the speed.** The first lowers the cap, the second moves the key mix towards a setting that lost (slice 1's design).

## Assumptions I cannot verify from the code

- **A1: the minor key learns error the existing keys do not.** Not verified, and **the evidence is weak**. The prototype taught candidate tables beside main's without using them. At each update it compared the entry with the residual main still had, as a partial correlation given main's own correction, recomputed at the update. The residual is clipped to ±200 cp, and the correlation is uncentred. A second copy of the pawn table is the yardstick. It stands for more pawn weight, not for D4's control, which the screen does not test.

  | Score above the pawn copy | pooled over updates | each position or game weighted equally |
  |---|---|---|
  | last move, before slice 1, cold (it then passed both arms) | **+0.107 ±0.019** | **+0.108 ±0.006** |
  | minor, on main, cold | +0.011 ±0.018 | **+0.052 ±0.006** |
  | major, on main, cold | +0.005 ±0.033 | **+0.028 ±0.005** |
  | minor, on main, warm | -0.066 ±0.052 | -0.012 ±0.024 |
  | major, on main, warm | -0.084 ±0.041 | -0.011 ±0.019 |

  Cold is the 200 positions, warm the 18 lab games (803 positions), and errors are one standard error. Pooled, a few positions dominate: one holds 20% of the pawn copy's sum of squares. So the cold signal depends on the weighting, and on warm tables, which games have, there is none. The screen did not see the last-move key on warm tables either, and that key passed. These figures are for the key without D1's skip.

  The screen has been checked against one known key only, and it looks at update frames, not at stand-pat. The residual probe on #1036 missed a key that then gained +15.50 ±6.19 at stop. So this lowers the expectation but does not cancel the arm. Arms A and K decide.
- **A2: 1.75 cp per unit of bonus is still a safe loop speed.** Not verified. Nothing between 1.50 and 2.25 has been measured. The prototype's control ran at 1.75, and its residual on warm games stayed at main's, 1.006 ±0.020 times, which is mildly reassuring. Arm A includes the risk, and N removes it.
- **A3: the read is cheap enough.** One more load from a 64 KiB table at every corrected eval, quiescence's stand-pat included. Not measured: the prototype's timing means nothing, as it taught seven tables at once. The bench below settles it.
- **A4: the lab can resolve the effect.** By the ship rule's calibration (#963), a Full run passes 3% of the time at a true 0 Elo, 48% at +3 and 89% at +5. With N as a second chance, at least one of A and N passes about 5% of the time when both are truly 0, taking the runs as independent. If the faster loop itself gains, a useless key passes A more often. The table then still ships, because it gains; K only stops the next key from being built on it. A true +3 in both A and N misses both about 28% of the time. Most of those runs end undecided at the cap and go to the owner.

The prototype patch, scripts and output are in `StratChessSupport\Spikes\1080-piece-keys\`. The domain review's variants, the skip among them, are in its `review\` folder. With every variant off the prototype searched exactly slice 1's recorded tree, 105,132,443 nodes.

## Invariants

- At weight 0, nodes and best moves equal `origin/main`.
- The minor key depends on knights and bishops only, of both colours, and its mixing treats the colours differently. Slots can still collide, as in every table here.
- With no knight or bishop on the board, the table is neither read nor taught, and the correction is main's.
- A frame's read and its update compute the key from the same board.
- The update stays below the per-move abort guard, so an aborted frame teaches no table.
- |correction| ≤ 1024 / grain.
- The table is per thread and cleared with the others.

## Validation

Engine tier. Elo is needed: the change exists to gain it.

- **Unit tests:**
  - The minor key ignores pawns, rooks, queens and kings, and the full 64-bit key changes for fixed example moves of each colour's knight and bishop. It also changes when the colours are swapped in white Na6, Ng5, Bf6 against black Nc5, Ba7, Bf7, which a rotation of 32 fails.
  - With no minor pieces, at weight 128, the correction is main's and the table stays zero after an update. The control and the loop-neutral form must pass this too.
  - Weight 0 returns today's correction and leaves the table zero.
  - One bonus of 8 moves the correction by 14 cp at weight 128 with a last-move key, and by 12 without. The control must pass this too. The loop-neutral form must give main's 12 and 10.
  - The clamp holds with every table saturated at maximum weights.
  - `clear()` zeroes the table, and a helper thread's table clears on a tuning change.
  - The option rejects 257.
- **`Compare-SearchEquivalence.ps1` at defaults:** IDENTICAL against the merge base, and for the control or loop-neutral build at weight 0.
- **Bench, before the lab, in a quiet window on the owner's go:**
  - Weight 0: `Compare-Bench.ps1` against the merge base. A resolved slowdown above 2% is fixed before any lab run.
  - Weight 128: alternating `Run-Bench.ps1 -UciOption` runs of weight 0 and 128, because `Compare-Bench.ps1` refuses different trees. Per-position nps is reported apart from the node-count shift. A resolved slowdown above 2% in the geometric mean goes to the owner before arm A, because the arm would then measure the key's cost as much as its value.
- **Bench of the control, only if A passes:** candidate and control, both at 128, in the same alternating `Run-Bench.ps1` form, with per-position nps and node changes and the compiler named. No gate. If their speeds differ, K's ledger row says so, because K then measures that too.
- **Lab, on the owner's go:** A, then K or N, SPRT [0, 3]. The ship rule as it stands: "H1 stops the run, and the change passes. H0 stops the run, and the change does not pass. A run with no decision after wave 4 passes only if Elo − err > 0 on all 26,568 games." A superseded, cancelled or discarded run is no result and is dispatched again.
- **`search-reviewer`** on this document and on the diff.

## Cost

- **Size:** 50–200 lines, mostly tests: `CorrectionHistory.h`, `SearchTuning.def`, `AIPerplex.cpp` (one line), tests, `Docs/Changelog.md`. The control and the loop-neutral form are under 10 lines each, and only one is built.
- **Blast radius:** search tier, one new UCI option.
- **Review:** one code review plus `search-reviewer` on the diff.
- **Lab:** two Full runs, 18 of 20 CI slots for about 1–4 h each.
- **Optional parts:** none. No new profile telemetry: D1's figures come from the prototype.
- **The cheaper alternative:** close #1080 now on A1's evidence. It saves all of the above and gives up a gain the screen may have missed.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1, why both colours share one key, why no kings, and why the table is skipped with no minors | `minor_key()` comment |
| D2, weight 0 = node-identical | `SearchTuning.def` entry comment |
| D3, the loop's new S | `CorrectionHistory::update()` comment |
| D4, both results, and the control's or loop-neutral form's SHA | `Measurements/ci-per-change.md`, headline in `Docs/Changelog.md` |
| A1's screen, and how it compared with the lab | comment on #1080 |
