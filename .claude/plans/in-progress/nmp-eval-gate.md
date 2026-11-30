# Null-move static-eval gate — Design

**Issue:** #1031, under the selectivity umbrella #1010 (refs #1012, #1027)

## Goal

`should_try_null_move()` reads no evaluation: it passes at any non-PV, not-in-check node at depth 3
or more with a non-mate beta, two non-pawn pieces and no null move just before it. A node standing
well below beta still pays for a null-move search at `depth - 1 - R` that the opponent almost always
refutes. PR #1022's profile, at `324a051` before correction history existed, put failed attempts at
10.7% of nodes in the six non-endgame bench positions at depth 16 with `NullMoveDepthDivisor=4`; this
change's own profile gives the reading on the current baseline. Requiring the node's static eval to
reach beta before passing removes the attempts least likely to cut before they cost anything. This
slice adds that gate behind a default-off option so the strength lab can decide whether it pays.

## Review focus

- **D1, the corrected eval, read without caching.** Is the corrected eval the right input, and does
  the uncached read keep correction history's update exactly as it is with the gate off?
- **The risk that decides whether it pays** (Assumptions): the null-move cutoffs from below beta that
  the gate gives up, against the failed-attempt work it saves.

## Scope

**This change will:**

- Add `SearchTuning::null_move_eval_gate_enabled` (UCI check `NullMoveEvalGate`, default false).
- Gate the single null-move call site in `pvs()` after `should_try_null_move()` (D3).
- List the gate among the corrected eval's readers in `Docs/EngineContracts.md`.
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

### D1: The gate reads the corrected eval, without caching it

Correction history is on by default (#1011), and its corrected eval is what reverse futility,
frontier futility and quiescence's stand-pat already compare. A gate on the same node reading a
different number would let reverse futility and null move disagree about where the node stands. #1011's
+58.55 was a bundle (correction history, corrected stand-pat, forced eval, grain 8); it supports
reading the shipped configuration's eval, not a measured value of the corrected eval at this gate.

Rejected: the raw `node_eval()`. #1012's triage proposed it to keep #1011's effect out of the
measurement while #1011 was unmeasured; #1011 has since shipped, so raw would now be the departure
needing a reason (#1027).

The read, `gate_eval`, a frame-local lambda beside `pruning_eval()`:

- correction history off: `node_eval()`, as `pruning_eval()` returns;
- on, with the frame's corrected eval already cached (reverse futility at depth 3): that value;
- on, otherwise: `corrected_static_eval(td, node_eval())`, not stored in the cache.

**Why uncached.** At depth 4 or more nothing reads `pruning_eval()` before the move loop today: the
first read is the correction-history update after the loop, so the update uses the value computed on
the restored board after descendants with the same pawns have updated the slot (#1011 D2). Filling the
cache at the gate would move that read before the loop at every gate-eligible frame and change how
each one teaches correction history, a second variable credited to the gate (domain review, finding 1).
Rejected: accepting the earlier cache as part of the arm. The pre-loop value may be the better update
target, but that is its own experiment.

The gate adds no correction-history write, and the update keeps its rule and its timing. A refused
frame's result now comes from its move loop instead of a null-move cutoff, which returns before the
update; and different descendants can leave different slot contents for the rule to read.

### D2: No margin: `eval >= beta` exactly, as a Boolean option

`>=` matches the cutoff's own test (`null_score >= beta`): a node whose eval already reaches beta is
the one a pass is expected to hold. One arm first; a margin, depth-scaled or not, is a later arm with
its own field.

Rejected: an integer margin field with an "off" sentinel. Margin 0 is itself the arm, so off would
need a sentinel value, and the lab tests one arm. Rejected for this arm: raising the gated eval with
a TT LOWER or EXACT value, as `ReverseFutilityTtRefine` does for reverse futility. It passes more
attempts, mixes a second variable into the measurement, and can come later as its own option.

### D3: The option is tested before the eval is read, at the call site

```cpp
if (should_try_null_move(td, depth, beta, ply, is_pv_node, in_check, zugzwang_safe) &&
    (!tuning_.null_move_eval_gate_enabled || gate_eval() >= beta)) {
```

The eval is read only at a node every existing guard has passed and only with the option on. With it
off, `gate_eval` never runs, so no correction lookup and no `Evaluate()` happens, and with forced eval
off a frame's `static_eval_known` stays as it is: the default search and every off configuration are
untouched. Rejected: a predicate taking the eval as an argument, `passes(gate_eval(), beta)`. C++
evaluates the argument before the call, so the eval would be read with the option off too (Codex
review, finding 1).

Rejected: an `int eval` parameter on `should_try_null_move()`. The eval would be read before the
guards run, at PV, shallow and consecutive-null nodes too, per-node hot-path work of the kind that
cost about 2% nps in PR #463's quiescence predicate. A callable parameter would make the member a
template defined in the header for one caller. The comment above the call, "centralises every guard",
is updated to name the gate as the one condition outside it.

**The eval is already computed.** At default tuning, `pvs()` forces `node_eval()` at every frame
with correction history on, `CorrectionHistoryForceEval` on, not in check and not an exclusion frame
(`AIPerplex.cpp`, after `pruning_eval`'s definition). `should_try_null_move()` refuses in-check
nodes and singular exclusion frames, and a multi-PV root exclusion frame is a PV node it also refuses,
so every gated node already has its eval. The gate adds a correction-history lookup (no `Evaluate()`)
where reverse futility has not cached one, that is above `ReverseFutilityMaxDepth` (3), plus a
comparison. Frames that go on to the move loop already pay one lookup at the update; the uncached read
adds a second there.

Non-default configurations, gate on: the raw eval may be unknown when the gate reads it (forced eval
off, TT miss, no earlier consumer). The gate's `Evaluate()` then marks it known, so with correction
history on the frame can teach correction history and stores the eval in the TT; with correction
history off nothing teaches, but the TT still stores the newly known eval. Accepted: these are
configurations the lab does not run.

### D4: Ship rule

The standing lab ship rule (`measure-strength` → strength lab → The ship rule), applied deliberately
where #1031's body says only "ship on H1". Full `sprt=true` run, `Threads=1`, `games=26568` (the
workflow defaults to 20,088), matched arms on one binary: `candidate_uci_options=NullMoveEvalGate=true`,
no reference option, and `reference_ref` set to the dispatched candidate SHA. Before using the verdict,
the preflight must be complete and `comparison.md` must show the same revision and playing conditions
on both arms, with `NullMoveEvalGate` the only resolved option difference.

H1, or no decision with Elo − err > 0 on the full 26,568 games: a follow-up PR flips the default to
true and the field stays as the runtime kill switch. H0 or a failed fallback: a follow-up PR deletes
the field and the gate. A discarded run, or one whose comparison does not match, gives neither and
leaves D4 pending. After merge this plan stays in `.claude/plans/in-progress/` until that follow-up.

## Assumptions I cannot verify from the code

- **The cutoffs given up cost less than the saved failed work.** At a refused frame the immediate
  null-move cutoff is gone and the ordinary selective search runs instead: it can still multi-cut,
  prune and reduce moves, and stop at the first real beta cutoff. Not verifiable from the code; the
  flag-on profile shows the mechanism and the lab settles the Elo.
- **No new tactical exposure.** The gate does not shorten any search the way #1012's depth term
  shortened the null child; a refused pass is replaced by the ordinary search of that frame. The tree
  elsewhere still changes (TT contents, history), so individual results can move either way; the
  flag-on tactical suites catch a gross change only.
- **The lab's `candidate_uci_options` reaches the engine.** Supported by inspection: the workflow
  validates the option against the staged engine's echo and forwards it to fastchess (Codex review);
  D4's comparison check confirms it per run.

## Invariants

- At `NullMoveEvalGate=false` the search is node-identical to `origin/main`, and no frame reads an
  eval it did not read before.
- With the gate on, no null move is tried at a node whose `gate_eval` is below beta; every node is
  otherwise treated as with it off, and the correction-history update reads its eval at the same point,
  after the move loop (D1).
- Every `should_try_null_move()` guard and the cutoff's R, store and return are unchanged.
- No write moves above the abort guard after the null child (EngineContracts tripwire).

## Validation

Tier: search change, default off.

- Unit (`[nullmove]`), each case a fresh fixture driving one non-PV null-window frame at depth 3 with
  an empty TT, reverse futility, frontier futility and `CorrectionHistoryQsearch` off, so the gate is
  the only eval reader before the move loop. At the default R the null child goes straight to
  quiescence and the move children (depth 2) cannot reach another null-eligible frame, so the search
  profile's `nullmove.tried` (compiled into every test build) counts the frame's own attempt, 1 or 0.
  - Gate off, forced eval off, non-draw raw eval: the frame's TT entry still has `kNoStaticEval`
    (fails for an eager read).
  - Gate on, `raw < beta <= corrected` under a positive seed: null tried; under a negative seed with
    `corrected < beta <= raw`: not tried (falsified by passing `node_eval()`).
  - Gate on, correction history off with a nonzero seed: the raw eval decides (`raw >= beta` tried,
    `raw < beta` not).
  - `SearchTuningTests`: the field's default, JSON and UCI round trip, and its option line.
- `Compare-SearchEquivalence.ps1 -After <exe>` against the merge base: IDENTICAL.
- `Compare-Bench` default build against the merge base: no slowdown.
- Flag on, from a temporary build with the default set to true (never committed): the `[tactical]`
  fast tier and the `[tactical_full]` suite pass.
- Mechanism, one profile build, `Compare-SearchProfile.ps1 -AfterUciOption NullMoveEvalGate=true` at
  depth 16 over the eight bench positions: total nodes, `nullmove` tried, cutoffs, failed and
  `failnodes` share, pooled and by endgame group, exact counts from the saved transcripts. Off and on
  search different trees, so the differences in tried and cutoffs are net, not the attempts the gate
  suppressed. Forecast (domain review): non-endgame nodes fall by at least 2%; a smaller fall misses the
  forecast on this unseeded set and is reported, not a gate. Recorded in the PR body and the
  `Docs/Changelog.md` entry.
- No quiet-threat probe (Assumptions).
- No Elo match in this slice; D4's lab run is the gate and the owner's to schedule.

## Cost

- **Size:** under 150 lines including tests, about 6 files (`SearchTuning.def`, `AIPerplex.cpp`, two
  test files, `Docs/EngineContracts.md`, `Docs/Changelog.md`). Planning estimate.
- **Blast radius:** search tier, default off. No gate, skill or script changes.
- **Review:** search-reviewer plus the standard code review.
- **Lab, later:** one Full `sprt=true` run, about 1–4 h of CI at 18/20 slots.
- **Profile build and runs:** one build and both arms, roughly 15 min (planning estimate).

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1 corrected eval and the uncached read | comment on `gate_eval` in `pvs()`; `Docs/EngineContracts.md` corrected-eval readers |
| D3 option before the read, and the free-eval argument | comment at the null-move call site in `pvs()` |
| D2 no margin, Boolean | `SearchTuning.def` comment on `null_move_eval_gate_enabled` |
| Flag-on mechanism numbers | `Docs/Changelog.md` entry; full table in the PR body |
| D4 lab command and ship rule | PR body; outcome later in `Measurements/ci-per-change.md` and the follow-up PR |
| The plan itself | `.claude/plans/in-progress/` until the ship-or-delete follow-up; copy in `DesignRecords\1031 - nmp-eval-gate.md` |

**Changed during implementation (minor, inside Scope):**

- The unit tests read the search profile's `nullmove.tried` directly: the test build always compiles
  the profile counters, so the node-count observable was unnecessary.
- No test distinguishes the uncached read from a caching one: a candidate case could not be made to
  fail against a caching read, so D1's uncached read rests on code review.
- The flag-on forecast missed: at depth 16 on the bench set non-endgame nodes rose 2.6%, and a seeded
  200-position screen (added) gave +0.7% ±1.9%. A same-tree diagnostic (temporary counter, not merged)
  found the refused attempts hold 1.2% of nodes in failed work and cut 1.3% of the time; half of those
  cuts are at frames with a TT LOWER or EXACT value at or above beta (D2's rejected refinement).
