# Null-move static-eval gate — Design

**Issue:** #1031, under the selectivity umbrella #1010 (refs #1012, #1027)

## Goal

`should_try_null_move()` reads no evaluation: it passes at any non-PV, not-in-check node at depth 3
or more with a non-mate beta, two non-pawn pieces and no null move just before it. A node standing
well below beta still pays for a null-move search at `depth - 1 - R` that the opponent almost always
refutes. With `NullMoveDepthDivisor=4` on `main`, failed attempts still hold 10.7% of non-endgame
nodes at depth 16 on the eight bench positions (PR #1022). Requiring the node's static eval to reach
beta before passing removes the attempts least likely to cut before they cost anything. This slice
adds that gate behind a default-off option so the strength lab can decide whether it pays.

## Review focus

- **D1, corrected eval.** The gate reads `pruning_eval()`, the correction-history eval reverse and
  frontier futility read, not the raw `node_eval()` #1012's triage proposed. Is the corrected eval
  the right input, and does reading it here create a feedback path through correction history?
- **The risk that decides whether it pays** (Assumptions): cutoffs the pass found from below beta
  are lost, and those nodes now search every move. The question is whether the saved failed work
  outweighs them.

## Scope

**This change will:**

- Add `SearchTuning::null_move_eval_gate_enabled` (UCI check `NullMoveEvalGate`, default false).
- Add one predicate, `AIPerplex::null_move_eval_gate_passes(int eval, int beta) const`, combined at
  the single null-move call site in `pvs()` after `should_try_null_move()` (D3).
- Prove the default build search-identical, and record flag-on mechanism evidence.

**This change will not:**

- Change any `should_try_null_move()` guard: enabled flag, exclusion frame, PV, in check,
  `null_move_min_depth`, mate-range beta, consecutive null, zugzwang (two non-pawn pieces).
- Change R, the null child's window, or what the cutoff stores or returns.
- Add a margin, a TT-value refinement of the gated eval, or an eval-dependent R (#1012's next slice).
- Add a null-move consumer to the search profile's correction-read counters
  (`CorrectionStats::Consumer`); the `nullmove` line already measures the mechanism.
- Run the lab. The owner schedules it.

## Decisions

### D1: The gate reads the corrected eval, `pruning_eval()`

Correction history is on by default (#1011, +58.55 in the lab), and its corrected eval is what reverse
futility, frontier futility and quiescence's stand-pat already compare. A gate on the same node reading
a different number would let reverse futility and null move disagree about where the node stands. With
`CorrectionHistory=false`, `pruning_eval()` is `node_eval()`, so the gate needs no branch of its own.

Rejected: the raw `node_eval()`. #1012's triage (2026-11-29) proposed it to keep #1011's effect out of
the measurement while #1011 was unmeasured; #1011 has since shipped, so raw would now be the departure
needing a reason (#1027).

The gate only reads the corrected eval; it adds no correction-history write. Correction history learns
from a frame's final search result. A gated frame's result now comes from its move loop instead of a
null-move cutoff, but the null-move cutoff already returns before the update, so the gate changes
which frames teach, not how.

### D2: No margin: `eval >= beta` exactly, as a Boolean option

`>=` matches the cutoff's own test (`null_score >= beta`): a node whose eval already reaches beta is
the one a pass is expected to hold. One arm first; a margin, depth-scaled or not, is a later arm with
its own field.

Rejected: an integer margin field with an "off" sentinel. Margin 0 is itself the arm, so off would
need a sentinel value, and the lab tests one arm. Rejected for this arm: raising the gated eval with
a TT LOWER or EXACT value, as `ReverseFutilityTtRefine` does for reverse futility. It passes more
attempts, mixes a second variable into the measurement, and can come later as its own option.

### D3: A separate predicate at the call site, after `should_try_null_move()`

```cpp
if (should_try_null_move(td, depth, beta, ply, is_pv_node, in_check, zugzwang_safe) &&
    null_move_eval_gate_passes(pruning_eval(), beta)) {
```

`null_move_eval_gate_passes()` returns true when the option is off, else `eval >= beta`. The `&&`
short-circuit reads `pruning_eval()` only at a node every existing guard has passed, so a node that
fails a guard pays nothing, and with the option off the eval is never read: the default search is
untouched.

Rejected: an `int eval` parameter on `should_try_null_move()`. The call site would then compute the
eval before the guards run, at PV, shallow and consecutive-null nodes too. A correction lookup calls the
out-of-line `Board::GetBitBoards()`, and one such call per quiescence node measured about 2% nps
(PR #463). A callable parameter would make the member a template defined in the header for one
caller. The comment above the call, "centralises every guard", is updated to name the gate as the one
eval-reading condition outside it.

**The eval is already computed.** At default tuning, `pvs()` forces `node_eval()` at every frame
with correction history on, `CorrectionHistoryForceEval` on, not in check and not an exclusion frame
(`AIPerplex.cpp`, after `pruning_eval`'s definition). `should_try_null_move()` refuses in-check
nodes and singular exclusion frames, and a multi-PV root exclusion frame is a PV node it also refuses,
so every gated node already has its eval. The gate adds a correction-history lookup (one table read,
no `Evaluate()`) where reverse futility has not already cached it, that is at depth above
`ReverseFutilityMaxDepth` (3), plus a comparison. With either correction option off, the gate calls
`Evaluate()` lazily at gated nodes only, a cost confined to non-default configurations.

### D4: Ship rule

Lab: Full `sprt=true` run, `Threads=1`, matched arms on one binary (`measure-strength` → strength
lab → The ship rule): `candidate_uci_options=NullMoveEvalGate=true`, no reference option, and
`reference_ref` set to the dispatched candidate SHA. Before using the verdict, `comparison.md` must
show the same revision on both arms and the option true against false.

H1, or no decision with Elo − err > 0 on the full 26,568 games: a follow-up PR flips the default to
true and the field stays as the runtime kill switch. H0 or a failed fallback: a follow-up PR deletes
the field and the predicate. After merge this plan moves to `.claude/plans/in-progress/` until that
follow-up.

## Assumptions I cannot verify from the code

- **The lost cutoffs cost less than the saved failed work.** A gated node with eval below beta whose
  pass would have cut now searches every move. Not verifiable from the code; the flag-on profile shows
  the mechanism (attempts, failed share, total nodes) and the lab settles the Elo.
- **Quiet-threat exposure cannot grow at the gated node.** A refused pass is replaced by a full search,
  never by a cheaper one. The tree elsewhere still changes (TT contents, history), so individual
  results can move either way; the flag-on tactical suites catch a gross change only.
- **The lab's `candidate_uci_options` reaches the engine.** Settled for #1012's run, whose
  `comparison.md` showed both values; D4's check confirms it per run.

## Invariants

- At `NullMoveEvalGate=false` the search is node-identical to `origin/main`.
- With the gate on, no null move is tried at a node whose `pruning_eval()` is below beta; every other
  node is treated exactly as with it off.
- Every `should_try_null_move()` guard and the cutoff's R, store and return are unchanged.
- No write moves above the abort guard after the null child (EngineContracts tripwire).

## Validation

Tier: search change, default off.

- Unit (`[nullmove]`): the predicate with the option off returns true for any eval, and on returns
  true at `eval == beta` and false at `beta - 1`; a whole search's node count changes with the option
  (falsified by reverting the call site); a seeded correction that moves the eval across beta decides
  whether the null move is tried, showing the gate reads the corrected eval (falsified by passing
  `node_eval()`). `SearchTuningTests`: the field's default, JSON and UCI round trip, and its option
  line.
- `Compare-SearchEquivalence.ps1 -After <exe>` against the merge base: IDENTICAL.
- `Compare-Bench` default build against the merge base: no slowdown (one Boolean test per attempt).
- Flag on, from a temporary build with the default set to true (never committed): the `[tactical]`
  fast tier and the `[tactical_full]` suite pass.
- Mechanism, one profile build, `Compare-SearchProfile.ps1 -AfterUciOption NullMoveEvalGate=true` at
  depth 16 over the eight bench positions: total nodes, `nullmove` tried, cutoffs, failed and
  `failnodes` share, pooled and by endgame group. Recorded in the PR body and the `Docs/Changelog.md`
  entry; not a gate.
- No quiet-threat probe: the gate only replaces passes with full searches (Assumptions).
- No Elo match in this slice; D4's lab run is the gate and the owner's to schedule.

## Cost

- **Size:** under 100 lines, about 6 files (`SearchTuning.def`, `AIPerplex.h/.cpp`, two test files,
  `Docs/Changelog.md`).
- **Blast radius:** search tier, default off. No gate, skill or script changes.
- **Review:** search-reviewer plus the standard code review.
- **Lab, later:** one Full `sprt=true` run, about 1–4 h of CI at 18/20 slots.
- **Profile build and runs:** one build, about 15 min for both arms.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1 corrected eval; D3 placement and the free-eval argument | comment on `null_move_eval_gate_passes()` and at the call site in `pvs()` |
| D2 no margin, Boolean | `SearchTuning.def` comment on `null_move_eval_gate_enabled` |
| Flag-on mechanism numbers | `Docs/Changelog.md` entry; full table in the PR body |
| D4 lab command and ship rule | PR body; outcome later in `Measurements/ci-per-change.md` and the follow-up PR |
| The plan itself | `.claude/plans/in-progress/` until the ship-or-delete follow-up; copy in `DesignRecords\1031 - nmp-eval-gate.md` |
