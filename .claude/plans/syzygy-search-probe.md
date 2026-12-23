# Syzygy probe in the main search — Design

**Issue:** #1175 (the spike whose results this builds on). Follows the root probe, #101 / PR #1174.

## Goal

The root probe acts only once five men are on the board, so it cannot help with the trade that gets there.
The spike replayed 36,276 positions from the last 6 plies before five men, at the depth each game reached.
Probing in the main search cut moves that lose the result from 517 to 74, a net 85.7% [82.2, 88.8]. Against
the +2 Elo ceiling that is at most about +1.7 Elo, and only for users who have the tables. It is an estimate
from replayed positions, not a match result.

Everyone else gets no gain and pays the per-node check. The prototype cost them 0.26% nps [0.17, 0.35], by
the rule of thumb about 0.3 Elo. **Whether that trade is worth it is the owner's call at approval.**

## Review focus

- **D4**: whether the pruning guards should treat a table score as proven, like a mate. The spike did not
  measure this, so a comparison decides it.
- **D3**: a table win is scored by distance and gets its own score band, where the prototype used a flat 20000.
- **D7**: whether the cost without tables can be brought below the prototype's.

## Scope

**This change will:**

- Probe WDL tables in `pvs()` below a root with more than five men, on every search thread.
- Store the result in the TT, and keep such entries away from searches that do not probe.
- Report table scores and `tbhits` for these searches.

**This change will not:**

- Probe in quiescence. The spike put it at under 0.1 Elo of extra fixes for about 0.5 Elo of extra slowdown.
- Change the root probe, or probe below a root with five men or fewer (D2).
- Use DTZ inside the search, or 6- and 7-man tables.
- Fix TT reuse across halfmove clocks in general (#347).
- Add an option. `SyzygyPath` is the switch; a second one would only be needed to turn half of it off.

## Decisions

### D1: Probe only at a halfmove clock of zero, and count cursed wins as draws

WDL tables answer for a clock of zero. A node is probed when it has at most `Syzygy::kMaxMen` men, no
castling rights and a clock of zero.

This misses almost nothing. The root has more than five men, so five men are first reached by a capture, and
that sets the clock to zero. The node returns there, so nothing below it is searched. A node with five men
and a running clock exists only below a probe that failed (castling rights, a missing table) or inside
quiescence. No repetition can reach back across the capture either.

| WDL | Score |
|---|---|
| Win / loss | the table score, D3 |
| Draw, cursed win, blessed loss | `draw_score(td)`, so contempt applies as to every other draw |
| Loss, and the side to move is checkmated | none; the ordinary search scores the mate |
| Probe failed | none; the node is searched as today |

The checkmate row keeps a capture that mates ahead of one that only wins: the tables call both a loss.

A cursed win needs more than 100 plies to its next capture or pawn move, so from a clock of zero it is a draw
under the rule the engine plays by. Scoring it slightly above a draw, to set the opponent a problem, was
rejected: it adds a score class the TT and the guards must know, for a rare case.

**Converting the win is the root probe's job.** At entry the clock is zero and the win is real; from then on
the root probe keeps it, given DTZ files. With WDL files alone the engine can now steer into a win it may not
convert. The warning at `setoption` already says so.

**Above five men the clock still matters, and #347 stays open.** The search sees a draw at 100 plies on its
own path, but the key omits the clock. So a six-man entry that says "won by trading in 8 plies" can be read at
clock 95. Mate scores have the same exposure today. Accepted here; a guard for #347 must cover both.

### D2: Decide once per search, from the root's man count

`Search()` sets one flag before any helper starts: tables on, `SetUseTablebases` true, and more than
`kMaxMen` men at the root. It never changes during a search.

At five men or fewer the root probe has already chosen the moves that keep the result, and the search picks
among them by its own scores. Probing below would reward the quickest capture or pawn move, even one that gives
material away, instead of the way to mate. The flag also makes a `ply > 0` test unnecessary, since the root
never qualifies.

**Accepted gap:** when the root probe itself fails (a missing table, castling rights), a root with five men gets
no help from either probe, though smaller tables may be there. It needs an incomplete table set or a very rare
position. Deciding by the root probe's outcome instead would mean moving that probe ahead of the helpers.

A node the tables answer returns before singular verification can start, so no exclusion frame gets an answer.
That is asserted after a successful probe, not on eligibility: below a failed probe an exclusion frame is
legitimate.

### D3: A table win scores `Table_Win - ply`, in a band of its own

The prototype scored every win 20000. Then all winning lines tie, so nothing favours trading now over trading
later. The spike could not see this, because it judged single moves and played no games. With the distance
included, the engine prefers the shorter way into the tables.

- `GameValues::Table_Win = 29000` and `Proven_Threshold = Table_Win - MAX_PLY` = 28744. Mate scores start at
  29744, so the bands cannot meet.
- **20000 cannot carry the band.** The bound in `Eval.h` on a static score is at least 20,692, above
  20000 - 256. The existing `static_assert` moves to `Proven_Threshold` and proves the new place is safe.
- The TT already converts mate scores between distance from the root and distance from the node. Its test
  widens from `Mate_Threshold` to `Proven_Threshold`: another constant in the same comparison, no new work.

Rejected: a flat score, for the reason above, and distance by DTZ, which needs the DTZ files in the search and
gives material away to reset the clock (the root probe's design rejected it for that reason).

**Reported score.** Without a root verdict `Syzygy::ReportedScore` returns the search's score unchanged today.
It will map the band back to 20000 less the plies, so a client sees one scale: `cp 20000` at a probed root, `cp
19991` when the win is 9 plies away. A table score does not stop iteration as a mate does; deeper search may
still find a shorter way or a mate.

### D4: Score arithmetic treats a table score as proven; the pruning guards do if a comparison favours it

**Certain.** These move from `Mate_Threshold` to `Proven_Threshold`, because their arithmetic is wrong on a
table score: singular candidacy and reverse futility's TT refinement (one shared test), the corrected eval's
clamp, `correction_update_allowed()`, and the TT's tests, its static-eval assert included.

**Decided by V3.** The pruning guards: null move, reverse and frontier futility, razoring, ProbCut, late-move,
SEE and history pruning, and multi-cut.

The case for moving them: with the prototype's guards, a side the tables call lost can appear to escape. The
opponent must then reach a table win to refute the line, and razoring or frontier futility cuts that attempt on
a static evaluation that can never come near the score. Likewise SEE and history pruning wait for a move that is
not lost by mate; they should also wait for one not lost by the tables.

The case against is time. When the root is a table win or loss, the window sits on the band, so all of them
switch off across the tree. The spike's 42% less time near five men came with the old guards, and a fixed-depth
test would not show the loss.

**So two builds are compared at 300,000 nodes per position**, about what the prototype used. The guards move
only if that makes fewer mistakes, with an interval by game that excludes zero. Otherwise they stay on
`Mate_Threshold`, as the spike measured them.

**Staying on `Mate_Threshold` in any case**, because they are about mate itself: the iteration stop, the
empty-move emergency, the full-window rule for a multi-PV seed, UCI's and `Game`'s mate output, the strength
limiter (tables are off there), the root's score mapping, and quiescence's refusal of mate scores. That last
one matters: quiescence must go on using stored table scores.

**Accepted:** null move and ProbCut store a table win found after a pass or a shallow search as a lower bound,
unclamped, as they do for mates. The prototype did too, and the judge agreed with all 12,013 wins and losses it
claimed at the root.

Without tables nothing changes: no static score or window reaches the new band, and V1 checks it.

### D5: In the TT, a table result is an exact main-search entry at depth `MAX_PLY - 1`

It is probed after the TT cutoff and stored before the node searches anything, so a second visit is an ordinary
TT hit, except at a PV node, which takes no TT cutoff and probes again. It answers at any remaining depth, and
quiescence can use it.

- **`EXACT`, not `LOWER` for a win and `UPPER` for a loss.** A win might also be a quicker mate, so a bound is
  the purer claim. But the node returns the same value in every window, so `EXACT` makes a TT hit agree with a
  new probe. Bounds would only send quiescence back to its static evaluation in a position known to be lost.
- **PV nodes return too.** The line ends where the tables begin. Searching on for a mate would spend the
  time the probe saves.
- **Abort rule.** The store follows from the position alone and sits above every child, so it is exempt from
  "an aborted frame keeps no results", like the stand-pat store.
- **Crowding.** Depth 255 outranks every searched entry of the same age, but there are few: 578,088 probes over
  200 searches near five men, about 2,900 each. Later searches retire them by age.

**A search that does not probe must not read these entries.** When a game goes from six men to five, the table
still holds scores that are true only at clock zero and would hide the way to mate. So `Search()` clears the TT
when it will not probe and the table may hold table scores. One private flag records that, set after the join if
any thread had a hit, and dropped by this clear. It covers entry into five men, tables turned off and
`UCI_LimitStrength` turned on. The clear sits beside the contempt clear, after `ApplyLimits`, so its time is
charged to the move. It happens about once per game, when the old entries have little left to offer.

The other direction needs no clear: ordinary scores stay valid for a search that probes. The prototype cleared
on every change of mode, before the clock started.

### D6: Threads probe independently and share only Fathom and the TT

- **Every thread probes**, unlike at the root, where only the main thread does. All threads share the TT, so
  they must agree on what a five-man node is worth.
- **The flag is written before helpers start** and only read after, like `root_color_`.
- **Fathom is safe to call in parallel here.** `tb_probe_wdl` works on its own stack. The first use of each
  table maps it under a mutex, behind an acquire/release flag; after that a probe takes no lock. `SetPath` stays
  idle-only, so no table is unmapped during a search.
- **Hits are counted per thread** in `ThreadData` and summed after the join, like nodes. The prototype's shared
  atomic counter is dropped: every probe on every thread would write one cache line.
- **`tbhits`** in an iteration line counts the main thread only, as `nodes` does there; the final line has the
  total. It is still left out when zero, so output without tables is unchanged.

A probe that hits a slow disk blocks its thread, and the main thread cannot check the clock meanwhile. The
guide will advise an SSD. The first use of a table can also make one thread wait while another maps it.

### D7: The cost without tables is one predicted branch per main-search node

The prototype added three checks. Two go away:

| Prototype check | Now |
|---|---|
| Every quiescence node | removed with the quiescence variant |
| Every correction-history update | none; D4 changes a constant in an existing test |
| Every main-search node past the TT cutoff | one `[[unlikely]]` test of the D2 flag |

Everything behind the flag, man count and clock included, moves into one `STRAT_NOINLINE` function in
`AIPerplex.cpp`, so `pvs()` grows by a test and a call.

How much of the 0.26% this recovers is unknown. The same series put two copies of the baseline 0.13% apart, so
the true cost is small and hard to pin down: 0.33% against one copy, 0.19% against the other.

**Accept at a mean slowdown of 0.26% or less with the verdict "No slowdown".** Anything worse goes back to the
owner with the figures, not into the PR.

Rejected: compiling `pvs()` twice, with and without the probe. It removes the branch, but the parameter would
run through `pvs()`, ProbCut, aspiration, the multi-PV loop and the helper loop, to save an amount near the
limit of what the bench can see.

## Assumptions I cannot verify from the code

- **Distance scoring does no harm and prevents dawdling.** Not measured; the spike used a flat score. V3 and
  V4 settle it.
- **Moving the pruning guards helps.** Reasoned, not measured. V3's comparison decides it.
- **Fathom's first-use locking is sound under contention.** Read in the source, and upstream documents
  `tb_probe_wdl` as thread safe. Not run. V5 settles it under TSan.
- **The spike carries over to games.** It used one thread, an empty table and no history. V4 adds
  history and a used table, V5 threads. Elo stays unmeasured.
- **Probe time from a cold disk.** Not measured, and V7 will not settle it: Windows keeps the files cached
  between runs. A run straight after a reboot would.

## Invariants

1. Without tables, search and UCI output are identical to the baseline.
2. No node with a running clock, castling rights or more than five men is probed.
3. A search that does not probe never reads a table score from the TT.
4. A table score never reaches the mate band, and no static evaluation reaches the table band.
5. A table score read from the TT has the distance of the node reading it.
6. Correction history and singular margins never use a table score.
7. `UCI_LimitStrength` play does not change when a path is set. It searches to a fixed depth with tables off.
8. Play from a root with five men or fewer keeps the result as before.

## Validation

Engine tier.

| | Evidence | Closes |
|---|---|---|
| V1 | `Compare-SearchEquivalence.ps1` IDENTICAL against the merge base, on the built-in set and `Tests/profile-screen.fen` | 1 |
| V2 | `New-OrderedBuildPair.ps1`, then `Compare-Bench.ps1` with a control and 60 rounds, no tables: D7's rule | D7 |
| V3 | The spike's positions and judge again. First the two builds of D4 at 300,000 nodes, which picks the guards. Then the chosen build at game depth, path set against no path: net share of mistakes avoided at least 82.2%, the low end of the spike's interval. If it fails with moved guards, the other build is run too, to tell D3 from D4 | D3, D4 |
| V4 | 300 won positions with 6 or 7 men from the same set, played out against the engine without tables, both at depth 12, once with tables for the winning side and once without. With tables at least as many wins, and every game that showed a table win and was not won is explained | D3 |
| V5 | Catch2, below. For races, `tsan_smp_drive.py` gains a search with the fixture tables loaded, from a six-man root whose captures reach them, and fails if it reports no `tbhits`: the TSan job runs that driver, not Catch2 | 2-7, D6 |
| V6 | The spike's `speed.py`: ordinary positions no more than 0.56% slower with tables (the spike's own limit), and positions near five men faster to the same depth than without, reported apart for won, drawn and lost roots | D3, D4 |
| V7 | `go movetime 100` in a new process for each of 50 positions near five men, at 1 and 4 threads, files cached: overshoot with and without tables. The worst case is reported, and goes in the guide if tables add more than 50 ms | D6 |
| V8 | `Scripts/check_syzygy_root.py` passes unchanged | 8 |

**Catch2, in `SyzygyTests.cpp`**, on the 3-man and KBN v K tables already in the tree, calling `pvs()` through
the test fixture where a six-man root cannot reach them:

- Win, loss and draw at clock zero give the D1 scores, and a checkmated side the mate score; clock 1, castling
  rights and a missing table give no hit.
- The mapping from Fathom's five results to D1's scores, as a function of its own: the fixture tables hold no
  cursed win.
- A table score stored at one ply and read at another has the reader's distance.
- A probing search, then one with tables off: the second gives the same nodes and move as when the test itself
  clears the TT between them. The same with `SetUseTablebases(false)`. A fresh engine is no reference, because
  histories carry over between searches.
- A node whose score is a table score leaves correction history unchanged.
- At four threads, the final `tbhits` is the sum over threads (`[smp]`).
- An iteration line and the final line show the mapped score and `tbhits`.

Each is checked by breaking the code it covers.

**No lab run.** The lab has no tables, so its engine would be the one V1 proves identical. The gain is also
below what it resolves.

## Cost

- **Size:** 50-200 engine lines in about 10 files, plus about 200 lines of tests.
- **Blast radius:** Engine tier. `EngineContracts.md`, `EngineGuide.md`, `Architecture.md`, `TestDesign.md`, the
  TSan driver, the score domains in `defines.h`, and the `CMakeLists.txt` comment that calls Fathom a
  once-per-move library.
- **Review:** one code review, and `search-reviewer` on this document and on the diff.
- **Machine time:** V2 needs about 20 quiet minutes and V6 a few. V3 took about 40 minutes in the spike, on 18
  processes; the extra comparison roughly doubles it.
- **Ongoing:** up to 0.26% nps for every user without tables.
- **Optional, droppable at approval:**
  - *D4's comparison* (about 12 constants and one extra V3 run): covers false escapes from table losses.
    Dropped, the guards stay as the spike measured them.
  - *V4* (a throwaway script): the only check on whole games. Dropping it leaves D3 resting on argument.

**#1168** (KRP v KR evaluation) stays on hold if this is built, by the agreed order. It would still be the only
help for play without tables, the default.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1, D2: when a node is probed, and why not below a five-man root | source comment on the probe function; `EngineContracts.md` → Search internals |
| D3: the third score band | score-domain comment in `defines.h`; `EngineContracts.md` → Telemetry and output, whose "never the search's" rule changes |
| D4: which tests say proven and which say mate, and the comparison's result | comment on `Proven_Threshold`; `Docs/Changelog.md` |
| D5: `EXACT`, the abort exemption, the clear | comment at the store; the exemption list and a TT entry in `EngineContracts.md` |
| D6: threads, and disk advice | `Architecture.md`'s Syzygy row; `EngineGuide.md` → `SyzygyPath` |
| D7, V2, V3, V4, V6 results | `Docs/Changelog.md`; full tables in the PR and on #1175 |
