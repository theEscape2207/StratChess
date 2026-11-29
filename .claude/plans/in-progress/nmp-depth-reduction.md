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
  true zugzwang can already be mis-scored at R = 3 and the material guard stays as it is, though a
  changed horizon can change which individual cutoffs occur.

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
- Carry a result over to a later search context: slice 3's eval-dependent reduction, or a separate
  static-eval eligibility gate, changes which attempts run, so the best divisor may shift and this
  arm would need re-measuring.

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

With the cap of 3:

| depth | 3 | 4–5 | 6–7 | 8–11 | 12–17 | 18+ |
|---|---|---|---|---|---|---|
| R now | 3 | 3 | 3 | 3 | 3 | 3 |
| R at /4 | 3 | 4 | 4 | 5 | 6 | 6 |
| R at /6 | 3 | 3 | 4 | 4 | 5 | 6 |
| child depth now | −1 | 0–1 | 2–3 | 4–7 | d − 4 | d − 4 |
| child depth at /4 | −1 | −1–0 | 1–2 | 2–5 | d − 7 | d − 7 |

A fixed R takes a fixed number of plies, so at depth 16 the pass's child (`d − 4`) costs nearly the
whole remaining depth. Slice 1 put about 81–88% of failed work at depth 6 and above. `/4` adds one
ply more than `/6` across 8–17, the bands holding most of that work, and also exercises the depth-5
hand-off (D3). That is the reason to try the stronger arm first. Rejected as the first arm: `/6`. It
is the smaller change at every depth below 18; that it is more likely to run to the SPRT cap
undecided is a hypothesis, not measured. `/6` needs no code, only a second lab run with a different
option value, if `/4` returns H0 or fails the cap fallback and the owner wants it.

### D3: Quiescence hand-off is unchanged in kind

The child is still `pvs(depth - 1 - R)`, and `pvs()` sends any `depth <= 0` to quiescence. At `/4`
the only depth whose child moves from main search to quiescence is 5 (child 1 → 0); depth 4 already
hands off (0 → −1). Depths 3 and below are untouched by any divisor ≥ 4. No clamp on the child depth
is needed: a negative depth reaches the same quiescence call as 0.

The new depth-5 cut is the kind depth 4 already takes: a fail-low of the opponent's quiescence search
on the null window. Its common path is stand-pat: with the child's beta at `−β + 1`, a stand-pat
above `−β` refutes the pass, so the cut usually means the evaluation already stands at β and no capture
or promotion the quiescence search keeps refutes the pass. Quiescence may also return a TT bound or
prune captures, so this is the common path, not a guarantee. It sees no quiet threat.

### D4: Narrow `null_move_reduction`'s domain to `[1, MAX_PLY]`

`base + 3` overflows `int` for a JSON-configured base near `INT_MAX`, which the current domain
accepts. Any `R >= depth` already hands the child to quiescence and `resolve_limits()` clamps depth
below `MAX_PLY`, so values above `MAX_PLY` buy nothing. Rejected: keeping the old domain and saturating
`base + term` at `INT_MAX` in the helper (Codex review, finding 1). It preserves acceptance of a JSON base
above 256, which no config in the tree or in `StratChessSupport` sets (all set 3) and which searches
exactly as 256 does; the schema should state the domain rather than the helper hide it. The new field's domain is `[0, MAX_PLY]` for the same reason.
The domain test loop moves `null_move_reduction` to its own bounds.

### D5: Ship rule

Lab: Full `sprt=true` run, `Threads=1`, of matched arms on one binary (`measure-strength` → strength
lab → The ship rule): `candidate_uci_options=NullMoveDepthDivisor=4`, no reference option (the reference
arm is the default; `Docs/CI.md` warns on a value equal to it), and `reference_ref` set to the
dispatched candidate SHA, so a pre-merge branch is not compared against its merge base. Before using
the verdict, `comparison.md` must show the same revision on both arms and the divisor at 4 and 0. An
invalid or discarded run leaves D5 pending.

H1, or no decision with Elo − err > 0 on the full 26,568 games: a follow-up PR flips the default to 4
and the field stays as the runtime kill switch. H0 or a failed fallback: a follow-up PR deletes the
field, helper and constant (D4's narrowing stays, it is independent). After merge this plan moves to
`.claude/plans/in-progress/` until that follow-up.

## Assumptions I cannot verify from the code

- **The extra cutoffs are mostly sound.** Not verifiable from the code or from any cutoff rate: a
  shallower child finds fewer quiet refutations, so some extra cutoffs are false, and the observed rate
  can move either way because the visited nodes change too. The flag-on profile is mechanism only; the
  lab settles whether it pays.
- **Tactical loss is small enough to be repaid.** Not verifiable before the lab. The flag-on checks
  below run at fixed depth, where the flag gets none of the depth it buys in a game, so a pass is
  conservative; they catch a gross quiet-threat miss only.
- **The lab's `candidate_uci_options` reaches the engine.** Settled by inspection in the Codex review:
  the workflow validates the option against the staged engine's response and the shard forwards it to
  fastchess. D5's `comparison.md` check confirms it per run.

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
- Flag on, from a temporary build with the default set to 4 (never committed): the `[tactical]`
  fast tier and the `[tactical_full]` suite pass. The fast suite's root depth 4 never reaches the term,
  so this is a smoke check only.
- Quiet-threat probe, flag on and off, through UCI on the profile build: three positions whose best
  move is a quiet move or a quiet defence (Stockfish 19 agreeing), `go depth 12`, comparing best move
  and score. The profile build's `nullmove tried` count shows the attempts were reached. Recorded in
  the PR body; a loss there is reported, not a gate.
- Mechanism, on the profile build at depth 16 over the eight bench positions, each arm: total nodes,
  `nullmove` tried, cutoffs, failed and `failnodes` (absolute and as a share of main plus quiescence
  nodes), for all eight and for the six non-endgames separately. Recorded in the PR body and the
  `Docs/Changelog.md` entry; not a gate.
- No Elo match in this slice; D5's lab run is the gate and the owner's to schedule.

## Cost

- **Size:** 50–200 lines, about 6 files (`SearchTuning.def`, `AIPerplex.h/.cpp`, two test files,
  `Docs/Changelog.md`).
- **Blast radius:** search tier, default off. No gate, skill or script changes.
- **Review:** search-reviewer plus the standard code review.
- **Lab, later:** one Full `sprt=true` run, about 1–4 h of CI at 18/20 slots.
- **The profile build** serves both the probe and the mechanism counters: one build plus about 15 min
  of runs.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1 formula, cap and kill switch; D3 quiescence hand-off | comment on `null_move_reduction()` and `kNullMoveDepthReductionMax` in `AIPerplex.h` |
| D2 candidate and its R by depth, D5 ship outcome | `SearchTuning.def` comment on `null_move_depth_divisor` (candidate); R by depth in the `[nullmove]` test rows; `Docs/Changelog.md`; the PR body (lab command) |
| D4 domain narrowing | `SearchTuning.def` comment on `null_move_reduction`; `Docs/Changelog.md` → Changed |
| Flag-on mechanism numbers | `Docs/Changelog.md` entry; full table in the PR body |
| Quiet-threat probe | PR body |
| The plan itself | stays in `.claude/plans/in-progress/` until the lab and the ship-or-delete follow-up; copied to `DesignRecords\1012 - nmp-depth-reduction.md` |

**Changed during implementation (minor, inside Scope):**

- Validation's separate bench node totals are the profile run's node totals: the same eight
  positions at depth 16, read from `Compare-SearchProfile.ps1` on two profile builds, the second
  with the default temporarily set to 4 (never committed).
- The quiet-threat probe found one fixed-depth miss: in
  `r2qk2r/pb1p1ppp/1p2pn2/n1p5/1bPP4/PQN1PN2/1P2BPPP/R1B1K2R w KQkq - 1 9` divisor 4 plays Qa4
  (Stockfish −188) instead of Qc2 (−80) at depths 10–14 and finds Qc2 from depth 15; divisor 0 finds
  it at depth 10. Divisor 4 keeps Qa4 through about 1M nodes and finds Qc2 at 2.4M, against 62k for
  divisor 0, so the miss holds at equal nodes, not only at fixed depth (diff review). Reported, not a
  gate, as Validation states.
