# Mate-distance pruning — Design

**Issue:** #1231

## Goal

Once the search has found a mate, it still searches every other root move to full depth, although only a
faster mate could change anything. Margin-based pruning is off against a mate score, so those moves are the
most expensive in the tree. In WAC.241 the mate is scored at 27M nodes and the depth is unfinished at 200M; the
unfinished depth is then discarded and another move is played. The search should stop where no faster mate is
possible.

## Review focus

- D1 and the transposition-table argument under it: a bound that came from the cut is stored by a parent and
  read at another ply.
- D3: a singular verification frame gets no guard of its own.
- Whether the two comparisons per node cost measurable nps (Validation).

## Scope

**This change will:**

- cut a `pvs()` frame below the root whose window no mate distance can enter;
- add the flag `MateDistancePruning`, default true;
- add tests for the cut, the stored bounds and a search that now finishes its mate depth.

**This change will not:**

- touch `quiescence()` (D4);
- narrow the window of a frame it does not cut (D2);
- change how an interrupted depth is accepted (#1229 measured that and dropped it);
- help a mate the search never finds (WAC.293, WAC.145, WAC.163).

## Decisions

### D1: Cut on the distance from the root, and store nothing

At ply p the side to move scores at least `-Mate + p` (it is mated now) and at most `Mate - p - 1` (it mates
with this move). With `alpha < beta`, the frame is cut in exactly two cases:

| Case | Returns | Why it is a valid bound |
|---|---|---|
| `alpha >= Mate - p - 1` | `alpha` | upper bound: no score here is higher |
| `beta <= -Mate + p` | `-Mate + p` | lower bound: no score here is lower |

**A parent may store the result, at any depth, and any ply may read it.** The table stores a mate score
relative to the storing node, and both bounds are statements about the node alone:

- First case: relative to the cut node, the value is at least `Mate - 1`. "This node mates in one move at
  best" holds for every position at every ply.
- Second case: relative to the cut node, the value is exactly `-Mate`. "This node is at worst mated now" also
  always holds.
- An ancestor k plies above takes the minimum and maximum of such bounds and the scores of searched moves. A
  cut leaf contributes "no mate for this side within k plies", measured from the ancestor. The distance from
  the root decides only **where** the tree is cut, never what the returned bound claims.

So no store needs suppressing. Other stored scores keep the limits they have today: path-dependent draws, and
selective pruning above the cut.

A cut child can only make its parent fail high or low, never produce an exact score: the first case returns the
parent's `beta`, the second a value at or below the parent's `alpha`.

The parent's scout at a PV node would be the exception, since its child's alpha is `-(alpha + 1)`. It cannot be cut:
after the first move alpha is at least `-Mate + q + 2` at parent ply q, and the cut needs `alpha + 1` at or below that.

Known side effect, accepted: a parent whose child was cut stores a true but nearly empty bound (such as `-Mate + 2`) at
full depth, where it used to store the child's searched score. It answers nothing in an ordinary window, and the
same-key rule can decline a shallower, more useful entry over it. Killer and history credit does not change: every legal
move already cuts against a beta that low.

Rejected: suppressing the parent's store. It needs a flag passed up the tree and protects nothing.

### D2: Test the window, do not narrow it

The issue describes a clamp. The frame is cut when the clamped window is empty and is otherwise searched with the
window it was given. `pvs()` classifies its result against the caller's window, so a narrowed one would report a
bound the caller did not ask about; the comment at the TT cutoff rejects narrowing for the same reason. At a
null window there is nothing to narrow. The measured version worked this way too.

### D3: No special case for a singular verification

A verification runs at its parent's ply with the window `[singular_beta - 1, singular_beta]`. Its base is a TT value
inside `±Proven_Threshold` (28488), lowered by `SingularMarginFactor * depth`, at most 256 at the default
factor of 1. The cut needs a bound beyond 29744. It therefore cannot fire there. At a sweep value of the factor
far above the default, `singular_beta` can drop below `-Mate + p`; the verification then fails high, so the move gets no
extension. Multi-cut refuses a mate-range beta, so nothing is returned from it.

Rejected: an exclusion guard. It would be a per-node test for a case no shipped setting reaches.

### D4: Leave `quiescence()` alone

`pvs()` tests before it hands a depth-0 frame to quiescence, so a hopeless leaf never enters it. Inside quiescence,
against a mate-range alpha most captures are delta-pruned. Promotions and captures in thin endings are still searched, but
each child stands pat at once unless it is in check. Against a low mate-range beta the stand-pat cuts at once. The saving is small, and
every quiescence node would pay for the test.

### D5: Placed after the draw test, before the horizon, never at the root

- After the draw test, so a repetition still returns the draw score.
- Before the depth test, the TT probe and the tablebase probe, which it saves.
- Not at ply 0: the root must return a move and a score.
- The PV row is already cleared at that point, so a cut PV child leaves an empty line, as a TT or tablebase return does.

### D6: A default-true runtime flag, `MateDistancePruning`

It lets a test and the lab compare on and off in one binary, like the other pruning rules. `UCI_LimitStrength` does not
override it: it changes only trees where a mate bound enters some window, and 750 random endings at fixed depth 8 and 12
showed no clear direction (domain review).

Rejected: no flag. The regression test could then not show that the cut is what ends the search.

## Assumptions I cannot verify from the code

- **The node savings.** Measured with a throwaway version of this cut (#1231): WAC.241 solved in 4 of 4 runs instead of
  0, and 988 of 1,000 lab-game positions node-identical at depth 16. Repeated on the final code, see Validation.
- **No Elo loss.** Not known. Only a lab run answers it, and the owner has not approved one.

## Invariants

- A search in which the cut never fires is node-identical with the flag on and off. One in which it fires can differ
  later in ordinary windows and in its root score, through the TT, killers and history.
- A value returned by the cut is a true bound for the node in any window and at any ply.
- The cut frame writes nothing: no TT store, PV, killer or history.
- The root is never cut.

## Validation

Engine tier.

- **Unit:** both cases and their edges, one point either side; the root exempt; no store from the cut frame.
- **TT reuse:** a parent entry made by the cut, read at a smaller and a larger ply, is checked against the known mate
  distance of a forced mate in 2, as UPPER for the mating side and LOWER for the mated one.
- **Regression:** a short mate position finishes its mate depth in under half the nodes with the flag on, compared in one
  binary. WAC.241 itself is too slow for a unit test and is checked on the final binary.
- **Node identity:** `Compare-SearchEquivalence.ps1` against `origin/main`, and 1,000 lab positions on and off. A temporary
  cut counter must read above zero in every position that differs; those positions are listed and inspected.
- **Spike comparisons repeated on the final binary:** the five mates, WAC and ECM at 2M nodes, 1,000 lab positions.
- **Speed:** `Compare-Bench.ps1` against `origin/main`; a loss beyond noise stops the change.
- **Elo:** the fixed-length harm gate (skill `measure-strength`), 26,568 games, ships unless Elo + err < 0. **Needs the
  owner's approval**; the PR states it as pending.
- **`UCI_LimitStrength`:** fixed-depth play changes only where a mate is in the window.

## Cost

- **Size:** under 50 engine lines, about 150 test lines; 5-7 files.
- **Blast radius:** Engine tier; one new UCI option; EngineGuide and EngineContracts.
- **Review:** full code review plus `search-reviewer` on design and diff.
- **Optional parts:** none.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1 why the bounds are valid at any ply; D2 no narrowing; D5 placement | comment at the cut in `pvs()` |
| D1 a parent stores a bound built on the cut; D3 | `Docs/EngineContracts.md`, Search internals |
| D4 quiescence has no cut | the same contract entry |
| D6 the option | `Docs/EngineGuide.md` |
| Measured before/after | `Docs/Changelog.md`, PR body |
