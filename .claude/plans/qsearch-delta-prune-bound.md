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

- **D1/D2, the `+ 1` floor.** Is flooring at `futility + 1` exactly the line where a revisit would
  prune the move itself (Invariant 3)? Does raising the *returned* value keep each `quiescence()` call's
  own result unchanged (Invariant 1), given the downstream `pvs()` effects listed under Assumptions?
- **D3, SEE-pruned moves stay as they are.** The argument rests on SEE pruning being window-independent.
  Challenge it if a qsearch entry can be read under a different SEE outcome.
- **D5, a non-regression ship rule for a correctness fix.** It departs from the lab's [0, 3] rule
  and needs the owner's approval before dispatch.

## Scope

**This change will:**

- In `quiescence()`'s delta-prune branch, raise `best_value` to `futility + 1`, one above the pruned
  move's optimistic bound, before `continue` (D1). That value is both returned and stored (D2).
- Add two `[search][qsearch]` tests in `StratChessTests/QuiescenceTests.cpp`: the bound contract and the
  cross-window reuse that #1138 hit, single-threaded and deterministic.
- Return WAC-004 to depth 5 and correct its description (D4).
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
const int futility = stand_pat + MoveHelper::DeltaGain(move, ...) + tuning_.delta_pruning_margin;
if (material_bounds_hold && !MoveHelper::IsPromote(move) && futility < alpha) {
    best_value = std::max(best_value, futility + 1);
    continue;
}
```

The pruning test itself is unchanged: the same sum, the same comparison, the same guards. The sum is
hoisted into a named local, so the only added per-move work is one `max` on a pruned move.

**Why `+ 1`.** The move is pruned exactly when `futility < alpha`, i.e. `alpha ≥ futility + 1`. The
entry floored at `futility + 1` cuts a revisit (UPPER, `value <= alpha`) exactly when that revisit's
alpha is at least `futility + 1`, so exactly when the revisit would prune the move itself: the cache
agrees with a recomputation. A floor at `futility` would also cut the revisit at `alpha == futility`,
which searches the move. "Futility is optimistic" does not cover that case, because a capture that
gives check leaves a child that cannot stand pat. hxg6# is such a move. `futility + 1 <= alpha` holds
whenever the branch fires, so the node still fails low.

Rejected: **floor at `futility`** (the usual qsearch futility form). It is off by one at exactly
#1138's kind of move, as above.

Rejected:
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
for exactly this defect, at its pre-#1137 depth. Rejected: keeping depth 7 with an edited description.
That would leave the Nightly 4-thread run unable to see a regression of D1.

### D5: Ship gate is a Full lab run, read as non-regression

This changes fixed-depth trees, so it goes through `batch=full`. The lab's ship rule, quoted as it
stands: "A change ships on a Full run, or on a Max batch at Elo − err > 0. … H1 stops the run, and the
change passes. H0 stops the run, and the change does not pass. A run with no decision after wave 4 passes
only if Elo − err > 0 on all 26,568 games."

This is a soundness fix with an expected |Δ| < 3, and on [0, 3] a true effect near 0 stops at H0 about
95% of the time. So the **keep/delete rule**, fixed before dispatch:
- **Ship** on the lab's pass (H1, or Elo − err > 0 at the cap). Also ship on H0 or a failed cap if the
  reported Elo + err ≥ 0 over the games played, i.e. no measured regression.
- **Park** (the PR stays a draft, the result goes on #1138) only when Elo + err < 0.

Rejected: the plain [0, 3] rule. It would park a correct fix for not gaining strength and leave the
Nightly 4-thread check depending on depth 7 to hide the defect. Launching the run is the owner's call.

## Assumptions I cannot verify from the code

- **The fix does not regress strength.** Within one `quiescence()` call nothing but the fail-low
  magnitude changes (Invariant 1). Downstream it does: a raised qsearch fail-low becomes a smaller
  fail-soft LOWER in a depth-1 `pvs()` parent or a null-move parent, stored as MAIN. That magnitude moves
  `singular_beta`, the reverse-futility TT refinement, `probcut_tt_skips()` and the correction-history
  residual, which feeds back into qsearch stand-pat. Razoring (fail-hard), the ProbCut pre-check (its
  own window) and aspiration (re-centred) do not change. qsearch fails hard on a high, so D2 never
  reaches a parent qsearch. The search-reviewer's prior is direction uncertain, |Δ| < 3. Settled by the
  D5 Full run, not done.
- **The GCC 4-thread flips at depths 5–6 are this mechanism.** The spike ran on Windows clang-cl only.
  Settled by the WSL GCC before/after runs in Validation, not done.
- **`UCI_LimitStrength` levels need no recalibration.** Levels search to a fixed depth, so their trees
  change too, and they were recalibrated in #1133. The effect should follow full strength (|Δ| < 3),
  well inside the ladder's ±50 calibration precision. Not verified. It would be settled by re-running the #1133 calibration, which is not planned unless the
  Full run moves Elo by more than its error.

## Invariants

1. **Within one `quiescence()` call, the moves searched, their windows and the call's classification
   (fail low, in window, fail high) are unchanged.** `alpha` is never raised by a pruned move. `best_value`
   rises only to `futility + 1 <= alpha`. When stand-pat had already raised alpha, `futility + 1 <= alpha = stand_pat`,
   so `best_value` does not move. Only the fail-soft magnitude of a fail-low result, its TT entry and
   its stored `best_move` change. A searched move scoring at or below the floor no longer becomes
   `best_move`. That is harmless: quiescence never reads `best_move`, and `pvs()` reads it only from MAIN entries.
2. **An all-pruned or partly-pruned fail-low claims no less than `futility + 1` of its best pruned
   move**, both in the returned value and in the stored UPPER.
3. **At the same stand-pat, a pruned fail-low entry cuts a later visit only if that visit would prune
   the move itself** (D1, "Why `+ 1`"). Across visits the corrected stand-pat can differ: correction
   history is per thread and keyed on the path (`cont_key`), capped at ±256 cp. A later visit with a higher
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
  bound + 1 and is not reused), a null window at `alpha1 = bound + 300` prunes both. Assert the result
  is `≥ bound + 1` and `≤ alpha1`. Today it returns `stand_pat`.
- **Invariant 3 and #1138, unit test.** In the same fixture, so the same TT, run the `alpha1` visit and then
  a null window at `alpha2 = bound`, the boundary where the revisit would search hxg6#. Assert the
  result is `> alpha2` (the mate is found). Today it cuts on the first visit's UPPER and returns
  `stand_pat`. A floor at plain `futility` would also cut here, so this case pins the `+ 1`.
- **Test premise.** Both tests switch quiescence correction off in the fixture (a setter beside
  `set_delta_pruning_margin()` if none exists), so the stand-pat the search reads is `fix.evaluate()`.
- **Falsification.** Revert D1 and watch both tests fail. Then floor at plain `futility` and watch the
  boundary test fail. Restore.
- **Invariant 1.** By construction (above), and the first test asserts the result stays `≤ alpha1`.
  `Compare-SearchEquivalence.ps1` is not a gate: trees are expected to differ through the TT.
- **Invariant 4.** The existing `[qsearch]` cases (scaled-class, boundary, in-check evasion) pass unchanged.
- **D4 and the GCC assumption.** WSL Ubuntu-26.04 GCC Release, WAC-004 at depth 5 with 4 threads, 100
  fresh-process runs on the merge base and on the change. Expected: misses on the base (the issue saw
  about 6 in 10), 0 on the change. Then the same on Windows clang-cl, 200 runs at depth 3 (the spike's
  stock rate was 3/200), expecting 0. A residual miss is either stand-pat drift (Invariant 3) or a wrong
  mechanism. It is classified by re-running with the spike's logging (main's first qsearch at the
  post-Kxh7 key: a TT cut whose stored value is within the correction difference counts as drift), not
  dismissed.
- **Speed.** `Compare-Bench.ps1` against the merge base. nps should not move: the added work is one
  `max` per pruned move. Bench nodes are expected to rise. Part of that is the floor loosening entries
  for moves a lower-alpha visit would SEE-prune anyway (delta runs before SEE). Avoiding it would cost
  a SEE call per pruned move, so it is accepted. A node rise above ~3% undercuts the neutral prior and
  is reported with the lab request.
- **Strength.** The D5 Full run.

## Cost

- **Size:** under 50 engine lines plus about 60 test lines. Files: `AIPerplex.cpp`, `QuiescenceTests.cpp`,
  `Tests/tactical_test_cases.json`, `Docs/EngineContracts.md`, `Docs/Changelog.md`.
- **Blast radius:** Engine tier. Fixed-depth trees change at every thread count. No gate, skill or script changes.
- **Review:** one code review plus `search-reviewer`.
- **Measurement:** WSL GCC build and 200 runs (~20 min), Windows runs (~1 min), `Compare-Bench` (~5 min
  quiet), and one Full lab run (1–4 h, 18 of 20 CI slots), the owner's call.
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
| Lab verdict and the D5 non-regression rule applied | `Measurements/` ledger plus a Changelog headline |
