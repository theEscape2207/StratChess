# History pruning beyond depth 3: domain widening for one lab arm — Design

**Issue:** #1070

## Goal

`HistoryPruningMaxDepth` stops at 3, so whether pruning negative-history quiets at any depth gains
Elo cannot be measured. Raise the option's maximum so that one option-only lab run can answer it. The
default, and the shipped search, do not change.

## Review focus

- D2: the deep band reuses the shipped fail-low store. Is a lab run on that rule a fair test, or does
  the store alone decide the result?
- D1: a UCI option now admits values nobody has shown to be good.

## Scope

**This change will:**

- raise the maximum of `HistoryPruningMaxDepth` from 3 to 64;
- correct the comments and contract text that give 3 as the limit of the fail-low argument.

**This change will not:**

- change the default (2), the threshold, any guard, or the store in `pvs()`;
- add a no-store or reduced-depth store;
- run the lab. The owner dispatches it.

## Decisions

### D1: maximum 64, not `MAX_PLY` or a small band

64 is past any depth a 10+0.1 game reaches, so it means "no limit"; `MAX_PLY` would add nothing. One arm
at no limit has the largest point estimate in the node screen. Rejected: a band such as 4 or 6, whose node
change at fixed depth was -2.0% ± 5.1 and +0.2% ± 5.4 at depth 12 on the profile screen, against
-4.7% ± 5.3 at no limit. None is resolved from zero. The arm includes depth 3, which lost, so a null or a
loss rejects "no limit", not every band from 4 up. Stopping there is a budget decision, not a proof.

### D2: keep the shipped store rule at every depth

A skipped fail-low claims alpha and stores UPPER, as at depth 1-2. There is no depth-monotonic argument
for that at any depth: history is not a function of the position. The lab justified it for the shipped
band, and the lab is what judges the wider one. Rejected: no store, or a reduced-depth store. Either
adds a second rule to `pvs()` before there is evidence of a gain. No store also drops the entry's best
move, which keeps internal iterative reduction off on later visits.

What grows with the band: a deeper UPPER entry answers more probes, can turn ProbCut away at more depths
(`ProbCutTtSkipProvenOnly` trusts UPPER entries), and feeds correction history a raised value at a larger
depth weight. Null-move children become eligible at every depth, scored without the one-ply continuation
row. And a wrongly negative score loses most of its recovery: a skipped move gets no bonus or malus, and at
no limit only exempt frames and moves, a better continuation context and ageing bring it back. The
probe's 0.02-0.09% miss rate at depth ≥ 4 predates history pruning and does not cover that. The lab arm
measures all of these together, so a loss cannot be pinned on the store.

## Assumptions I cannot verify from the code

- "64 is past any depth a lab game reaches." Checked: the deepest recorded move is 20 over 6.7M moves in
  the four newest lab PGN sets. A frame above depth 64 would simply not prune.

## Invariants

- At the default, the search is node-identical to `origin/main`.
- 64 is accepted over UCI and 65 is refused.
- At 64 the search completes without an assertion failure.

## Validation

- `Compare-SearchEquivalence.ps1` against `origin/main`: identical.
- Unit tests for the domain edge and for eligibility at depth 64 and 65.
- A Debug build searches the bench positions at `HistoryPruningMaxDepth=64`.
- Elo: none needed to merge, since the default is unchanged. Afterwards, one fixed 36,000-game run of 64
  against 2 on the same commit. The default moves only if Elo − err > 0; otherwise the maximum goes back
  to 3.

## Cost

Cost: minimal

## Harvest

| Decision / rationale | Lands in |
|---|---|
| Why the maximum is 64 while the default is 2; lost recovery | comment in `SearchTuning.def` |
| The store has no depth argument; what a deeper band exposes | `Docs/EngineContracts.md` |
| Lab plan and ship rule | issue #1070 |
