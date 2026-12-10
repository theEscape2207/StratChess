# ProbCut in the main search — Design

**Issue:** #1013

**Approved** by the owner on 2026-12-10: the design, D3's 5% second-arm bar, and no
`MATERIAL_PRUNING_MIN_PIECES` guard (D6).

## Goal

At a non-PV node where null move failed or was not tried, the engine finds a fail-high on a winning
capture and confirms it with a full search of that capture at depth − 1. #1013's slice-1 diagnostic
(`origin/main` `e8bdb643`, `Threads=1`) measured how many nodes sit inside frames where a capture
clears `see_ge(move, beta + 200 − pruning_eval())` and the frame then cuts. That is a
nesting-exclusive share of all nodes: **15.5%** on the bench set at depth 16 and **9.2%** on the
screen set at depth 12. ProbCut replaces the confirming search with a quiescence test plus a probe at
depth − 4, against the raised bar `beta + margin`. The diagnostic did not measure how often such a
probe succeeds. If every probe cut where the full search did, the saving would be 13.6% of bench
nodes and 7.4% of screen nodes (`share × (1 − EBF⁻³)`). Those are optimistic modelled figures:
they leave out the extra quiescence, failed probes and the TT skip (D5). This change adds ProbCut
behind a default-off option so the strength lab can measure it.

## Review focus

- **D8, the cut's store and return.** The cut stores the probe's value as LOWER at depth − 3 and
  returns `beta` fail-hard. That entry is then reused selectively (D8 lists where). A wrong cut is
  a capture that wins at depth − 4 but loses to a deeper refutation.
- **D3, the margin and the second arm.** The first arm runs at 200. The second arm, 100 or 250 or
  none, is picked by an isolated confirmation spike, and only after a first arm that does not pass.
  Its 5% bar is a chosen decision threshold, not a calibrated one.
- **Assumption 1, the probe's reach.** Nothing measured yet says how often a raised-window probe
  succeeds, or how much of the population D5's skip removes.

## Scope

**This change will:**

- add ProbCut to `pvs()`, between null move and move generation, behind `ProbCut` (default
  false), with `ProbCutMargin` and `ProbCutMinDepth`;
- add a profile-build `ProbCutStats` counter set to `SearchTelemetry`, and register its `probcut`
  key in `Compare-SearchEquivalence.ps1`'s `$OptionalInfoKeys`;
- add guard, window, store, abort, tuning and telemetry tests, and update `Docs/EngineContracts.md`
  and `Docs/Changelog.md`.

**This change will not:**

- add ProbCut to quiescence or at PV nodes;
- add an "improving" term, capture history or a depth-scaled margin (#1027 lists "improving" as its
  own experiment);
- tune beyond the first margin plus one alternative (D3);
- flip the default. That is a follow-up PR, after the lab rules (slice 3).

## Decisions

### D1: Placement and procedure

ProbCut runs after the null-move block and before `MoveList move_list` is generated
(`AIPerplex.cpp:498`), so a frame where null move cut never reaches it. That is the population the
diagnostic counted. It runs before the singular verification, so a ProbCut cut also pre-empts
singular extension and multi-cut at that frame.

At an eligible frame (D2), unless the TT-skip rule (D5) applies:

1. `probcut_beta = beta + ProbCutMargin`.
2. Generate captures into a local `MoveList` with `MoveGenerator::ComputeCaptures`, and keep the
   moves with `MoveHelper::IsCapture`. That keeps capture-promotions and drops the quiet promotions
   `ComputeCaptures` also adds, as in the diagnostic. Order them with the hash move first when it is
   among them, then by `MoveHelper::Value()` (MVV-LVA), which is `ScoreMoves`' order inside a
   capture tier.
3. For each capture in order, skip it unless `See::see_ge(board, move, probcut_beta − pruning_eval())`.
   The threshold is not clamped: when the eval already stands above `probcut_beta` it is ≤ 0, so a
   capture that SEE calls slightly losing still qualifies. This is the rule the diagnostic measured.
4. `DoMove`. On an illegal move, continue. Set `cont_key[ply + 1]` as the move loop does, and
   increment `nodes_searched`: a probe is a move edge actually searched.
5. `value = −quiescence(td, −probcut_beta, −probcut_beta + 1, QSEARCH_BUDGET, ply + 1, tt)`.
6. If `control_.IsAborted()`: `UndoMove` and `return best_value`. An aborted quiescence never
   launches the probe.
7. If `value >= probcut_beta`: `value = −pvs(td, depth − 4, −probcut_beta, −probcut_beta + 1,
   ply + 1, false, false, tt)`.
8. `UndoMove`, then `if (control_.IsAborted()) return best_value;`, as null move does.
9. If `value >= probcut_beta`, store and return (D8). Otherwise try the next capture.

The probe child gets `cut_node = false`. The probe cuts only if that child fails low, the same
reasoning as the null-move child (`:476`) and the singular verification (`:566`). For the profile's
node types it is recorded as expected All, as `expect_null_child()` does.

**Rejected: no quiescence pre-test.** That makes each success cheaper by one quiescence, but every
failure costs a depth − 4 search instead of a quiescence. The diagnostic's modelled ceiling assumes
the pre-test.

**Rejected, for now: a cap on the number of captures probed.** No measurement bears on it. The
diagnostic's 99% is the index of the baseline's cutting move, not a statement about which ProbCut
attempt succeeds. Attempts after a frame's first capture are counted separately (D9), so a cap is a
follow-up if they show waste.

**Rejected: reusing the frame's move list.** Staged generation produces a capture list only at
depth ≤ 2, and ProbCut runs from depth 5. A separate list is discarded when ProbCut returns, so the
move loop's lazy-ordering and staged-generation contracts are untouched.

### D2: Guards and the score window

A member `AIPerplex::probcut_eligible(int depth, int beta, bool is_pv_node, bool in_check, bool
is_exclusion_frame)`, beside `should_try_null_move()`, so the test fixture can call it. (Implementation
dropped the drafted `const ThreadData&` parameter: no guard reads it.) It is true when all of these hold:

- `tuning_.probcut_enabled`, tested first so a search with the option off pays only that test;
- `!is_pv_node` (so also `ply > 0`) and `!in_check`;
- `!is_exclusion_frame`. **Load-bearing, not defence in depth:** a verification frame has had its
  TT probe skipped, and its capture list would include the excluded move. A cut there would answer
  the question for the full move set and could deny a singular extension on the strength of the very
  move being tested;
- `depth >= ProbCutMinDepth`, read after IIR's decrement like every other depth guard below it;
- **the shifted window stays finite.** `std::abs(beta) < GameValues::Mate_Threshold`, and also
  `probcut_beta < Mate_Threshold` and `probcut_beta − 1 > −Mate_Threshold`. The `beta` guard
  alone is not enough. At `beta = Mate_Threshold − 1` and margin 200 the child's window lies in
  the mate band, where an ordinary stand-pat fail-high would be stored as a synthetic mate value and
  rebased by ply. At margin 0 and the lowest finite `beta`, `probcut_beta − 1` reaches
  `−Mate_Threshold`. The two extra terms close both ends.

There is no `zugzwang_safe` term. ProbCut plays a real move, not a pass, so the null-move
assumption it guards does not arise. Material: D6.

### D3: Margin 200 first; the second arm is chosen by an isolated confirmation spike

`ProbCutMargin` defaults to 200. It is the triage's start and the diagnostic's middle row. It is
also the conservative arm: the first lab run should answer whether the mechanism pays at all, with
the fewest unverified cuts.

| Margin | Bench d16 | Screen d12 |
|---|---|---|
| 100 | 30.1% | 16.4% |
| 200 | 15.5% | 9.2% |
| 300 | 10.2% | 5.3% |

These are node shares, not Elo, and they say nothing about how a margin step maps to Elo. The bench's
30.1% at margin 100 repeats across all three bench rows of the diagnostic. That looks like a
transcription slip and cannot be re-checked: the slice-1 patch was kept local. The screen ratio,
16.4 / 9.2 ≈ 1.8×, is the one this doc relies on.

**The second arm runs only after a first arm that does not pass** (Validation), and the direction
depends on why it failed. Probes that rarely fire, or fire and mostly fail, call for a lower margin.
Wrong cuts call for a higher one, because a lower margin would make them worse. The candidates are 100
and 250. Nothing measured rules out 150 or any other step: these keep the second arm clearly apart
from 200 and inside the measured grid's range, and they are a choice, not a derivation.

**The confirmation spike.** It is throwaway, in a profile build like slice 1, and not for merge.

- **Collect.** With `ProbCut=true` at margin M, run the bench set at depth 16 and the screen set at
  depth 12, `Threads=1`. At each ProbCut cut, record the frame's position (FEN), `depth` and
  `beta`. Nothing is searched in the traversal itself, so the recording changes no cut. M is 200 and
  then 100.
- **Confirm, in isolation.** Afterwards, for each recorded cut, a fresh engine instance with
  `ProbCut=false`, an empty TT and cleared history searches the recorded position. It runs
  non-PV `pvs()` at the recorded `depth` with window (`beta − 1`, `beta`). The cut is
  **unconfirmed** if that search returns below `beta`. This counts false *node* cutoffs: another
  move reaching `beta` confirms the cut, since that node would have failed high anyway. A FEN
  carries no repetition history, so a cut that only a repetition would refute reads as confirmed.
  That bias is accepted and stated.
- **Statistic.** Per margin, unconfirmed / completed confirmations, pooled over both sets, with each
  set also reported. If more than 2,000 cuts are recorded at a margin, a uniform sample of 2,000 is
  confirmed. A margin with no cut has no statistic.
- **Rule.**
  - **Unconfirmed share at 200 above 5%:** the second arm is 250.
  - **Otherwise, unconfirmed share at 100 at most 5%:** the second arm is 100.
  - **Otherwise, or with no statistic:** there is no second arm, and the code is deleted.

The 5% is a decision threshold chosen for this statistic, **approved by the owner on 2026-12-10**. Slice
1's 5% was a share of all nodes, so it does not calibrate this one. The second arm also needs clean
tactical gates at its margin and the owner's approval of its lab budget.

### D4: Depth floor 5, and the option cannot go below it

`ProbCutMinDepth` defaults to 5 with domain [5, `MAX_PLY`]. At 5 the probe searches at depth 1,
so every cut rests on a full-width search and not only on a quiescence. At depth 4 the probe would
be `pvs()` at depth 0, which is a quiescence. ProbCut would then be a second stand-pat cut, a
different heuristic that the diagnostic did not measure. That makes the minimum a policy choice,
not a crash guard. At margin 200, frames at depth 5–7 hold 9.4% of bench nodes and 7.1% of screen
nodes, out of 15.5% and 9.2%. That aggregate supports starting at 5. What a floor of 6 would give
up is not known, since the band was not split by depth.

### D5: TT skip — an entry at least as deep as the probe's store, valued below `probcut_beta`

ProbCut is skipped when the frame's probed entry (`tt_entry`, from the probe above IIR) has
`phase == SearchPhase::MAIN`, `depth >= depth − 3` and `value < probcut_beta`, with any bound.
`depth − 3` is what D8's store would claim, so the rule says the table already holds a search at
least as deep as the probe that came out below its bar. A QUIESCENCE entry carries another depth
unit and is ignored, as at the cutoff. The rule is a private static member, `AIPerplex::probcut_tt_skips()`,
so it can be tested on entries directly. (Drafted as a free function beside `tt_entry_cuts_off()`;
that sits in an anonymous namespace the tests cannot reach.)

**Rejected: only UPPER or EXACT entries.** Only those prove the probe would fail. A LOWER entry
below `probcut_beta` at that depth proves nothing either way, and it is common: on an
iterative-deepening revisit the frame often holds the previous iteration's LOWER at `depth − 1`,
valued in [`beta`, `probcut_beta`). The any-bound rule is the one in wide use. It trades missed
cuts for probes never started. How many frames it skips is counted (D9). Narrowing it to UPPER and
EXACT is a one-term follow-up.

### D6: No `MATERIAL_PRUNING_MIN_PIECES` guard

`enough_men_for_see_pruning()` (`AIPerplex.cpp:49-60`) protects moves that SEE prunes
**unverified**: a capture skipped on SEE alone may be an endgame-scale change that SEE cannot see.
ProbCut uses SEE only as a filter. The cut comes from a quiescence and a depth − 4 search of the real
position, scored by the real eval, endgame scale included. So that guard's reason does not apply.
In a scaled ending the SEE filter can forgo a cut, but it cannot create one. Sparse endings also
hold much of the opportunity: at margin 200 the two bench endgames hold 13.2% of their 71.1M nodes,
and rook-endgm alone 13.4%. The risk that remains in sparse positions is a long conversion that
depth − 4 misses. The tactical gates and the lab cover it.

**Owner decision, 2026-12-10: no guard.** The rejected option was the guard as a one-line node
term, costing whatever share of the endgame opportunity falls below four men a side, which the
diagnostic did not split out.

### D7: The corrected eval, through the frame's cache

The SEE threshold reads `pruning_eval()`, the corrected eval, as #1027 asks of every new
eval-reading heuristic and as the diagnostic measured. The raw eval is rejected: correction history
is on by default, and the bundle that shipped it measured +58.55. That result does not isolate which
eval a pruner should read, so the choice rests on #1027's policy and on measuring what slice 1 counted.

The read goes through the frame's cached `node_eval()`/`pruning_eval()`. It comes after the TT skip
and once a capture exists, which is nearly every eligible frame that passes the skip, not only the
24% where a capture clears SEE. **That has side effects, and they are accepted.** At default tuning,
an eval at depth ≥ 5 is otherwise known only when a TT entry served it: reverse futility stops at
depth 3 by default, frontier futility at 2, and null move reads none. With the option on, such a
frame now stores its static eval in the TT and may make a correction-history update at the bottom
of `pvs()`. So the option-only lab arm estimates ProbCut **together with** those TT and
correction-history effects, and cannot separate them. #1054 is context, not a bound: forcing the
eval at every frame measured −0.67 ± 2.61 for turning it off. ProbCut forces it at a different
subset and at a different time, so that interval does not carry over.

**Rejected: a side-effect-free read.** It isolates ProbCut, but it pays an `Evaluate()` the frame
then throws away. It would also make ProbCut the one eval consumer that bypasses the frame's cache,
a special case for every later reader to remember.

### D8: The cut stores LOWER at depth − 3 and returns `beta`

On a probe value `value >= probcut_beta`, after `UndoMove` and the abort check, the frame makes one
store attempt and returns:

- **Store attempt:** `tt.store(key, value, depth − 3, ply, move, BoundType::LOWER,
  NodeType::CUT_NODE, SearchPhase::MAIN, storable_static_eval(...))`, through `record_tt_store`. The
  capture's child searched at depth − 4, plus the capture itself, is nominally a depth − 3 search of
  this node, and its fail-soft value is a valid lower bound at that nominal depth. The child is still
  selective, like any searched move: IIR and the pruners act inside it. The same-key policy decides
  whether the store lands. It declines a shallower store over a same-generation entry, but it can
  replace a deeper entry from an older generation. For example, a depth-5 CUT entry from the
  previous generation ranks 5 × 256 − 512 = 768, below a fresh depth-4 CUT entry at 1024
  (`TranspositionTable.h:517-545`, `:581`). When the store lands, the capture is the hash move for
  later visits.
- **Return** `beta`. The frame's claim at its own depth is the speculative one, so it makes the
  smallest claim available. Its null-window caller sees exactly its alpha, gains no alpha
  improvement, and writes no killer, history or PV for this move. Its fail-low bound is the one any
  full search of this node would also support.
- **No other write by this frame.** No killer or history update, no PV write (non-PV only), and no
  correction-history update: the return sits above the common store, as null move's does. Completed
  descendants of the probe may still have updated ordering state at deeper plies, as any completed
  search does.

**Where the stored LOWER is reused,** without the evidence behind it being repeated:

- a later non-PV `pvs()` visit at depth ≤ depth − 3 takes a cutoff from it when its `beta` is at
  or below the value (`AIPerplex.cpp:322`);
- quiescence reads a non-mate MAIN bound at any positive depth;
- reverse futility's TT refinement raises its comparison with a MAIN non-mate LOWER at any depth
  (`tt_refines_reverse_futility()`, `:438`);
- singular verification can treat the capture as a candidate when the entry is within
  `singular_tt_depth_margin` of a later frame's depth (`:334`).

This is the same kind of selective reuse the engine already accepts from null move's and the move
loop's stores. It is part of the policy the lab tests.

**Rejected: store at full depth** (null move's rule). That would let one depth − 4 probe answer
later probes at depth − 1 and depth, and those would take a cutoff the probe cannot support.
**Rejected: return `value`** (fail-soft, null move's rule). The caller would store a bound as tight
as a shallow search's best line, at the caller's full depth. **Rejected: return
`value − ProbCutMargin`**, a fail-soft refinement used elsewhere. It adds a magnitude that no
evidence in this frame supports, and none of the engine's other speculative cuts carry one.

The store sits below the abort check. That is the CLAUDE.md → Engine contracts rule: no persistent
write survives a child that never finished. An aborted attempt returns `best_value` (still
`−Search_Init`), which the caller discards at its own guard.

### D9: Options and telemetry

`SearchTuning.def`, all UCI-visible so the lab arms run one binary through `candidate_uci_options`:

- `TUNING_FLAG(probcut_enabled, false, …, "ProbCut", true)`;
- `TUNING_FIELD(int, probcut_margin, 200, 0, 1000, …, "ProbCutMargin", true)`;
- `TUNING_FIELD(int, probcut_min_depth, 5, 5, MAX_PLY, …, "ProbCutMinDepth", true)`.

`SearchTelemetry` gets `ProbCutStats` (profile builds, like `NullMoveStats`), appended last per the
layout comment. Units are frames unless marked:

- `eligible`: frames passing D2;
- `ttskips`: eligible frames skipped by D5;
- `tried`: frames that started a quiescence pre-test on at least one capture;
- `qsearches` (captures): legal SEE-qualified captures given the pre-test;
- `later` (captures): those among `qsearches` that were not the frame's first;
- `probes` (captures): pre-tests passed, so depth − 4 searches started;
- `cutoffs`: frames cut;
- `failnodes` (nodes): the nodes of tried frames that did not cut, nesting-exclusive as
  `NullMoveStats` counts them.

`ttskips / eligible` is the skipped share of eligible frames. How many SEE-qualified candidates D5
removes is not measured, since a skipped frame never runs SEE. The ratios are descriptive.

It prints one `info string probcut …` line, only when `eligible` is non-zero, so a transcript with
the option off is unchanged. `Compare-SearchEquivalence.ps1` reads profile keys from
`SearchTelemetry.h`, and its self-test requires each one in `$OptionalInfoKeys`
(`:235`, `:448`), so `probcut` is added there in the same change.

## Assumptions I cannot verify from the code

1. **Probes reach `probcut_beta` at depth − 4 often enough, and the TT skip leaves enough frames.**
   The diagnostic counted frames that failed high at `beta` at full depth. It did not count probes
   clearing `beta + margin` at depth − 4: its 1.1–1.3% is failure to cut among SEE-triggered frames,
   and a successful quiescence can still be followed by a failed probe. It also ignored D5, which may
   remove a large share: revisits hold LOWER entries at `depth − 1` (D5), and at default tuning
   (`singular_tt_depth_margin` = 3) every singular-eligible frame meets D5's depth term. Not
   verified. The flag-on bench run reports D9's counters as information only.
2. **The modelled ceiling does not predict wall clock or Elo.** Screens have been directional
   evidence only in this engine (#634, #664). Not verifiable before the lab.
3. **The lab's Elo sign (GCC, Linux) carries over to the shipped clang-cl build.** This is the
   standing working assumption, and it is not re-verified here.

## Invariants

- `ProbCut=false` is node-identical to the merge base at `Threads=1`.
- ProbCut never runs at a PV node, in check, in an exclusion frame, below `ProbCutMinDepth`, or
  with `beta`, `probcut_beta` or `probcut_beta − 1` in mate range.
- A frame whose ProbCut attempt aborts makes no persistent write of its own: no TT store, killer,
  history, PV or correction write. The node counter (an exemption in `Docs/EngineContracts.md`) and
  the `cont_key[ply + 1]` scratch (justified at the null move, `AIPerplex.cpp:470-472`, and added to
  that contract here) are exempt. Completed descendants and quiescence's documented exemptions
  (`Docs/EngineContracts.md`) may still leave their own results.
- A cut makes exactly one store attempt, LOWER at `depth − 3` with the capture as its move, and
  returns `beta`.
- A ProbCut attempt that fails leaves the frame's move-loop state untouched: its own move list,
  ordering and `legal_moves_searched` start as today.

## Validation

Engine tier, Full PrePR.

- **Equivalence:** `Compare-SearchEquivalence.ps1 -After <worktree build>` against the merge base,
  at default options, gives identical nodes and best moves. `Compare-SearchEquivalence.ps1 -SelfTest`
  passes with the new key registered.
- **Unit tests**, a new `StratChessTests/SearchProbCutTests.cpp` tagged `[search][probcut]`,
  following `SearchHistoryPruningTests.cpp`. Each guard test is falsified by reverting its term:
  - eligibility: the flag off, PV, in check, exclusion frame, and depth 4 against depth 5;
  - the window, at both ends: `beta = Mate_Threshold − 1` is refused; a finite `beta` whose
    `beta + margin` reaches `Mate_Threshold` is refused while one step lower is accepted; at margin
    0, the lowest finite `beta` (`probcut_beta − 1 = −Mate_Threshold`) is refused while one step
    higher is accepted;
  - TT skip on entries: a MAIN entry at `depth − 3` below `probcut_beta` skips, one at `depth − 4`
    does not, a value equal to `probcut_beta` does not, and a QUIESCENCE entry is ignored;
  - a cut: on a position with a hanging piece, `search_node()` at depth ≥ 5 after IIR in a non-PV
    frame, with null move off (`set_null_move_enabled(false)`, else it cuts first) and an empty TT.
    The search returns `beta`, `cutoffs` is 1 in a profile build, and the key holds LOWER at
    `depth − 3` with the capture. Changing the store depth fails the test;
  - an abort inside the probe: the same frame, first shown to cut with no abort. The abort is then
    forced at the first limit poll after the frame's own (a limit already exceeded, with
    `nodes_since_check` primed). With null move off and an empty TT, ProbCut's quiescence is the
    first thing the frame searches, so the abort lands inside the probe. `beta` is chosen at or
    below `−margin`, so the aborted child's `GameValues::Draw` would pass `value >= probcut_beta`
    without the guard. Assert the search reports aborted, the board equals the root board, and the
    key holds no ProbCut entry. Removing either abort check fails the test;
  - the option off counts zero `probcut` events.
- **Tuning tests** (`SearchTuningTests.cpp`): the three options round-trip over UCI, and
  `ProbCutMinDepth=4` and `ProbCutMargin=1001` are rejected.
- **Telemetry tests** (`SearchTelemetryTests.cpp`): the counters reset and sum across threads, and
  the line is absent while `eligible` is zero.
- **Tactical gate with the option on:** a local, uncommitted build with `probcut_enabled` defaulting
  to true passes `Run-Tests.ps1 "[tactical]"` and `"[tactical_full]"`. The triage also named the
  `[slow]` KBN/KRK conversions. They no longer exist: #657 removed the KBN test as depth-chaotic, so
  the tactical suites are the gate.
- **Bench:** `Run-Bench.ps1` per skill `measure-strength`, with the option off against the merge
  base: no nps regression beyond noise (the per-node-cost rule). With the option on, a paired
  fixed-depth series on one binary through an option-capable UCI driver, as #944 did. It records
  nodes, time and D9's counters, as information only.
- **Elo: the strength lab, the owner's call** (slice 3). Full batch: SPRT [0, 3], and at the cap a
  run passes only if Elo − err > 0 (`Docs/CI.md`). Arm 1: `reference_ref` is the PR head's SHA with
  default options (`ProbCut` off), and the candidate is the same SHA with `ProbCut=true` (margin
  200), so the run measures the option alone.
  - **Pass** (H1, or the cap fallback): a follow-up PR flips the default.
  - **Non-pass** (H0, or the cap without Elo − err > 0): run D3's confirmation spike. If it picks a
    second arm and the owner approves it, run the same Full batch with both sides on one explicit
    source SHA, the then-current `main`, which carries the code default-off. The reference runs
    `ProbCut` off by default; the candidate sets `ProbCut=true` and the chosen `ProbCutMargin`.
    The second arm promotes on a pass, as above. With no second arm, or a second non-pass, delete
    the code, its options and its tests.
  - Every verdict goes to `Measurements/ci-per-change.md`.

## Cost

- **Size:** 50–200 lines of engine code, and over 200 with tests. About 10 files: `AIPerplex.{h,cpp}`,
  `SearchTuning.def`, `SearchTelemetry.h`, `SearchProbCutTests.cpp`, `SearchTuningTests.cpp`,
  `SearchTelemetryTests.cpp`, `Scripts/Compare-SearchEquivalence.ps1` (one key),
  `Docs/EngineContracts.md` and `Docs/Changelog.md`.
- **Blast radius:** engine tier, three new UCI options, one script line. With the option off,
  search is unchanged.
- **Review:** `search-reviewer` on this doc and on the diff, the Codex cross-agent review of the doc,
  and one code review (170–270k tokens, 3–5 min).
- **Optional parts:** the material guard (D6), one line, not in the plan.
- **Paid measurement:** one Full lab batch (~1–4 h, 18 of 20 slots). After a non-pass only: the
  confirmation spike (an estimated 1–2 h of agent time, no CI) and, if it picks one, a second batch
  priced the same.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1 procedure, D2 guards (the exclusion term is load-bearing, the finite-window terms), D6 no material guard | source comment at the ProbCut block in `pvs()` |
| D5 TT-skip rule and why any bound | comment on the TT-skip helper |
| D8 store depth, fail-hard return, no ordering writes by the frame, where the LOWER is reused, older-generation replacement | source comment at the store; `Docs/EngineContracts.md` → Search internals, beside the TT-score consumers |
| `cont_key[ply + 1]` as a scratch write above the abort guard (null move and ProbCut) | `Docs/EngineContracts.md` → the aborted-frame exemptions |
| D7 eval read and its side effects | source comment at the eval read |
| D3 margin, the confirmation spike and its rule, lab verdicts | issue #1013 comment; `Measurements/ci-per-change.md` row; `Docs/Changelog.md` |
| Options | `Docs/Changelog.md` |
