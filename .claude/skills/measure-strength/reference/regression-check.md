# Regression check: a change that should cost nothing

For a refactor, a configuration or plumbing change, or anything else meant to leave search alone.
The question is **did anything unforeseen happen**, not "how much faster is it". Two runs, both
against the **merge base**:

1. **Behaviour** — `Compare-SearchEquivalence.ps1 -After <candidate> -BaselineRef origin/main`.
   Node counts, best moves and every `info string` line must match. It builds and caches its own
   baseline. That exe answers equality only; leave it out of the speed run.
2. **Speed** — `Compare-Bench.ps1`, below.

## The paired bench series

1. **Build the baseline the way the candidate was built:** `New-BaselineTree.ps1 [-Ref <sha>]`
   (default `origin/main`). It builds a detached worktree under `%TEMP%` with that tree's own
   `build.ps1 main` and prints the exe; `-Remove` deletes it afterwards. An exe from any other
   build path is a different binary: the equivalence cache's baseline read 7.7% slower than a
   `build.ps1` build of the same commit.
2. **Quiet the machine.** Finish builds and the code review first, then follow
   [the quiet-window rule](../SKILL.md#before-a-local-measurement-quiet-window) at launch.
   Review subagents running beside a series read one pair −14% (#640).
3. **Run** `Compare-Bench.ps1 -Baseline <exe> -Candidate <exe> -BaselineCommit <sha>
   -CandidateCommit <sha>`: 12 rounds of alternating order, about 5 min. Fix `-Rounds` before it
   starts. Its `-?` covers the schedule, the rejections and the verdict rule.
4. **Report its verdict** with the interval line and the output directory's `metadata.json`.

## Reading it

**No slowdown** is done. Report a positive delta as "no slowdown", never as a speedup: timing noise
and placement have not been ruled out.

**Claiming a speedup** — when faster nps is the change's success criterion — needs one **Speedup**
from a predeclared `-Control` series on the placement-equalised pair that
`New-OrderedBuildPair.ps1 -BaselineTree <dir> -CandidateTree <dir>` relinks from both built trees.
Speedup already requires the gain to clear both baseline copies, so that run is its own noise
control; a plain as-built series beforehand is optional screening. The script cannot tell an
ordered pair from an as-built one — that part is yours. Report every series tried, failures
included; the first predeclared run is the answer. An A/A WARNING leaves a Speedup standing.
This covers node-identical changes only. A change that reshapes the tree is judged on wall clock and
Elo, and the script rejects it.

**Unresolved or Slowdown is not yet a slowdown.** If the change added no per-node work, code
placement alone accounts for several percent — #556 read −3.90% over 9 pairs and was pure
placement; #809's −0.60% on a 60-round control read −0.15% relinked. Escalate with one series,
its round count fixed up front:

1. `New-OrderedBuildPair.ps1` on both trees. It fails rather than return a pair whose `pvs` and
   `quiescence` addresses differ. Read its `only in candidate` lines: a per-node helper there was
   inlined in the baseline, and the relink cannot remove that call.
2. `-Control -Rounds 60 -Affinity 4` on the pair it prints, about 35 min, so wait for the
   owner's go. The control arm measures the machine's own noise and the relink removes placement, so
   the one series settles both.

If the relink fails, run step 2 on the as-built exes and report its verdict as placement-unruled.
Only a delta that survives the relink is a slowdown, and then find it before shipping.

For a default-off option the lab is still deciding, hold this escalation until the lab verdict: its
cost at the default matters only if the lab parks it and the code merges anyway.
