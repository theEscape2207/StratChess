# Correction history — Design

**Issue:** #1011 (child of epic #1010). Baseline `origin/main` `14632cf9`.

## Goal

The static evaluation's error is biased by position class, not random (#593, #600), and reverse and
frontier futility trust that evaluation as if it were unbiased. A per-thread table, keyed on pawn
structure and side to move, can learn online how far completed searches land from the static eval
and feed that bias back into the two margins. This is the first arm: default off behind one
`SearchTuning` flag, so a lab SPRT [0, 3] decides whether it ships.

## Review focus

- **D4, the error is measured against the corrected eval, not the raw one.** This refines the
  triage's pinned decision 4 on arithmetic grounds; if it is wrong, the table saturates or never
  converges and the arm measures nothing.
- **D3, what may teach the table.** Frontier's floor and the LMP / SEE alpha floors feed
  `best_value` with selective claims; the sign gate keeps a frame's own frontier floor out of the
  table. Feedback through recursion is accepted, not prevented (D3).
- **Assumption A1, signal content.** Updates come mostly from shallow frames, where a structural
  bias largely cancels between parent and children. If the table learns a common offset instead,
  the arm is largely a margin retune, not a correction; the flag-on summary describes which.

## Scope

**This change will:**

- Add a per-thread correction table, cleared per game, learning at completed main-search nodes.
- Apply the correction to the eval reverse futility and frontier futility read, behind
  `correction_history_enabled` (default off).
- Share the pawn-structure hash with `PawnCache`.
- Let the fixed-depth UCI driver send extra options, so bench and profile screens can run the flag-on
  arm (Validation).

**This change will not:**

- Correct the quiescence stand-pat (a second arm: it changes the value of every quiescence leaf).
  This arm already changes some returned and stored scores, through frontier's floor (D1).
- Force an `Evaluate()` at nodes that would not otherwise evaluate (a later arm, pinned decision 2).
- Add material or non-pawn keys, or a continuation-correction table.
- Tune the constants in D5; they are fixed for this arm.
- Touch null move or LMP: neither reads the eval (`should_try_null_move()`; LMP gates on move
  index). Null-move eval ≥ beta is #1012's.

## Decisions

### D1: Consumers are reverse futility and frontier futility, reading one cached corrected value

Pinned decision 1. `pvs()` gains a second lazy accessor beside `node_eval()`: the first call
computes `corrected_eval = clamp(node_eval() + correction, -(Mate_Threshold - 1), Mate_Threshold - 1)`
and caches it for the frame; every later read returns the cache. Reverse futility starts
`rfp_eval` from it (the TT refine still takes `max` with the entry's value afterwards);
frontier's per-move test `... + frontier_margin <= alpha` and its fail-low floor
`frontier_floor = ... + frontier_margin` both read it.

The cache is load-bearing, not an optimisation. The table is written by descendants during the
move loop — a grandchild with the same pawns and the same side to move hits the same slot — so a
recomputed correction could differ between the skip test and the floor, and the floor could then
exceed the alpha it skipped under (the argument at the `frontier_skipped` block in `pvs()`). One
value per frame keeps that argument intact. The floor is returned and stored as the TT entry's UPPER
value, so this arm changes stored *scores*, though never the stored `static_eval` field. Rejected: correcting `static_eval` in place — it is
the value `storable_static_eval()` hands the TT, which must stay raw (D6).

**Dead-draw evals are not corrected.** When the raw eval equals `draw_score(td)` — what
`Evaluate()`'s `endgame_scale == 0` early-out returns, and the test `storable_static_eval()`
already uses for the same reason — the correction is 0 and the frame does not update the table.
A settled draw is not an estimate to correct, and pawnless dead draws all share the
`(0, 0)` pawn slot. A real eval equal to the draw score loses its correction, as it already loses its
TT eval; how often that happens is unmeasured.

### D2: Update only where `static_eval_known`

Pinned decision 2. No new `Evaluate()` calls. Code note on the triage's reasoning: the
learning is not only from shallow nodes. A TT probe serves a stored eval at any depth
(`static_eval_served`), so deep nodes revisiting a position that was once evaluated shallow also
qualify, and carry the largest depth weight. That is wanted, not a defect: it is the most
accurate evidence. Deeper samples are eligible with larger nominal weights, up to the bonus cap; their
frequency and contribution are unmeasured. The corrected eval for an updating frame that no consumer read is computed at
the update, on the restored board.

### D3: The update gate

Pinned decision 3, sited at the end-of-node classification in `pvs()`, beside the common TT
store, so it inherits the per-move abort guard and its `!any_exclusion` condition. A frame
updates only when all hold:

- `correction_history_enabled`, `static_eval_known`, raw eval ≠ `draw_score(td)` (D1);
- `!in_check` and `!any_exclusion`;
- for a frame that beat alpha, `best_move` is not a capture or promotion:
  `bound == UPPER || ThreadData::is_quiet(best_move)`;
- `|best_value| < Mate_Threshold`;
- the bound agrees with the error's sign against the **corrected** eval: EXACT always; LOWER only
  if `best_value > corrected_eval`; UPPER only if `best_value < corrected_eval`.

**Refinement of pinned decision 3's wording, on code evidence (domain review finding 1).** At a
fail-low, `best_move` proved nothing: `pvs()` sets it on `value > best_value`, so ties keep the first
move searched, and ties at alpha are the norm (quiescence fails high at exactly its beta, reverse
futility returns `beta`). The first move is the hash move or the best good capture, so testing
`best_move` at UPPER frames would reject the fail-lows of nearly every position with a capture and
bias the table positive. Stockfish's `bestMove` is set only on `value > alpha`, so its fail-lows
always pass; the rule above matches that.

Exits that never reach that site do not update: the TT cutoff, reverse futility's `return beta`,
the null-move cutoff, singular multi-cut, the terminal (no legal move) store and the depth-2 LMP
no-store return. All are either not a search of this node's moves or carry no best move.

The floors that raise `best_value` before classification are the selective claims. Frontier's
floor is `corrected_eval + margin`, at or above the corrected eval at any margin ≥ 0, under an
UPPER bound, so the strict sign gate always rejects the frame's **own** floor. The LMP / quiet-SEE /
capture-SEE floor sets `best_value = original_alpha` under UPPER; it updates only when alpha lies
below the corrected eval, and then claims "the node is worth at most alpha", the same selective
bound the TT stores from that frame. Rejected: excluding every frame with a skip, which would drop
most shallow fail-lows (the frames the consumers prune at) for a bias the TT already accepts.

**The guarantee stops at the frame.** A child pruned on a corrected eval returns a fail-hard bound
its parent can learn from (e.g. a depth-1 child cut by reverse futility only because of its
correction), and quiescence can take a MAIN TT bound written by an earlier corrected search. So the
table learns policy-dependent search bounds, the admitted LMP and SEE floors included. This arm
accepts that feedback rather than tracking provenance through recursive returns; the SPRT measures
the combined heuristic.

### D4: Gravity update on the residual

Pinned decision 4, with the error made explicit. **Departure, on code evidence:** the gravity rule
`apply_history()` uses (`ThreadData.h`, `entry += delta - entry * |delta| / MAX`) has its fixed
point where `E[delta - entry * |delta| / MAX] = 0`. Fed the **raw** error, a consistent bias of any
converges to `MAX * E[d] / E|d|`, a signal-to-noise ratio of the bonuses, not the bias's size, and
saturates when every sample has the same sign. Fed the **residual** `best_value - corrected_eval`, it
integrates towards the bias with feedback (Stockfish does the same, against its corrected
`staticEval`). The gravity term still shrinks it: the fixed point is `E[d] = (e / L) * E|d|`. As an
illustration only — fixed depth, no clipping, no rounding — the correction settles near
`bias / (1 + grain * E|r| / L)`, about 0.39 of the bias at a mean |residual| of 100 cp with D5's
constants. Varying depth weights, the bonus clip, integer truncation and D1's per-frame cache all
move it, so this is no forecast of how often the ±64 cp cap binds: a steady +100 cp error at depth 1
can still reach it.

`bonus = clamp((best_value - corrected_eval) * depth / kCorrectionBonusDivisor, -kCorrectionBonusMax, kCorrectionBonusMax)`,
then gravity with `kCorrectionLimit`. `depth` is the frame's post-IIR depth, the one its TT
entry claims. Rejected: a weighted moving average (another common form) — it needs a second
constant and a different update shape for no shown gain, while the gravity shape is already in the
tree and tested.

### D5: Constants, compile-time

| Constant | Value | Effect |
|---|---|---|
| `kCorrectionSlots` | 16384 per side | `int16_t [2][16384]` = 64 KiB, `PawnCache`'s size |
| `kCorrectionLimit` | 1024 | `|entry| <= 1024`; gravity bound |
| `kCorrectionBonusMax` | 256 | one update moves at most a quarter of the range |
| `kCorrectionBonusDivisor` | 8 | a 100 cp residual at depth 3 is a bonus of 37 |
| `kCorrectionGrain` | 16 | correction = `entry / 16`, truncated: at most ±64 cp |

At shipped margins, ±64 cp is below the smallest margin it shifts (reverse futility's 100 cp at
depth 1; both margins accept 0), so the
correction can tip a decision near the margin but cannot by itself prune a node whose raw eval
sits a full margin away. All products fit `int32_t` (`1024 * 256`). Tuning these is not this
issue.

### D6: Table, key and lifetime

A small class `CorrectionHistory` in its own header `StratEngine/CorrectionHistory.h`, owned by
`ThreadData` through `std::unique_ptr` beside `pawn_cache`, for the reason that comment gives (a
`ThreadData` stays cheap to move; tests construct `AIPerplex` as a local). Interface:
`int correction(eColor side, BITBOARD wp, BITBOARD bp) const` (centipawns),
`void update(eColor side, BITBOARD wp, BITBOARD bp, int residual, int depth)`, `void clear()`.
The gate in D3 is a free function, `correction_update_allowed(...)`, unit-tested directly as
`should_try_null_move()` is.

**Key:** the multiply-xor-multiply hash in `PawnCache::Slot()`, extracted to a free
`pawn_structure_hash(wp, bp)` in `PawnCache.h` that both call; the slot is its top 14 bits. No tag:
a collision shares a correction, which only blurs it. No `Board` change. Indexed
`[side to move]` because `Evaluate()` is side-to-move-relative.

**Lifetime** (pinned decision 5): zeroed at construction and in `reset_for_new_game()`; never aged;
kept across searches within a game. Lazy SMP helpers get fresh `ThreadData` per game
(`StartNewGame()` clears `helper_tds_`), so they start zeroed too. **Cleared on `SetTuning()`**,
for the reason the TT is: its samples are search bounds the old pruning produced (D3), not pure eval
error. Unlike history, it is not aged between searches.

**Raw eval stays raw.** The TT stores and serves the uncorrected eval
(`storable_static_eval()`); the correction is added after the read, every time.

### D7: Flag

Pinned decision 6. `TUNING_FLAG(correction_history_enabled, false, false, true, true,
"CorrectionHistory", true)` in `SearchTuning.def`, beside the futility entries. Every table read and
write sits behind it, so off is node-identical to `main`. For arm 1, shipping needed an **H1 crossing**:
a lab pass at the game cap without a crossing did not flip the default. On H1 the default would have
flipped to true, the flag staying as a runtime bool. Arm 2's rule is E5's.

**Amended after arm 1 (owner, 2026-11-29).** Arm 1 missed H1 (Arm 1 result), and the code stays for
arm 2 instead of being deleted. If arm 2 also fails its ship rule (E5), the flag, its sub-options, the
class and the call sites are deleted.

## Arm 1 result

Run `46290859580`, `d54e0638` against itself, `CorrectionHistory=true` against `false`: **−0.22 ±
3.03 Elo** at the 26,568-game cap, LLR −2.16, undecided (`Measurements/ci-per-change.md`). The interval
[−3.3, +2.8] rules out the +3 the SPRT was looking for. A re-run of the same arm cannot clear.

Read with the flag-on table summary (PR #1021: mean +3.5 cp, sd 8.5 cp, 57% of reads zero), the arm
moved too few decisions to matter. Four causes, each addressed below or deferred:

- **Weak correction.** Gravity settles near 0.39 of the bias (D4), and `entry / 16` truncates
  most entries to 0.
- **Narrow reach.** Only reverse and frontier futility read it, and reverse futility's TT refine
  overrides part of that.
- **Shallow learning.** Updates come only from frames whose eval was already known (D2), mostly depth
  1–3, where a structural bias largely cancels (A1).
- **Pawn-only key.** Deferred: a material or non-pawn table is a larger change, for after arm 2.

## Arm 2: stand-pat, every-node eval, grain 8

One combined arm, so one lab run tests the mechanism at the reach other engines give it. It lifts
three of Scope's "will not" items: stand-pat correction, forced `Evaluate()`, and the D5 constants.
D1–D4 and D6 hold unless an item below changes them.

### E1: Quiescence stand-pat reads the corrected eval

`quiescence()` keeps the raw eval for every TT store (the beta cutoff store, the best-move store and the
end-of-node store all pass it to `storable_static_eval()`), and sets
`stand_pat = corrected_static_eval(td, raw)` (D1's dead-draw and mate-range rules). Everything
downstream reads the corrected value: the `stand_pat >= beta` cutoff, `best_value`, the alpha raise
and delta pruning's `stand_pat + gain + margin < alpha`. Quiescence never updates the table: its
values are capture-only bounds, not the main-search evidence D3 gates. Off-path cost: one pawn hash
and one table read per quiescence node that is not in check, even when the TT serves the eval. Bench
it (a per-node check has cost ~2% nps before).

### E2: Every main-search node not in check computes its eval

At each `pvs()` frame not in check, `node_eval()` runs before reverse futility, so
`static_eval_known` holds at every depth and at PV nodes. D3's gate is unchanged; it now admits deep
and EXACT frames, the most accurate evidence (D2's code note). The eval reaches the TT through
`storable_static_eval()` as before, so later probes serve it. Cost: one `Evaluate()` per depth ≥ 4
and PV frame without a served eval, a small share of nodes; bench it.

### E3: Grain 8

`correction = entry / 8`, at most ±128 cp. At E|r| = 100 cp the D4 illustration moves from 0.39 to
0.56 of the bias, and fewer entries truncate to 0. **D5's guarantee no longer holds:** 128 cp exceeds
reverse futility's 100 cp depth-1 margin, so a correction can prune a node by itself. Accepted:
that is the reach this arm is testing. With E1 on, the D4 illustration does not hold at all (search
review): quiescence leaves carry the same slot's correction, so the residual stops shrinking as the
entry grows and a steady bias can drive a slot to ±128 cp. The screen reports the spread to show it.

### E4: Options

Three `SearchTuning.def` entries beside `CorrectionHistory`, each read only while it is true, so one
binary carries both sides and `CorrectionHistory=false` stays node-identical to `main`. The forced eval
(E2) also skips exclusion frames, which the gate refuses anyway:

| Entry | UCI name | Default | Range |
|---|---|---|---|
| `correction_history_qsearch` | `CorrectionHistoryQsearch` | false | bool |
| `correction_history_force_eval` | `CorrectionHistoryForceEval` | false | bool |
| `correction_history_grain` | `CorrectionHistoryGrain` | 16 | [4, 64] |

`kGrain` and `kMaxCorrection` become a runtime grain passed to `correction()` (cap = `kLimit / grain`).
`kLimit`, `kBonusMax` and `kBonusDivisor` stay compile-time. Defaults reproduce arm 1.

### E5: Validation and ship rule

- Default (`CorrectionHistory=false`): `Compare-SearchEquivalence.ps1` node-identical to the merge base.
  Arm-1 settings (`CorrectionHistory=true`, sub-options at default) are node-identical to the merge base
  run with the same option.
- Unit tests: stand-pat reads the corrected value while every quiescence TT store keeps the raw eval;
  a forced eval at a PV frame, which no pruner evaluates, lets it teach the table; the grain's cap at 4, 8 and 64; each
  sub-option inert while `CorrectionHistory=false`.
- Screen, descriptive, before the lab (owner's go): `Run-Bench.ps1` nps flag-on against flag-off, and
  the profile table summary extended with a quiescence consumer. Expect the non-zero share and the
  spread to rise well above arm 1's (43%, sd 8.5 cp). If they do not, report that before using lab time.
- Lab: a **Night** batch (owner, 2026-11-29: CI is idle overnight), fixed 36,000 games, `-f games=36000
  -f shards=20`, ±2.60, `Threads=1`, on the arm-2 revision against itself:
  `candidate_uci_options="CorrectionHistory=true CorrectionHistoryQsearch=true CorrectionHistoryForceEval=true CorrectionHistoryGrain=8"`,
  `reference_uci_options="CorrectionHistory=false"`. Dispatched from the PR branch (`--ref`) before
  merge. Verdict to `Measurements/ci-per-change.md`.
- **Ship rule:** a fixed batch has no SPRT, so it passes on Elo − err > 0, the rule the owner set for
  earlier fixed batches (#944). On a pass, the four candidate values become the defaults and the
  options stay as runtime values. Otherwise D7's amended rule deletes everything. A pass ships the combination: which part earned
  it is not attributed, unless the bench cost argues for dropping one.

## Arm 2 result

Run `46321659604`, `affb8ff5` against itself, the four E5 values against `CorrectionHistory=false`:
**+58.55 ± 2.73 Elo**, 36,000 games, interval [+55.8, +61.3], 20 of 20 shards for the candidate. It
passes E5's rule, so the four values became the defaults (one combination, not attributed).

- Flag-off cost: PR #1023's −0.37% Slowdown did not survive `New-OrderedBuildPair.ps1`. A 60-round
  `-Control` series on the ordered pair read **No slowdown**, +0.49% [+0.37%, +0.61%] against the
  geomean of both baseline copies (A/A itself +1.64%). The equivalence run's "newly out of line"
  `node_eval` was a renumbered lambda (`lambda_0` → `lambda_1`, same body, same four call sites),
  so nothing needed a fix.
- Flag on, `Run-Bench.ps1` depth 14, 3 runs per arm: nps −0.4% against flag-off; nodes −0.3% and wall
  clock −4% against the merge base (middlegames −25% to −34% nodes, both endgames +84% and +102%).
  The tree changes, so the nps figure is not a per-node cost.

## Assumptions I cannot verify from the code

- **A1: the table learns pawn structure, not a common offset.** Volume is not the risk: every
  non-PV depth 1–3 frame that reaches reverse futility evaluates. Content is. A depth-1 frame's
  value is built from its children's raw stand-pats, mostly in the same pawn structure, so a
  structural bias largely cancels; what remains is the mover's best-quiet gain (positive by
  selection; `Eval.cpp` has no tempo term), clipped UPPER residuals and tactics. That predicts a
  shared signed offset `c`, which acts as reverse futility margin −c (where the eval leg wins the TT refine's `max`) and
  frontier margin +c. #529 settled the depth-1 frontier margin on a fixed-depth comparison; it did not
  test reverse futility or an Elo-optimal margin. Pawn and single-piece endings learn little (reverse futility
  needs `zugzwang_safe`). Not verified; the flag-on table summary in Validation describes it before the lab.
- **A2: the mechanism's gain in other engines transfers.** Those engines correct more consumers
  (stand-pat, null move, LMR) at higher eval-call density. A precedent, not a forecast; only the
  SPRT verifies it.
- ~~A3~~ **Resolved (Codex review 6):** the lab's pinned fastchess (v1.8.2-alpha, `strength.yml`)
  sends `ucinewgame` to both engines at every game start, after the options, and
  `StartNewGame()` resets `td_` and discards helpers. The table resets per game.

## Invariants

- Flag off: node counts and best moves identical to `main` at `Threads=1`.
- The table is zero after `SetTuning()`.
- The TT's `static_eval` field never holds a corrected eval (its value field may hold frontier's
  corrected floor, D1).
- Within one frame, every consumer reads the same corrected value (D1).
- An aborted frame writes nothing to the table (the update sits below the per-move guard).
- `|entry| <= kCorrectionLimit` and `|correction| <= 64` always; the corrected eval stays out of
  mate range.
- The table is zero after `StartNewGame()`.

## Validation

Tier: search. Flag-off equivalence closes the default path; the lab closes the flag-on value.

- `Compare-SearchEquivalence.ps1 -After <build> -BaselineRef 14632cf93d617bffe505364f8d8299616be38601`
  (the merge base) at default: node-identical.
- **Flag-on plumbing.** `Invoke-UciFixedDepthSearch` (`Scripts/UciDriver.ps1`) sends only
  `Threads`, and UCI does not load `game_settings.json`, so today's bench and profile screens can
  only run the default arm. Add a `-UciOption Name=Value` list to the driver, `Run-Bench.ps1` and
  `Compare-SearchProfile.ps1`, sent as `setoption` before `position`; fail unless the engine echoes
  the accepted value; include the options in `Compare-SearchProfile.ps1`'s resumable request identity;
  cover it in each script's `-SelfTest` (skill `write-powershell`).
- Unit tests: `correction_update_allowed()` for each gate term, both bound-sign cases and the
  EXACT case, including an UPPER frame whose `best_move` is a capture, admitted when
  `best_value < corrected_eval`; `CorrectionHistory` bound under repeated max bonuses of both signs and the
  ±64 cp cap; zero after `reset_for_new_game()`; an injected abort (`SearchTestFixture`'s
  abort injection) leaves the table unchanged; a seeded non-zero correction at the tested frame's own key makes the corrected frontier floor bind
  while that frame's stored `static_eval` still equals `Evaluate()`; an abort before a qualifying
  frame's update leaves that frame's slot unchanged (or a depth-1 fixture whose descendants are all
  quiescence, so a whole-table assertion is valid).
- Flag on: `Run-Bench.ps1` nps and profile-screen node deltas recorded in the PR. The tree
  changes, so the nps delta is not a paired per-node cost.
- Flag on, search-profile build, after a bench: a **descriptive** table summary, counting reads at
  the pruning comparisons only (not training lookups), by consumer and depth — read count, non-zero
  read share, read-weighted mean and the spread around it. A small spread around a large mean
  suggests a common offset (A1); it is a diagnostic for the owner before lab time, not a gate.
  Attribution to pawn structure would need a calibrated constant-correction control, a separate arm
  not planned here.
- Lab SPRT [0, 3] on the candidate revision against itself:
  `candidate_uci_options=CorrectionHistory=true`, `reference_uci_options=CorrectionHistory=false`,
  `Threads=1`; confirm the staged binary hashes and the resolved options in the setup summary.
  **Owner's go required.** Verdict to `Measurements/`.

## Cost

- **Size:** engine 50–200 lines, ~6 files (`CorrectionHistory.h` new, `ThreadData.h`,
  `AIPerplex.cpp`, `PawnCache.h`, `SearchTuning.def`, one test file); scripts 50–100 lines across
  `UciDriver.ps1`, `Run-Bench.ps1`, `Compare-SearchProfile.ps1` and their self-tests.
- **Blast radius:** search tier; `Docs/EngineContracts.md` gains one line.
- **Review:** one code review plus this design's `search-reviewer` pass.
- **Lab:** one SPRT, ~1–4 h of slots.
- **Table summary** (Validation, A1): under 40 lines (per consumer and depth), search-profile build
  only, no Elo effect.

## Harvest

| Decision / rationale | Lands in | Landed |
|---|---|---|
| Raw eval stays raw; correction applied after the read | `Docs/EngineContracts.md` → Search internals, beside the `storable_static_eval()` line | EngineContracts "With `CorrectionHistory` on, the static eval stays raw" |
| One cached corrected value per frame (D1) | source comment at the accessor in `pvs()` | `pruning_eval` comment "Computed once and cached for the frame" |
| Residual, not raw error, and its illustrative ~0.39 shrinkage (D4); the sign gate, UPPER capture rule and frame-only guarantee (D3) | source comments on `CorrectionHistory::update()` and `correction_update_allowed()` | both comments in `CorrectionHistory.h` |
| Constants and their ±64 cp bound (D5) | comment beside the constants | `CorrectionHistory.h` grain comment (64 cp at 16, 128 at 8) |
| Flag semantics, H1-crossing ship rule (D7 as amended) | comment on the `SearchTuning.def` entry | `SearchTuning.def` "Off is node-identical"; the ship rule retired with the pass |
| Arm 1 verdict and why it moved little; arm 2 rationale (E1–E3) | `Measurements/` row detail; source comments at each arm-2 site | ci-per-change arm 1 and arm 2 details; `raw_eval` comment in `quiescence()`, forced-eval comment in `pvs()` |
| `-UciOption` passthrough | each script's `-?` help | `Run-Bench.ps1` and `Compare-SearchProfile.ps1` help |
| Lab verdict | `Measurements/` ledger, headline in `Docs/Changelog.md` | ci-per-change 2026-11-30 row; Changelog "Correction history on by default" |
