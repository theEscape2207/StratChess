# Razoring — Design

**Issue:** #1014

## Goal

Nothing in `pvs()` acts on a non-PV node whose static eval sits far *below* alpha before it generates
moves. Reverse futility covers the case far above beta. Frontier futility skips quiets one at a time
inside the move loop, but captures and the quiets it keeps still get full children. Razoring
mirrors reverse futility. At a shallow node far below alpha, it runs one quiescence search, and when
that also fails low the node returns without searching. The slice-1 probe (below) shows enough
headroom to build it and give it one lab arm.

## Slice-1 gate: would-razor subtrees on stock `main`

A throwaway `STRAT_SEARCH_PROFILE` probe (its diff is in the #1014 slice-1 comment; never committed) marked every frame where razoring would apply, at the placement in D1. The guards are those
in D5 except the `RazoringMaxDepth` check, and the margins are those in D2. The probe razored
nothing, and `Compare-SearchEquivalence.ps1 -BaselineRef origin/main` matched every search line up
to `bestmove`.

- **outer:** the subtree nodes of the outermost marked frames, as a share of all nodes, so nested
  frames are not counted twice.
- **saved:** the same nodes, counted only for frames whose full search failed low.
- **fail-low:** the share of marked frames whose full search returned ≤ alpha.

Built from `ec64b6dc`, clang-cl Release, `Threads=1`, the 200 positions of `Tests/profile-screen.fen`,
one run each.

| Band, margin/ply | d12 outer | d12 saved | d12 fail-low | d14 outer | d14 saved | d14 fail-low |
|---|---|---|---|---|---|---|
| d2, 150 | 3.03% | 2.22% | 86.0% | 3.15% | 2.36% | 86.6% |
| d2, 250 | 1.05% | 0.94% | 95.0% | 1.21% | 1.08% | 94.8% |
| d2, 350 | 0.78% | 0.71% | 96.0% | 0.87% | 0.78% | 95.9% |
| d2–3, 150 | **4.24%** | **3.34%** | 87.8% | **4.64%** | **3.74%** | 88.4% |
| d2–3, 250 | 1.77% | 1.60% | 95.4% | 2.06% | 1.86% | 95.2% |
| d2–3, 350 | 0.87% | 0.79% | 96.2% | 0.98% | 0.89% | 96.1% |
| d1–3, 150 | 14.38% | 11.75% | 80.4% | 15.08% | 12.40% | 80.8% |
| d1–3, 250 | 7.85% | 6.75% | 85.1% | 8.30% | 7.21% | 86.3% |
| d1–3, 350 | 4.04% | 3.77% | 94.6% | 4.46% | 4.15% | 94.4% |

Total nodes: 98.4 M at d12 and 277.6 M at d14.

**Verdict: proceed.** The park rule in #1014 was "d2–3 subtrees < 1% of nodes at the widest
margin". "Widest" here means the loosest margin, the one that marks the most frames: 150. There,
outer is 4.2–4.6% and saved is 3.3–3.7%, and both grow from d12 to d14.

Read the other way, at the largest margin of 350, d2–3 sits at 0.8–1.0%, which is a park. So the
gate supports building the feature, not a particular arm. Validation step 3 picks the arm.

**What this ceiling leaves out.** "saved" assumes quiescence confirms every fail-low, and it does not
subtract the cost of that quiescence search. At depth 1 the subtree is little more than quiescence
already: about 5 nodes per marked frame at 250. So the d1 rows overstate the gain the most. Of the
frames where the full search beat alpha, 5–20% depending on the row, quiescence must rescue each one
or razoring returns a wrong fail-low. The probe cannot see either effect without running the
quiescence search, which would change the tree. The profile screen in Validation measures both.

The issue's triage expected depth 1 to be "nearly covered" by frontier futility. The probe does not
support that: the depth-1 rows carry most of the ceiling.

## Review focus

- **D2, choosing the arm from a three-arm profile screen.** At depth 1 the ceiling is mostly
  quiescence cost it never subtracted, and margin 250 sits just above frontier's 200 there.
- **D4, a fail-hard alpha with no store.** The null-window parent cuts on quiescence evidence alone.
  That includes a null-move parent, which stores LOWER at its full depth.
- **D5, the passer guard in place of a material guard.**

## Scope

**This change will:**

- add razoring to `pvs()` behind `Razoring` (default off), with `RazoringMargin`,
  `RazoringMinDepth` and `RazoringMaxDepth`;
- add a unit test for the guard set and a profile counter for razor attempts and cuts;
- run one lab SPRT, once the owner approves it.

**This change will not:**

- change reverse futility, frontier futility or null move. How razoring overlaps them is measured,
  not tuned, here.
- try a quadratic or depth-dependent margin. A margin sweep after a pass is an idle-lab candidate.
- razor PV nodes or nodes in check.

## Decisions

### D1: Placement after reverse futility, before null move

Razoring goes right after `best_value` is declared and before `should_try_null_move()`. At that
point the TT probe, IIR and reverse futility have all run. A razored node then also skips the null
attempt that would fail.

**Node classes reached:** ordinary null-window frames at depth 1–3, singular verification frames
excluded. This includes null-move children at depth 1–3, whose parents sit at depth about 6–10.
There, a razor fail-low becomes a null-move cut that stores LOWER at the parent's full depth. That
is standard for razoring, and the profile screen reads the null-cut count.

**Rejected:**

- **Before reverse futility.** Both tests can pass on one node: with `ReverseFutilityTtRefine` on,
  reverse futility compares a TT value above `pruning_eval()`. Reverse futility runs first and
  wins, which is the right result: the searched TT evidence outranks a static guess. It is also the
  cheaper test.
- **After null move or ProbCut.** A node far below alpha would pay for both and gain nothing from
  them.

### D2: A margin linear in depth; a profile screen picks the arm

The test is `pruning_eval() + RazoringMargin * depth < alpha`, at
`RazoringMinDepth ≤ depth ≤ RazoringMaxDepth` (each 1–3). A linear margin keeps the same per-ply
scale as reverse futility.

**The arm comes from Validation step 3, not from the ceiling.** One profile build is screened three
times:

- **A:** d1–3, 250
- **B:** d2–3, 250
- **C:** d2–3, 150

The lab gets the arm with the largest node drop outside noise whose tactical gate (step 4) and
passer test (step 1) pass. Ties go to the narrower band.

Why each arm is a candidate:

- **A** has the largest ceiling. Its excess over B is all depth-1 ceiling, which overstates the
  most.
- **C** is the configuration that passed the gate. It accepts the most frames whose full search beat
  alpha, 12% of them.
- **Depth 2 alone** is not screened: its ceiling is at most 2.4%.
- **Margin 350** is not screened: below 1% at d2–3.

Depth 4 and above is out of range, because reverse futility's band also ends at 3. Once the lab
reads a verdict, the band options that were not chosen become constants (D6).

### D3: Verify with a null-window quiescence search at this node

The node calls `quiescence(td, alpha, beta, QSEARCH_BUDGET, ply, tt)`, the same call as the
depth ≤ 0 handoff. The node's window is `beta == alpha + 1`, and D5 requires it. A value ≤ alpha
razors the node. Otherwise the node searches normally.

- The entries quiescence stores at this key are `SearchPhase::QSEARCH`. `pvs()` takes neither
  their cutoff nor their hash move, so a verification that fails high changes only what quiescence
  would store anyway.
- **Rejected: an eval-only cut** with no verification. It would turn the false fail-lows the probe
  saw, 5–20% of marked frames, into wrong results.
- **Rejected: the issue's [alpha − 1, alpha] window.** It tests one point lower than the question
  "can this node beat alpha?".

### D4: A fail-hard alpha, no TT store

A razored node returns `alpha` and stores nothing at this frame.

**What the parent does with it.** The return differs from reverse futility, ProbCut and multi-cut,
which return `beta` so that the parent gets exactly its alpha and writes nothing. Razoring's
null-window parent gets exactly its beta and cuts. It then writes a LOWER entry at its full depth,
a killer and history credit, all on quiescence evidence. The nearest precedents are LMP's depth-2
fail-low and frontier's floor, both claims at alpha resting on less than a full search. The
null-move parent case is in D1.

**Why no store.** A MAIN UPPER entry at this depth would answer later probes at the same or a
shallower depth (`pvs()` needs `entry->depth >= depth`), and quiescence takes a MAIN entry at any
positive depth. A revisit already finds the verification's own QSEARCH entry and fails low at once,
so a MAIN store would add exposure for little saving.

The nearest measured precedent did store: `LateMovePruningDepth2StoreUpper`,
+6.30 ± 4.31 (`Measurements/ci-per-change.md`). A store variant can be its own idle-lab arm after a
pass.

**Rejected: a fail-soft quiescence value.** The parent would store a LOWER bound above its beta,
which claims more than the evidence shows.

### D5: Guards, in `razoring_eligible()`

The node qualifies when all of these hold:

- `Razoring` is on;
- the node is not PV and not in check;
- **it is not an exclusion frame.** Quiescence carries no exclusion state, so it would search the
  excluded move;
- `beta == alpha + 1`. Fail-hard alpha assumes no score lies strictly inside the window, as LMP's
  guard does;
- `|alpha| < Mate_Threshold`;
- `RazoringMinDepth ≤ depth ≤ RazoringMaxDepth`;
- **at depth ≥ 2, the side to move has no pawn on its relative 6th rank.** There, frontier futility
  keeps a quiet push to the 7th (`pawn_push_to_seventh`, AIPerplex.cpp:835), because the push's
  subtree then reaches the promotion. Razoring would drop the whole node, and this node's
  quiescence does not generate that push. At depth 1 frontier already skips the push, so the guard
  matches its band. The test is one bitboard AND.

Then the node tests the margin against `pruning_eval()`. Correction history applies, as #1027 asks
of every eval-reading guard. The per-frame cache contract holds: the call caches, so later readers
see the same value.

**A side effect of that call.** On a frame that had not computed an eval yet, the call computes
one: a depth-3 frame that is not `zugzwang_safe`, or a depth-1–2 frame where frontier futility
never reached a candidate. That frame then updates correction history and stores `static_eval` in
the TT, even when razoring does not fire. So `Razoring=true` changes correction learning beyond the
razored nodes. This is part of the arm.

**Rejected: evaluating into a local** unless the margin test passes. It is not worth the added code.

**No zugzwang guard.** Being far below alpha and having to move is the fail-low that razoring
claims; zugzwang only makes it truer. The guard protects claims that a side is doing well.

**No material guard.** The verification is a real quiescence search scored by the real eval,
endgame scale included. The passer guard above covers the one quiet saving move frontier already
exempts. Any other quiet resource is what the tactical suite and the lab cover.

**The abort guard.** `IsAborted()` is checked after quiescence returns and before its value is
read. An aborted node returns `best_value`, still the sentinel.

### D6: Options and their end state

| Option | Type | Default | Range |
|---|---|---|---|
| `Razoring` | `TUNING_FLAG` | false | — |
| `RazoringMargin` | int | 250 | 0–1000 |
| `RazoringMinDepth` | int | 1 | 1–3 |
| `RazoringMaxDepth` | int | 3 | 1–3 |

All four go in `SearchTuning.def` and are UCI-facing. One binary carries both lab arms.

- **On H1:** `Razoring` defaults to true, and the defaults take the screened arm, in the same PR
  as the ledger row. A band option left at its default and not needed to tune further becomes a
  constant then.
- **On H0:** the feature and its options are deleted.

## Assumptions I cannot verify from the code

- **The ceiling becomes a real node reduction.** Not verified, because the probe ran no quiescence.
  The on/off profile screen settles it, and a node delta inside noise parks the change before the
  lab.
- **Other engines' 0–5 Elo** (issue) is context, not a forecast. Settled only by the SPRT.

## Invariants

- **`Razoring=false` is node-identical to `main`.** The guard test reads no eval while the flag is
  off.
- **`Razoring=true` changes more than the razored nodes.** Eligible frames compute and cache
  `pruning_eval()`, so correction learning and TT `static_eval` stores change too (D5). This is
  part of the arm, not a defect.
- **A razored node writes nothing persistent** (no TT, killer, history, PV or correction write),
  except what quiescence itself stores.
- **These never razor:** an exclusion frame, a PV node, a node in check, a mate-range alpha, a
  non-null window, or a depth ≥ 2 node whose side to move has a pawn on its relative 6th rank.
- **The unwind invariant:** no value from an aborted quiescence search is used.

## Validation

**Engine tier, full PrePR.**

1. **`razoring_eligible()` unit test.** It covers each guard: PV, check, exclusion frame,
   non-null window, mate alpha, depth out of band, a 6th-rank pawn and flag off. Falsify it: break
   each guard in turn and watch the test fail.

   Add a pawn-race position whose only win is a quiet push to the 7th. At fixed depth, Razoring on
   and off must find the same best move. Falsify it by removing the passer guard.
2. **`Compare-SearchEquivalence.ps1 -BaselineRef origin/main`** with the option off: identical.
3. **Profile screen, three arms** (D2). Run `Compare-SearchProfile.ps1 -Seeds 8 -Depth 12
   -Positions Tests/profile-screen.fen` on one profile build, with
   `-AfterUciOption Razoring=true` plus each arm's band and margin. That is about 25 min per arm.
   - **Park** if no arm drops nodes by more than the ±1.4% noise floor.
   - Read the endgame group separately, and read the null-cut count (D1).
4. **Tactical gates.** The fast-tier `[tactical]` positions pass with the option on.
5. **Bench.** Its nps is the per-node cost of the eligibility test. The node change is step 3's.
6. **Lab SPRT H1 [0, 3]**, owner-approved, against current `main` (Full, `sprt=true`), with the arm
   in D2. Ship on H1, delete on H0. If the cap is reached without a bound, the lab fallback applies.

## Cost

- **Size:** 50–200 lines.
  - `SearchTuning.def`
  - `AIPerplex.cpp/.h`: the eligibility helper and the call site
  - `SearchTelemetry.h`: the counter
  - `Compare-SearchProfile.ps1`: parsing and its self-test
  - one test file
  - `Docs/EngineGuide.md`: the option rows and the output line
  - `Docs/EngineContracts.md`: one bullet beside reverse futility's
  - the Changelog
- **Blast radius:** engine tier, UCI-facing, full PrePR.
- **Review:** search-reviewer on this doc and on the diff. One code review.
- **Screen:** three arms, about 75 min local.
- **Lab:** one SPRT, about 1–4 h on 18/20 slots.
- **Optional, the profile counter** (`razor` line plus parser): about 40 lines. It is what lets the
  screen show razor reach by depth, and without it step 3 reads only the totals.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| Slice-1 gate counts | #1014 comment; `Measurements/` ledger row with the lab verdict |
| D1, D3–D5 (placement, verification, fail-hard and no store, guards) | source comment at the call site and on `razoring_eligible()` |
| D4's TT exposure | `Docs/EngineContracts.md` → Search internals |
| D6 options | `SearchTuning.def` comments, `Docs/EngineGuide.md` |
| Lab verdict | `Measurements/` ledger, `Docs/Changelog.md` |
