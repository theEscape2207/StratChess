# Depth-dependent null-move reduction — Design

**Issue:** #1012 (slice 2 of 3), under the selectivity umbrella #1010

## Goal

Null-move pruning searches every attempt at a fixed `R = 3` (`SearchTuning::null_move_reduction`), so
the pass's child costs the same fraction of the remaining depth at depth 16 as at depth 4. The
slice 1 diagnostic (2026-11-29 comment on #1012, `origin/main` `14632cf9`) found failed attempts hold
24.6% of non-endgame nodes at depth 16 on the eight bench positions, 80–88% of that work at node
depth 6 and above, with a cutoff rate flat at about 33–37% across depth bands. A reduction that grows
with depth makes deep attempts, failed and successful, cheaper. This slice adds one bounded
depth term behind a default-off option so the strength lab can decide whether it pays.

## Review focus

- **D2, the candidate value.** `depth / 4` capped at +3 is more aggressive than the measured band
  needs: it also reaches depths 4–5 and turns a depth-5 attempt's depth-1 verification into a
  quiescence call. Is that the right first arm, against `depth / 6`?
- **The unverified tactical cost** (Assumptions): missed quiet threats. A shallower null child gives
  the opponent fewer plies to find a quiet refutation of the pass, so some extra cutoffs are false. A
  true zugzwang is already mis-scored at R = 3 and a larger R does not widen that gap.

## Scope

**This change will:**

- Add `SearchTuning::null_move_depth_divisor` (UCI `NullMoveDepthDivisor`, default 0 = off).
- Compute R through one pure helper, `null_move_reduction()`, used at the single null-move call site.
- Narrow `null_move_reduction`'s domain from `[1, INT_MAX]` to `[1, MAX_PLY]` (D4).
- Prove the default build search-identical, and record flag-on mechanism evidence.

**This change will not:**

- Change eligibility or any guard in `should_try_null_move()`: disabled flag, exclusion frame, PV,
  in check, `null_move_min_depth`, mate-range beta, consecutive null, zugzwang (two non-pawn pieces).
- Add an eval-dependent term or a static-eval-versus-beta gate (slice 3, a separate experiment).
- Add a null-move verification search, or change what the cutoff stores or returns.
- Change the default `R = 3` or `null_move_min_depth = 3`.
- Run the lab. The owner schedules it, after the #1011 run.
- Carry a result over to a later eval ≥ β gate (slice 3): that gate removes many failed attempts
  outright, so the best divisor may shift and the arm would need re-measuring.

## Decisions

### D1: Formula — `R = null_move_reduction + min(depth / divisor, kNullMoveDepthReductionMax)`

Integer division on the node's depth after IIR (the same `depth` the child is searched from), a
cap of 3 as a constant in `AIPerplex.h` beside the LMP constants, and `divisor == 0` returning the
base unchanged. The helper is a free inline function beside `lmr_reduction()`:
`int null_move_reduction(int depth, int base, int depth_divisor) noexcept`, pure, so the bound is
asserted on it directly.

Rejected: a fractional linear form like Stockfish's `(c0 + c1 * depth) / 256`. UCI spins are
integers, it needs two fields to express what one divisor does, and the lab tests one arm.
Rejected: the cap as a tuning field. Only the divisor is under test now; a second field would be for
a later arm, and changing a constant is a one-line rebuild.

The cap is what makes the term bounded: R never exceeds base + 3, so at the default base the child
is searched at `depth - 7` at worst. `divisor == 0` as the kill switch follows
`lmr_history_divisor`; no separate Boolean.

### D2: The lab candidate is `NullMoveDepthDivisor=4`

`3 + depth / 4` is a common depth term in engines of this strength before an eval term is added. With
the cap of 3 it gives:

| depth | 3 | 4–5 | 6–7 | 8–11 | 12+ |
|---|---|---|---|---|---|
| R now | 3 | 3 | 3 | 3 | 3 |
| R at /4 | 3 | 4 | 4 | 5 | 6 |
| child depth now | −1 | 0–1 | 2–3 | 4–7 | d − 4 |
| child depth at /4 | −1 | −1–0 | 1–2 | 2–5 | d − 7 |

Rejected as the first arm: `/6` (R 4 at depths 6–11, 5 at 12–17, 6 from 18). It targets the measured
band exactly but reaches the cap only at depth 18, so at lab depths it is about half the change, and
an arm that small risks running to the SPRT cap undecided. `/6` needs no code, only a second lab
run with a different option value, if `/4` fails H0 and the owner wants it.

### D3: Quiescence hand-off is unchanged in kind

The child is still `pvs(depth - 1 - R)`, and `pvs()` sends any `depth <= 0` to quiescence. At `/4`
the only depth whose child moves from main search to quiescence is 5 (child 1 → 0); depth 4 already
hands off (0 → −1). Depths 3 and below are untouched by any divisor ≥ 4. No clamp on the child depth
is needed: a negative depth reaches the same quiescence call as 0.

### D4: Narrow `null_move_reduction`'s domain to `[1, MAX_PLY]`

`base + 3` overflows `int` for a JSON-configured base near `INT_MAX`, which the current domain
accepts. Any `R >= depth` already hands the child to quiescence and `resolve_limits()` clamps depth
below `MAX_PLY`, so values above `MAX_PLY` buy nothing. Rejected: clamping inside the helper, which
hides a domain the schema can state. The new field's domain is `[0, MAX_PLY]` for the same reason.
The domain test loop moves `null_move_reduction` to its own bounds.

### D5: Ship rule

Lab: Full `sprt=true` run of matched arms on one binary, `candidate_uci_options=NullMoveDepthDivisor=4`
and no reference option (the reference arm is the default; `Docs/CI.md` warns on a value equal to it),
`Threads=1` (`measure-strength` → strength lab → The ship rule). H1, or no decision with
Elo − err > 0 on the full 26,568 games: a follow-up PR flips the default to 4 and the field stays as the
runtime kill switch. H0 or a failed fallback: a follow-up PR deletes the field, helper and constant
(D4's narrowing stays, it is independent). After merge this plan moves to
`.claude/plans/in-progress/` until that follow-up.

## Assumptions I cannot verify from the code

- **The extra cutoffs are mostly sound.** A shallower child finds fewer refutations, so the cutoff rate
  is expected to rise above slice 1's 33–37%; a rise is not good news on its own, since part of it is
  quiet threats beyond the child's horizon (`d − 7` from depth 12). Depth 5's new quiescence hand-off
  is the same prune depth 4 already gets: with the opponent to move on a null window, stand-pat fails
  high unless eval ≥ β, so the cut means "eval ≥ β and no capture refutes the pass". The flag-on
  profile reads as nodes down by X at cutoff rate Y, mechanism only; the lab settles whether it pays.
- **Tactical loss is small enough to be repaid.** Not verifiable before the lab. The flag-on tactical
  run below is at fixed depth, where the flag gets none of the depth it buys in a game, so a pass is
  conservative; it catches a gross quiet-threat miss only.
- **The lab's `candidate_uci_options` reaches the engine.** `Docs/CI.md`: `build` checks each option
  against the engine's advertised table; an integer spin in `[0, MAX_PLY]` qualifies. Not exercised
  by this slice.

## Invariants

- At `NullMoveDepthDivisor=0` the search is node-identical to `origin/main`.
- R lies in `[base, base + 3]` for every depth and divisor, and equals base when the divisor is 0.
- Every `should_try_null_move()` guard and the cutoff's store and return are unchanged.
- No write moves above the abort guard after the null child (EngineContracts tripwire).

## Validation

Tier: search change, default off.

- Unit (`[nullmove]`, SearchTuningTests): the helper against an independent restatement over depths
  1..MAX_PLY−1 and divisors 0..MAX_PLY, including the bound and `divisor 0 → base`; the D2 table rows
  as literal checks; the new field's default, domain edges over JSON and UCI, and its option line;
  `null_move_reduction`'s new upper edge.
- `Compare-SearchEquivalence.ps1 -After <exe>` against the merge base: IDENTICAL.
- `Compare-Bench` default build against the merge base: no slowdown (one extra branch per null
  attempt, not per node).
- Flag on, from a temporary build with the default set to 4 (never committed): the fast tier tagged
  `[tactical]` and the `[tactical_full]` suite pass; bench node totals and the profile build's
  `nullmove` counters at depth 16 on the eight bench positions, against the same counters at 0. Mechanism
  evidence only, recorded in the PR body.
- No Elo match in this slice; D5's lab run is the gate and the owner's to schedule.

## Cost

- **Size:** 50–200 lines, about 6 files (`SearchTuning.def`, `AIPerplex.h/.cpp`, two test files,
  `Docs/Changelog.md`).
- **Blast radius:** search tier, default off. No gate, skill or script changes.
- **Review:** search-reviewer plus the standard code review.
- **Lab, later:** one Full `sprt=true` run, about 1–4 h of CI at 18/20 slots.
- **Optional, the flag-on profile counters:** about 15 min with a profile build; shows whether the
  failnodes share actually drops. Drop it and the PR carries bench node totals only.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1 formula, cap and kill switch | comment on `null_move_reduction()` in `AIPerplex.h` |
| D2 candidate and its child-depth table, D5 ship rule | `SearchTuning.def` comment on the field; the PR body |
| D3 quiescence hand-off | comment on `null_move_reduction()` |
| D4 domain narrowing | `SearchTuning.def` comment |
| Flag-on mechanism numbers | PR body and `Docs/Changelog.md` entry |
| The plan itself | `DesignRecords\1012 - nmp-depth-reduction.md`; moves to `in-progress/` at merge |
