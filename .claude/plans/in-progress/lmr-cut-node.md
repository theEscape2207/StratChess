# LMR: one more ply at expected cut nodes — Design

**Issue:** #1059

## Goal

`pvs()` reduces every non-PV late quiet by the same formula. Stronger engines reduce harder at
nodes expected to fail high, where a late quiet is least likely to matter. The engine cannot tell
those nodes apart: it has no cut-node flag. #1016 showed R is a live lever here (`LmrCapSlack=1`,
+3.19 ± 2.63). This change adds the flag and a default-off option to test one extra ply there.

## Review focus

- **D1, the cut-node rule.** Two rules are reasonable, and the search profile already uses the other
  one. This is the decision most likely to be wrong.
- **D3, null-move and verification children are non-cut.** That contradicts the issue body, which
  says to pass true.
- **Assumption A1:** the extra ply has room under the `depth - 1` cap.

## Scope

**This change will:**

- Add a `bool cut_node` parameter to `AIPerplex::pvs()`, set at every call site per D1/D3.
- Add `LmrCutNodeExtra` (spin, default 0, 0..1). At 1, a reduced quiet at a cut node gets
  one more ply of R, before the history shift and under the existing cap (D2).
- Add a search-profile reach counter (Validation) and pass `cut_extra` to `record_lmr_reach()`.
- Add unit tests, an `EngineGuide.md` entry and a Changelog line.
- Run one CI lab SPRT [0, 3], option-only against the same commit, if the reach probe clears. Ship
  (default 1) on H1, or when Elo − err > 0 at the cap. Otherwise delete the option and the flag.

**This change will not:**

- Change the search profile's node-type model (`NodeTypeStats::expected[]`). See D4.
- Use the flag for anything except LMR (no cut-node IIR, no pruning changes).
- Change the PV re-search, the TT key, or any TT store. The stored `NodeType` tag stays derived from
  the bound, as now.

## Decisions

### D1: The cut-node rule is alternation, as the issue says

The root and PV nodes are non-cut. A null-window child gets `!cut_node`. The first-move call site
(`AIPerplex.cpp:762`, shared by PV and non-PV frames, the singular-extended hash move included)
passes `is_pv_node ? false : !cut_node`; a blanket `false` would silently make every non-PV
first-move child an all-node. `pvs()` asserts `!(is_pv_node && cut_node)` on entry. A PV node's later moves are therefore searched as cut nodes, and the type
alternates down a null-window line. This holds for all three null-window searches of a move: the
reduced search, the full-depth re-search and the unreduced null-window search.

Rejected: the Knuth-Moore rule the search profile uses (`NodeTypeStats::expect_move_child()`). Given
the same parent label, the rules differ in one case: a child at move index 1 or more of a cut-labelled
parent is cut under Knuth-Moore and all under alternation. The difference then propagates down the
line, since that child's own non-PV children flip too. So alternation both adds reductions Knuth-Moore
would skip and skips ones it would add. Knuth-Moore may guess the root case better: a cut node whose
first move failed is turning into an all-node. Alternation is kept because it is the issue's rule and
the one with outside use. The probe counts both directions of disagreement, so the owner can see
whether switching rules would recover reach.

### D2: The extra ply goes on the base, before the history shift, under the cap

`lmr_reduction()` gets an `int cut_extra` argument (0 or 1):
`base = min(max(1, trunc(raw)) + cut_extra, cap)`, then the existing history shift
`clamp(base - score / history_divisor, 1, cap)`. The floor comes before the extra, so at
`LmrLogBase=0` a zero truncated base still gains the ply.

Rejected: `min(R + 1, cap)` after the history shift. At the default `LmrHistoryDivisor` of 64, the
shift is nearly a sign switch, and adding the ply after it would override the relief a good-history
quiet gets. Before the shift, a sufficiently positive score still reaches R = 1; a marginal one
does not (depth 4, move index 4, score +64 gives R 1 at option 0 and 2 at option 1). #848's -13.7
(easing reductions at improving nodes) shows capped reductions are sensitive; the effect of
overriding history at cut nodes is unmeasured. It is the fallback if the probe shows too little reach.

Rejected: going past the cap. At `LmrCapSlack=1` the cap is `depth - 1`, so a deeper R reaches
quiescence just as R = `depth - 1` does. Past the cap there is nothing to gain.

### D3: Null-move and singular-verification children are non-cut

The issue says to pass true for both. Both searches are there to prove a fail-low: the null-move
child must fail low for the pass to cut, and the verification must fail low for the extension. So
they are all-nodes by expectation. The search profile classes them as All for that reason. A
false-negative cut flag costs only a ply that was not reduced, so false is the safe side.

### D4: The search profile keeps its own Knuth-Moore tracking

The profile's `expected[]` array and the new flag answer different questions until the lab decides.
Merging them now would change what `nodetypes` and `cutfaillow` report, and break comparisons with
earlier profiles. If the option ships, a follow-up can decide whether the profile should read the
flag. If it does not ship, the flag is deleted and nothing is left behind.

## Assumptions I cannot verify from the code

- **A1: The extra ply changes enough reductions to be worth a lab run.** Not verified, and the
  domain review doubts it. Three filters stack: the frame must be cut-labelled and reach a late quiet,
  the base must sit below the cap (at today's defaults it reaches the cap from move index 4 at depth 3,
  9 at depth 4, 17 at depth 5, 29 at depth 6, 48 at depth 7), and the history shift must not clamp R.
  (In an old depth-8 profile fixture 7,412 of 7,713 move-loop fail-highs came on move 0; that does not
  count alternation-cut frames that fail low, so it bounds nothing here.) The probe measures realised
  reach; the ~2% cut-off is the owner's spending threshold, not a power calculation, since the
  reach-to-Elo relation is unknown.
- **A2: The heuristic pays with alternation labels.** Not verified; the lab run answers it. It says
  nothing about Knuth-Moore labels, which would need their own arm.

## Invariants

- At `LmrCutNodeExtra=0` the search is node-identical to `origin/main`.
- The flag never enters the TT key, an entry, or any store decision.
- R stays within `[1, lmr_cap()]`, so the `depth - 1 - R >= 1 - lmr_cap_slack` assert stands
  unchanged.
- The PV re-search is unchanged: it passes `is_pv_node = true`, and its frame ignores the flag.

## Validation

Engine tier, `search-reviewer` on the diff.

- `Compare-SearchEquivalence.ps1` at option 0: node-identical.
- `[search][lmr]`: `lmr_reduction()` with `cut_extra` 0 and 1 at small depths, the cap binding,
  and a positive history score still giving R = 1. An option-reaches-`pvs()` test in the style of
  the existing divisor test: node counts differ at option 1.
- `SearchTuningTests`: parse, range and the `option name` line.
- `Compare-Bench.ps1` (interleaved `Run-Bench.ps1`) at option 0 against main, Release builds,
  uncertainty recorded: the lab's same-binary arms share the threading cost, so this is the only place
  it shows. A repeatable slowdown is carried into the ship decision.
- **Reach probe, before the lab.** A new optional search-profile line, `info string lmrcut`, leaving
  the `lmr` line's schema alone (`Compare-SearchProfile.ps1` anchors its five fields). It counts, over
  LMR attempts with R(1) and R(0) evaluated on the same move, depth, score and tuning: `raised`
  (R(1) > R(0) under alternation), and the two disagreement directions (raised under alternation but
  not Knuth-Moore, and the reverse). Reach = `raised` / `lmr reduced`, pooled. The line is registered
  in `Compare-SearchProfile.ps1` (absent on older builds = unknown, parser self-test covers both) and
  in `Compare-SearchEquivalence.ps1`'s optional-key list. `record_lmr_reach()` takes `cut_extra`, so
  at option 1 `capped` includes bases the extra pushed to the cap. Run on the bench positions at depth
  13 at option 1. Under ~2% reach, the lab is not requested as designed; the owner chooses between
  after-shift placement, Knuth-Moore labels, or parking.
- The lab: `sprt=true`, `games=26568`, 18 shards, ~1–4 h (~4 h at the cap), 18 of 20 slots,
  candidate option `LmrCutNodeExtra=1`, reference pinned to the same SHA at option 0. Ship on H1, or
  Elo − err > 0 at the cap. Owner's call to start.

## Cost

- **Size:** 50–200 lines, mostly tests. 13 `pvs()` call expressions plus four direct fixture calls,
  `AIPerplex.{h,cpp}`, `AIPerplexRoot.cpp`, `SearchTuning.def`, `SearchTelemetry.h` (the `lmrcut`
  line), `SearchTestFixture.h`, two test files, `Compare-SearchProfile.ps1` and
  `Compare-SearchEquivalence.ps1`, and docs.
- **Blast radius:** Engine tier. Every `pvs()` caller changes signature.
- **Review:** search-reviewer on the doc and on the diff.
- **Lab:** one SPRT, up to ~4 h, 18/20 slots. Needs owner approval, and only after the probe clears.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1 alternation rule, and why not Knuth-Moore | source comment at the `pvs()` parameter |
| D2 before the history shift, under the cap | comment on `lmr_reduction()` |
| D3 null and verification children non-cut | comment at those two call sites |
| D4 two node-type models coexist | comment on `NodeTypeStats`, if shipped |
| reach probe numbers | the PR body and the lab row's note |
| lab result | `Measurements/ci-per-change.md`, Changelog headline |
