# The CI strength lab (`strength.yml`)

The dispatch line is in the skill body; this is what it does and what the inputs mean. Both sides are
built from source by the same GCC, sharded (default 18), pooled **pentanomially** over
colour-swapped pairs. Full input table and internals: `Docs/CI.md` → Strength lab.

- `reference_ref` beyond the `merge-base` default: a tag like `elo-reference-v2` measures cumulative
  strength; the candidate's own SHA is a null test only when build configuration, effective options
  and playing conditions also match.
- **One run at a time, repository-wide** (concurrency group `strength-lab`), holding one of the 20
  concurrent job slots per shard: 18 for Full and Normal, all 20 for Max
  ([Batch sizes](#batch-sizes)). A second dispatch queues behind the running one, so two lab runs
  never overlap.
- **A failed shard discards the whole batch**, not just itself: the survivors are the ones that
  happened to avoid whatever went wrong, so pooling them would be a biased subset wearing a full
  batch's error bar. An engine or harness failure ends there. **A shard lost to its runner is
  replayed inside the run**, because the same openings complete the batch designed rather than
  selecting from it: [Repairing a lost shard](#repairing-a-lost-shard).
- **Judge a run by its report heading, not its colour.** A repaired run stays red, since `wave-1 / match (N)`
  failed, and its report still says `## Strength lab` with a `Replayed` row. A waved run's heading
  also names its verdict.
- **Screening several settings in one run:** `candidate_arms` splits the shards among K option sets,
  each pooled alone at about √K times the full run's error bar. Arms are fixed-size, since `setup`
  refuses `sprt` with them: dispatch `batch=max` (K = 2, 4, 5) or `batch=normal` (K = 2, 3, 6, 9). Confirm the winner in a
  single-candidate run with its own `opening_offset`. The best of K noisy arms reads high, so the
  screen figure is never the claimed gain. Size the confirmation from the winner's lead over the
  runner-up (σ = error bar / 1.96): past 2σ it holds, and arms tied within ~1σ lose about 0.6σ (two
  tied) or 0.85σ (three).
- **A ~0 result from `candidate_uci_options`:** preflight already refused any override the engine
  rejected. MultiPV, UCI_Elo and UCI_LimitStrength apply without an echo, so preflight marks them
  unproven; for those the shard PGNs settle it: each move comment carries the mover's own score
  (`{-0.20/12 0.313s}`), so compare a score the option should move between the candidate's moves
  and the reference's.
- **Runners are 2 physical cores × 2 SMT threads.** A `threads=4` run understates real 4-core Lazy
  SMP scaling; say so beside the result, and read the report's "Runner CPU use" table before
  changing `concurrency` or `threads`.
- **`aggregate` failed with every shard green:** the games are valid. A rerun replays the run's own
  harness, so when the aggregate code itself is at fault, download the shard artifacts and pool them
  with `main`'s `plan_arms.py verify` and `pool_pentanomial.py` (shard i plays arm i mod K), and
  note the local pooling in the row.
- **`aggregate` lost its own runner:** `gh run rerun <run> --failed` runs it again from the stored
  shard artifacts (90 days), with no games replayed.
- Results go in `Measurements/ci-per-change.md` or `ci-anchor.md`.

## Batch sizes

| Batch | Dispatch | Slots held | Time | Error bar |
|---|---|---|---|---|
| Full, the default | `-f batch=full` | 18 of 20 | 1–4 h, stops at the first SPRT decision | ±3.02 at the cap |
| Max | `-f batch=max` | **20 of 20** | ~5 h with the build (worst shard ~292 of the job's 340 min) | ±2.60 |
| Normal | `-f batch=normal` | 18 of 20 | ~3 h | ±3.48 |

**Full**, unless the owner says CI is free for ~5 h: then **Max**, for any candidate, because
results often land between ±2.6 and ±3.5, where only Max decides. **Normal** is a fixed run between
the two. **Idle-lab candidates** run whenever CI is otherwise unoccupied, by day too, preferably as
Max.

**Max needs the owner's go in the current session**, since PR CI waits until it ends. An issue, plan
or ship rule naming Max sets the batch, never the time. On the go, state `Holds 20 of 20 CI slots
until ~HH:MM` in the owner's timezone; the run summary prints the same.

`batch=custom` takes `games`, `shards` and `sprt` as given, for repairs, calibration and [the harm gate](#the-harm-gate). A preset
refuses a raw value that is neither its input default nor the preset's own.

## The ship rule

**A change ships on a Full run**, or on a Max batch at Elo − err > 0. The Full run plays four
waves of about 1 h. After each one, a pentanomial SPRT [0, 3] with α = β = 0.05 either stops it or plays the next wave:

- H1 stops the run, and the change passes.
- H0 stops the run, and the change does not pass.
- A run with no decision after wave 4 passes only if Elo − err > 0 on all 26,568 games, as a fixed
  Full run would.

The report heading carries the verdict. A clear gain or loss stops after about 1 h, and a change near
+3 runs to the cap. At every true Elo simulated from −15 to +15, the pass probability is within 0.005
of the fixed Full run's (#963).

- **A stopped run gives a decision, not a size.** How to record it: `Measurements/README.md`.
- **Re-dispatch a discarded waved run.** Neither the manual repair below nor `--failed` applies: a
  rerun replays the failed wave and every wave after it. Each wave still repairs lost shards itself.
- **Max, Normal and multi-arm runs stay fixed-size.** `setup` refuses `sprt` with `candidate_arms`
  or at another size.

## The harm gate

A change kept for a reason other than Elo, such as a correctness or tactical fix, ships **unless
Elo + err < 0**. Declare that before dispatch and play a **fixed 26,568-game run** (18 slots, ~4 h, ±3.02):

```
pwsh -Command "& '<abs>\Scripts\Start-StrengthLab.ps1' -Ref <branch> -Batch custom -Field 'games=26568','candidate_uci_options=<Name>=<Value>'"
```

`-Command`, because `-File` passes the two fields as one string. On the owner's go, Max serves too.

Full's SPRT asks whether the change gains, so it stops at H0 just where harm is plausible, and the wider
error bar of a short run lets more harm through. Chance of blocking a true loss, simulated:

| True Elo | Full (SPRT) | Fixed 26,568 | Max |
|---|---|---|---|
| −2 | 20% | 25% | 33% |
| −4 | 54% | 74% | 86% |
| −6 | 84% | 97% | 99% |

## Repairing a lost shard

**Automatic, in the run, per wave.** A run plays one or more waves (`strength-wave.yml`); a
fixed-size run is one. When a wave's shards have finished, its `repair-plan` reads its failed jobs
(`wave-<k> / match (N)`), replays the lost slices as small jobs from the batch's own toolkit, and its
`decide` verifies each piece and pools the wave. The next wave waits for the repair, and the limit of
2 lost shards counts across the whole run. Replaying adds roughly 15-30 min. GitHub took about 45 min to declare a
powered-off runner lost, so a loss late in a batch can add that as well. A shard counts as lost only when its job failed, "The
hosted runner lost communication with the server" is its only failure annotation, and it left no
artifact. Anything else discards the batch, as do three or more lost shards: two independent losses
are already about 1 batch in 2,400 at the estimated 1 loss per 600 shard jobs. Cancelling during the repair discards it too, and the
artifacts stay.

**What this can't see:** a lost job's log is gone, so a fatal line played before the loss is invisible,
and a failure that builds up over hours wouldn't recur in a short slice. The owner accepted this: the
surviving shards ran the same binaries for the full duration.

**Manual, the fallback** for a single lost shard the job didn't repair: a repair job was itself lost,
or GitHub reworded the annotation. Three or more lost shards get `gh run rerun <run> --failed` instead,
as does a multi-arm run. A waved run gets neither: re-dispatch it. Only attempt 1 repairs
automatically.

1. **Wait for the batch to finish**, then pool the survivors with `pool_pentanomial.py`, read as a
   preview rather than a result.
2. Dispatch at the batch's exact commit through a temporary branch. `pool_pentanomial.py` refuses mixed revisions, so `--ref main` fails
   once `main` moves. Repeat every other input the batch set, concurrency included, since
   `comparison.md` omits it. Size the repair so its shards divide the lost shard's pairs evenly, and
   take `<reference sha>` from the preview's `Revisions:` line:

   ```
   git push origin <batch sha>:refs/heads/lab-repair-<original run>
   gh workflow run strength.yml --ref lab-repair-<original run> -f reference_ref=<reference sha> \
     -f batch=custom -f opening_offset=<batch offset + lost shard x pairs> -f games=<2 x pairs> -f shards=<repair shards>
   ```

   Done when every repair shard is green. A repair shard lost in turn gets
   `gh run rerun <repair run> --failed`.
3. **Pool both runs**, downloading their `strength-<run>-comparison` and `strength-<run>-shard-*`
   artifacts into one directory:

   ```
   python .github/scripts/pool_repaired_batch.py --root <dir> --original-run <original run> \
     --repair-run <repair run> --shards <batch shards> --pairs-per-shard <batch pairs> \
     --lost-shard <lost shard> --repair-shards <repair shards> --opening-offset <batch offset>
   ```

   Done when it prints the pool with no `REFUSED`. Its pool counts each repair shard separately, so
   take shard agreement from its `For the ledger:` line.
4. **Record** both run IDs in the row, then delete the branch.
