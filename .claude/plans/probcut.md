# ProbCut in the main search — Design

**Issue:** #1013

## Goal

At a non-PV node where null move failed or was not tried, the engine finds a fail-high on a winning
capture and confirms it with a full search of that capture at depth − 1. #1013's diagnostic
(`origin/main` `e8bdb643`, `Threads=1`) puts the frames where a capture clears
`see_ge(move, beta + 200 − pruning_eval())` and then cuts at **15.5%** of nodes on the bench set at
depth 16 and **9.2%** on the screen set at depth 12. Only 1.1–1.3% of those frames then fail to
cut, and 99% of the cuts come on the first legal move. ProbCut replaces that confirming search
with a quiescence test plus a probe at depth − 4, which costs about EBF⁻³ of it. The diagnostic's
ceiling on the saving is 13.6% of nodes on the bench and 7.4% on the screen, a bound and not a
forecast. This change adds ProbCut behind a default-off option so the strength lab can measure it.

## Review focus

- **D8, the cut's store and return.** The cut stores the probe's value as LOWER at depth − 3 and
  returns `beta` fail-hard. This is the decision most likely to be wrong: null move returns
  fail-soft and stores at full depth, and reverse futility and multi-cut return `beta` and store
  nothing. A wrong cut here is a capture that wins at depth − 4 but loses to a deeper refutation.
- **D3, the margin and the second arm.** The first arm runs at 200. The second arm, 100 or 250, is
  picked by a wrong-cut spike, and only if the first arm does not pass. Margin 100 covers about 1.8×
  the work of 200 on the screen set, at a higher risk of wrong cuts.
- **Assumption 1, the probe's hit rate.** The diagnostic measured frames that fail high at `beta`
  at full depth, not probes that reach `beta + margin` at depth − 4. How often a probe cuts is
  unknown until the slice-2 counters run, and the TT skip (D5) removes an unmeasured part of the
  population.

## Scope

**This change will:**

- add ProbCut to `pvs()`, between null move and move generation, behind `ProbCut` (default
  false), with `ProbCutMargin` and `ProbCutMinDepth`;
- add a profile-build `ProbCutStats` counter set to `SearchTelemetry`;
- add guard, store, abort, tuning and telemetry tests, and update `Docs/EngineContracts.md` and
  `Docs/Changelog.md`.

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
   moves with `MoveHelper::IsCapture` (capture-promotions included, quiet promotions excluded, as
   in the diagnostic). Order them with the hash move first when it is among them, then by
   `MoveHelper::Value()` (MVV-LVA), which is `ScoreMoves`' order inside a capture tier.
3. For each capture in order, skip it unless `See::see_ge(board, move, probcut_beta − pruning_eval())`.
   The threshold is not clamped: when the eval already stands above `probcut_beta` it is ≤ 0, so a
   capture that SEE calls slightly losing still qualifies. This is the rule the diagnostic measured.
4. `DoMove`. On an illegal move, continue. Set `cont_key[ply + 1]` as the move loop does, and
   increment `nodes_searched`: a probe is a move edge actually searched.
5. `value = −quiescence(td, −probcut_beta, −probcut_beta + 1, QSEARCH_BUDGET, ply + 1, tt)`. If
   `value >= probcut_beta`, `value = −pvs(td, depth − 4, −probcut_beta, −probcut_beta + 1, ply + 1,
   false, false, tt)`.
6. `UndoMove`, then `if (control_.IsAborted()) return best_value;`, as null move does.
7. If `value >= probcut_beta`, store and return (D8). Otherwise try the next capture.

The probe child gets `cut_node = false`. The probe cuts only if that child fails low, the same
reasoning as the null-move child and the singular verification (see `pvs()`'s `cut_node`). For
the profile's node types it is recorded as expected All, as `expect_null_child()` does.

**Rejected: no quiescence pre-test.** That makes each success cheaper by one quiescence, but every
failure costs a depth − 4 search instead of a quiescence. The diagnostic's ceiling assumes the
pre-test.

**Rejected: a cap on the number of captures probed.** 99% of the qualifying cuts come on the first
legal move, so a cap would change little. Probes past the first are counted (D9). If they show
waste, a cap can be added as a follow-up.

**Rejected: reusing the frame's move list.** Staged generation produces a capture list only at
depth ≤ 2, and ProbCut runs from depth 5. A separate list is discarded when ProbCut returns, so the
move loop's lazy-ordering and staged-generation contracts are untouched.

### D2: Guards

A member `AIPerplex::probcut_eligible(const ThreadData&, int depth, int beta, bool is_pv_node, bool in_check,
bool is_exclusion_frame)`, beside `should_try_null_move()`, so the test fixture can call it. It is true
when all of these hold:

- `tuning_.probcut_enabled`, tested first so a search with the option off pays only that test;
- `!is_pv_node` (so also `ply > 0`) and `!in_check`;
- `!is_exclusion_frame`. **Load-bearing, not defence in depth:** a verification frame has had its
  TT probe skipped, and its capture list would include the excluded move. A cut there would answer
  the question for the full move set and could deny a singular extension on the strength of the very
  move being tested;
- `depth >= ProbCutMinDepth`, read after IIR's decrement like every other depth guard below it;
- `std::abs(beta) < GameValues::Mate_Threshold`.

There is no `zugzwang_safe` term. ProbCut plays a real move, not a pass, so the null-move
assumption it guards does not arise. Material: D6.

### D3: Margin 200, and 100 as the second arm

`ProbCutMargin` defaults to 200. It is the triage's start and the diagnostic's middle row. It is
also the conservative arm: the first lab run should answer whether the mechanism pays at all, with
the fewest unverified cuts.

| Margin | Bench d16 | Screen d12 |
|---|---|---|
| 100 | 30.1% | 16.4% |
| 200 | 15.5% | 9.2% |
| 300 | 10.2% | 5.3% |

The bench's 30.1% at margin 100 repeats across all three bench rows of the diagnostic, which looks
like a transcription slip and cannot be re-checked here (the slice-1 counter patch was kept local).
The screen ratio, 16.4 / 9.2 ≈ 1.8×, is the one this doc relies on.

**The second arm is picked by measurement, between 100 and 250.** 150 is dropped: it is a smaller step
from 200 than one lab batch can resolve. Which way to move depends on why 200 failed, so a lower margin
is not assumed. Probes that rarely fire, or fire and mostly fail, call for 100. Wrong cuts call for 250,
because 100 would make them worse. Wrong cuts can be counted. If the first arm is H0 or inconclusive,
a throwaway profile-build spike, like slice 1 and not for merge, runs on the bench set at depth 16 and
the screen set at depth 12, at margins 200 and 100. After each ProbCut cut it also searches the capture
at `depth − 1` against `beta` and counts the cuts that search does not confirm. The rule:

- **Unconfirmed share at 200 above 5%:** the second arm is 250.
- **Otherwise, unconfirmed share at 100 at most 5%:** the second arm is 100.
- **Otherwise:** there is no second arm, and the code is deleted.

5% matches slice 1's park threshold: it is the scale of tree noise already accepted. It is a stated
bar, not a derived one. The second arm also needs clean tactical gates at its margin and the owner's
approval of its lab budget (Validation).

### D4: Depth floor 5, and the option cannot go below it

`ProbCutMinDepth` defaults to 5 with domain [5, `MAX_PLY`]. At 5 the probe searches at depth 1,
so every cut rests on a full-width search and not only on a quiescence. Depth 4 would make
the probe `pvs()` at depth 0, which is a quiescence. ProbCut would then be a second stand-pat cut,
a different heuristic that the diagnostic did not measure. The saving is concentrated at the floor:
at margin 200, frames at depth 5–7 hold 9.4% of bench nodes and 7.1% of screen nodes, out of 15.5%
and 9.2%.

**Rejected: 6.** It gives up most of that band before anything is measured.

### D5: TT skip — an entry at least as deep as the probe's store, valued below `probcut_beta`

ProbCut is skipped when the frame's probed entry (`tt_entry`, from the probe above IIR) has
`phase == SearchPhase::MAIN`, `depth >= depth − 3` and `value < probcut_beta`, with any bound.
`depth − 3` is what D8's store would claim, so the rule says the table already holds a search at
least as deep as the probe that came out below its bar. A QUIESCENCE entry carries another depth
unit and is ignored, as at the cutoff. The rule is a free function beside `tt_entry_cuts_off()`, so
it can be tested on entries directly.

**Rejected: only UPPER or EXACT entries.** Only those prove the probe would fail. A LOWER entry
below `probcut_beta` at that depth proves nothing either way. It is a fail-high from a window below
the bar, and it is the more common reason such an entry did not cut at the top of `pvs()`. The
any-bound rule is the one in wide use. It trades a few missed cuts for probes it never starts. The
skip is counted (D9). Narrowing it is a one-term change if the counts call for it.

### D6: No `MATERIAL_PRUNING_MIN_PIECES` guard

`enough_men_for_see_pruning()` protects moves that SEE prunes **unverified**: a capture skipped on
SEE alone may be an endgame-scale change that SEE cannot see. ProbCut uses SEE only as a filter. The
cut comes from a quiescence and a depth − 4 search of the real position, scored by the real eval,
endgame scale included. So that guard's reason does not apply. Sparse endings also hold much of the
opportunity: at margin 200 the two bench endgames hold 13.2% of their 71.1M nodes, and rook-endgm
alone 13.4%. The risk that remains in sparse positions is a long conversion that depth − 4 misses.
The tactical gates and the lab cover it.

**Optional, for the owner:** add the guard anyway as a node term, at one line. It would cost
whatever share of the endgame opportunity falls below four men a side, which the diagnostic did not
split out.

### D7: The corrected eval, through the frame's cache

The SEE threshold reads `pruning_eval()`, the corrected eval, as #1027 asks of every new
eval-reading heuristic and as the diagnostic measured. Raw eval is rejected because correction
history is on by default and is the engine's better estimate (#1011's arm 2, +58.55).

The read goes through the frame's cached `node_eval()`/`pruning_eval()`. It comes after the TT skip
and once a capture exists, which is nearly every eligible frame that passes the skip, not only the 24%
where a capture clears SEE. **That has side effects, and they are accepted.** At depth ≥ 5 the eval
is otherwise known only when a TT entry served it (reverse futility stops at depth 3, frontier at 2,
and null move reads none). With the option on, such a frame now stores its static eval in the TT and
may make a correction-history update at the bottom of `pvs()`. So the lab arm measures ProbCut
together with those. #1054 measured the forced eval at every frame, a superset, at −0.67 ± 2.61
(36,000 games). Its interval, [−3.28, +1.95], is about as wide as the SPRT's [0, 3] band, so the
confound can shift the arm by about ±2–3 Elo. That is accepted, not bounded away.

**Rejected: a side-effect-free read.** It isolates ProbCut, but it pays an `Evaluate()` the frame
then throws away. It would also make ProbCut the one eval consumer that bypasses the frame's cache,
a special case for every later reader to remember.

### D8: The cut stores LOWER at depth − 3 and returns `beta`

On a probe value `value >= probcut_beta`, after `UndoMove` and the abort check:

- **Store** `tt.store(key, value, depth − 3, ply, move, BoundType::LOWER, NodeType::CUT_NODE,
  SearchPhase::MAIN, storable_static_eval(...))`, through `record_tt_store`. The probe is a real
  search: this capture's child at depth − 4 plus the capture itself is a depth − 3 search of this
  node, and its fail-soft value is a valid lower bound at that depth. When the store wins (the
  same-key path declines a shallower one), the capture becomes the hash move for later visits.
- **Return** `beta`. The frame's claim at its own depth is the speculative one, so it makes the
  smallest claim available. The null-window parent sees exactly its alpha, gains no improvement, and
  writes no killer, history or PV. Its fail-low bound is the one any full search of this node would
  also support.
- **No other write.** No killer or history update (the cut is a capture found by a probe, not by
  the move loop), no PV write (non-PV only), and no correction-history update: the return sits above
  the common store, as null move's does.

**Rejected: store at full depth** (null move's rule). That would let one depth − 4 probe answer
later probes at depth − 1 and depth, and those would take a cutoff the probe cannot support.
**Rejected: return `value`** (fail-soft, null move's rule). The parent would store a bound as tight
as a shallow search's best line, at the parent's full depth. **Rejected: return
`value − ProbCutMargin`**, a fail-soft refinement used elsewhere. It adds a magnitude that no
evidence in this frame supports, and none of the engine's other speculative cuts carry one.

This store sits below the abort check, so it is one of the "persistent write after a finished
child" cases in CLAUDE.md → Engine contracts. An aborted probe returns `best_value` (still
`−Search_Init`), which the parent discards at its own guard.

### D9: Options and telemetry

`SearchTuning.def`, all UCI-visible so the lab arms run one binary through `candidate_uci_options`:

- `TUNING_FLAG(probcut_enabled, false, …, "ProbCut", true)`;
- `TUNING_FIELD(int, probcut_margin, 200, 0, 1000, …, "ProbCutMargin", true)`;
- `TUNING_FIELD(int, probcut_min_depth, 5, 5, MAX_PLY, …, "ProbCutMinDepth", true)`.

`SearchTelemetry` gets `ProbCutStats` (profile builds, like `NullMoveStats`), appended last per the
layout comment:

- `tried`: eligible frames that passed the TT skip and had a capture clear SEE;
- `ttskips`: frames skipped by D5;
- `probes`: depth − 4 searches, the captures that passed the quiescence pre-test;
- `cutoffs`;
- `failnodes`: the nodes of tried frames that did not cut, nesting-exclusive as `NullMoveStats`
  counts them.

It prints one `info string probcut …` line, only when `tried` or `ttskips` is non-zero, so a
transcript with the option off is unchanged.

## Assumptions I cannot verify from the code

1. **Probes reach `probcut_beta` at depth − 4 often enough, and the TT skip leaves enough frames.**
   The diagnostic counted frames that failed high at `beta` at full depth. It did not count probes
   clearing `beta + margin` at depth − 4, and it ignored D5. D5 may remove a large share: on an
   iterative-deepening revisit the frame often holds the previous iteration's LOWER entry at
   `depth − 1`, valued in [`beta`, `probcut_beta`). And with `singular_tt_depth_margin` = 3, every
   singular-eligible frame meets D5's depth term. Not verified. The flag-on bench run reads
   `ttskips / (tried + ttskips)`, `probes / tried` and `cutoffs / tried` (Validation). It is
   reported, not gated. Nodes dropping by less than about 3% would mean the mechanism is starved,
   most likely by the skip. Narrowing D5 to UPPER and EXACT entries is then the one-term follow-up.
2. **The node ceiling does not predict wall clock or Elo.** Screens have not predicted either in
   this engine (#634, #664), and the ceiling assumes that every probe cuts where the full search did.
   Not verifiable before the lab.
3. **#1054's forced-eval result bounds D7's side effects.** That arm forced the eval at every
   frame; ProbCut forces it at a subset. The result is assumed to carry over. Not measured
   separately.
4. **The lab's Elo sign (GCC, Linux) carries over to the shipped clang-cl build.** This is the
   standing working assumption, and it is not re-verified here.

## Invariants

- `ProbCut=false` is node-identical to the merge base at `Threads=1`.
- ProbCut never runs at a PV node, in check, in an exclusion frame, below `ProbCutMinDepth`, or
  with `|beta|` in mate range.
- A probe that aborts writes nothing persistent: no TT store, killer, history, PV or correction
  write. The node counter (an exemption in `Docs/EngineContracts.md`) and the `cont_key[ply + 1]` scratch
  (justified at the null move, `AIPerplex.cpp:470-472`, and added to that contract here) are exempt.
- A cut stores exactly one entry, LOWER at `depth − 3` with the capture as its move, and returns
  `beta`.
- The frame's move-loop state is untouched by a ProbCut attempt that fails: its own move list,
  ordering and `legal_moves_searched` start as today.

## Validation

Engine tier, Full PrePR.

- **Equivalence:** `Compare-SearchEquivalence.ps1 -After <worktree build>` against the merge base,
  at default options, gives identical nodes and best moves.
- **Unit tests**, a new `StratChessTests/SearchProbCutTests.cpp` tagged `[search][probcut]`,
  following `SearchHistoryPruningTests.cpp`. Each guard test is falsified by reverting its term:
  - eligibility: the flag off, PV, in check, exclusion frame, depth 4 against depth 5, and a mate-range
    `beta`;
  - TT skip on entries: a MAIN entry at `depth − 3` below `probcut_beta` skips, one at `depth − 4`
    does not, a value equal to `probcut_beta` does not, and a QUIESCENCE entry is ignored;
  - a cut: on a position with a hanging piece, at depth ≥ 5 in a non-PV frame, with null move off
    (`set_null_move_enabled(false)`, else it cuts first) and an empty TT (the same-key path declines
    a shallower store), the search returns `beta` and the key holds LOWER at `depth − 3` with the
    capture. Changing the store depth fails the test;
  - an aborted search with the option on unwinds to the root board and leaves no entry a finished probe
    would have written, following the existing "aborted search unwinds" cases;
  - the option off counts zero `probcut` events.
- **Tuning tests** (`SearchTuningTests.cpp`): the three options round-trip over UCI, and
  `ProbCutMinDepth=4` and `ProbCutMargin=1001` are rejected.
- **Telemetry tests** (`SearchTelemetryTests.cpp`): the counters reset and sum across threads, and
  the line is absent at zero.
- **Tactical gate with the option on:** a local, uncommitted build with `probcut_enabled` defaulting
  to true passes `Run-Tests.ps1 "[tactical]"` and `"[tactical_full]"`. The triage also named the
  `[slow]` KBN/KRK conversions. They no longer exist: #657 removed the KBN test as depth-chaotic, so
  the tactical suites are the gate.
- **Bench:** `Run-Bench.ps1` per skill `measure-strength`, with the option off against the merge
  base: no nps regression beyond noise (the per-node-cost rule). With the option on, a paired
  fixed-depth series on one binary through an option-capable UCI driver, as #944 did. It records
  nodes, time and the `probcut` counters, with `ttskips / (tried + ttskips)`, `probes / tried` and
  `cutoffs / tried` (Assumption 1), as information only.
- **Elo: the strength lab, the owner's call** (slice 3). Full batch, `sprt=true`, SPRT [0, 3].
  `reference_ref` is the PR head's SHA with default options, and the candidate is the same SHA with
  `ProbCut=true` (margin 200), so the run measures the option alone.
  - **H1:** a follow-up PR flips the default.
  - **H0 or inconclusive:** run D3's wrong-cut spike. If it picks a second arm (100 or 250) and the
    owner approves it, run it as the same Full batch against the then-current `main`. If there is no
    second arm, or it is also H0 or inconclusive, delete the code, its options and its tests.
  - Every verdict goes to `Measurements/ci-per-change.md`.

## Cost

- **Size:** 50–200 lines of engine code, and over 200 with tests. About 9 files: `AIPerplex.{h,cpp}`,
  `SearchTuning.def`, `SearchTelemetry.h`, `SearchProbCutTests.cpp`, `SearchTuningTests.cpp`,
  `SearchTelemetryTests.cpp`, `Docs/EngineContracts.md` and `Docs/Changelog.md`.
- **Blast radius:** engine tier, three new UCI options. With the option off, search is unchanged.
- **Review:** `search-reviewer` on this doc and on the diff, the Codex cross-agent review of the doc,
  and one code review (170–270k tokens, 3–5 min).
- **Optional parts:** the material guard (D6), one line, not in the plan.
- **Paid measurement:** one Full lab batch (~1–4 h, 18 of 20 slots). The second arm is conditional:
  the wrong-cut spike (~45 min of agent time, no CI) plus one more batch, priced the same.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1 procedure, D2 guards (the exclusion term is load-bearing), D6 no material guard | source comment at the ProbCut block in `pvs()` |
| D5 TT-skip rule and why any bound | comment on the TT-skip helper |
| D8 store depth, fail-hard return, no ordering writes | source comment at the store; `Docs/EngineContracts.md` → Search internals, beside the TT-score consumers |
| `cont_key[ply + 1]` as a scratch write above the abort guard (null move and ProbCut) | `Docs/EngineContracts.md` → the aborted-frame exemptions |
| D7 eval read and its side effects | source comment at the eval read |
| D3 margin and the second-arm plan, lab verdicts | issue #1013 comment; `Measurements/ci-per-change.md` row; `Docs/Changelog.md` |
| Options | `Docs/Changelog.md` |
