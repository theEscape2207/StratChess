# LMR: reduce late quiets at PV nodes below the root — Design

**Issue:** #1195

## Goal

Late move reduction (LMR) skips PV nodes. The exemption dates from the first LMR, and #1010's triage
found no issue, PR or ledger row that tested it. On `c13010cc` the null-window searches of late
quiets at PV nodes hold 72.3% of all nodes at depth 15, and 97.8% of them fail low
([#1010](https://github.com/theEscape2207/StratChess/issues/1010#issuecomment-8100346169)). This
change reduces them behind a default-off option and lets one lab run decide.

## Review focus

- **A1, the risk that decides it:** a reduced search can miss the move that should have replaced the
  PV move. The rate of missed PV re-searches is measured (D1), but not what one costs in Elo.
- **D1, how much to reduce.** The full non-PV reduction saves more nodes and passes the same tactical
  suite, but misses more. Which side of that trade wins is a judgement until a lab run.
- **D4, off under `UCI_LimitStrength`,** although the two latest LMR changes stay on there.

## Scope

**This change will:**

- Add `LmrPvNodes` (check, default false; `lmr_pv_nodes_enabled` in `SearchTuning.def`, bound in JSON).
  When true, `pvs()` also applies LMR at PV frames with `ply > 0`, by D1's amount.
- Turn it off while `UCI_LimitStrength` is on.
- Keep the `lmrhistory` and `lmrcut` profile counts correct at PV frames (D5).
- Add the tests and docs named below, and run one strength-lab batch.

**This change will not:**

- Reduce at the root, or change which moves are exempt: captures, promotions, killers, checking moves
  and evasions stay at full depth.
- Change the re-searches, `lmr_reduction()`, or any LMR constant. #1196 re-screens `LmrLogDivisor` if
  this ships.
- Add a PV-specific profile line. The `lmr` line will mix both node kinds while the option is on.

## Decisions

Numbers marked *probe* come from a throwaway build of `c13010cc`: the 200 positions of
`Tests/profile-screen.fen`, depth 15, `Threads=1`, `Hash=64`, no tablebases. Node changes are geometric
means with bootstrap 95% intervals. Diff, scripts and raw data:
`DesignRecords\1195 - lmr-pv-nodes.probe\`. Miss rates come from the domain review's own probe, on the
same positions and depth: it re-searched every 32nd reduced fail-low at full depth, and a miss is one
that then beats alpha in the null window. That is a lost chance of a PV re-search, not a proven change of
move or score: the full window can still refute it.

### D1: R at a PV node is the non-PV value minus one, at least 1

| R at PV nodes below the root | Nodes against `main` (*probe*) | Reduced fail-lows missed | Exe tactical suite (*probe*) |
|---|---:|---:|---:|
| **`lmr_reduction()` − 1, at least 1** | −48.6% [−51.4, −45.5] | 1.09% | 36 / 36 |
| `lmr_reduction()` unchanged | −56.4% [−59.0, −53.7] | 1.83% | 36 / 36 |

For scale, the non-PV reductions that ship today miss 0.61%. Minus one takes most of the saving
and stays under twice that rate; the unchanged value is at three times it. We expect a miss to cost more at a PV node, because it can
change the move or score passed up to the root; that is a hypothesis. The lab run decides D1 against
off, not D1 against the unchanged value.

Rejected: the unchanged value, for its miss rate. It is the natural second arm if this one ships.
Rejected: also stopping a bad history score from raising R at PV nodes. It changes nodes by +3.4%
[−1.9, +9.1] at the same miss rate (1.06%).
Rejected: a separate base for PV nodes. It adds constants to tune before we know that reducing here
gains at all.

### D2: The root is exempt, in every search of it

The test is `ply > 0`. It covers each aspiration retry and each `MultiPV` rank, because every rank is its
own search from ply 0 (`search_root_set()`). Below the root, PV nodes reduce the same way in every rank.

A missed reply at ply 1 can make the root move above it look too good, and the aspiration retry is no
independent check, because it reduces the same way and reads the same table. Misses at ply 1 are not
elevated: 0.62% (17 of 2,731).

Rejected: reducing at the root too. #1010's prototype did so with the same R and saved more (−62.8%), but
failed 4 of 36 tactical positions; two of them needed depth 16 instead of 10. A smaller R at the root
is untested. It would be its own experiment, since its risk is the move played and not a line's score.

### D3: The re-search order stays: reduced, then full-depth null window, then full window

Rejected: going from a reduced fail-high straight to the full window. It shows no node saving (*probe*:
+3.9% [−1.7, +10.1] against D1's variant). The null-window step is a cheap filter: it rejects 46% of the
reduced fail-highs before they cost a PV search, where TT cutoffs are not allowed.

### D4: The option is off while `UCI_LimitStrength` is on

`UciHandler::effective_tuning()` forces it false, as it does for razoring and ProbCut. Limited levels
search to a fixed pick depth. There a reduction buys no extra plies and only makes the same depth
shallower, so the `UCI_Elo` labels would drift.

Rejected: leaving it on, as `LmrCapSlack` and `LmrCutNodeExtra` are. This change moves far more of the
tree than either. The clock-bound levels (14 and up) give up the gain, a trade already accepted for
razoring and ProbCut.

### D5: `pvs()` subtracts the ply; `lmr_reduction()` keeps its signature

At a PV frame `pvs()` passes the formula's R through a small pure helper, `lmr_pv_reduction(R)`, which
returns `max(1, R − 1)`. `record_lmr_reach()` gets the formula's R, so the subtracted ply is not counted
as a history adjustment. `record_lmr_cut_reach()` gets `is_pv_node`: today it assumes a non-PV frame
and would read a node-type slot that is meaningless at a PV one, inflating `kmonly`.

Rejected: a ninth parameter on `lmr_reduction()`. The ply has to come off after the cap and the history
shift, so it does not interact with anything inside the formula.

## Assumptions I cannot verify from the code

- **A1: The plies gained are worth more than the late PV quiets missed. Not verified.** At 1.5 M nodes
  the option reaches 1.50 plies deeper [1.33, 1.66], but those plies are shallower ones. The feared
  case, a PV node where no move has beaten alpha yet, misses no more than the rest: 0.95% against
  1.17%. How much score a miss loses is unknown. The lab run settles it; Elo is unknown until then.
- **A2: The depth-15, one-thread probe describes lab games. Partly verified.** Lab games reach about
  depth 13, where the saving is 49.5% [46.2, 52.6]. Behaviour at more threads is
  untested until the pre-lab check below.
- **A3: Limited levels would lose strength with the option on. Not measured**, and D4 makes it moot.

## Invariants

- With `LmrPvNodes=false` the search is node-identical to `origin/main`.
- No move is reduced at `ply == 0`.
- With `lmr_min_depth` at least 3, a reduced search from a PV frame starts at depth 1 or more, never in
  quiescence. An assert beside the existing one states it.
- A score that raises alpha at a PV node still comes from a full-depth, full-window search.
- No new persistent write: the existing abort check after the re-searches covers the added search.
- Intended change: what a PV frame stores rests on reduced searches, as a non-PV frame's already does.
  That covers the "nothing is better" half of an EXACT entry, an UPPER bound, and the correction
  history learned from it.

## Validation

Engine tier, with `search-reviewer` on the diff.

- **Off is identical:** `Compare-SearchEquivalence.ps1` against `origin/main`.
- **Unit tests** (`SearchLmrTests.cpp`), option on: a PV frame at ply 1 reduces exactly the late quiets
  a non-PV frame does, and none at ply 0; killers, checking moves and evasions stay exempt. A sweep of
  `lmr_pv_reduction()` over depth, move index, score and cap slack: R ≥ 1, and from depth 3 the child
  depth is at least 1. Exact values: 1 → 1, 2 → 1, 4 → 3. Option off: a PV frame reduces nothing.
- **The right R reaches the child:** one fixed option-on search whose node count changes if `pvs()` uses the
  unmodified R or a constant 1. Show both mutations diverging once, and compare the count once with the
  archived probe's D1 mode.
- **Profile tests:** `adjusted_less` is 0 where the subtracted ply is the only change; passing the
  reduced R instead counts 21 of 21. `kmonly` is 0 at a PV frame of depth 4 or more whose node-type
  slot is seeded with `Cut`. A frame entered directly leaves that slot unset and passes without the
  fix, so remove the guard once and watch this test fail.
- **JSON tests** (`SearchTuningTests.cpp`): the member joins the layout checks, and both Boolean values
  parse into it. An unbound key is silently ignored, so UCI tests alone would not notice.
- **UCI tests:** the `option name` line, the parse, and that limiting forces the option off and then
  restores the user's value.
- **Speed:** a bench pass with the option off, to show the extra condition costs nothing measurable.
- **Before the lab, option on:** flip the default locally and build both executables, because the tactical
  runner takes the default tuning and no UCI option reaches it. Run `tactical test`,
  `tactical stability 10 tactical_test_cases.json 4` and the extended test suite, then restore the
  default. The probe already ran the extended suite: 1,143 of 1,144 cases pass. The
  one failure is a test artefact: "a nonzero divisor reaches the search" compares divisor 256 with 0
  on a depth-8 tree now too small to show a difference. It needs divisor 64, which does differ there.
- **The lab:** one Max run (fixed-size, 20 of 20 slots) from this branch, `LmrPvNodes=true` against the same
  commit with it off. It passes at Elo − err > 0. The owner gave the go on 2026-12-26 and chose Max over
  the planned Full run because CI is free tonight.
- **After it:** a pass flips the default in the same PR. Otherwise the option is deleted and only the
  ledger row merges. Either way #1010 closes; without a pass, #1196 closes too.

## Outcome (2026-12-28)

The lab passed: +21.43 ± 2.64 Elo, 36,000 games, run 52014219446, candidate and reference both `0bad69ce`.
`LmrPvNodes` defaults to true. **A1 is settled** for one ply less than the non-PV reduction against none;
D1's unchanged value is #1199, still unmeasured. **A2** held in direction: lab games reached 1.18 plies deeper.
More than one thread had only the tactical stability run, no Elo.

## Cost

- **Size:** 50–200 lines, mostly tests. Engine code is under 50: `AIPerplex.cpp`, `SearchTuning.def`,
  `UCIHandler.cpp`.
- **Blast radius:** Engine tier. `EngineGuide.md` (the option, the limiting note, and that the
  `lmr*` lines are not comparable between option on and off), `EngineContracts.md` (the two places that
  list what limiting turns off) and the `StrengthLimit.h` header comment. No gate or skill changes.
- **Review:** `search-reviewer` on this document and on the diff, plus the code review.
- **Lab:** one Max run, ~5 h on 20 of 20 slots.
- **Optional, not planned:** a `lmrpv` profile line with reduced, re-searched and confirmed counts at PV
  frames. About 40 lines with its parsers. The probe has answered what it would tell us for now.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1 why one ply less, D2 why the root is exempt | source comment at `apply_lmr` in `pvs()` |
| D3 the null-window step filters reduced fail-highs | source comment at the re-search |
| D4 off while limiting | `EngineContracts.md`, the `effective_tuning()` comment |
| D1's unchanged-R arm | #1199 |
| The lab verdict | `Measurements/ci-per-change.md`, `Measurements/lab-depth.md`, a Changelog headline |
