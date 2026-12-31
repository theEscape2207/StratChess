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
| 2 | `NnueEval` default `true`, the D7 test changes, user docs with PR 1's lab result | the network is the default on `main`, searching the same nodes as PR 1's binary with `NnueEval=true` |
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
`eval` shows the active evaluation with neutral draws, before correction history. With `Contempt` set, a
dead draw therefore prints 0 where the search uses minus or plus the contempt.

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
keeps the evaluator and table every level was calibrated with. The two highest calibrated levels are often
stopped by the clock before their pick depth (they reached it on 16% and 2% of moves), so a material
slowdown of the classical path would reopen those two.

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
its comment saying the search calls the same function is corrected. `UCIEvalTests.cpp` compares `eval`
with the classical evaluator and reads its table, so those cases set `NnueEval=false`; the script's
start-up test asserts its exact commands and is updated with it.

Rejected: the classical table with a network line added. `static eval:` would then name a score the search
does not use.

### D7: Tests that need classical numbers pin the classical evaluation, the rest follow the default

With the prototype's default switched on, 25 of 1,160 fast test cases fail, plus one of 4 slow ones; the
failures examined were all in a premise that classical scores produce, not in the search. That count
leaves out `UCIEvalTests.cpp` (D6), because the prototype's `eval` never switched. About half fail only
because `AIPerlexTestFixture`'s own `evaluate()` and `static_eval()` helpers call the classical evaluator.
Those helpers follow the active evaluation, which leaves the option list and 12 search tests:

- **Four get a premise that holds with the network**, because they check TT and abort behaviour that
  should run on what ships: the two "bound inside the window does not change the value" tests get a wider
  window, with the planted value itself required to be inside it; `fixed_nodes` gets a deeper depth cap, 10 for 8,
  and still requires the budget to run out (a deeper cap keeps the overshoot bound far below a full search); the abort in the first root frame gets a busier start position.
- **Eight set `nnue_enabled = false` themselves**, with the reason: the contempt publish-before-spawn test, whose race
  only the classical evaluation can show, the
  two quiescence tests on scaled endings, the quiescence correction-history store test, and four
  razoring tests: the three that fail, and the flag-off control of one of them, where the network would not razor anyway. PR 3 reruns the search tests at a new scale before changing the default.

The two ProbCut tests that fail need no pin: with beta at minus the margin the network's score clears the bar.

PR 2 found two things this count missed. The strength-pick tests compare a limited search with a full-strength control,
so D5 makes the control set `NnueEval=false`. And eight node-budget tests checked the abort through a flag that
`Search()` sets on every return, so with the network's smaller tree some passed without aborting; they now check the
node count, and those that no longer reached their budget got a deeper cap or a smaller budget. The TSan scenario `threads4-nnue` became
`threads4-classical`, since every other scenario now runs the network.

Everything else runs on what ships. The evaluation tests call `Evaluator` directly and are unaffected. The
slow failure is two test positions, not a misplay: K+B against K+R, where the test expects `Bxa8` and the
network plays `Bc6+`, which forks king and rook and wins the same rook. Those two rows accept either move.
`Docs/TestDesign.md` notes them as exceptions to its one-expected-move rule.

Rejected: pinning the whole fixture, which would hide the search tests from the shipping evaluation.
Rejected: rewriting the eight around network scores. Every #1217 network change would break them again.

## Assumptions I cannot verify from the code

- **A1: GCC 15 can compile the inference code.** Checked, and the prototype **fails**: GCC 15.2 rejects
  `std::array<const __m256i*, 64>` under `-Werror` and then crashes (internal compiler error in the
  `ldist` pass) on `patch()` at `-O2` and `-O3`. Storing the rows as `const int16_t*` in separate added
  and removed arrays fixes both. That form passes the `[nnue]` tests on GCC 15.2 and clang-cl, and
  compiles with `-flto` and at `-O1 -fsanitize=thread`. It is saved as
  `StratChessSupport\Spikes\856-nnue-gcc15-patch.diff`. On clang-cl it runs at the prototype's speed
  (six alternating depth-15 runs a side: medians 1.460M and 1.472M nps).
- **A2: The network's origin and licence** are taken from its publisher's release page and README. The
  hash of the prototype's file was checked and matches the one in the #856 spike.
- **A3: The network file is read correctly.** Four positions match a separate Python reading of the same
  file. Not compared with a Viridithas binary; the match results make a gross misreading unlikely.
- **A4: Won endings are still entered and converted.** Checked in the evaluation review: tablebase-won
  starts, the same engine on both sides, 60,000 nodes per move, no tablebases in play. Network / classical
  wins of 80: KR-K 80/79, KQ-KR 78/75, KBB-K 73/75, KBN-K 34/43. From 11 classes one step earlier, such as
  KP-K, KRP-KR and KBN-KP: 523/503 of 550. KBN-K is weak with both. Real games may differ, so PR 1 also
  counts unwon bare-king endings in its lab PGNs, per side.
- **A5: The speed loss is about 34%**: 1.45M against 2.22M nps, medians of six alternating depth-15 runs a side in PR 1,
  over different trees. The prototype's first figure was 28%, from three runs a side. No verdict rests on it, since the
  lab plays on the clock.
- **A6: The gain holds on GCC, at the lab's time control and over many openings.** Not verified. PR 1's
  lab run settles it.

## Invariants

1. `Nnue::State::Evaluate(board)` equals `Nnue::EvaluateReference(board)` for every position, whatever was
   evaluated before.
2. With `NnueEval=false` the search is node-identical to the merge base.
3. While `UCI_LimitStrength` is on, a fresh one-thread fixed-depth search with matching options has the merge
   base's nodes and scores before the pick, whatever `NnueEval` says. The pick itself is seeded at random.
4. A network score is strictly inside `±Proven_Threshold`, and a dead-drawn position scores `draw_score(td)`.
5. The TT's static eval stays the raw, uncorrected score, and no entry outlives a change of evaluation
   (`SetTuning()` already clears the table and correction history).
6. No accumulator is shared between threads.
7. Every output weight is at most 126 in magnitude, which keeps the 16-bit product and the 32-bit sums in
   `forward()` from overflowing. A bias plus 32 feature weights fits 16 bits (`artemis`: at most
   183 + 32 × 358 = 11,639); sums passing through more pieces inside `patch()` may wrap and still end exact.

## Validation

Tier: Engine, full validation, on every PR.

| Closes | Evidence |
|---|---|
| Inv. 1, in the search | In the test binary, a small search with the network explicitly on, at `Threads` 1 and 4, in which every evaluation is checked against `EvaluateReference()`. Requires comparisons above zero on the main thread and on at least one helper, collected after they join |
| Inv. 1 | The prototype's random-play test, over 3,000 comparisons, changed so that a comparison always follows each castling, en passant, promotion, null and rejected move and its undo; the prototype counted such moves even when it skipped the comparison. The rest stay sparse, to cover skipped plies. One case overwrites a slot at the same ply and patches from it again. Plus known scores from separate readings of the file: the prototype's four and four with 3 to 7 men, listed below |
| The port equals the prototype | `Run-Bench.ps1 -UciOption NnueEval=true` on prototype `4ecdb25b` and PR 1: identical nodes and best moves. The match gate cannot see a port that lost part of a gain this large |
| PR 2's default is what the lab measured | The same comparison, PR 1 with `NnueEval=true` against PR 2 at its default |
| Inv. 2 | `Compare-SearchEquivalence.ps1` against the merge base: identical nodes and best moves |
| Inv. 3 | Limited fixed-depth searches against the merge base, `NnueEval` both ways: identical nodes and pre-pick scores. A UCI test that `NnueEval=true` set before or during limiting leaves the search's tuning at `false` and applies once limiting stops |
| Inv. 4 | `4k3/8/8/8/8/8/PPPPPPPP/RNBQKBNR w KQ - 0 1` at `NnueScale=4000` scores exactly `Proven_Threshold - 1` (not a many-queens position: the network's score falls past three); a dead draw with `Contempt` 20 |
| D6 | `eval` with the network at scale 460 on `rnb1kbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR b KQkq - 0 1`: -531 cp, White +531, the network label, no table. In the same handler the table returns while limiting and goes again after. The D2 fortress and K+N against K print 0 |
| Inv. 5 | A test that toggling `NnueEval` leaves no TT hit for the old score |
| Inv. 6 | A new `threads4-nnue` scenario in `.github/scripts/tsan_smp_drive.py`: `NnueEval=true`, its echo expected, then searches across a root change. The TSan job drives the engine over UCI and never runs the Catch2 tests, so without this it would not see an accumulator. Since PR 2 every scenario but `threads4-classical` covers this |
| Inv. 7 | A test over all 3,072 output weights, and one that the largest bias plus 32 times the largest feature weight fits 16 bits |
| D4 | Both Release builds green in CI; `Test-ReleaseReproducibility.ps1` still passes |
| A5 | Alternating `Run-Bench.ps1 -UciOption NnueEval=true` and `=false`, reported as nps over different trees (`Compare-Bench.ps1` refuses arms whose nodes differ) |
| D1, classical path not slower | `Compare-Bench.ps1`, merge base against PR 1 with the option off |

The four extra known scores (raw, side to move), from the evaluation reviewer's own reader:
`8/5k2/8/8/8/2Q5/1K6/8 b - - 0 1` -1198, `8/5k2/8/8/8/2R5/1K6/8 b - - 0 1` -383,
`8/5k2/8/8/8/2B5/1K6/3N4 b - - 0 1` -201, `7k/8/8/7P/7P/7P/5K1P/1B6 w - - 0 1` 861.

**Strength, PR 1:** the tactical suite with the network on first, then `batch=full` with
`candidate_uci_options=NnueEval=true` against the merge base. The tactical command line always uses the
default tuning, so this first check runs on a local build with PR 2's one-word default change; from PR 2
on, the ordinary gate covers it.

PR 2 goes ahead if the run passes the lab's ship rule **and** wave 1 alone gives Elo minus error above the
owner's +15. Wave 1 is always 6,660 games, whether or not the run continues, so it is a fixed sample; the
figure at an SPRT stop is not. Otherwise the default stays off and the owner decides. A wave-1 lower end
below +100 contradicts the prototype: look for a porting or GCC fault before PR 2, even though the gate
passed. If wave 1 is so one-sided that it has no finite Elo, the owner decides on the score itself.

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

**Absolute strength, once the final scale is known:** `Run-UciEloCalibration.ps1 -FullStrength -SfElo
2800,3000,3190` against Stockfish 19, fitted with `fit_full_strength.py`, replacing the "about 2816" in
`Docs/EngineGuide.md`. About 1 to 1.5 h of quiet machine, started on the owner's go. Until then PR 2 marks
the old figure as classical.

`UCI_LimitStrength` levels are unchanged (Inv. 3).

## Cost

- **Size:** over 200 lines. PR 1 is about 400 across 14 files plus the 2.4 MB network; PR 2 about 100,
  mostly tests and docs; PR 3 one default and its option-list test, if an arm wins.
- **Runtime:** about 34% fewer nodes per second (A5); 1.6 MB per search thread; the executable grows from
  4.0 to 6.3 MB. The repository grows by 2.4 MB for good.
- **Blast radius:** Engine tier. Move-quality baselines and centipawn thresholds in `Measurements/` were
  set with the classical evaluation, so later runs are not comparable with them; PR 2 notes that in the
  ledgers.
- **Lab:** PR 1 one Full run (1–4 h, 18 of 20 slots; likely about 1 h, given the size of the gain). PR 3
  one Normal run (about 3 h), and a Full run only if an arm wins.
- **Review:** a code review and both domain reviewers for PR 1; both reviewers for PRs 2 and 3.
- **Follow-up measurements, both approved by the owner on 2026-12-30:** PR 3's scale runs (about 3–7 h of
  lab) and the absolute-strength run. Each still starts on the owner's go.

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
| Which tests pin the classical evaluation, and why; the two rows with two accepted moves | `Docs/TestDesign.md` |
| Lab and strength results | `Measurements/` ledgers, headline in `Docs/Changelog.md` |
