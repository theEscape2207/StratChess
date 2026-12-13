# Correction history: continuation-keyed table — Design

**Issue:** #1080, slice 1

## Goal

Correction history learns how far the static eval lands from completed searches. It is keyed on pawn structure and on each colour's non-pawn pieces, so it can only learn error that depends on the position. Error that depends on the last move, such as a threat the static eval does not see, has no key. More of the existing keys is used up: `CorrectionHistoryNonPawnWeight=512` lost (-11.48 ±6.07 at stop, #1079), and a faster loop did not pay either (grain 2: -3.90 ±4.38 at stop, #1024). This slice adds one table keyed on the previous move's piece and destination, and measures whether it earns Elo beyond what the same faster learning gives the existing tables, since any added table speeds the loop.

## Review focus

- **D5, the control.** Does it really hold everything but the key constant, and does each outcome lead to the right next step?
- **A1, the training mismatch.** Half of the corrected reads follow a capture, but only about one update in seven does. This decides whether the change pays.
- **D4, the quiescence key.** Is the key right at every read, including after ProbCut's pre-test and singular verification?

## Scope

**This change will:**

- Add a continuation table to `CorrectionHistory`, read and taught beside the others.
- Add the UCI option `CorrectionHistoryContinuationWeight` (spin, 0–256, default 0).
- Make `quiescence()` write `cont_key[ply + 1]` before each child.
- Add profile-build telemetry for the added term (D5).
- Run two lab arms: the candidate against main, and the candidate against a loop-speed control.

**This change will not:**

- Add minor-piece or major-piece keys (#1080 slice 2).
- Key on the move two plies back, or on whether the last move was a capture.
- Change the grain, the cap, the bonus, the update gate, the non-pawn weight or which consumers read the corrected eval.
- Merge the control, or any option that exists only for it.

## Decisions

### D1: Continuation key first

It needs no hash and no new key state: `cont_key[ply]` already holds `continuation_index(piece, to)` of the move that led to the node. It depends on the last move, which no current key does. Rejected as first: minor-piece and major-piece keys. They regroup pieces the non-pawn keys already hash, and each costs a hash plus a 64 KiB table at every corrected eval.

Two richer continuation keys are rejected for this arm, both tried in the domain review's prototype (depth 12, `Tests/profile-screen.fen`):

- **A capture bit** (1,536 entries). It would separate the two populations in A1, but barely changed what was read: the added term after captures had mean 3.57 cp against 3.39, rms 14.1 against 15.1. It is the first variant to try if arm A misses narrowly.
- **The last two moves**, hashed into 16,384 slots. Mostly cold: mean |added term| 0.93 cp after quiets and 1.72 after captures, against about 5 for the single-move key.

The table is `std::array<int16_t, kPieceSquares>`: 768 entries, 1.5 KiB per thread. It has no side-to-move index, unlike the other tables, because the piece in the key belongs to the side that just moved and so already fixes the side to move.

With `kNoContinuation` (the root, and the child of a null move) the table is neither read nor taught. Rejected: a 769th slot for "no last move". It would pool the root and all null-move children into one entry.

### D2: One weight per table, default 0, first arm at 128

`correction = clamp((128·pawn + w_np·(np_white + np_black) + w_c·cont) / (128·grain), ±1024/grain)`

Each table gets its own weight, so an arm changes one table. Weight 0 reads and writes no continuation entry and is node-identical to main. The maximum is 256, like the non-pawn weight, and the `static_assert` covers the sum: 1024 · (128 + 2·256 + 256) = 917,504, far inside int32.

The arm runs at **128**, equal to the pawn table. That raises the loop speed by a fifth (D3). Rejected as first arm: 256, which raises it by two fifths and so moves further towards the two settings that failed.

Interface slice 2 builds on:

```cpp
struct CorrectionWeights { int non_pawn; int continuation; };
int  correction(eColor side, std::span<const BITBOARD> boards, uint16_t cont_key, int grain, CorrectionWeights w) const noexcept;
void update(eColor side, std::span<const BITBOARD> boards, uint16_t cont_key, int residual, int depth, CorrectionWeights w) noexcept;
```

The struct replaces what would be two adjacent `int` weights, which a caller could swap without a warning. `kNoContinuation` moves from `ThreadData` to `Sort.h`, beside `continuation_index()`, because `ThreadData.h` includes `CorrectionHistory.h`.

### D3: Keep the shared bonus, and state what it does to the loop

Every table takes the same bonus from the same residual, `best_value − corrected_eval`. The tables therefore share one error instead of each learning all of it. Rejected: a residual per table, where each would learn the whole bias and the sum would overshoot.

The price is loop speed. Let `S` be the sum of the weights over 128. One unit of bonus moves the correction of the position that taught it by `S / grain` cp, before gravity. That step is what changes here: the share of a steady bias the loop settles on hardly moves, about 98.8% at S = 5 and 99.0% at S = 6 by the formula on `update()` at the measured mean |residual| of 16 cp.

| Setting | S | grain | cp per unit of bonus | Cap | Against its reference |
|---|---|---|---|---|---|
| main | 5 | 4 | 1.25 | 256 cp | — |
| **this arm, w_c = 128** | 6 | 4 | **1.50** | 256 cp | to measure |
| non-pawn weight 512 | 9 | 4 | 2.25 | 256 cp | -11.48 ±6.07 |
| grain 2 | 5 | 2 | 2.50 | 512 cp | -3.90 ±4.38 |

The step from main to this arm is small, but nothing between 1.25 and 2.25 has been measured. The faster loop alone could help or hurt, so a run against main cannot say how much of its result the faster loop explains. D5 adds the comparison that bears on that.

### D4: Quiescence writes the key

`quiescence()` writes `cont_key[ply + 1]` after `DoMove()` succeeds and before it recurses, the same expression as `pvs()`'s move loop. The write is unconditional, so one rule holds at any weight: **`cont_key[ply]` names the move that led to the node at `ply`, in both searches.**

Today it is never written there, so any stand-pat below the first quiescence ply would read a key left by an earlier branch. That is **46% of stand-pats** (7.58 M of 16.56 M; profile build of `9788de1b`, every fifth position of `Tests/profile-screen.fen`, 40 positions, depth 12, one thread).

- **No other reader sees the new writes.** A `pvs()` frame at `ply` reads only `cont_key[ply]` and `cont_key[ply - 1]`. Quiescence entered at `ply` writes only above `ply`, and `pvs()` rewrites `ply + 1` before every child. ProbCut's pre-test runs quiescence at `ply + 1`, which writes from `ply + 2` up, so its probe still finds its own key. Quiescence's in-check ordering passes no continuation rows.
- **In bounds.** A node at `ply >= MAX_PLY - 1` returns before its move loop.
- **Guard.** Whenever correction history is on, **at any weight**, `corrected_static_eval()` asserts that the key is `kNoContinuation`, or that the key's piece stands on the key's square and belongs to the side not to move. The piece that just moved always does. Tied to a non-zero weight it would almost never run, since the default is 0. In the domain review's prototype it held on all 97.5 M corrected reads with the write, and failed on 4.90 M of 22.3 M without it. A test that plants a key must plant one true of its board.

Rejected:
- **Skip the table below the first quiescence ply.** Also correct, but it drops the key from 46% of the reads of the consumer that carries the gain (stand-pat correction off: -106.49 ±2.81). It would also leave the array half-valid for the next reader.
- **Write only at a non-zero weight.** It swaps one store for a branch, and makes the rule depend on a setting.

### D5: A required control at the candidate's loop speed

**Two arms, both required, from the same frozen candidate commit:**

| Arm | Candidate | Reference | Question |
|---|---|---|---|
| **A, ship gate** | branch, `CorrectionHistoryContinuationWeight=128` | merge base | Does the change gain Elo? |
| **K, loop control** | the same | control build, the same option | Does the new key beat giving the same extra loop speed to the existing keys? |

The control is the candidate commit plus one commit that changes only the read. Where the key is valid it replaces the continuation term with the same share of the existing tables:

`sum = (128·pawn + w_np·(np_white + np_black)) · (128 + 2·w_np + w_c) / (128 + 2·w_np)`

At the arm's weights that is main's sum times 6/5. The control has S = 6, grain 4 and the 256 cp cap, like the candidate, and main's own mix of keys. It keeps the candidate's key writes and table updates, so the per-node cost stays close. Where there is no key, both run at main's S = 5. From cleared tables, taught and read at a single position and key, the two return the same correction. They differ in which *other* positions share what was learnt. The product is at most 5.9e8, at weight 256, inside int32.

**What K cannot separate.** The control matches the nominal step, before gravity, truncation and the clamp. In play the slots hold different values, so the realized step and the size of the correction differ too. The prototype read, over 200 positions at depth 12 with tables cleared for each, counting every correction computed, update-only ones included:

| | main | control | candidate |
|---|---|---|---|
| mean \|correction\| | 12.92 cp | 14.29 cp | 15.83 cp |
| mean \|added term\|, after a quiet / a capture | — | 2.62 / 1.65 cp | 5.37 / 6.40 cp |
| rms of the added term, quiet / capture | — | 5.5 / 3.9 cp | 11.3 / 15.1 cp |

So K ranks two heuristics: the new key, with the density that comes with it, against this scaled form of the existing keys. A pass says the key adds something that a faster loop on the old keys does not. It does not say that the faster loop alone is worth nothing, since the control may itself beat main, nor that the key's *specificity* is what helps. Measuring the control against main would settle the first. It is not planned up front: only the pass / no pass row calls for it.

The profile build reports the figures that qualify K, for all three builds over one population, **consumer reads** (update-only reads excluded, as `CorrectionStats` already counts): the mean |correction| after the clamp, and the added term's mean |·| and rms before it, with read counts, split by whether the last move was a quiet or a capture. They go beside the result in the ledger.

Both arms use the ship rule's Full run, and "pass" means passing that rule. A run that is superseded, cancelled or discarded is no result, and is dispatched again.

- **Frozen refs:** two pushed branches, `lab-candidate-1080` and `lab-control-1080`, neither merged. Both stay until both rows are recorded with their SHAs and options, whatever happens to the PR branch.
- **One at a time:** A first, K when A has ended. The lab keeps a single pending run, and any later dispatch replaces it.
- **Separate openings:** K runs at `opening_offset=13284`, just past A's 13,284 pairs.

| A | K | Next step |
|---|---|---|
| pass | pass | Default becomes 128. The candidate beat both main and the faster old-key loop, which is reason enough to invest in the next key: slice 2 starts. |
| pass | no pass | Default becomes 128, because A is the ship gate. Record the gain as **not attributed to the key**. Slice 2 waits for the owner. If K stopped at H0, also file an arm for the control against main, since it could replace the table. |
| no pass | pass | The candidate beats the faster loop, but whether the key helps is **open**: K also passes when the key is useless and the faster loop loses. Run the loop-neutral arm below against main. If it passes the ship rule, the scaled form ships at 128. If it stops at H0, the table is deleted. If it reaches the cap undecided, keeping it is the owner's call, as below. Slice 2 goes back to the owner either way. |
| no pass | no pass | Delete the table and the option, unless A reached the cap undecided: then keeping it is the owner's call. Slice 2 goes back to the owner with this result. |

**The loop-neutral arm** is the candidate with its whole sum scaled by (128 + 2·w_np) / (128 + 2·w_np + w_c), here 640/768, **only where the key is valid**. With `kNoContinuation` the sum stays main's, unscaled. So the nominal S is 5 at every node, at main's cap and main's pawn to non-pawn mix: from cleared tables, a bonus of 8 gives 10 cp with and without a key, as on main. It is a small code change on the branch, not an option setting.

A pass in A ships without waiting for K. K still runs to its verdict, because it decides the attribution and slice 2.

Rejected:
- **Only a loop-neutral candidate against main.** By options alone (non-pawn 192, continuation 128) it also drops non-pawn weight, and 128 → 256 earned +5.09 ±3.54, so a loss could be the missing weight. The scaled form shrinks every existing term, so a loss could be that. It stays as the follow-up above.
- **A higher grain for the candidate.** Grain 5 gives 1.20 cp per unit, close to main, but lowers the cap to 204 cp.
- **Non-pawn weight 320 as the control.** Same S, but it moves the mix towards the setting that just lost, so the candidate would look good beside it.
- **Scaling the bonus down.** The mean |bonus| is about 3 after quiets, and `residual * depth / 8` already truncates to 0 below 8, so a factor of 5/6 would mostly change rounding.
- **A control keyed on random slots of the same table.** It matches the density too, but adds noise of its own. It could lose to main for that reason, and beating it would say nothing about the faster loop.
- **A residual probe instead of a match.** #1036's missed its bar and the arm then gained +15.50 ±6.19.

## Assumptions I cannot verify from the code

- **A1: what main-search frames teach fits quiescence's reads.** The key does not say whether the last move captured. On main, 51% of corrected reads follow a capture (50.0 M of 97.5 M) but only 13% of admitted updates do (219 k of 1,655 k). Those updates are larger, mean |bonus| 6.0 against 2.7 after quiets, so captures supply about 26% of what the slots are taught. The mean residual at updates is +12.4 cp after captures against +4.0 after quiets (domain review's prototype). One slot mixes both offsets. Whether that costs strength is not verified. Arm A decides it.
- **A2: 768 slots are specific enough.** Every position with the same last piece and square shares one entry, so the entry is a running mean over recent updates, and it drifts. In the prototype that added 11–15 cp rms to the corrected eval. A single clipped bonus moves a cold slot's term 64 cp, but clipping was 0.000 of updates at depth 12. Not verified as a gain. Arm A decides it.
- **A3: path-dependent evals do not hurt through the TT.** The same position reached by two last moves now gets two corrections, and a stored bound carries the one it was searched with. Search results already depend on the path, through continuation history and draw detection. What is new is that the correction added to one raw eval, before pruning and stand-pat, depends on it too. The TT keeps the raw eval, so no correction is applied twice. Not verified in isolation. Arm A includes it.
- **A4: the lab can resolve the effect.** By the ship rule's calibration (#963, `StratChessSupport\Spikes\962-lab-sprt\simulate_a5.txt`, 40,000 runs per point), a Full run passes 3% of the time at a true 0 Elo, 48% at +3, 89% at +5 and over 99% at +8. So K without a pass does not prove the key worthless. Taking the two arms as independent, a true +3 in both lands in each of the four rows about a quarter of the time. It is rarely deleted outright: A stops at H0 in about 0.5% of runs at +3, and an undecided A goes to the owner.

## Invariants

- At weight 0, nodes and best moves equal `origin/main`.
- `cont_key[ply]` names the move that led to the current node at every corrected read and update.
- A frame's read and its update use the same key: descendants write only above `ply`.
- The update stays below the per-move abort guard, so an aborted frame teaches no table.
- `pruning_eval()` stays cached per frame, so frontier futility's skip test and its floor see one value.
- |correction| ≤ 1024 / grain.
- The table is per thread and cleared with the others.

## Validation

Engine tier. Elo is needed: the change exists to gain it.

- **Unit tests:**
  - Weight 0 returns today's correction and leaves the table zero.
  - One update at weight 128 moves the correction by 6/4 of the bonus, and by 5/4 with `kNoContinuation`. It must pass on the control build too. That shows the control is coded as D5 defines it, for one position, and no more than that.
  - If the loop-neutral arm is built: the same test gives 5/4 of the bonus with a key and with `kNoContinuation`.
  - The clamp holds with every table saturated at maximum weights.
  - `clear()` zeroes the table, and a helper thread's table clears on a tuning change.
  - The option rejects 257.
- **Quiescence key test:** plant a stale key at `ply + 1` whose slot is saturated, run a quiescence node with one winning capture, and check that the child's stand-pat used the capture's own slot. Remove the write and watch this test fail, and the Debug assert fire.
- **`Compare-SearchEquivalence.ps1` at defaults:** IDENTICAL against the merge base. Control at weight 0: IDENTICAL too.
- **Bench at weight 0:** `Compare-Bench.ps1`, the branch against the merge base. A resolved slowdown above 2% reopens D4's unconditional write before any lab run.
- **Bench at weight 128:** alternating `Run-Bench.ps1 -UciOption` runs of weight 0, weight 128 and the control at 128. `Compare-Bench.ps1` refuses builds that search different trees. Per-position nps is reported apart from the node-count shift. No gate: the lab Elo includes the cost.
- **Profile build, before the lab:** D5's figures for main, control and candidate. No gate: they word K's result.
- **Lab, on the owner's go:** arms A and K, SPRT [0, 3]. The ship rule as it stands: "H1 stops the run, and the change passes. H0 stops the run, and the change does not pass. A run with no decision after wave 4 passes only if Elo − err > 0 on all 26,568 games."
- **`search-reviewer`** on this document and on the diff.

## Cost

- **Size:** 50–200 lines: `CorrectionHistory.h`, `Sort.h`, `ThreadData.h`, `SearchTuning.def`, `AIPerplex.cpp`, tests. The control is under 10 lines and is not merged.
- **Blast radius:** search tier, one new UCI option.
- **Review:** one code review plus `search-reviewer` on the diff.
- **Lab:** two Full runs, 18 of 20 CI slots for about 1–4 h each, so 2–8 h in all. One more run only when A does not pass and K does.
- **Profile telemetry:** ~20 lines, profile build only, part of the plan. Dropping it leaves K's result without its caveat's numbers.
- **Optional parts:** none.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1, no side index; `kNoContinuation` is skipped | `CorrectionHistory.h`, table comment |
| D2, weight 0 = node-identical | `SearchTuning.def` entry comment |
| D3, loop speed as S / grain | `CorrectionHistory::update()` comment, replacing its three-slot wording |
| D4, quiescence writes the key | `ThreadData::cont_key` comment and `Docs/EngineContracts.md` (`cont_key[ply + 1]`) |
| D5, control definition, its SHA and both results | `Measurements/ci-per-change.md` details, headline in `Docs/Changelog.md` |
| K's verdict for slice 2 | comment on #1080 |
