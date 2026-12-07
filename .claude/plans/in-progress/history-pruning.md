# History pruning, depth ≤ 2 arm — Design

**Issue:** #1015

## Goal

A shallow non-PV quiet move whose history says it rarely works is still searched today unless it is
late (LMP, index ≥ 8), SEE-losing (quiet SEE) or hopeless on eval (frontier futility). None of those
reads history. The slice-1 probe (`c72f7ef0`, Threads=1) found that the quiets those pruners keep at
depth ≤ 2 with a negative ordering score cost 13.8% of bench d16 nodes and 24.1% of the d12 screen,
and beat α only 0.25–0.31% of the time, against 1–16% for positive scores. Depth 1 dominates that
rate (0.24% / 0.30%); at depth 2 it is 0.95% / 0.99%. This change adds a
default-off history pruner so the lab can price that reach.

## Review focus

- **D4, the fail-low claim.** A skip claims `original_alpha` and the frame stores UPPER, like quiet
  SEE. History pruning skips far more often than quiet SEE does, so many more shallow entries rest on
  unsearched moves. Is the selective bound safe to reuse at this volume?
- **D3, the guard set.** It keeps probe parity, and adds `zugzwang_safe`, which the probe did not
  have. It has no push-to-seventh exemption. Null-move children stay eligible.
- **Assumption A1:** the probe's node share predicts some of the saving. Earlier screens here have
  not predicted wall clock or Elo, so the lab decides.

## Scope

**This change will:**

- add `HistoryPruningMaxDepth` (0 = off, the default) and `HistoryPruningThreshold` to the tuning
  catalogue, both exposed over UCI;
- add the skip to `pvs()`'s move loop and join its fail-low into the existing alpha floor;
- add a `histprune skips N` work counter, always compiled, like `lmp skips`;
- add tests, an `EngineGuide` option row and a telemetry row, an `EngineContracts` line, and a
  Changelog entry.

**This change will not:**

- prune at depth ≥ 4, or use a predicted-LMR-depth basis. The probe puts about another 9.2 pp of bench
  nodes at depth ≥ 4 (15.1 pp on the screen), but LMR already sends most of those moves to
  quiescence. That is a
  separate arm with its own design. This change only stops it from being expressible without one
  (D1's domain).
- change the history tables, their aging, or LMR's use of the score;
- give a skipped move a malus (D6);
- turn the option on. The default changes only after the lab passes, in its own PR, per the
  compile-gate end-state rule.

## Decisions

### D1: Depth basis and `HistoryPruningMaxDepth`

The basis is the node's remaining depth after IIR's decrement, the same `depth` LMP reads. A node is
eligible when `1 ≤ depth ≤ HistoryPruningMaxDepth`. The domain is `[0, 3]`, default 0, and 0 is the
off switch: no node is eligible, so the search is node-identical to `main`. Arm 1 sets it to 2.

- **Depth 3 is in the domain** because it costs nothing and matches LMP's and quiet SEE's band.
  The probe says it adds 0.2–0.4 pp over depth 2. LMP already takes the depth-3 quiets that meet its
  exemptions from index 8, and from index 3 (`lmr_min_move_index`) LMR sends most negative-history
  quiets to quiescence.
- **Rejected: a domain up to `MAX_PLY`.** That would let a lab run the depth ≥ 4 arm with no design.
  D4's argument and the guard set are written for shallow frames only. Widening the domain is a
  one-token change in `SearchTuning.def` that the later arm makes.
- **Rejected: a single `HistoryPruning` flag with a fixed depth** (the triage's name). The owner
  chose two options, so one binary can carry several arms.

### D2: Threshold semantics: `HistoryPruningThreshold` = T

A candidate quiet is skipped when `scored_idx[si].first < -T`. The value is the ordering score LMR
already reads: butterfly, plus the 1-ply and 2-ply continuation entries. T is a non-negative
magnitude, because `SearchTuningSchema`'s `read_uci()` accepts only unsigned digits. The domain is
`[0, 3 * ThreadData::HISTORY_MAX]`, written as the literal `49152` beside a comment that ties it to
`HISTORY_MAX`. The default is 0.

- **T = 0 means "any negative score"**, which is arm 1. A score of exactly 0 means the move is unseen
  or its entries cancel out. It is never skipped: the probe has unseen moves beating α 0.6–0.8% of
  the time, which is two to three times the negative buckets' rate.
- **T at its maximum skips nothing.** No quiet score is below `-3·HISTORY_MAX`, so the upper bound is
  where the threshold becomes inert. A larger value would add nothing.
- **The threshold is flat across depth.** Rejected: `-T·depth`, the probe's shape. Accuracy does not improve
  with magnitude: the cumulative policies at T = 0, 128·d, 256·d and 512·d beat α 0.22–0.33% across
  both sets. The disjoint buckets vary more, at depth 2 and in the sparse tail. Scores do not grow
  with depth either, so a depth-scaled threshold only shrinks reach. Within depth ≤ 2 the two shapes
  differ by at most a factor of 2, so nothing the probe measured favours the extra term.
- **Rejected: a signed option.** Teaching `read_uci()` a sign is its own change
  (`SearchTuning.def`'s contempt comment), and a positive cutoff, which would prune moves with
  positive history, is not an arm anyone proposes.

### D3: Guards

There is a node half, computed once per frame, as LMP does. The new member function is
`AIPerplex::history_pruning_eligible(depth, alpha, beta, is_pv_node, in_check, is_exclusion_frame,
zugzwang_safe)`, declared beside `late_move_pruning_eligible` in `AIPerplex.h`. It requires:
`HistoryPruningMaxDepth > 0`, `depth ≤ HistoryPruningMaxDepth`, not PV, not in check, not an
exclusion frame, `zugzwang_safe`, and `|alpha|` and `|beta|` both below `Mate_Threshold`.

The move half has a pre-move part and a post-move part:

- **Pre-move:** `history_node && !frontier_candidate && !lmp_candidate && legal_moves_searched >= 1 &&
  best_value > -Mate_Threshold && ThreadData::is_quiet(move) && !MoveHelper::IsCastle(move) &&
  scored_idx[si].first < -T && move != td.killers[ply][0] && move != td.killers[ply][1]`
- **Post-move:** `!td.check_draws(ply + 1) && !td.board.InCheck()`, the same as every quiet pruner.

The guard set is the probe's candidate set plus `zugzwang_safe`. The reasons for each choice:

- **`zugzwang_safe` is required. The probe did not have this guard.** The shared SEE gate's comment
  (`see_pruning_node_eligible()`) names what LMP and frontier have and the SEE pruners lack: a late
  index or an eval margin behind the guard. History pruning has neither, because it fires from legal
  index 1 with no eval term. In a K+P or single-piece ending that leaves every move but the first
  skippable. The probe cannot clear that risk: only 12 of the screen's 200 positions are below the
  bar. The term is the frame constant `pvs()` already computes, so it costs nothing. It shrinks the
  reach by roughly the endgame share of nodes.
- **Live killer compares stay; the hash move needs none.** The hash move scores 1,900,000, so a
  negative score excludes it, and staged frames have no hash move. Killers are different. Unstaged
  quiets are scored before singular verification, and that verification can store new
  `td.killers[ply]`. So a killer may carry a stale negative score whenever
  `SingularMinDepth ≤ HistoryPruningMaxDepth`, which UCI allows. LMR reads `is_killer` live for
  the same reason. The two compares come after the score test, so they cost nothing, and they keep
  parity with the probe.
- **No push-to-seventh exemption.** Frontier needs one because an eval margin cannot cover a
  promotion. Here the history of the push itself is the evidence, and `zugzwang_safe` now covers the
  pawn endings where a push is most often the only move. Rejected: adding the exemption without
  evidence of a miss. An endgame-only loss in the lab would point here.
- **Null-move children stay eligible.** Null-move R is `3 + depth/4`, so post-IIR parents at depths
  5, 6, 7 and 8 have children at depths 0, 1, 2 and 2; depth 0 goes straight to quiescence. The
  probe does not count how many eligible frames are null-move children. Two things follow. Skipping the
  opponent's negative-history quiet threats makes the child fail low more easily, so the null cutoff
  above comes more readily. Their score also lacks the 1-ply continuation entry
  (`cont_key = kNoContinuation`). LMP, frontier and quiet SEE already fire there, and LMR reads the
  same score. Rejected: a probe split by `last_move_was_null`. The lab prices the whole policy, and
  an exclusion with no measured miss rate would be a guess.
- **Castling is excluded**, as in the probe. That keeps the measured set and the shipped set the
  same, and castling is at most two moves per node.
- **`best_value > -Mate_Threshold`.** This matches quiet SEE: while every searched move is mated,
  the rescue is often a move history has never rewarded.

### D4: Fail-low floor and store

A history skip sets a local `history_skipped`, which joins the existing claim after the loop:

    if (quiet_see_skipped || capture_see_skipped || history_skipped || (lmp_skipped && ...))
        best_value = std::max(best_value, original_alpha);

The frame then reaches the common store: UPPER at alpha with the best searched move,
`MAIN`/`ALL_NODE`. A searched cutoff still stores LOWER.

- **Why alpha, not fail-soft.** A history skip bounds no score, so the searched subset proves nothing
  below alpha. This is the reasoning quiet SEE, capture SEE and depth-3 LMP already state at the floor.
- **The volume and the depth-2 miss rate.** At depth ≤ 2 with score < 0, the probe counted 13.75M
  (bench) and 31.29M (screen) candidate moves beyond quiet SEE's skips. Quiet SEE itself skipped
  4.00M and 14.25M moves across all its depths. So this pruner would claim alpha several times as
  often as quiet SEE does, before `zugzwang_safe` trims it. The floor binds most often at depth 2,
  where a skipped move beats α 0.95–0.99% of the time, four times depth 1's rate. The probe did not
  count fail-low frames newly floored, TT writes or downstream cutoffs. Arm 1 stays at depth ≤ 2 as
  chosen; `HistoryPruningMaxDepth=1` can carry a depth-1-only arm if the lab result asks for one.
- **Why store.** The skip fires from the second legal move at depths 1–2, which are most fail-low
  frames. Withholding the store would cost them their entry, and IIR and staged generation would lose
  the best move the entry carries. That was quiet SEE's reason, and the default-on
  `LateMovePruningDepth2StoreUpper` made the same choice for depth-2 LMP.
- **Rejected: return `original_alpha` without a store**, the non-default depth-2 LMP path. With
  `LateMovePruningDepth2StoreUpper=false`, a depth-2 frame that also has an LMP skip still takes
  that return. That is the same precedence quiet SEE already has, and it is left unchanged.
- **What the bound claims.** The entry is selective, like null move's. Later visits reuse it where
  the move may no longer be skipped:
  - a probe at the same or shallower depth, after the move's history has changed or it has become a
    killer;
  - a transposition reached by another move order, whose 1-ply and 2-ply continuation rows give the
    move a different score with every table entry unchanged;
  - at Threads > 1, another worker, whose own history scores the move differently;
  - quiescence, which accepts a usable non-mate MAIN entry at depth ≥ 1, on a PV leaf too.

  A surviving best move can also change IIR or staged generation on a later visit, even when the
  value supplies no cutoff. This is the exposure
  quiet SEE and LMP already carry. Quiet SEE adds a depth-monotonic argument for its threshold; this
  change cannot make one, because history is not a function of the position. With a flat threshold
  and a band that stops at depth 3, the remaining exposure is aging and learning between visits.
  The lab prices that.
- **Correction history also reads the raised value.** It learns at the common store, under its
  existing guards (a known static eval, a non-draw raw eval), and with an UPPER bound it updates
  whenever `best_value` is below the corrected eval. So a history-skipped fail-low where eval > α
  teaches "eval too high by eval − α". Where the searched score alone would also have qualified,
  lifting it to alpha shrinks the negative residual rather than creating one; the open question is
  how often the enabled policy produces eligible updates. That lesson reaches reverse futility,
  frontier and stand-pat. Quiet SEE and LMP already carry this, but history pruning skips more often.
  The lab prices this too.
- **Frontier interplay.** A frame with both frontier and history skips is raised to alpha, which is
  above frontier's floor, because a fail-low has best_value ≤ alpha. That is the existing rule for
  quiet SEE and LMP mixes, and the frontier comment already says it.

### D5: Place in the move loop

The pre-move test sits after `lmp_candidate` and before `quiet_see_candidate`. `quiet_see_candidate`
gains `!history_candidate`. The post-move test sits after LMP's and before quiet SEE's.

- Every quiet pruner skips under the same post-move gates, so the order cannot change which moves are
  skipped. The union is the same, so the tree is the same whichever order holds. The order decides
  only two things: which counter a skip lands in, and what it costs.
- **History first saves quiet SEE's SEE call**, the costliest guard term, on every history candidate.
  The history term is a compare on a value already in the loop.
- The cost is attribution: with the option on, `quietsee skips` falls, because SEE-losing,
  negative-history quiets count as `histprune skips`. The `EngineGuide` telemetry row says so, as
  the `lmp skips` row does for LMP's precedence.
- **Off, nothing moves.** `history_candidate` is false at every move, so `!history_candidate` leaves
  `quiet_see_candidate` unchanged. `history_node` comes first in the conjunction, so the move-level
  test costs one branch on a frame-constant bool.
- **LMR is untouched.** A negative-history quiet that is not skipped (index 0, a checking move, a draw,
  depth ≥ 3 with MaxDepth 2) is reduced exactly as today.

### D6: Skipped moves get no malus and no bonus

A skip does not set the move's `searched` bit, so `penalize_searched_quiets()` never charges it, and
no update reaches it from this frame. Its entries freeze rather than spiral. Butterfly entries are
halved every iteration, but continuation entries only once per search. So recovery comes mostly from
frames deeper than the band, where the move is still searched and its entries keep learning. Rejected: a malus on skip. It would compound the evidence that caused the skip, and
nothing was searched to justify it.

### D7: Telemetry

`HistoryPruningStats` in `SearchTelemetry.h` is a copy of `LateMovePruningStats`: always compiled,
`skips`, and `histprune skips N` printed only when non-zero. Per that file's layout rule, it goes
last in `SearchTelemetry`. It is a work counter, so it is exempt from the abort contract the way node
counters are. When the option is off it prints nothing, so `Compare-SearchEquivalence.ps1` and
`Run-Bench.ps1` see unchanged output. Tests read it to confirm a skip fired.

## Assumptions I cannot verify from the code

- **A1: The probe's node share is the work present in the baseline subtrees it counted, not a
  forecast.** Once pruning runs, TT, history and cutoffs reshape the rest of the tree, so the total
  node saving can differ in either direction. A skipped depth-1 move still pays DoMove, the draw
  check, InCheck and UndoMove; it saves only the quiescence call. Earlier leaf-pruning screens here
  did not predict wall clock or Elo. The arm-1 bench (Validation) gives elapsed time and the node
  split, informational; the lab decides. Not done yet.
- **A2: The lab can carry the arm as a candidate option.** `strength.yml` takes
  `candidate_uci_options` (and `candidate_arms`), so arm 1 is
  `candidate_uci_options: HistoryPruningMaxDepth=2` against `main`. The workflow checks those names
  against the engine's advertised option table before any shard starts, and the catalogue advertises
  both. This was read from the workflow, not run. The first lab dispatch settles it.
- **A3: This design's strength conclusions hold at Threads = 1 only.** History is per thread, so each
  helper prunes on its own tables, and one worker's selective UPPER entry is reused by another whose
  history scores the skipped move differently (D4). Not verified. The lab runs at Threads=1; an SMP
  verdict needs its own run.

## Invariants

- **Off is node-identical.** At `HistoryPruningMaxDepth=0`, whatever the threshold, the search
  matches `origin/main`: the same nodes and best moves at Threads=1.
- **Abort contract.** A skip runs no child search and makes no persistent write. The board is
  restored before the `continue`. `history_skipped` is a frame local that only the post-loop floor
  reads, and an aborted frame returns inside the loop before that floor.
- **Never skipped:** the first legal move; a capture, promotion or castling move; a checking move; a
  move triggering threefold repetition or the fifty-move rule in the child (`check_draws`; a
  stalemate is found only inside the child, so a skip can bypass it); a live killer; any move at a PV, in-check, exclusion, mate-window or
  non-`zugzwang_safe` frame; any move while every searched move is mated; any move with score ≥
  `-T`, which includes the hash move by tier.
- **A history-skipped fail-low stores UPPER at `original_alpha` with the best searched move**, except
  that the non-default depth-2 LMP no-store return keeps its precedence.
- **No history write for a skipped move.**

## Validation

Engine tier, Full PrePR.

- **Equivalence:** `Compare-SearchEquivalence.ps1 -After <worktree build>` against `origin/main` at
  default options gives identical nodes and best moves on its default set.
- **Unit tests**, in a new `StratChessTests/SearchHistoryPruningTests.cpp` tagged
  `[search][histprune]`, following `SearchLateMovePruningTests.cpp`:
  - eligibility: off at 0, the depth band, PV, in check, exclusion, `!zugzwang_safe`, and a
    mate-range α or β;
  - a skip set: a seeded negative-history quiet is skipped and its `histprune skips` counted, a score
    of exactly `-T` is kept, and a checking move, a repetition move and the first legal move are kept;
  - **a live killer with a stale negative score is searched.** Seeding history and setting the
    killer before sorting cannot test this, because the killer tier then wins. The fixture lowers
    `SingularMinDepth` into the band so a singular verification stores the killer after the frame
    scored the move negative, with every other history guard passing. Falsified by removing each
    live compare;
  - **the floor binds.** An isolated depth-2 fail-low, built from the LMP test's fifty-move fixture:
    the drawn piece moves stay, the pawn pushes get seeded negative history, and reverse futility,
    frontier, LMP, quiet SEE and capture SEE are off. At least one history skip happens and the best
    completed child is strictly below entry alpha. The return and the stored MAIN/UPPER/ALL_NODE
    value equal alpha, and the stored move is a searched child. Removing only `history_skipped` from
    the floor must fail the value assertion with the skip still counted;
  - a searched cutoff after a skip stores LOWER.

  Each guard test is falsified by reverting its term and watching the test fail.
- **Tuning tests:** both fields round-trip over UCI, and `HistoryPruningThreshold=49153` and
  `HistoryPruningMaxDepth=4` are rejected (`SearchTuningTests.cpp`).
- **Bench, option off (the gate):** paired `Compare-Bench.ps1` of the candidate against an
  `origin/main` build from the same toolchain, per skill `measure-strength`. The input trees must
  agree, and the verdict is its measured spread: no nps regression beyond it.
- **Bench, arm 1 (informational):** the same candidate binary, `Run-Bench.ps1` without and with
  `-UciOption HistoryPruningMaxDepth=2`, same positions and depth. Record elapsed search time and the
  main/quiescence node split, not aggregate nps, which the changed node mix makes hard to read (A1).
  A third run at `HistoryPruningMaxDepth=1` shows depth 2's share of `histprune skips` and of
  elapsed time before the lab.
- **Elo:** lab, owner-approved separately. Night (owner's choice at dispatch, 2026-12-08, run
  47941642597): `games=36000`, `shards=20`, `threads=1`, fixed-size (Night takes no `sprt`),
  default equal clocks; arm 1 (`HistoryPruningMaxDepth=2`, threshold 0)
  against current `main`, with the reference SHA pinned at dispatch and recorded beside the resolved
  options. Ship when Elo − error > 0. Otherwise the depth-1-only arm is still open, because depth 2
  holds both most of the saving and the 4× miss rate (D4). The owner chooses between one
  `HistoryPruningMaxDepth=1` run, priced separately, and deleting the option outright. The verdict goes to the
  `Measurements/` ledger. A second threshold arm, if any, is a fixed-size run priced at approval.

## Cost

- **Size:** 50–200 lines. `SearchTuning.def`, `AIPerplex.h/.cpp`, `SearchTelemetry.h`, one new test
  file plus `SearchTuningTests.cpp`, `EngineGuide.md`, `EngineContracts.md`, Changelog.
- **Blast radius:** engine tier, and the UCI-facing option list grows by two. Default off, so
  shipped play is unchanged until the lab.
- **Review:** one search-reviewer pass on the diff, plus the code review.
- **Lab:** one Night run, ≈5 h holding all 20 CI slots, approved separately.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D2 threshold semantics, domain, why flat | `SearchTuning.def` comment on the two entries |
| D3 guards: why `zugzwang_safe`, live killers, hash by tier | source comment at the pre-move guard in `pvs()` |
| D4 alpha claim and store | the floor comment in `pvs()`; the selective-bound bullet in `Docs/EngineContracts.md` → Search internals |
| D5 precedence over quiet SEE | source comment; `EngineGuide.md` telemetry row |
| D6 no malus | source comment at the skip |
| Probe numbers, lab verdict | already on #1015; lab verdict in the `Measurements/` ledger, with a Changelog headline |
| Depth ≥ 4 arm | #1015 (or a follow-up issue), not this change |
