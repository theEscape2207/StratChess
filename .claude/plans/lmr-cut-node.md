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
- Run one CI lab SPRT [0, 3], option-only against the same commit. Ship (default 1) on H1, or when
  Elo − err > 0 at the cap. Otherwise delete the option and the flag.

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

Rejected: the Knuth-Moore rule the search profile uses (`NodeTypeStats::expect_move_child()`). The two
rules label about the same share of frames cut, and differ in one case only: a child at move index 1
or more of a cut-labelled parent. Knuth-Moore calls it cut, alternation calls it all. Knuth-Moore may
guess that case better: a cut node whose first move failed is turning into an all-node. Alternation is
kept as the conservative side (a missed cut label costs only an unreduced ply), and the probe below
counts the reductions where the two rules disagree, so the lab result can be read against it.

### D2: The extra ply goes on the base, before the history shift, under the cap

`lmr_reduction()` gets an `int cut_extra` argument (0 or 1). It is added to the truncated base, and
the result is capped at `lmr_cap()`. The history shift is applied afterwards, as now.

Rejected: `min(R + 1, cap)` after the history shift. At the default `LmrHistoryDivisor` of 64, the
shift is nearly a sign switch: a clearly positive score gives R = 1. Adding the ply after the shift
would override that. Easing capped reductions lost 13.7 Elo (#848), so cut nodes should not lose
the history relief either. Before the shift, a good-history quiet keeps R = 1, and the extra ply
reaches the moves the base would already reduce.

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

- **A1: The extra ply changes enough reductions for a [0, 3] SPRT to decide.** Not verified, and the
  domain review doubts it. Three filters stack: the frame must be cut-labelled and reach a late quiet
  (a cut node cuts on move 0 about 96% of the time), the base must sit below the cap (at today's
  defaults the base reaches the cap from move 4 at depth 3, move 9 at depth 4, move 17 at depth 5,
  and never below move 32 from depth 7), and the history shift must not clamp R to 1 or the cap.
  Settled by the probe in Validation before the lab is requested.
- **A2: Alternation transfers to this engine.** This is taken on trust from other engines and is
  not verified. The lab run settles it.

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
- `Run-Bench.ps1` nps at option 0 against main, because the extra parameter adds per-node work.
- **Reach probe, before the lab.** A search-profile counter on the `lmr` line: reductions whose R
  `cut_extra` raised, and reductions where alternation and the profile's Knuth-Moore label disagree.
  `record_lmr_reach()` takes `cut_extra` too, so `capped` and `more` stay right at option 1. Run on
  the bench positions at depth 13 at option 1. If R changes on under ~2% of reductions, the lab is
  not requested as designed; the owner decides between placing the ply after the history shift or
  parking the issue.
- The lab SPRT [0, 3] (owner's call to start), option-only against the same commit.

## Cost

- **Size:** 50–200 lines, mostly tests. About 12 `pvs()` call sites, `AIPerplex.{h,cpp}`,
  `AIPerplexRoot.cpp`, `SearchTuning.def`, `SearchTestFixture.h`, two test files, and docs.
- **Blast radius:** Engine tier. Every `pvs()` caller changes signature.
- **Review:** search-reviewer on the doc and on the diff.
- **Lab:** one run, about 3 h, 18/20 slots. Needs owner approval.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1 alternation rule, and why not Knuth-Moore | source comment at the `pvs()` parameter |
| D2 before the history shift, under the cap | comment on `lmr_reduction()` |
| D3 null and verification children non-cut | comment at those two call sites |
| D4 two node-type models coexist | comment on `NodeTypeStats`, if shipped |
| reach probe numbers | the PR body and the lab row's note |
| lab result | `Measurements/ci-per-change.md`, Changelog headline |
