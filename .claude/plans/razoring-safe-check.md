# Razoring: search safe quiet checks before cutting — Design

**Issue:** #1187

> **A tactical fix, not an Elo change.** Owner decision, 2026-12-26: a zero lab result is acceptable, because the engine then misses fewer
> tactics that start with a safe quiet check. v1 of this document recommended parking, judged as an Elo gain; the search design is unchanged since.

## Goal

Razoring returns alpha when a frame's eval is far below alpha and a quiescence search agrees.
Quiescence out of check searches captures and promotions only, so a side whose one resource is a
quiet check looks hopeless. When such a frame has a quiet check that SEE calls safe, the cut is wrong
2.4% of the time, against 0.45% for razoring overall. This change searches those checks before the cut is
taken. In the probe it reliably solves 6 more WAC-300 positions and 4 more ECM positions, and reliably loses none.

## What it costs in Elo

- **Gain, very roughly +2 Elo.** The guard corrects about 28% as many wrong cuts as razoring makes in all (arm totals, not matched cuts). The only yardstick for what a wrong cut costs is the
  margin sweep: 250 to 200 saved about 2.6% of nodes and gained +5.40 ± 2.58, while 200 to 150 saved 6.5% and gained
  only +2.81 ± 3.02, as its new depth-2 cuts were wrong 5.8% of the time. The intervals are wide, so this sets a scale and no more.
- **Price, about 2.9 Elo at 1.7 Elo per 1%,** a rate `Docs/Workflow.md` calls an upper bound. 0.63% of nodes go directly into the new
  searches, and finding the checks costs 1.05% nps, 95% interval [0.68%, 1.41%]. At the slow end of that interval it is 3.5 Elo.
- **Net: about −0.5 ± 2 Elo, a judgement and not a measurement.** Near zero, slightly more likely below than above.
- **The lab run is a check for harm, not proof of neutrality.** D4's rule blocks a true −2 Elo one time in five, −4 about half
  the time and −6 five times in six (simulated, `gate_power.py` in the probe folder). On the estimate above the change ships about
  seven times in eight. Max would block a true −2 one time in three.
- Outside context: Stockfish razors on a bare quiescence search, and an earlier change removed quiet checks from its quiescence, as the
  message of `official-stockfish/Stockfish` commit `607c3e40` records.

## Evidence

Throwaway build of `25945924` (engine sources identical at `bec33d55`), clang-cl, `Threads=1`,
`Hash=64`, the 200 positions of `Tests/profile-screen.fen` at depth 12. Three runs per arm: the default and two
near-neutral option changes. "Wrong" means the exempted frame's own search then beat alpha.

| Class of razor cut | Share of cuts | Wrong, d1 / d2 / d3 | Wrong, all | Mate seen |
|---|---:|---:|---:|---:|
| all of them | 100% | 0.37% / 0.84% / 0.73% | 0.45% | — |
| random, same share | 5.7% | 0.40% / 0.80% / 0.76% | 0.48% | 0.06% |
| **has a safe quiet check** | **6.0%** | **2.41% / 2.30% / 1.61%** | **2.37%** | **0.51%** |
| cut at margin 200 but not 250 | 14.4% | 0.38% / 1.81% / 0.58% | 0.62% | 0.06% |
| cut at margin 150 but not 200 | 17.2% | 0.49% / 5.78% / 1.39% | 2.31% | 0.07% |

"Mate seen" is a floor and mostly mate in one, because quiescence returns a longer mate as a bare fail-high. How much the other
wrong cuts lose is unknown.

| Variant | Wrong cuts corrected | of them mates seen | Direct extra nodes | WAC-300 at 2M | ECM-183 at 2M |
|---|---:|---:|---:|---|---|
| `main` | 0 | 0 | 0 | 265 [265–272] | 79 [75–84] |
| skip razoring, all depths | 8,723 | 1,894 | 1.12% | 279 [273–279] | 87 [82–93] |
| skip, depth 1 only | 7,745 | 1,547 | 0.94% | 271 [268–274] | 83 [77–85] |
| skip, depths 2–3 only | 1,540 | 377 | 0.19% | 274 [272–274] | 84 [80–88] |
| **search the safe checks, all depths** | **7,790** | **1,909** | **0.63%** | 276 [275–279] | 88 [82–88] |
| search the safe checks, depth 1 only | 6,314 | 1,284 | 0.54% | not run | not run |

- **Direct extra nodes** are the added checks, the searches below them and the frames they reopen. The change in whole-tree nodes over
  seven runs, +2.0% to +3.0% with a standard error of 0.5 to 1.3, does not separate the variants.
- **Solves** are from `Scripts/measure_epd_solves.py`, seven runs, range in brackets. They show the mechanism works and
  are not evidence of Elo (#1139). The WAC positions suggested this guard, so ECM is the more independent of the two, and its ranges overlap.

This revises #1187's probe, where searching checks cost +5.7% nodes. That probe searched every quiet check,
SEE-losing ones included.

## Review focus

- **D4, the ship rule:** it accepts an unseen loss of about 2 Elo for the tactical fix. Is that stated plainly, and can each gate fail?
- **D1:** search the checks, rather than skip razoring as #1187 proposed.
- **D2:** the generator's correctness for discovered checks.

## Scope

**This change will:**

- add a quiet-check generator and use it in razoring, behind `RazoringChecks` (default off);
- run one lab batch as a check for harm, once the owner approves it.

**This change will not:**

- change `quiescence()`, razoring's margin or its depth band;
- search checking captures that delta or SEE pruning drops, or SEE-losing quiet checks. That loses some good discovered checks:
  SEE assumes the piece can be retaken at once, but the king must answer the slider first. #1187's probe searched the losing
  ones too and still overturned only 0.1% of cuts;
- add a profile counter. The counts above already answer what it would show.

## Decisions

### D1: Keep razoring, and search the safe quiet checks after the verification fails low

When the verification returns ≤ alpha, each safe quiet check is made and its child searched with
`-quiescence(td, -beta, -alpha, QSEARCH_BUDGET - 1, ply + 1, tt)`. The child is in check, so it searches every
evasion. The first score above alpha stops the loop and the frame falls through to its normal search.
Otherwise the frame returns alpha as today.

- Each check sets the child's continuation key and counts in `qnodes_searched`, as quiescence's own moves do.
- The budget is quiescence's own for a child, and what the counts above used. A reopened depth-1 frame therefore repeats the
  check's search at the full budget, on 0.13% of cuts.
- A reopened frame is an ordinary frame from there on. It may store a MAIN entry, and a cut credits whichever move made it, which need not be
  the check. The profile's razor `cuts` counts only frames that returned alpha.
- The guard also covers null-move children. The parent loses its null cut only if the reopened search confirms the threat.
- A check that repeats the position scores as a draw, so a perpetual reopens the frame when alpha is below the draw score.

**Rejected:**

- **Skipping razoring on such a frame** (#1187's proposal). It corrects 12% more wrong cuts and no more mates, for
  1.8 times the direct nodes: 98% of the frames it reopens fail low again. At depth 1 the two are nearly
  the same search anyway, because frontier futility then skips every quiet that is not a check, a killer or the first
  move.
- **Testing for checks before the verification.** It saves the verification on 6% of frames but runs the
  detector on the 15% of tries that verification already refutes. Its whole-tree cost was the same (+2.0% against
  +2.2%, seven runs).
- **Generating the checks inside `quiescence()`.** Entries at one key and budget would then mean two
  different searches, and every quiescence root would need the distinction.
- **Returning the check's score.** Razoring claims only fail-lows today. The reopened frames are 0.13% of cuts, so
  searching them normally costs little and keeps that claim.

### D2: A pseudo-legal quiet-check generator, then SEE, then `DoMove()`

`MoveGenerator::ComputeQuietChecks(const Board&, MoveList&)` appends every pseudo-legal quiet, non-castling move
that gives check:

- **Direct:** each piece's reachable empty squares, intersected with the squares from which that piece type
  attacks the enemy king. Pawn single and double pushes included, promotions not.
- **Discovered:** own sliders that see the king through exactly one own piece, found as
  `ComputeEvasions()` finds pins, with the file's existing `Between()`. That piece's quiet moves off the line all check.

A move that does both appears once. The caller tests `see_ge(move, 0)`, then `DoMove()`, which rejects pinned movers. The loop
sits in a `STRAT_NOINLINE` member so that its `MoveList` stays off `pvs()`'s frame.

The slider scan repeats about five lines of `ComputeEvasions()` with the colours swapped. Sharing them would put
every in-check node's generator at risk for that saving.

Castling is left out because `see_ge()` may not be called on it. A castling check existed in 143 of 316,176 cuts.

**Rejected:** making every quiet move and asking `InCheck()`, as #1161's probe did. It stays as the test's
oracle. The probe's version of this generator matched it on the number of safe checks in all 316,176 cuts of a depth-9 screen.

### D3: Every razoring depth, with no depth option

Depth 1 holds 81% of the cuts and 89% of the errors the all-depths arm corrected. Against the depth-1 arm, the all-depths arm
costs 0.09 points more direct nodes and sees 625 more mates, a third of its total. Depths 2 and 3 also hold about 19% of the detector's calls, roughly 0.2% nps (inferred, not measured). In
all that is at most 0.5 Elo for 23% more corrected errors.

### D4: One flag, shipped as a tactical fix unless the lab shows harm

`TUNING_FLAG(razoring_checks_enabled, false, …, "RazoringChecks")`, read only once a razor is about to cut. The PR is finished and reviewed with the
flag off. The default flips to true in that PR when both gates pass, and the flag stays as the runtime switch:

- **Tactical gate, before the lab.** `Scripts/measure_epd_solves.py` with `--arm RazoringChecks=true`, at 2M nodes. On WAC-300 the arm's
  worst of seven runs must beat the default's best, and over both sets it must reliably gain more positions than it reliably loses.
  The probe did: 275 against 272, and 10 gained against 0 lost. This gate shows the fix does its job. It says nothing about Elo (#1139).
- **Harm gate.** One Full lab run from the PR branch, `candidate_uci_options=RazoringChecks=true`, with `reference_ref` left at its
  default, the merge base. The run then measures everything that ships, the flag's own overhead included, which a same-commit reference would hide. H1
  ships. On H0 or an undecided run it still ships **unless Elo + err < 0** over the games played, the rule #1138 shipped under. The ledger row
  records the statistical verdict and says strength is unresolved, not neutral. A discarded run decides nothing.

**If either gate fails,** the option, generator, loop and tests are all deleted, and #1187 closes. A harm verdict leaves its ledger row. A tactical
failure happens before any game is played, so its solve output goes to the design record and no row is written. No retune and no
depth-limited second arm.

**Rejected:**

- **The lab's ordinary ship rule,** which needs a proven gain. It would delete the fix at the zero result the owner accepts.
- **A fixed Normal batch.** It blocks a true −2 equally often and cannot stop early.
- **Max.** Better at seeing harm, but it holds all 20 CI slots for 5 h. The owner can choose it at dispatch; the rule is the same.

## Assumptions I cannot verify from the code

- **The detector's nps cost carries over to the real code.** Measured on two builds that search the same tree, the candidate
  computing the checks after every failed verification and discarding them: −1.05% [−1.41%, −0.68%], placement matched, 60 rounds with a control arm, whose
  two copies differed by +0.35% [−0.18%, +0.88%]. An earlier 12-round series read −0.93%, unresolved. The probe collected every check and
  tested its legality separately, so the real loop should cost slightly less. Not verified.
- **1% nps ≈ 1.7 Elo.** Taken from `Docs/Workflow.md`, not checked here.
- **The 200 screen positions stand for game positions.** Not verified. The wrong-cut rates hold at depths 10, 12 and 14.
- **The lab's GCC build pays a similar cost.** Not verified. The lab result includes it.

## Invariants

- **`RazoringChecks=false` is node-identical to `main`.**
- **An aborted check search keeps nothing.** The board is restored and `IsAborted()` read before the score is used,
  and the frame returns `best_value`, still the sentinel.
- **A frame that returns alpha writes nothing at its own key**, except what its verification stores. Children store
  ordinary QSEARCH entries.
- **The moves of `ComputeQuietChecks()` that `DoMove()` accepts are exactly the legal non-castling moves of
  `ComputeQuiets()` that give check**, each once.
- **`UCI_LimitStrength` play is unchanged:** razoring is off there, so this code is never reached.

## Validation

Engine tier, full PrePR.

1. **Generator test:** the same legal move set as the brute-force oracle, over the perft positions and their children, both colours. Named cases:
   a check discovered by a pawn, a knight, a bishop off a file, a rook off a diagonal and the king, with a queen among the rear sliders (a queen
  in front would already give check); the front piece staying on the line, which must not count; a double push; a pinned checker; a move that checks both
  ways; castling. Duplicates are asserted separately, and the sets are compared before SEE.
2. **Node tests** on a frame the razor cuts wrongly: off returns alpha, on returns above it. The same for a frame
   whose check repeats the position. A frame whose only check loses material is still cut, and stores no
   MAIN entry; the reopened one does not count as a razor cut. Falsify by removing the check loop, then the SEE test.
3. **`Compare-SearchEquivalence.ps1 -After <exe> -BaselineRef origin/main`** with the option off: identical.
4. **Tactical:** the fast `[tactical]` tests and the exe tactical suite, with the option on. Then D4's tactical gate, about 140 core-minutes.
5. **Speed.** `Compare-Bench.ps1` with the option off, about 5 min, before the lab. On Slowdown or Unresolved, relink the pair as
   `regression-check.md` says; a slowdown that survives is fixed, or put to the owner, before dispatch. Nps cannot compare on against off, because the trees
   differ, so the detector's own cost is the compute-and-discard figure under Assumptions. It needs no second run.
6. **Lab:** D4's harm gate, one Full run, **owner-approved**.

## Cost

- **Size:** 50–200 lines. `MoveGenerator`, `AIPerplex`, `SearchTuning.def`, two test files, `Docs/EngineGuide.md`,
  `Docs/EngineContracts.md`, the Changelog.
- **Blast radius:** Engine tier, one new UCI option.
- **Review:** one code review and one search review of the diff.
- **Lab:** 18 of 20 CI slots for 1–4 h.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1, why the checks are searched here and not in quiescence | source comment at the razor |
| D2, what the generator returns | declaration comment in `MoveGenerator.h` |
| D3 and the option | `SearchTuning.def` comment, `Docs/EngineGuide.md` |
| No store at the frame's key | `Docs/EngineContracts.md`, the razored-frame entry |
| Lab verdict, solve counts and the wrong-cut table | `Measurements/ci-per-change.md`, headline in `Docs/Changelog.md` |
