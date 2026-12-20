# Quiescence delta-prune fail-low bound — Design

**Issue:** #1138

## Goal

A quiescence node that delta-prunes a capture and then fails low reports and stores its stand-pat
(or best searched score) as an UPPER bound. Delta pruning proves less than that: a pruned move is only
known to stay below the *alpha it was pruned under*, at most `stand_pat + DeltaGain + DeltaPruningMargin`.
A later visit with a lower alpha, where that move would be searched, takes the overclaimed UPPER as a
cutoff instead. The #1138 spike confirmed this is why WAC-004 (Qxh7+ Kxh7 hxg6#) misses with 4 threads.
A helper stores UPPER −729 at the post-Kxh7 node from a (−25, −24) visit. Main's (−473, −472) visit,
which would search hxg6#, cuts on that entry. Razoring's verification at depth 1 then reads the same
entry every iteration. The split was 152/152 misses on that cutoff and 148/148 hits without it. The defect
is single-thread reachable: any revisit at a lower alpha after a pruned fail-low hits it. Fixing it makes
the TT bound claim only what pruning proved.

## Review focus

- **D1/D2, the `+ 1` floor.** Does flooring at `futility + 1` make every cutoff on a pruned fail-low
  one the reader would have pruned itself (Invariant 3)? Does raising the *returned* value keep each `quiescence()` call's
  own result unchanged (Invariant 1), given the downstream `pvs()` effects listed under Assumptions?
- **D3, SEE-pruned moves stay as they are.** The argument rests on SEE pruning being window-independent.
  Challenge it if a qsearch entry can be read under a different SEE outcome.
- **D5, an owner veto in place of the lab's pass rule.** It does not establish non-regression and
  needs the owner's approval before dispatch.

## Scope

**This change will:**

- In `quiescence()`'s delta-prune branch, raise `best_value` to `futility + 1`, one above the pruned
  move's optimistic bound, before `continue` (D1). That value is both returned and stored (D2).
- Add two `[search][qsearch]` tests in `StratChessTests/QuiescenceTests.cpp`: the bound contract and the
  cross-window reuse that #1138 hit, single-threaded and deterministic.
- Return WAC-004 to depth 5 if the D4 check is clean, and correct its description either way (D4).
- Record the contract in `Docs/EngineContracts.md` → Search internals and in the source comment at the
  qsearch store classification.

**This change will not:**

- Change SEE pruning's bookkeeping in quiescence (D3), the stand-pat cutoff store, or which moves are pruned.
- Change razoring, its eligibility, or `kRazoringMaxDepth`. Razoring only exposed the overclaim.
- Change Lazy SMP result selection or helper scheduling. The triage cleared both.
- Change `pvs()`'s selective stores (frontier futility floor, LMP/SEE/history alpha floors). Each
  already states its own claim in `Docs/EngineContracts.md`.
- Tune `DeltaPruningMargin`.

## Decisions

### D1: Fail-soft floor at the pruned move's optimistic bound

In the delta-prune branch, before `continue`:

```cpp
if (material_bounds_hold && !MoveHelper::IsPromote(move)) {
    const int futility = stand_pat + MoveHelper::DeltaGain(move, ...) + tuning_.delta_pruning_margin;
    if (futility < alpha) {
        best_value = std::max(best_value, futility + 1);
        // existing profile counter
        continue;
    }
}
```

The pruning test itself is unchanged: the same sum, the same comparison, the same guards, which still
short-circuit before the sum (in check, near a scaled class, promotions). The only added per-move work
is one `max` on a pruned move.

**Why `+ 1`.** The move is pruned exactly when `futility < alpha`, i.e. `alpha ≥ futility + 1`. The
entry floored at `futility + 1` cuts a revisit (UPPER, `value <= alpha`) exactly when that revisit's
alpha is at least `futility + 1`, so exactly when the revisit would prune the move itself: the cache
agrees with a recomputation. A floor at `futility` would also cut the revisit at `alpha == futility`,
which searches the move. "Futility is optimistic" does not cover that case, because a capture that
gives check leaves a child that cannot stand pat. hxg6# is such a move. `futility + 1 <= alpha` holds
whenever the branch fires, so the node still fails low.

Rejected:
- **Floor at `futility`** (the usual qsearch futility form). It is off by one at exactly #1138's kind
  of move, as above.
- **Fail-hard `alpha` whenever anything was pruned.** Sound, but looser than D1, since `futility < alpha`.
  Every later probe with alpha in `[futility, alpha)` loses a cutoff D1 keeps.
- **Store nothing when anything was pruned.** Throws away every all-pruned node's cache entry, the
  common case deep in quiescence.
- **Exempt checking captures from delta pruning**, the triage's candidate. It treats the symptom: the
  overclaim affects any pruned capture revisited at a lower alpha, not only mates. It also needs a
  gives-check test per pruned move, which does not exist yet.
- **Exempt delta pruning inside razoring's verification only.** The poisoned entry is written by an
  ordinary qsearch visit and read by every later one, razoring's included. Narrowing the reader does not
  fix the writer.

### D2: The raised value is returned, not only stored

`best_value` feeds both the return and the store, and both must change. The parent negates the
returned value into a bound on its own move. In the spike the post-Qxh7 node stored LOWER 729 at depth 1
from the child's −729, which is the same overclaim one ply up. A store-only fix would leave that path open.

### D3: SEE-pruned moves keep today's bookkeeping

Quiescence's SEE test is `see_ge(move, -SeePruningMargin)`, a function of the position alone. Every
quiescence visit to a key therefore prunes the same SEE-losing moves, whatever its window. The stored
bound agrees with what any later quiescence visit would compute, so it cannot cause #1138's cross-window
miss. No `pvs()` reader takes a value from a QUIESCENCE entry: the TT cutoff, `probcut_tt_skips()` and
`tt_refines_reverse_futility()` all require `SearchPhase::MAIN`; only the stored `static_eval` crosses
phases, and it is not a bound. Razoring and ProbCut reach these entries only through `quiescence()`,
which applies the same SEE test. SEE ignoring pins is a separate, pre-existing limit of the pruner, and it is out of scope.

### D4: WAC-004 back to depth 5

#1137 raised it to 7 so the Nightly 4-thread job stayed green, and its description ("razoring hides it
at 5–6 under GCC") becomes false after this change. Depth 5 restores the suite-level regression signal
for exactly this defect, at its pre-#1137 depth. One failed mate case fails the Nightly whatever the
aggregate, so the move is **conditional**: depth 5 only if the GCC base reproduces the miss and the
candidate passes all 100 depth-5 runs (Validation). Otherwise WAC-004 stays at 7 with a corrected
description, and the residual miss goes on #1138 as unexplained. Rejected: keeping depth 7
unconditionally. That would leave the Nightly 4-thread run unable to see a regression of D1.

### D5: Ship gate is a Full lab run, with an owner veto on evidence of harm

This changes fixed-depth trees, so it goes through `batch=full`. The lab's ship rule, quoted as it
stands: "A change ships on a Full run, or on a Max batch at Elo − err > 0. … H1 stops the run, and the
change passes. H0 stops the run, and the change does not pass. A run with no decision after wave 4 passes
only if Elo − err > 0 on all 26,568 games."

This is a soundness fix with an expected |Δ| < 3, so an H0 stop is a likely outcome and says only that
a +3 gain is not there. It leaves the sign unresolved. The **keep/delete rule**, fixed before dispatch:
- **The lab verdict is recorded as the lab reports it** (pass, H0, or cap fail). It is not reinterpreted.
- **Ship** on a pass. On H0 or a cap fail, ship as a correctness fix **unless the run shows evidence of
  harm**: Elo + err < 0 over the games played. This is a discretionary veto, not a non-regression test.
  An early-stopped interval is selection-biased, and a wide interval makes the veto easier to clear
  (run 47378844992, −3.90 ± 4.38 at H0, would ship). The record says strength is unresolved.
- **Park** (the PR stays a draft, the result goes on #1138) on evidence of harm.

Rejected:
- **The plain [0, 3] rule.** It would park a correct fix for not gaining strength.
- **A predeclared non-inferiority test** (a fixed full-cap sample with Elo − err > −δ). It establishes
  non-regression, but it always costs the full ~4 h cap. That is out of proportion for a fix to a rare
  cross-window path with no new per-node work.

Launching the run is the owner's call.

## Assumptions I cannot verify from the code

- **The fix does not regress strength.** Within one `quiescence()` call nothing but the fail-low
  magnitude changes (Invariant 1). Downstream it does: a raised qsearch fail-low becomes a smaller
  fail-soft LOWER in a depth-1 `pvs()` parent or a null-move parent, stored as MAIN. That magnitude moves
  `singular_beta`, the reverse-futility TT refinement and the correction-history residual, which feeds
  back into qsearch stand-pat. `probcut_tt_skips()` reads it only with `ProbCutTtSkipProvenOnly` off,
  since a LOWER cannot trigger the default skip. A changed qsearch `best_move` can also reach MAIN
  indirectly: a same-key store with an empty move, such as a null-move cutoff's MAIN LOWER, inherits
  the previous entry's move across phases, so a later probe can use it for ordering or singular
  candidacy. The TT policy stays as it is. Razoring (fail-hard), the ProbCut pre-check (its
  own window) and aspiration (re-centred) do not change. qsearch fails hard on a high, so D2 never
  reaches a parent qsearch. The search-reviewer's prior is direction uncertain, |Δ| < 3. Settled by the
  D5 Full run, not done (owner's call). Compare-WallClock read summed nodes −1.9%, not the expected rise.
- **The GCC 4-thread flips at depth 5 are this mechanism.** The spike ran on Windows clang-cl only.
  Settled 2026-12-20: at depth 5 with 4 threads the GCC merge base missed 86/100 and the change 0/100.
  Depth 6 is not checked, and no claim is made for it.
- **`UCI_LimitStrength` levels need no recalibration.** Levels have a target depth, and their trees change
  too. #1133 remeasured levels 10, 14 and 19, and the upper two reached their target depth on only 16%
  and 2% of moves. Limited play also disables razoring and ProbCut. The prior is a small ladder effect
  against the ±50 fit target. Not verified, and deferred on cost: a Full run that moves Elo by more
  than its error is a trigger to investigate, not a calibration.

## Invariants

1. **For a given probe result and given child results, a `quiescence()` call searches the same moves
   under the same windows and reaches the same classification (fail low, in window, fail high).** The
   changed TT can still alter later visits. `alpha` is never raised by a pruned move. `best_value`
   rises only to `futility + 1 <= alpha`. When stand-pat had already raised alpha, `futility + 1 <= alpha = stand_pat`,
   so `best_value` does not move. Only the fail-soft magnitude of a fail-low result, its TT entry and
   its stored `best_move` change. A searched move scoring at or below the floor no longer becomes
   `best_move`. That is harmless: quiescence never reads `best_move`, and `pvs()` reads it only from MAIN entries.
2. **An all-pruned or partly-pruned fail-low claims no less than `futility + 1` of its best pruned
   move**, both in the returned value and in the stored UPPER.
3. **At the same stand-pat, an UPPER cutoff on a pruned fail-low entry implies the reader would prune
   every move the writer pruned.** The converse does not hold. Let `B` be the stored value: the maximum
   of stand-pat, the searched scores and every pruned move's `futility + 1`. The reader cuts when
   `B ≤ alpha_reader`, and every pruned floor is `≤ B`, so the reader prunes those moves too. A searched
   score can raise `B` and refuse a cut the pruning alone would allow, which is safe. The cutoffs gained
   over a fail-hard store lie in `B ≤ alpha_reader < alpha_writer`, a range that can be empty. At
   `alpha_reader == futility`, no cut comes from that floor. Delta pruning is a heuristic, so none of this
   bounds the true chess score: hxg6# itself refutes the "optimistic bound". The guarantee is about
   reuse agreeing with recomputation. Across visits the corrected stand-pat can differ: correction
   history is per thread and keyed on the path (`cont_key`), capped at ±256 cp per visit by default, so
   up to 512 cp between two visits. A later visit with a higher
   stand-pat can still be cut inside a window as wide as that difference. D1 narrows the overclaim from
   "all the way to stand-pat" to that drift. The qsearch stand-pat cutoff store already has the same
   property, so this follows existing practice and is not closed here.
4. In check, promotions and `!material_bounds_hold` nodes behave exactly as before. None of them reaches
   the delta-prune branch.

## Validation

Engine tier: `Validate-PrePR.ps1` runs build, extended tests, tactical suite and self-play.

- **Invariant 2, unit test.** WAC-004's post-Kxh7 position (`r1bq2r1/pp3pbk/2p1p1p1/7P/3P4/2PB1N2/PP3PPR/2KR4 w - - 0 2`).
  Its only captures are hxg6# and Bxg6+, both taking a pawn (python-chess confirmed), so with
  `bound = stand_pat + pawn value + margin` (computed in the test; `pruning_threshold_alpha()` returns
  bound + 1 and is not reused), a null window at `alpha1 = bound + 300` prunes both. On a fresh fixture assert
  zero searched quiescence edges, a result of exactly `bound + 1`, and a `QUIESCENCE`/UPPER entry at
  the requested budget holding `bound + 1`. Checking value and store separately catches a fix that
  returns `alpha1`, or one that floors the return but not the store. Today it returns `stand_pat`.
- **Invariant 3 and #1138, unit test.** In the same fixture, so the same TT, run the `alpha1` visit and then
  a null window at `alpha2 = bound`, the boundary where the revisit would search hxg6#. Assert the
  revisit searches at least one new edge and fails high, returning `beta` (a null-window high is a
  cutoff, not the mate score). Today it cuts on the first visit's UPPER and returns `stand_pat`. A floor
  at plain `futility` would also cut here, so this case pins the `+ 1`.
- **Test premise.** Both tests call the fixture's `set_correction_history_qsearch(false)`, so the
  stand-pat the search reads is `fix.evaluate()`.
- **Falsification.** Revert D1 and watch both tests fail. Then floor at plain `futility` and watch the
  boundary test fail. Restore.
- **Invariant 1.** By construction (above), and the first test asserts the result stays `≤ alpha1`.
  `Compare-SearchEquivalence.ps1` is not a gate: trees are expected to differ through the TT.
- **Invariant 4.** The existing `[qsearch]` cases (scaled-class, boundary, in-check evasion) pass unchanged.
- **D4 and the GCC assumption.** WSL Ubuntu-26.04 GCC Release, WAC-004 at depth 5 with 4 threads, 100
  fresh-process runs each on the merge base and on the change. D4 restores depth 5 only if the base
  misses (the issue reported about 6 in 10, not re-verified) and the change passes 100/100. Then 200
  runs of the change on Windows clang-cl at depth 3 (the base rate, 3/200, is the spike's), expecting
  0. A residual miss is reported on #1138 as unexplained and keeps WAC-004 at 7. It is not attributed
  to stand-pat drift: the spike's logging cannot recover the correction difference, and logging moved
  the miss rate from 3/200 to 152/300. Building a diagnostic that could is out of proportion here.
- **Speed.** `Compare-WallClock.ps1 -Baseline <merge-base exe> -Candidate <exe>` at defaults (~6–9 min
  quiet). It accepts different trees and exports paired node counts. `Compare-Bench.ps1` cannot be used,
  because it rejects any node or best-move difference. Node growth means summed candidate nodes over
  summed baseline nodes on the same positions. No aggregate nps conclusion is drawn across different
  trees. Nodes are expected to rise. Part of that is the floor loosening entries
  for moves a lower-alpha visit would SEE-prune anyway (delta runs before SEE). Avoiding it would cost
  a SEE call per pruned move, so it is accepted. A node rise above ~3% undercuts the neutral prior and
  is reported with the lab request.
- **Strength.** The D5 Full run.

## Cost

- **Size:** under 50 engine lines plus about 60 test lines. Files: `AIPerplex.cpp`, `QuiescenceTests.cpp`,
  `Tests/tactical_test_cases.json`, `Docs/EngineContracts.md`, `Docs/Changelog.md`.
- **Blast radius:** Engine tier. Fixed-depth trees change at every thread count. No gate, skill or script changes.
- **Review:** one code review plus `search-reviewer`.
- **Measurement:** WSL GCC build and 200 runs (~20 min), 200 Windows runs (~1 min), `Compare-WallClock`
  (~6–9 min quiet), and one Full lab run (1–4 h, 18 of 20 CI slots), the owner's call.
- **Optional part:** D4 (one JSON line plus the WSL runs, ~20 min). Dropping it keeps WAC-004 at
  depth 7, which leaves the Nightly blind to a regression of D1, and its description still has to be corrected.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1/D2: why a pruned move floors `best_value`, and why the return changes too | source comment at the delta-prune branch |
| D3: why SEE-pruned moves need no floor | the same comment, one sentence |
| Invariants 2–3 as a contract, including the `+ 1` and the stand-pat drift residue | `Docs/EngineContracts.md` → Search internals, beside the razoring bullet |
| #1138 mechanism and the fix | `Docs/Changelog.md` entry |
| D4: depth 5 rationale | WAC-004's `description` in `Tests/tactical_test_cases.json` |
| Lab verdict as reported, and whether the D5 veto applied | `Measurements/` ledger plus a Changelog headline |
