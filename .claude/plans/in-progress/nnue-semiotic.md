# Network evaluation with semiotic — Design

**Issue:** #1217 (parent #100). `artemis` shipped in #856; its design is in git history
(`git show 6c9c8f2c^:.claude/plans/in-progress/nnue-evaluation.md`).

## Goal

Find out whether evaluating with Viridithas' `semiotic` network instead of `artemis` gains at least
+5 Elo, the owner's smallest worthwhile gain (lowered from +10 on 2027-01-01), and have a branch that can
merge if it does. `semiotic`
judged positions better than `artemis` in the static screen: rank correlation with Stockfish 0.886
against 0.880 on classical games and 0.777 against 0.749 on the network's own games. The screen does not
predict Elo, and it did not measure speed. `semiotic` differs from `artemis` in having nine king buckets with
mirroring, eight output buckets, QA 255 instead of 181, and a 21.3 MB file instead of 2.4 MB.

## Review focus

- **D1**, the accumulator scheme: a wrong slot gives a plausible wrong score, not a crash.
- **D5**, the pass rule: it decides what a +5 bar means against a ±3 error bar.
- **A3**, speed: the counts say king buckets add little work, but the cost of a nine times larger file
  in the caches is not measured, and a loss of 2.5 to 3% could use up the whole +5.

## Scope

**This change will:**

- replace `artemis` with `semiotic` in `Nnue.h/.cpp`, in the reference and the AVX2 path;
- set the `NnueScale` default to a value fitted to `semiotic`;
- run one fixed-length lab run against `main`, and merge only if it passes.

**This change will not:**

- keep `artemis` selectable, or support more than one network design (non-goal of #1217);
- change how the search uses the score: `Evaluator::FromNetwork()`, the pruning margins, and the classical
  evaluation behind `NnueEval=false` and `UCI_LimitStrength` stay as they are;
- compare Viridithas networks after `semiotic`, or train one.

### Slices

One PR, opened only after the lab run passes. Until then the work is a branch. `Nnue::State::Evaluate(const Board&)` and `Nnue::EvaluateReference(const Board&)` keep
their signatures, so nothing outside `Nnue.cpp` changes except the scale default, tests and docs.

## Decisions

### D1: Keep one slot per ply, and add a cache with one entry per side and king bucket

A side's **view key** is its king's bucket (0–8) and whether its board is mirrored (king on files e–h):
18 values, a pure function of that king's square. Two positions can be patched into each other for a side
only if that side's keys match.

- **Slots** stay as they are: both sides' sums and the pieces they were summed over. Each also records
  its two view keys, with an explicit "no key" for a slot not yet written.
- **The cache**, new, holds 2 × 18 entries: one side's sums for one key, and the pieces they were summed over.
  Every entry starts as the empty board, which is the bias alone, so it is a valid source from the start. It
  replaces the empty slot.
- **The source** is chosen for each side separately, in today's order, where a slot whose key for that side
  differs counts as infinitely far: this ply; the ply before if the best so far is more than 2 pieces away;
  then, if it is still more than 3 away, two plies before, the last slot written, and that side's cache entry
  for the current key. A later candidate wins only if strictly nearer. When the cache wins, the entry
  itself is patched to the position and copied to the slot, so it follows the game.
- **The order of writes matters:** choose both sources, then compute both sides' sums, then write the slot's
  pieces and keys. Writing the pieces after the first side would make the second side see distance 0 in the
  slot and keep stale sums.

Every source still describes itself, so make, unmake, null moves, aborted frames, a new root and a new game
still need no notification, and the arithmetic is still exact.

The choice rests on a count over the bench set (8 positions, depth 14, 3.6 million evaluations), made by
simulating each scheme's bookkeeping inside the current `artemis` search. A row is one piece's 1536 weights,
added or subtracted for one side:

| Scheme | Rows per side per evaluation |
|---|---|
| Today, no king buckets | 3.19 |
| **Slots and cache (chosen)** | **3.42** |
| Cache only, no slots | 4.35 |

No candidate slot had the right key for 6% of side evaluations (up to 18% in endgames with active kings),
and the cache then needed 7 rows on average, where a rebuild from the empty board needs one per piece.

Rejected: the cache alone. It is the simplest state, but costs 27% more row work, and the slots already
exist. Rejected: rebuilding a side on every bucket change, for the reason just given. Rejected: Viridithas'
own scheme, move deltas replayed lazily with a validity flag per ply. It needs the notifications this class
avoids, and those go stale silently.

### D2: The output bucket is chosen at evaluation time

The bucket is (pieces on the board − 2) / 4, kings included. FEN parsing refuses more than 32 pieces and
anything but one king a side, so it is always 0–7. Accumulators do not depend on it.

A capture can therefore change the output weights as well as the inputs. Nothing is added to smooth that,
because it does not strain the pruning margins. Delta pruning assumes a capture gains at most its material
plus 200 cp. Over 21,380 real captures, those that change bucket broke that less often than the others (1.42% against
1.66% on classical games, 1.20% against 1.37% on network games). Both are slightly above `artemis`
(0.66% to 1.33%), so the small rise is general and does not come from the buckets.

### D3: `forward()` stays 16-bit, but its overflow bound changes

Checked over the whole file (`bounds.py`, see Evidence):

| Quantity | `semiotic` | Limit | Holds |
|---|---|---|---|
| Clamped input × output weight | 255 × 126 = 32,130 | 32,767 | yes |
| A finished sum: largest bias + 32 × largest feature weight | 238 + 32 × 422 = 13,742 | 32,767 | yes |
| One 32-bit lane, by `artemis`'s argument (384 products at the largest weight) | 3.15 × 10⁹ | 2.15 × 10⁹ | **no** |
| One 32-bit lane, by the weights actually in it (largest of 64) | 255² × 15,827 = 1.03 × 10⁹ | 2.15 × 10⁹ | yes |

So the code can stay as it is, but the comment and the test must use the last row: for every output bucket
and each of the eight lanes, 255² times the sum of the weights' magnitudes fits `int32_t`. The feature bound
holds for all nine buckets. Rejected: widening to 64-bit lanes midway, which costs time for a case the file cannot
produce.

### D4: `NnueScale` becomes 450, fitted to the screen's positions rather than by a lab run

No tested scale beat 460 for `artemis`, so the starting point for `semiotic` is the scale that puts it on the
same footing. Three fits on both samples (3,970 and 10,080 positions) agree:

| Fit | Classical games | Network games |
|---|---|---|
| Each network fitted to Stockfish's expected score, ratio applied to 460 | 449 | 453 |
| Equal median size of the score | 441 | 445 |
| `semiotic` fitted to `artemis` at 460 | 440 | 436 |

450 is within 3.2% of all six. The #856 lab arms lost 10.9 Elo at −20% and 7.1 at +25%. A parabola through
them peaks near 483, so around 460 a scale 5% too low costs about 1.4 Elo and one 5% too high gains about
0.5. Four of the six fits are below 450, so an error is more likely on the cheap side. Either way it is too small to
spend a lab run on before knowing whether the network is worth having.

One number cannot fit every phase: the fits are 420–440 above 20 pieces and 446–523 at 10 or fewer. At 450,
pieces are worth about 10% more than today with over 20 men on the board, and up to about 12% less with 10
or fewer, against margins that stay fixed. A small loss in the lab could come from that rather than from the network.

Rejected: a multi-arm lab screen, before the run or after a near miss. It costs about 3 h at ±5 to ±6 Elo per
arm, and the parabola predicts that no scale gains more than about 1.5 Elo. That is nearly a third of a +5 bar, so it
could decide a result just below it, but a screen that coarse could not find it.

### D5: One fixed 26,568-game run, passing at a point estimate of +5 or more

The branch plays the merge base, `artemis` at 460, at the lab's 10+0.1:
`Start-StrengthLab.ps1 -Ref <branch> -Batch custom -Field 'games=26568'`, 18 of 20 CI slots for about 4 h, ±3.02.
It is dispatched on the owner's go, given once the pre-lab results (Validation) are in.

**Changed on 2027-01-01 by the owner:** the run is `-Batch max` instead, because CI was free overnight: fixed-size too, ±2.60,
20 of 20 slots for about 5 h. The pass rule below is unchanged.

| Result | Action |
|---|---|
| +5 or more | Pass. Open the PR |
| Below +5 | Do not merge. `artemis` stays. The result goes to the owner beside the measured nps loss (A3), and the branch is deleted once the owner agrees it is finished |

The nps loss is reported because a slow port and a weak network give the same Elo. If the two cannot be told
apart, a fixed-node match separates them; that too is the owner's call.

+5 is the *smallest* gain worth having, so a true +5 should be a coin toss, and it is. The chance to pass is about 3%
at a true +2, 10% at +3, 90% at +7 and 97% at +8 (normal approximation, standard error 1.54). A result of exactly +5
has an interval of about +2 to +8, so the lab's own ship rule, Elo − err > 0, is met by any pass.

Rejected: `batch=full`. Its SPRT asks whether the gain is above 0 to 3 Elo and stops early with a decision,
not a size, so it would often pass a true +3. Rejected: requiring Elo minus error to reach +5. That refuses a true +8
half the time.

### D6: The network is committed as `StratEngine/nnue/semiotic-4515e89a.nnue`, and `artemis` is removed

21,285,952 bytes, CC0 by the publisher's README, from `cosmobobak/viridithas-networks` release `v86`,
SHA-256 `4515e89acef55ec36ddbb855b24feefd4f2fa26dfd891f35333571ee65230d66`. It is compiled in with
`#embed` under the existing rules in `Docs/Dependencies.md`. The #856 reasons against loading at runtime, downloading
at configure time and Git LFS were weighed at 2.4 MB. At 21.3 MB the first two still hold, being about
new ways to fail. LFS still asks every clone and CI job for another tool, to save about 10 MB compressed.

The lab builds from `origin`, so the branch is pushed to the public repository for the lab run, which the owner has
allowed. Deleting an unmerged branch lets GitHub drop the file; a pull request would keep it reachable
for good. That is why the PR waits for the verdict.

## Owner decisions

Settled on 2027-01-01, with the design approved:

1. `semiotic` may ship.
2. The bar is +5 Elo, passed at a point estimate of +5 or more on D5's fixed run.
3. The branch, with the 21 MB file in it, may be pushed for the lab run.

## Assumptions I cannot verify from the code

- **A1: The file is read correctly.** The layout, bucket map, mirroring and output-bucket rule were read from
  Viridithas' `network.rs` and `feature.rs` at `1214daba`, the commit that introduced `semiotic`, and the Python reader follows them. Its
  `artemis` path gives the known `artemis` scores exactly. Deliberate misreadings score worse: a wrong king
  bucket (screen), and an output bucket one too high (rank correlation 0.876), one too low (0.874) or
  reversed (0.718) against 0.886. The search reviewer read the two Rust files separately and found the reader
  faithful to them. **Not compared with a Viridithas binary.** That means
  building `1214daba`, and Rust is not installed here. An error too small to show in those checks would cost strength,
  not correctness, and the lab run would include it.
- **A2: Both compilers take a 21 MB `#embed`.** Checked on a file holding only the array: clang-cl 23.1.7 in
  about 1 s, with and without ThinLTO, and GCC 15.2 in 0.3 s. Not checked: the full engine link, and the
  test binary, which embeds the file too. The prototype's first build and CI settle it.
- **A3: Speed does not eat the gain.** Unmeasured. Row work rises 7% (D1). Each side reads one bucket's
  2.4 MB of weights at a time, so a typical search touches up to twice `artemis`'s weights, not nine times; that is reasoning, not
  a measurement. Older measurements in this repository price 1% of nps at roughly 2 Elo, so the prototype measures nps before the lab run, once alone
  and once with three engines running, as on a lab runner. Above a 2.5% loss, the price of the whole +5, it is profiled
  first. nps over different trees is noisy at that size, so a loss near the threshold is a reason to look, not a finding.
  The lab run on the clock is still the verdict.
- **A4: The endgame decisions made for `artemis` still hold.** Checked in the domain review against 3-4-5
  tablebases. On drawn positions of the scaled classes `semiotic`'s median is within 16 cp of zero, so the
  partial scales stay dropped. Won bare-king endings score low but positive (K+R about 220 cp, K+B+B 130,
  K+B+N 75), slightly below `artemis` for the last two. In a small fixed-node search `semiotic` won more of
  those three than `artemis`, 86 of 160 against 54. That search is far weaker than the engine, so the prototype repeats
  #856's 60,000-node probe (Validation). Opposite bishops with two pawns have too many pieces for the
  tables; the two networks score them alike.
- **A5: The licence and origin** are taken from the publisher's README and release page, as for `artemis`.

## Invariants

1. `Nnue::State::Evaluate(board)` equals `Nnue::EvaluateReference(board)` for every position, whatever was
   evaluated before.
2. A side's sums are only ever patched from sums with the same view key.
3. With `NnueEval=false`, and while `UCI_LimitStrength` is on, the search is node-identical to the merge base.
4. No accumulator or cache entry is shared between threads.
5. D3's three bounds that hold, over every king and output bucket.

## Validation

Tier: Engine, full validation.

| Closes | Evidence |
|---|---|
| Reference (A1) | `EvaluateReference()` gives the 19 scores in `known_scores.txt`, which cover all 18 view keys for both sides and all 8 output buckets, plus the existing low-material rows rescored by the Python reader. Mirroring the files of a position without castling rights leaves its score unchanged |
| Inv. 1, 2 | The random-play test, extended with starts where both kings are free to walk, and guards that the run saw both kings change bucket, cross the d/e files, return to a key used earlier, and took one side from the cache and the other from a slot. The in-search test at 1 and 4 threads, from Kiwipete and from a king-and-pawn ending. Shown to fail with the key comparison removed |
| D1 picks the source it claims | Rows per side per evaluation, counted once over the bench set: close to 3.42 (the tree differs). A cache that is never used or never updated still scores exactly, so no test above sees it |
| A4 | #856's conversion probe with each network, 80 starts each of K+B+B, K+B+N and K+Q against K+R, before the lab run. `artemis` won 73, 34 and 78. A clear drop goes to the owner before the lab |
| Inv. 3 | `Run-Bench.ps1 -UciOption NnueEval=false` on the merge base and the branch: identical nodes and best moves. The existing limited-strength tests |
| Inv. 4 | The existing TSan scenarios, all but one of which run the network |
| Inv. 5 | The weight-bound test, rewritten to D3's per-lane sums and all nine buckets |
| Score clamp | The current test position no longer reaches the clamp (raw 6,721 against 14,301), so the test passes `FromNetwork()` a fixed raw score instead of a network's. Its comment that a network's score falls past three queens goes too: `semiotic`'s does not |
| Pinned tests | The fast and slow tiers. A search test that fails because of a premise about scores is given one that holds, as #856 did, not pinned to the classical evaluation |
| A2 | Both Release builds green in CI once the PR is open; before that, a local clang-cl build and a GCC 15 build in WSL. `Test-ReleaseReproducibility.ps1` |
| A3 | Alternating `Run-Bench.ps1` runs, merge base against branch, six a side, as nps over different trees, alone and with three engines running. Above a 2.5% loss, profile before the lab run |
| Before the lab | The tactical suite on the branch |
| Strength | D5 |

## Cost

- **Size:** about 250 lines, mostly `Nnue.cpp` and its tests, plus the network file.
- **Runtime:** nps to be measured (A3). About 110 KB more per search thread for the cache, on 1.6 MB. The executable
  grows from 6.4 to about 25 MB.
- **Repository:** about 10 MB compressed, for good once merged. `artemis` stays in history.
- **Lab:** one run of about 4 h on 18 of 20 slots, on the owner's go.
- **Review:** full code review and both domain reviewers for the PR.
- **After merging:** the "≈3197" absolute-strength figure describes `artemis`. Re-measuring takes 1 to 1.5 h
  of quiet machine and is the owner's call.

## Evidence

The scripts behind D1 to D4 and A1 are in `StratChessSupport\Spikes\1217-semiotic`: `bounds.py`,
`scale_fit.py`, `output_bucket_controls.py`, `known_scores.py` and `accumulator-counters.diff`, the counting
patch for `Nnue.cpp`. They read the network and scored positions from
`StratChessSupport\EvalDatasets\2026-12-31_network-screen-1217`. The scripts behind the capture, ending
and conversion figures are the reviewers', in `domain-review-eval` and `domain-review-search` beside them.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| View keys; slots and cache describe themselves, so nothing is notified | comment on `Nnue::State`, replacing the "no king buckets" sentence |
| The accumulator exemption, whose last sentence says king buckets break it | `Docs/EngineContracts.md`, aborted-frame exemptions |
| Per-lane overflow argument | comment on `forward()` and its test |
| Network source, licence, hash, layout | `Docs/Dependencies.md`, the evaluation network |
| Default scale and how it was fitted | `SearchTuning.def` comment; `Docs/EngineGuide.md` |
| `semiotic`'s low bare-king scores, replacing `artemis`'s figures | `Docs/EngineGuide.md`, beside `eval` |
| Known scores and where they come from | `NnueTests.cpp` |
| Lab result, pass or fail | `Measurements/ci-per-change.md`; headline in `Docs/Changelog.md` if merged, otherwise on #1217 |
