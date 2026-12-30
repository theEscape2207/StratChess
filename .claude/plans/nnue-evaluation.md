# Network evaluation with artemis — Design

**Issue:** #856 (parent #100). Choosing between networks is #1217, which waits for this.

## Goal

Replace the classical evaluation in the search with the pretrained `artemis` network. The prototype
(local commit `4ecdb25b`, branch `worktree-nnue-artemis-prototype-856`) won 99 and drew 1 of 100 games
against the classical evaluation at 10+0.1, and scored 43.8% of 80 games against Stockfish 19 at
`UCI_Elo` 3190 where the classical evaluation scored 8.8% of 40. That puts the gain at very roughly
+360 Elo, against an owner bar of about +15. The classical evaluation stays switchable for the first
release that ships the network.

## Review focus

- **D3**, the accumulator state: a wrong slot gives a plausible wrong score, not a crash.
- **D5**, what a limited (`UCI_LimitStrength`) search evaluates with: it ties the classical evaluation
  to the `UCI_Elo` table, so it decides what removing the classical evaluation later costs.
- **D7**, pinning some search tests to the classical evaluation: the risk is losing coverage of what
  ships.

## Scope

**This change will:**

- evaluate with `artemis` in every search frame, on by default after its lab run (three PRs, below);
- keep the classical evaluation behind `NnueEval=false`, with its tests, scripts and `eval` table;
- build on clang-cl, GCC 15 and the lint clang, which the prototype does not (A1);
- fit the network's one output scale, `NnueScale`.

**This change will not:**

- compare or add other networks, or support more than one network design (#1217);
- train a network;
- retune individual pruning margins. `NnueScale` moves the evaluation against all of them, and also against
  what stays fixed: SEE values, delta pruning's material gain and the correction cap. A margin worth
  tuning alone afterwards, `delta_pruning_margin` first (Validation, PR 3), is its own issue;
- remove the classical evaluation. That is a decision after the first release, and D5 names its price.

### Slices

| PR | Content | Later PRs rely on |
|---|---|---|
| 1 | `Nnue.h/.cpp`, the network file, the search seam, `eval`, the D5 override; `NnueEval` default `false` | `Nnue::State::Evaluate(const Board&)`, `Nnue::EvaluateReference(const Board&)`, `Evaluator::FromNetwork(const Board&, int raw, int scale, int draw_score)`; UCI `NnueEval` (check), `NnueScale` (spin, thousandths, 1–4000, default 460) |
| 2 | `NnueEval` default `true`, the D7 test pin, user docs, strength figure | the network is the default on `main`, searching the same nodes as PR 1's binary with `NnueEval=true` |
| 3 | `NnueScale` default from the lab, if an arm wins | — |

The scale comes last because arms measured against the classical evaluation all score about 99% and
cannot be told apart. Once the network is the default, both sides of a lab run use it.

## Decisions

### D1: One evaluation seam in `AIPerplex`

`AIPerplex::evaluate(ThreadData&)` replaces the five direct `evaluator_.Evaluate()` calls in `pvs()` and
`quiescence()` and picks the evaluation from `tuning_.nnue_enabled`. The network path is a separate
`STRAT_NOINLINE` function, so the classical path stays as it was.

Rejected: a virtual evaluator interface. There are two evaluations, one of them temporary, and the
network needs per-thread state that `Evaluator`, shared unsynchronised between workers, must not hold.
Rejected: a compile-time switch. It would mean two binaries to build, test and measure, and the lab
compares settings through UCI options.

### D2: The network keeps the dead-draw rule and drops the other endgame scales

A position with `Evaluator::EndgameScale() == 0` returns `draw_score(td)`, as today, so contempt still
reaches every draw the evaluator settles. The network still needs the rule: it gives the wrong-bishop
fortress `7k/8/8/7P/7P/7P/5K1P/1B6 w - - 0 1` +396 cp. Any other position returns the network's score times
`NnueScale` / 1000, computed in 64-bit and clamped inside `±(Proven_Threshold - 1)`.

All of it lives in one public static function, `Evaluator::FromNetwork()`, because `EndgameScale()` is
private to `Evaluator`. The search passes `draw_score(td)` and the `eval` command `GameValues::Draw`, so
the two cannot disagree.

Rejected: applying the partial scales (rook endings, opposite bishops) on top. On tablebase-drawn
positions of those classes the network's median is already within 13 cp of zero, where the scaled
classical score is 33 to 174 in all but KR-KR, so scaling again would double count and squash real
opposite-bishop wins. Quiescence's exception for captures near a scaled class stays: it is keyed on piece
count and only skips pruning.

Rejected: a mop-up term, or the classical score, for a bare king. The network does score such wins low
(medians: KR-K about +220 to +240 cp, KBN-K and KBB-K about +95), which could make the search avoid
trading into them. Probed from one step before such endings, it won more often than the classical
evaluation (A4).

### D3: Accumulators in `ThreadData`, one slot per ply, each recording its pieces

A slot holds the two 1536-wide sums and the twelve piece bitboards they were summed over. An evaluation
takes the nearest of a few recent slots (this ply, the two before it, the last one written, the empty
board) and applies the pieces that differ. The arithmetic is exact integer addition, so the score does
not depend on which slot was chosen, and make, unmake, null moves, a new root and a new game need no
notification.

Rejected: updating inside `Board::DoMove()` / `UndoMove()`. `DoMove()` changes pieces before it rejects an
illegal move, many nodes never evaluate, and it would put evaluation state in `Board`. Rejected: replaying
`PositionState` moves lazily, the spike's first proposal: it needs a validity rule per ply, which is what
goes stale silently.

This depends on `artemis` having no king buckets. A #1217 candidate with them needs its own scheme.

### D4: The network is committed to the repository and compiled in with `#embed`

`StratEngine/nnue/artemis-988c1dd1.nnue` (2,368,576 bytes, CC0, from
`cosmobobak/viridithas-networks` release `v80.1`, SHA-256
`988c1dd151cda2beedc2b53cc5e0e00692af66a9a48415102f484f1afb208228`). `Docs/Dependencies.md` records source,
licence and hash. `.gitattributes` marks `*.nnue binary`.

**The file name carries the start of the hash, and a network file is never edited in place.** The
compiler caches make this necessary: with one in front of clang-cl the build records dependencies from
`/showIncludes`, which does not report `#embed`. In the prototype's build tree `.ninja_deps` lists `Nnue.h`
and not the network, so replacing the file under the same name rebuilds nothing. A new name changes
`Nnue.cpp`, which rebuilds it and misses the cache. The `CMakeLists.txt` comment that says nothing here can
use `#embed` is replaced by this rule.

Rejected: loading a file at runtime. A missing or wrong file becomes a new way to fail in every GUI, match
and lab setup, for a setting nobody needs to change. Rejected: downloading at configure time, which adds a
network dependency to every fresh tree and CI job to save 2.4 MB. Rejected: Git LFS, a tool every clone
would need.

### D5: A limited search uses the classical evaluation

`UciHandler::effective_tuning()` also sets `nnue_enabled = false` while `UCI_LimitStrength` is on. The
`UCI_Elo` table was measured with the classical evaluation at fixed pick depths, where a stronger
evaluation raises every level. This is the existing rule for razoring, ProbCut and LMR at PV nodes, and
keeps every level's calibration valid with no new gauntlet.

The consequence: **the classical evaluation cannot be deleted until `UCI_Elo` is recalibrated on the
network**, at the final `NnueScale`, since the weakened pick works in centipawn gaps. The removal issue
has to carry that cost.

Rejected: recalibrating now. It costs a full gauntlet, and PR 3 may change the scale it would be fitted to.

### D6: `eval` reports the evaluation the search would use

With the network active, `eval` prints `evaluation: network`, then `static eval:` and `white pov:` from
`Evaluator::FromNetwork()`, and no term table, since the terms do not add up to that score. With
`NnueEval=false`, or while limiting, output is exactly today's. The raw score comes from
`EvaluateReference()`, so the handler needs no accumulators.

`Scripts/measure_eval_error.py` reads the term table, so it sends `NnueEval=false` at start-up; without
that it stops with a missing-rows error rather than reading a wrong number. The batch scorer
(`StratChessEvolved.exe eval <file>`) stays classical, because it exists for tuning the classical terms;
its comment saying the search calls the same function is corrected.

Rejected: the classical table with a network line added. `static eval:` would then name a score the search
does not use.

### D7: Tests that need classical numbers pin the classical evaluation, the rest follow the default

With the prototype's default switched on, 25 of 1,160 fast test cases fail, plus one of 4 slow ones. One
is the option list. The other fast ones compare the search with a classical score, or need a window,
position or tree size that classical scores produce; the failures examined were all in that premise, not
in the search. About half fail only because `AIPerlexTestFixture`'s own `evaluate()` and `static_eval()`
helpers call the classical evaluator. Those helpers follow the active evaluation, which leaves the option
list and 12 search tests; the 12 set `nnue_enabled = false` themselves, with the reason. The evaluation
tests call `Evaluator` directly and are unaffected.

Everything else, the abort, TT, singular and contempt tests included, runs on what ships. The slow failure
is two test positions, not a misplay: K+B against K+R, where the test expects `Bxa8` and the network plays
`Bc6+`, which forks king and rook and wins the same rook. Those two rows accept either move.

Rejected: pinning the whole fixture, which would hide the search tests from the shipping evaluation.
Rejected: rewriting the 12 around network scores. Every #1217 network change would break them again.

## Assumptions I cannot verify from the code

- **A1: GCC 15 can compile the inference code.** Checked, and the prototype **fails**: GCC 15.2 rejects
  `std::array<const __m256i*, 64>` under `-Werror` and then crashes (internal compiler error in the
  `ldist` pass) on `patch()` at `-O2` and `-O3`. Storing the rows as `const int16_t*` in separate added
  and removed arrays fixes both. That form passes the `[nnue]` tests on GCC 15.2 and clang-cl, and
  compiles with `-flto` and at `-O1 -fsanitize=thread`. It is saved as
  `StratChessSupport\Spikes\856-nnue-gcc15-patch.diff`. Its speed was not compared with the prototype's.
- **A2: The network's origin and licence** are taken from its publisher's release page and README. The
  hash of the prototype's file was checked and matches the one in the #856 spike.
- **A3: The network file is read correctly.** Four positions match a separate Python reading of the same
  file. Not compared with a Viridithas binary; the match results make a gross misreading unlikely.
- **A4: Won endings are still entered and converted.** Checked in the evaluation review: tablebase-won
  starts, the same engine on both sides, 60,000 nodes per move, no tablebases in play. Network / classical
  wins of 80: KR-K 80/79, KQ-KR 78/75, KBB-K 73/75, KBN-K 34/43. From 11 classes one step earlier, such as
  KP-K, KRP-KR and KBN-KP: 523/503 of 550. KBN-K is weak with both. Real games may differ, so PR 1 also
  counts unwon bare-king endings in its lab PGNs, per side.
- **A5: The 28% speed loss** (about 1.61M against 2.24M nps) is three runs a side at depth 15 over
  different trees. PR 1 repeats it with alternating runs. No verdict rests on it, since the lab plays on
  the clock.
- **A6: The gain holds on GCC, at the lab's time control and over many openings.** Not verified. PR 1's
  lab run settles it.

## Invariants

1. `Nnue::State::Evaluate(board)` equals `Nnue::EvaluateReference(board)` for every position, whatever was
   evaluated before.
2. With `NnueEval=false` the search is node-identical to the merge base.
3. While `UCI_LimitStrength` is on, the search is node-identical to the merge base whatever `NnueEval` says.
4. A network score is strictly inside `±Proven_Threshold`, and a dead-drawn position scores `draw_score(td)`.
5. The TT's static eval stays the raw, uncorrected score, and no entry outlives a change of evaluation
   (`SetTuning()` already clears the table and correction history).
6. No accumulator is shared between threads.
7. Every output weight is at most 126 in magnitude, which is what keeps the 16-bit product and the 32-bit
   sums in `forward()` from overflowing.

## Validation

Tier: Engine, full validation, on every PR.

| Closes | Evidence |
|---|---|
| Inv. 1, in the search | A small search at `Threads` 1 and 4 in which every evaluation is checked against `EvaluateReference()`; the 4-thread case is `[smp]`, so the TSan job runs it |
| Inv. 1 | The prototype's random-play test: over 3,000 comparisons, with minimum counts for castling, en passant, promotion, null and rejected moves; plus known scores from separate readings of the file: the prototype's four and four with 3 to 7 men, listed below |
| The port equals the prototype | `Run-Bench.ps1 -UciOption NnueEval=true` on prototype `4ecdb25b` and PR 1: identical nodes and best moves. The match gate cannot see a port that lost part of a gain this large |
| PR 2's default is what the lab measured | The same comparison, PR 1 with `NnueEval=true` against PR 2 at its default |
| Inv. 2 | `Compare-SearchEquivalence.ps1` against the merge base: identical nodes and best moves |
| Inv. 3 | A UCI test that `NnueEval=true` with limiting on leaves the search's tuning at `false`, and applies once limiting stops |
| Inv. 4 | `4k3/8/8/8/8/8/PPPPPPPP/RNBQKBNR w KQ - 0 1` at `NnueScale=4000` scores exactly `Proven_Threshold - 1` (not a many-queens position: the network's score falls past three); a dead draw with `Contempt` 20 |
| D6 | `eval` with the network on prints 0 for the D2 fortress and for K+N against K |
| Inv. 5 | A test that toggling `NnueEval` leaves no TT hit for the old score |
| Inv. 6 | The 4-thread search above, under TSan |
| Inv. 7 | A test over all 3,072 output weights |
| D4 | Both Release builds green in CI; `Test-ReleaseReproducibility.ps1` still passes |
| A5 | Alternating `Run-Bench.ps1 -UciOption NnueEval=true` and `=false`, reported as nps over different trees (`Compare-Bench.ps1` refuses arms whose nodes differ) |
| D1, classical path not slower | `Compare-Bench.ps1`, merge base against PR 1 with the option off |

The four extra known scores (raw, side to move), from the evaluation reviewer's own reader:
`8/5k2/8/8/8/2Q5/1K6/8 b - - 0 1` -1198, `8/5k2/8/8/8/2R5/1K6/8 b - - 0 1` -383,
`8/5k2/8/8/8/2B5/1K6/3N4 b - - 0 1` -201, `7k/8/8/7P/7P/7P/5K1P/1B6 w - - 0 1` 861.

**Strength, PR 1:** tactical suite with `NnueEval=true` first, then `batch=full` with
`candidate_uci_options=NnueEval=true` against the merge base. PR 2 goes ahead if the run passes the lab's
ship rule and the interval's lower end is above the owner's +15. Otherwise the default stays off and the
owner decides. A lower end below +100 contradicts the prototype: look for a porting or GCC fault before PR
2, even though the gate passed.

**Strength, PR 3:** one `batch=normal` run with `candidate_arms`
`NnueScale=370;NnueScale=575;NnueScale=690` against `main` at 460, about ±6 Elo per arm. If the best arm's
Elo minus its error is above 0, it is confirmed by a `batch=full` run with its own `opening_offset` and
ships on the ship rule. If no arm gets there, 460 stays and PR 3 is only the measurement row; that shows
no gain above roughly 6 to 10 Elo, not that 460 is best.

Reading the arms: delta pruning assumes a capture gains at most its material plus 200 cp. In a sample of
1,492 captures that failed for 0.6% at 460, 4.0% at 575 and 8.3% at 690, so a loss at 575 or 690 may be
delta pruning rather than the scale, and becomes an issue to raise the two together. A confirmed win at 690
means the best value may lie higher: that is a follow-up lab issue, not a longer PR 3. Resignation reads the
engine's own score, so arms resign at different real deficits; check resigned games before confirming a
narrow winner.

**Absolute strength, after PR 3:** `Run-UciEloCalibration.ps1 -FullStrength` against Stockfish 19 levels
2800, 3000 and 3190, replacing the "about 2816" in `Docs/EngineGuide.md`. About 1.5 h of quiet machine, on
the owner's go. PR 2 marks the old figure as classical until then.

`UCI_LimitStrength` levels are unchanged (Inv. 3).

## Cost

- **Size:** over 200 lines. PR 1 is about 400 across 14 files plus the 2.4 MB network; PR 2 about 100,
  mostly tests and docs; PR 3 one default.
- **Runtime:** about 28% fewer nodes per second (A5); 1.6 MB per search thread; the executable grows from
  4.0 to 6.3 MB. The repository grows by 2.4 MB for good.
- **Blast radius:** Engine tier. Move-quality baselines and centipawn thresholds in `Measurements/` were
  set with the classical evaluation, so later runs are not comparable with them; PR 2 notes that in the
  ledgers.
- **Lab:** PR 1 one Full run (1–4 h, 18 of 20 slots; likely about 1 h, given the size of the gain). PR 3
  one Normal run (about 3 h), and a Full run only if an arm wins.
- **Review:** a code review and both domain reviewers for PR 1; both reviewers for PRs 2 and 3.
- **Optional, droppable:** PR 3 (about 3–7 h of lab, no code; covers a first-guess scale). The
  absolute-strength run (1.5 h; only the documented figure depends on it).

## Harvest

| Decision / rationale | Lands in |
|---|---|
| Network source, licence, hash; how to replace it and why the name carries the hash | `Docs/Dependencies.md`, with a pointer from the `CMakeLists.txt` dependency-record comment |
| Slots record their pieces, so nothing has to be notified; depends on no king buckets | comment on `Nnue::State` |
| Why the rows are `int16_t` pointers in two arrays (GCC 15.2 crash) | comment in `patch()` |
| Weight limit behind the overflow argument | comment on `forward()` and its test |
| Dead-draw rule kept, other scales dropped | `Docs/EngineContracts.md`, search internals |
| Limiting forces the classical evaluation, while `NnueEval` still echoes as applied; removing it needs recalibration | `Docs/EngineContracts.md`, beside the razoring override and in its list of echo exceptions, and `effective_tuning()` |
| An accumulator written in an aborted frame stays valid, like the pawn cache | `Docs/EngineContracts.md`, the aborted-frame exemptions |
| The delta margin's 110 cp derivation holds for the classical evaluation only | comment in `SearchTuning.def` |
| Won bare-king endings score low; not a bug | `Docs/EngineGuide.md`, beside `eval` |
| Where the evaluation and its state live | `Docs/Architecture.md` |
| `NnueEval`, `NnueScale`, `eval` output | `Docs/EngineGuide.md` |
| Which tests pin the classical evaluation, and why | `Docs/TestDesign.md` |
| Lab and strength results | `Measurements/` ledgers, headline in `Docs/Changelog.md` |
