# StratChessEvolved — Test Design

**Owner**: Thees

Read only the section your task needs: search this file for the `## ` heading below, then read that
line range.

| Need | Section |
|---|---|
| which tag and file cover a component | Coverage Map |
| how much of the engine the suite executes | Measured coverage |
| what an existing suite asserts | Existing component coverage, Component-specific coverage |
| fast tier vs `[slow]` | Test Tiers |
| writing a regression test for a fixed bug | Regression Protocol, Test Isolation Rules |
| a test or bug that behaves strangely | Testing and debugging traps |
| running the suite, FEN positions, constructing `AIPerplex`, perft | Writing tests — mechanics |
| reaching private engine state from a test | Evaluator / AIPerplex / Game Loop Test Access |
| what a finished game must report | The terminal-result contract |

---

## Philosophy

Tests are **protection tools for the roadmap**, not bureaucratic overhead.

- **Fast feedback above all**: the fast Catch2 tier must run in < 10 seconds (Release build). The
  `[slow]` tier is deliberate, and runs pre-PR and nightly.
- **Tests protect the next change, not the last one**: write tests just before touching a component, especially for high-risk roadmap items (LMR, MoveSorter, parallel search).
- **Direction over precision**: for evaluation and search, verify the *direction* and *relative magnitude* of results. Exact centipawn values are fragile and mislead.
- **Perft is the ground truth for move generation**: do not replace it with unit tests — extend it with more positions.

---

## Test Tiers

| Tier | Executable | Tag / command | Max time | Trigger |
|------|-----------|---------------|----------|---------|
| Unit & fast integration | `StratChessTests.exe` | `~[slow]`, or `[tag]` | < 10 s | PR CI and local validation |
| Extended Catch2 | `StratChessTests.exe` | all, including `[slow]` | Minutes | Pre-PR and nightly |
| Deep perft | `StratChessEvolved.exe perft test` | — | Minutes | Release PR CI |
| Tactical stability | `StratChessEvolved.exe tactical stability 10 tactical_test_cases.json 4` | one run: `tactical test` | Seconds | Pre-PR at 1 and 4 threads; 4 threads in Windows Release CI; 100 runs of each nightly |
| Corpus move-gen sweep | `Scripts\Run-PerftCheck.ps1` | — | ~25 min | On demand — see [the corpus sweep](#corpus-move-generation-sweep-perftcheck) |

Run all fast tests at once:
```bash
build/windows-clang-cl/StratChessTests.exe "~[slow]"
```

Run by tag:
```bash
build/windows-clang-cl/StratChessTests.exe [tt]
build/windows-clang-cl/StratChessTests.exe [eval]
build/windows-clang-cl/StratChessTests.exe [tactical]
build/windows-clang-cl/StratChessTests.exe [repetition]
build/windows-clang-cl/StratChessTests.exe [moves]
build/windows-clang-cl/StratChessTests.exe [perft]
build/windows-clang-cl/StratChessTests.exe [search]
build/windows-clang-cl/StratChessTests.exe [sort]
build/windows-clang-cl/StratChessTests.exe [time_mgr]
build/windows-clang-cl/StratChessTests.exe [board]
build/windows-clang-cl/StratChessTests.exe [board_moves]
build/windows-clang-cl/StratChessTests.exe [board_state]
build/windows-clang-cl/StratChessTests.exe [board_api]
```

The `[tactical_full]` suite is tagged `[slow]` and excluded from the default `~[slow]` run. Use `extended-tests` to include it:
```powershell
.\build.ps1 extended-tests          # all tests including [slow]
.\build.ps1 run-tests "[tactical_full]"  # slow tier only
```

---

## Measured coverage

The Coverage Map below says which tests target a component; `Scripts/Get-Coverage.ps1` measures
what the fast tier actually executes (LLVM source-based coverage, `windows-clang-cl-coverage`
preset). `-Html <dir>` writes annotated source to find the unexecuted lines. Near-zero figures for
`defines.h` and `Magic.h` are compile-time tables, not gaps; `Tools/` is exercised by `[slow]`.
Nightly's `coverage` job publishes the same report for `main` (`Docs/CI.md` → Nightly).

---

## Coverage Map

| Component | Tag | File |
|-----------|-----|------|
| Move structure & sentinels | `[moves]` | `StratChessTests/MoveFieldTests.cpp` |
| Board ASCII grid and Move coordinate stream output | `[stream_output]` | `StreamOutputTests.cpp` |
| Repetition detection | `[repetition]` | `RepetitionTests.cpp` |
| Move generation (perft d1–d4) | `[perft]` | `PerftTests.cpp` |
| Move generation (deep perft d5+) | — | `StratChessEvolved.exe perft test` |
| Move generation (142,953-position corpus, d1–d4) | — | `Scripts\Run-PerftCheck.ps1` |
| **MoveFormatter** | `[formatter]` | `MoveFormatterTests.cpp` |
| **TranspositionTable** | `[tt]` | `TTPackedMetadataTests.cpp`, `TTStoreProbeTests.cpp`, `TTTornPairTests.cpp`, `TTAllocationTests.cpp`, `TTReplacementTests.cpp` |
| **Evaluation (Evaluator)** | `[eval]` | `EvalBasicTests.cpp`, `EvalSymmetryTests.cpp`, `EvalTermTests.cpp`, `EvalPawnAndTaperTests.cpp`, `EvalEndgameTests.cpp`, `EvalKingSafetyTests.cpp` |
| Network evaluation: known scores from separate readings of the file covering every king and output bucket, file mirroring, accumulators against a full recomputation over random play and inside searches at 1 and 4 threads, weight bounds, clamp and dead draws; the `eval` output and the limited-strength override are in the UCI files. Its races: every `tsan_smp_drive.py` scenario but `threads4-classical` | `[nnue]` | `NnueTests.cpp`, `UCIEvalTests.cpp`, `UCIStrengthLimitTests.cpp` |
| **Pawn-structure cache** | `[pawncache]` | `EvalPawnCacheTests.cpp` |
| **Search regression (tactical)** | `[tactical]` | `TacticalTests.cpp` |
| **Search regression (slow tier)** | `[tactical_full][slow]` | `TacticalFullTests.cpp` |
| Concrete search service, lifecycle and factory | `[search]` | `SearchServiceTests.cpp` |
| Iteration policy (acceptance, metric derivation, retained state, soft-limit extension, mate stop) | `[search][iteration_policy]` | `IterationPolicyTests.cpp` |
| Iteration integration, emergency fallback and null-move guards | `[search]` | `SearchIterationTests.cpp` |
| Search telemetry (thread clamp, terminal verdicts, node counters, aspiration windows, `info string` payload wording, search profile invariants and verification node-type guard — each falsified by mutation; `Compare-SearchProfile.ps1 -SelfTest` pins the profile lines' parsed schema) | `[search]` | `SearchTelemetryTests.cpp` |
| Search/TT contract (terminal stores, probed-bound cutoffs, mate scores refused as cutoffs) | `[search][tt]` | `SearchTTContractTests.cpp` |
| Quiescence (delta pruning, SEE pruning margin, in-check evasions, terminal states, ordering) | `[search][qsearch]` | `QuiescenceTests.cpp` |
| Late move pruning (eligibility, legal index, exemptions, depth-2 fail-low UPPER at alpha with a searched move and effective depth, disabled-store TT suppression, abort/exclusion no-write; depth 3 behind its flag: per-depth index, fail-low UPPER at alpha, LOWER on a cutoff, skip precedes LMR) — every non-redundant guard falsified by mutation; the UCI `lmp skips` line is `[uci][lmp]` in `UCIGoReportingTests.cpp` | `[search][lmp]` | `SearchLateMovePruningTests.cpp` |
| Quiet SEE pruning (eligibility, depth band, threshold shape, exemptions, fail-low UPPER at alpha, abort unwind) — every behavioural guard falsified by mutation; the UCI `quietsee skips` line is `[uci][quietsee]` in `UCIGoReportingTests.cpp` | `[search][quietsee]` | `SearchQuietSeePruningTests.cpp` |
| Capture SEE pruning (eligibility, material floor, losing-tier read, linear threshold, recapture and check exemptions, fail-low UPPER at alpha, abort unwind) — every behavioural guard falsified by mutation; the UCI `capturesee skips` line is `[uci][capturesee]` in `UCIGoReportingTests.cpp` | `[search][capturesee]` | `SearchCaptureSeePruningTests.cpp` |
| History pruning (eligibility and depth band, threshold strictness, continuation-row read, first-move, check, draw, castling and stale-killer exemptions, fail-low UPPER at alpha, off node-identical, abort unwind) — every behavioural guard falsified by mutation except the killer slot-1 compare, which one verification store cannot reach | `[search][histprune]` | `SearchHistoryPruningTests.cpp` |
| Internal iterative reduction (eligibility guards, stored depth with the knob on, off and with a hash move — the reduction falsified by mutation; staged generation's same-tree test runs with it on from depth 2) | `[search][iir]` | `SearchIirTests.cpp` |
| Late move reduction (sqrt and log base formulas, `[1, depth - 2]` bounds, `LmrCapSlack` 1 raising the cap to `depth - 1`, history shift applied after the cap, truncation, displaced-killer score, near sign switch at small divisors, divisor reaching `pvs()`, `LmrCutNodeExtra` ply on the floored base before the shift and under the cap, the option reaching `pvs()`; checking moves, killers and evasions never reduced; `LmrPvNodes`: the ply taken off, the child depth it gives, the root exempt, the profile counts; each falsified by mutation) | `[search][lmr]` | `SearchLmrTests.cpp` |
| Syzygy root probe and loading (ranking and history, path handling, the automatic folder, each value of `SyzygyPath`, non-ASCII and code page paths, WDL only, filtered root with MultiPV, aborts, ordering hint, reported score, UCI lines) — falsified by mutation. Tables: `Tests/syzygy/` | `[syzygy]` | `SyzygyTests.cpp` |
| Syzygy probe in the main search (which nodes are answered, first probed ply, stored entry, table clear when a search will not probe, correction history, `tbhits` over threads, reported score) — falsified by mutation. Its races: `threads8-tablebases` in `tsan_smp_drive.py` | `[syzygy]` | `SyzygyTests.cpp` |
| Move ordering (Sort) | `[sort]` | `SortTests.cpp` |
| Static exchange evaluation | `[see]` | `SeeTests.cpp` |
| Board DoMove/UndoMove completeness | `[board]` | `BoardTests.cpp` |
| Board move-type round-trips (all types) | `[board_moves]` | `BoardMoveTests.cpp` |
| Board position-state lifecycle (ep, castling, clock, last move) | `[board_state]` | `BoardStateTests.cpp` |
| Fifty-move rule (clock advance/reset via DoMove, root, draw reporting) | `[fifty_move]` | `FiftyMoveRuleTests.cpp` |
| Board public query APIs + FEN round-trip | `[board_api]` | `BoardApiTests.cpp` |
| Time management (TimeManager + compute_budget) | `[time_mgr]` | `TimeManagerTests.cpp` |
| Sliding-piece attack generation (PEXT) | `[magic]` | `MagicBitboardTests.cpp` |
| Startup CPU check: verdict over raw CPUID words, message wording, the host read | `[cpu]` | `CpuCheckTests.cpp` (the pre-main hook is not unit-testable: checked on the linked exe: `StratChessEvolved/StartupCpuCheck.cpp`) |
| Bitboard helpers (set_bits/clear_bits/print_bitboard) | `[bitboard]` | `BitBoardHelperTests.cpp` |
| UCI command loop | `[uci]` | `UCITests.cpp`, `UCIEvalTests.cpp`, `UCIPerftTests.cpp`, `UCIGoReportingTests.cpp`, `UCIGoStopTests.cpp` (+ `StratChessEvolved.exe uci` pipe smoke test) |
| FEN parsing (FenBatch, FENParser, Board::SetupFromFEN/Board(fen)) | `[fen]` | `FenParsingTests.cpp` |
| PV legality (`pv_replays_legally`) | `[pv]` | `PVIntegrityTests.cpp` |
| Full tactical suite (WAC/mate-in-N) | — | `StratChessEvolved.exe tactical test` |
| Board instance independence (post-de-singleton) | `[board_instance]` | `BoardInstanceTests.cpp` |
| Game loop outcome handling (`Game::Run`) | `[game]` | `GameLoopTests.cpp` |
| Human player's non-interactive terminal paths | `[human_player]` | `HumanPlayerTests.cpp` |
| External integer parsing (argv, JSON keys) | `[argparse]` | `ArgParseTests.cpp` |
| Settings-file parsing and its failure modes | `[config]` | `ConfigTests.cpp` |
| Search tuning catalogue: layout, defaults, domains, JSON and UCI binding | `[tuning]` | `SearchTuningTests.cpp`, `UCITests.cpp` |
| Contempt on drawn scores: sign against the root colour, the four draw endpoints, the classes the evaluator settles as drawn, the publish-before-spawn ordering, neutral abort values, TT context clearing | `[contempt]` | `SearchContemptTests.cpp` (a configured `Evaluator` is reachable only through `EvaluatorTestFixture::SetDrawScores`) |

---

## Existing component coverage

### TranspositionTable Tests (`[tt]`)

**Files**, by subject, over the `TranspositionTableTestFixture` friend, store helpers and keys
shared in `TTTestFixture.h`:
- `TTPackedMetadataTests.cpp` — packed entry metadata, age wrap, `hashfull`, store outcome
- `TTStoreProbeTests.cpp` — store/probe round-trips, static eval, key matching, mate-score ply adjustment, `clear()`
- `TTTornPairTests.cpp` — the lock-free slot encoding: torn pairs and concurrent probes (`[tt_torn]`, `[smp]`)
- `TTAllocationTests.cpp` — `memory_mb`, bucket geometry, huge-page alignment, prefetch target
- `TTReplacementTests.cpp` — quiescence vs main ranking and same-key store rules (`replacementScore`)

**Rationale**: The TT is fully self-contained (no Board dependency). Its correctness affects every depth of search — a silent TT bug could mask wins or produce ghost moves. Tests added now provide a safety net before the TT is stressed by LMR and parallel search.

**Test cases**:
- Store and probe: entry is retrievable by key
- Probe miss: unknown key returns `nullopt`
- Same-key store: a deeper store of the same phase wins even against a PV entry; otherwise the
  incoming entry is scored against the one it would replace — a store that outranks it wins (ties
  included), a quiescence store or a shallower one is declined, and an
  accepted store with no move keeps the move already there
- Score below the table band: unaffected by normalization at any ply
- Winning mate round-trip: `normalize`/`denormalize` at same ply recovers original value
- Losing mate round-trip: same for negative mate
- Mate score ply adjustment: probe at different ply returns adjusted distance
- `clear()`: removes all entries; subsequent probes return `nullopt`
- Slot encoding: a slot holding one word from each of two entries misses both keys and decodes to
  their pseudo-key, whichever store's word landed last
- Concurrent probe/store (`[tt][smp]`): four threads on one bucket; every hit carries the probed
  key's payload, and at least 10% of probes hit
- `hashfull`: samples 1,000 entries, counts the current search's single generation (across the
  255 → 0 wrap too), excludes the previous search's content, and falls for the same workload when `Hash` is larger

### Evaluation Tests (`[eval]`)

**Files**: `EvalBasicTests.cpp`, `EvalSymmetryTests.cpp`, `EvalTermTests.cpp`,
`EvalPawnAndTaperTests.cpp`, `EvalEndgameTests.cpp`, `EvalKingSafetyTests.cpp`, over the FEN
constants and fixtures shared in `EvalTestFixture.h`. The list below is the accumulated coverage
across all six, not one file's contents; the table above maps a term to the file that owns it.

**Approach**: `Board board(fen)`, then either `Evaluator().Evaluate(board)` for a whole-position
assertion or an `EvaluatorTestFixture` static for a single term.

**Test cases**:
- Starting position: within ±200 cp (symmetric, tables may not sum to exactly 0)
- White extra queen: > 500 cp
- Doubled pawn penalty: score lower with doubled pawns than without
- Rook on 7th: endgame position with rook on 7th scores positively
- Mop-up evaluation (issue #70): decisively-won pawnless ending scores higher with the losing
  king cornered vs. centered
- Mop-up evaluation: gated off once either side has a pawn on the board
- Mop-up evaluation: gated off below the 400 cp decisive-material threshold
- Color symmetry (issue #125): `getEvalBoard` mirrors a Black piece's square vertically
  (`square ^ 56`), not by 180-degree rotation — direct cases via a test-local `EvalProbe`
  subclass, plus file-preservation/rank-inversion checked over all 64 squares
- Color symmetry: whole-position cases via a file-local `MirrorFen` FEN color-mirror helper —
  starting position, a queen-PST asymmetry regression (queen on c6), a middlegame with
  rooks on open/half-open files, an endgame that trips the king-PST switch, and a pawnless
  mop-up ending — `Evaluate(fen) == Evaluate(MirrorFen(fen))`
- Rook open-file definition (issue #126): an enemy knight sharing the rook's file must not
  demote an open file to half-open (`all_black`/`all_white` narrowed to `black_pawns`/`white_pawns`)
  — an enemy pawn on the file still demotes it (guard); an own pawn behind the rook still leaves
  the file half-open/open, a deliberate scope decision
- Color symmetry: the #126 knight-on-file and pawn-on-file positions added to the `MirrorFen`
  whole-position symmetry cases above, since the two new masks are the most likely place for a
  color asymmetry to be introduced
- Term-level tests: `EvaluatorTestFixture` reads twelve blended per-colour contributions through
  `Evaluator::Breakdown().at(term, color)`, retaining each test's term-specific assertions:
  - `eval_pawns`: a normal (non-isolated, non-doubled) structure scores exactly 0; the doubled
    a-file pair (`FEN_WHITE_DOUBLED`) scores exactly `-(DOUBLED_PAWN_PENALTY + 2*ISOLATED_PAWN_PENALTY)`
  - `eval_rooks`: a 7th-rank rook on a fully open file scores exactly `ROOK_ON_7TH_BONUS + OPEN_FILE`;
    the issue #126 knight-on-file case and the D5 own-pawn-behind case are re-asserted as exact
    term-level equalities, not just whole-position deltas
  - `eval_pst`: the king receives exactly one PST contribution, blended from the (mg, eg) table
    pair — verified against an independently-computed expected value (`EvalProbe::GetPositionalScore`
    plus a direct `g_Eval_Bitboards` lookup). The middlegame table is flat, so that leg of the
    check is a tautology and the orientation logic is covered by the endgame table alone
  - `eval_mopup`: only the winning color gets a nonzero contribution; both colors get 0 below the
    decisive-material threshold
  - `eval_mobility` (#98, #113): a central knight outscores a cornered one; an open-file rook
    outscores one boxed in behind its own pawns; a square covered by an enemy pawn stops counting
    (the safe-mobility mask); an own piece blocks a bishop's diagonal while an enemy piece on the
    same square does not (pinning the capture-target convention); a lone queen scores nonzero (#113,
    so the queen cannot be silently skipped); a bare king scores exactly 0 (king mobility is
    #97's, not this term's); and a dead-drawn material class scores 0 because `BuildContext` skips
    the attack pass entirely for one. That last case is why several of these positions carry an idle
    pawn: without it they are K+N vs K, which `EndgameScale` scores 0, and the term would be
    comparing two zeroes
  - `eval_outposts` (#112): the weight tables are pinned to their literal values in one case and
    named through the fixture everywhere else; the detector is then driven condition by condition
    from one frame (a pawn-supported White Nd5 with idle Black pawns on a7/h7) — a challenger on
    either adjacent file disqualifies although it does not attack the square yet, a same-file pawn
    and a pawn already level with the knight do not, a blocked or pinned challenger still does, a
    pinned supporting pawn still supports, the a-file case does not wrap, the same frame mirrored
    pins the span's DIRECTION (a White-only span would score a Black knight on d4 identically in
    every other case), relative ranks 3 and 7
    score zero while 4/5/6 rise, a bishop scores from its own smaller table, and two knights on
    outposts are both paid. Every one of these FENs is round-tripped through `Board::ExtractFEN`
    first: an illegal FEN leaves the board **empty**, whose outpost score is zero — which is what
    most of these cases assert, so a typo would otherwise pass silently
  - Passed and backwards pawns (#116): the span masks are asserted for **content** before any term
    consumes them — `g_bbPassedMaskWhite[d4]` is exactly the c/d/e files ahead, an a- or h-file pawn's
    span never reaches the opposite edge (the wraparound bug this kind of generator invites), and a
    pawn on the promotion rank has an empty span. Then the term itself: a passer outscores the same
    pawn with an enemy pawn in its span; the bonus grows as the pawn advances and is larger at low
    phase than high (the tapering property); an a-file passer is detected past a black h-pawn; a
    backwards pawn is penalised, and a pawn failing **either** clause is not — the clause-(a) case
    differs from its comparison by one added pawn that contributes nothing itself, so the whole delta
    is the penalty disappearing
  - Kingless board: a default-constructed `Board` (no kings, all bitboards zero) evaluates to
    exactly 0, as it did before the restructure. This is a **Debug-build** regression test in
    substance: `Board::GetFirstPiece` has an `assert(mask != 0)` precondition, so an unguarded king
    lookup asserts in Debug and reads out of bounds in Release — where the suite would pass anyway.
    Reachable in shipping code because `UciHandler::board_` is default-constructed and never set to
    the start position, so a UCI `eval` issued before any `position` command lands here.
  - Structural check: all catalogued terms plus raw material, summed the same way `Evaluate()` sums
    them, reproduce `Evaluate()`'s result exactly across every whole-position FEN used by the
    color-symmetry cases above
  - `Evaluator::Breakdown()` (the public production path the UCI `eval` command reads): selected
    rows are checked against fixture wrappers, and `material` against `Board::GetMaterialScore`.
    Those wrappers and breakdown rows now use the same production path, so this checks wiring.
    Independent exact-term assertions, pairwise inequalities, and raw endpoint checks provide
    the separate expectations that catch term regressions.
  - `Breakdown().total` agrees with `Evaluate()`, *and* the rows reproduce it: material plus all
    catalogued terms, summed white-minus-black, up to the side-to-move sign — the latter is what makes
    the printed net column trustworthy. D8's stronger claim (that `total` *is* `Evaluate()`'s
    return value, not a correct re-derivation of its sign flip) is structural and enforced by the
    code, not by these assertions; what they catch is a re-derivation that is *wrong*
  - `Breakdown().phase` matches what `BuildContext` computes: `MAX_GAME_PHASE` at full material,
    4 for K+Q vs bare king, 0 for bare kings, unchanged by adding a full pawn set (pawns carry no
    phase weight), and clamped rather than extrapolating on a three-queens-a-side promotion overshoot

**Drawish material (`[eval]`, issue #128)**. The evaluator scales positions that cannot be won by
material to exactly `GameValues::Draw`, so these assert an exact value rather than a direction — any
nonzero score in one of those classes *is* the defect.

- Each drawn class (bare kings, K+minor vs K, K+NN vs K) is asserted four ways: the attacking
  material as White and as Black, each with either side to move. All four must be exactly 0. The
  scale is applied to the white-POV score before the side-to-move sign, and applying it after would
  still pass the White-to-move half — which is why the side-to-move axis is here at all
- Kings are placed differently in each entry, since a piece-count rule must not depend on where they
  stand
- The complement, which is what stops the whole thing being satisfied by scaling every pawnless
  ending to zero: K+B+N, K+B+B, K+R, K+Q and three knights against a bare king keep their score, and
  report a zero endgame adjustment
- One pawn keeps K+B+P vs K out of the drawn class it is a single capture away from
- Minors on both sides (K+N vs K+B) are asserted *unscaled*, recording an exclusion from the first
  cut so that widening the classifier later is a visible change
- Rook against rook is level material, so it is the one scaled class with no stronger side and no
  material floor: its case asserts that the unscaled score is nonzero to begin with, since a position
  scoring zero cannot tell a scale from a clamp
- Opposite-coloured bishops with one or two pawns against none (#599) are asserted at the exact
  scaled value, four ways, over a nonzero unscaled score. The complements: same-coloured bishops,
  a defender pawn, three pawns, an added knight and a second bishop each keep full value
- The #129 honesty invariant extended: on a scaled position, the printed rows plus the endgame
  adjustment still reproduce `total` exactly

**Pawn-structure cache (`[pawncache]`, issue #837, `EvalPawnCacheTests.cpp`)**. One invariant: `Evaluate(board, cache) == Evaluate(board)` for every position and prior cache content. A walk of
every node to depth 3 under each `Tests/perft_test_cases.json` root ([slow]; depth 2 in the fast
tier) checks it through one shared cache, at 4,096 entries and at 1, where nearly every structure
change overwrites. Directed cases pin what the walk reaches only by luck: a blockader on and off
under one tag, one king moving, phase 0, the empty board, a cold pawnless tag, and a replacement
at phase 0 that must not let the old structure's cover survive.

**King safety (`[eval]`, issue #97, `EvalKingSafetyTests.cpp`)**. Shelter, storm, king-file
openness and attack pressure. Every case keeps a queen on each side: all four contributions are
middlegame-only, so a bare-king position sits at phase 0 where each blends to exactly 0 and any
assertion is vacuous. The attack cases are the exception: several hold a queen on one side only —
removing White's queen is how one of them isolates the attacker — and they assert on the unblended
`mg` endpoint rather than the blended row, so a lower phase cannot make them vacuous.

- **The zone anchor** is pinned by enumerated squares, not by a property: `Kg1`, `Kh1` and `Kg2` must
  all anchor on `g2`, and the queenside and Black mirrors likewise. That is the g1->h1 discontinuity
  the file clamp exists to prevent, asserted directly instead of inferred from a count. A sweep adds
  the two invariants over all 64 squares — anchor on the b..g files, off the outermost rows, never
  more than one square from the king
- **Shelter** orders intact > pushed > absent with the *same three pawns* on the board in all three,
  so placement is the only variable; a king with no cover scores below zero rather than merely small
- **The absence sentinel**: a pawn LEVEL with the king outscores no pawn on that file. Indexing by
  distance-from-the-king would have given a level pawn distance 0, colliding with the sentinel — this
  is the case that separates them. Own pawns BEHIND the king score equal to an empty file
- A rank sweep covers every reachable shelter bucket and checks each against its color mirror, which
  is what pins the defender-relative rank index
- **Storm** is zero for an enemy pawn behind the king and negative for the same pawn ahead of it. The
  blocked case asserts the exact halving on the unblended `mg` endpoints, where it is exact —
  the same enemy pawn with our own pawn either in its path or one file off it
- **King files** order open < half-open < closed, isolated on one file, and an own pawn behind the
  king still closes the file — the deliberate difference from `eval_rooks`' forward-span rule
- **The zone mask** is pinned as the enumerated square lists of D3, per colour — a zone of the right
  width and the wrong height, or shifted the wrong way for one colour, passes every count-based
  assertion in the file. A sweep adds the size invariant over all 64 squares and both colours:
  twelve squares, or nine where the forward rank falls off the board
- **The danger curve** is tested as a pure function of its input rather than through positions,
  which is what makes a *sweep* possible: monotone non-decreasing from -200 to 800, exactly 0 for
  every negative input (the clamp is about sign, not overflow — squaring first would turn any future
  safety *bonus* into a penalty), and saturating at `KING_DANGER_CAP` from below rather than
  only at an absurd input
- **Attack pressure** asserts inequalities, never tuned values: two attackers cost more than one,
  and a lone queen beside the king costs something — the case the rejected minimum-attacker gate
  would have scored at exactly zero. The danger count's two halves are then isolated against each
  other in both directions: one queen covering more or less of the zone at a fixed attacker count,
  and one attacker of each type — knight, bishop, rook, queen — placed to cover the SAME three zone
  squares, where only the weight can still differ (knight equals bishop, rook worse, queen worst).
  The second direction is the one that bites: coverage moves with the attacker count in every other
  case, so without it the weighted-attacker term can be deleted outright and the file still passes.
  Each case changes exactly one White piece, so nothing else in the position can move the row
- **Invariants**: every contribution's `eg` endpoint is exactly 0; all four blend to 0 at phase 0;
  a kingless board contributes nothing; and the combined per-color `mg` stays inside
  `KING_SAFETY_MAX_PENALTY` over the corpus. The constant is tied to the tables by a `static_assert`,
  which proves the arithmetic — the corpus case proves the other half, that the bound is right about
  which entries are reachable. Reachability is checked against the two halves separately: no pawn
  structure can approach the attack cap, so a shelter case measured against the combined figure
  would assert almost nothing

**Tapered evaluation (`[eval]`, issue #99)**. The taper is asserted on its *endpoints* wherever
possible rather than on a blended value at one position's particular phase — a blended assertion
silently depends on the phase weights, so it would start testing something else the moment those
change.

- `BlendPhase` is exact at both endpoints (`phase == MAX_GAME_PHASE` yields `mg`, `phase == 0`
  yields `eg`) and moves monotonically between them. The classic tapering bug is an off-by-one
  that makes neither endpoint reproduce its own input, so both are asserted directly
- `eval_pst`: the king's two endpoints are exactly `g_Eval_Bitboards[5]` and `[6]` plus the
  independently-computed non-king PST sum — and the two tables are asserted to *differ* at the
  test square, so the blend cannot be a no-op masquerading as one. A companion case ties the
  reported value to `BlendPhase(pair, phase)` for the position's own phase
- `eval_rooks`: the 7th-rank bonus appears only at the `eg` endpoint, the open-file bonus at both
- **No cliff**: two positions differing by exactly one minor piece — which used to straddle the old
  `min(material) <= 11500` threshold — now move the king's contribution by far less than the ~100 cp
  jump the hard switch produced. This is the property the change exists to create, so it is tested
  directly rather than inferred
- King centralization is worth strictly more at low phase than at high phase
- **#118 item 4 regression**: in a gated pawnless K+Q vs K+R position, walking the winning king
  toward the cornered loser must *raise* the score. Written before the fix and confirmed failing
  (approach cost 4 cp); it gains 4 cp after. The test also guards its own premise by asserting
  mop-up is actually active in both positions, so it cannot pass vacuously
- **#572, bishop and knight**: for that class alone the corner target is keyed on the bishop's square
  colour, so the coverage is a *polarity* case (bishop's colour the only variable, kings held still, so
  the king-distance component drops out) plus a *gradient* case (bishop fixed, the losing king walked
  a8 → b7 → d5 → a1 with the exact `Mopup()` integer asserted at each square). Both are needed: the
  colour mirror in `kSymmetryFens` catches the absence of colour keying but not a wholly inverted
  mapping, which is symmetric, and the gradient is the thing the search actually follows.

### Tactical Tests (`[tactical]`)

**File**: `StratChessTests/TacticalTests.cpp`
**Rationale**: Direct regression tests for search correctness. If LMR, aspiration windows, or move ordering changes break tactical play, these catch it fast. Each test uses `AIPerplex` at depth 4 — fast on simple positions (< 100 ms each), finds forced results reliably.

**Approach**: construct `AIPerplex(AIPerplexConfig{.default_depth = 4, .verbose_logging = false})`,
then call `Search(board, limits).best_move`. Check `m.from()` and `m.to()`.

**Test cases**:
- Mate in 1 (rook delivers back-rank mate): engine plays Ra8# (`6k1/5ppp/8/8/8/8/5PPP/R5K1`)
- Mate in 1 (queen delivers back-rank mate): engine plays Qd8# (`6k1/5ppp/8/8/8/8/3Q4/6K1`)
  — queen slides along the d-file; lands 3 squares from king (cannot be captured)
- Capture hanging rook: engine captures undefended piece (`4k3/8/8/8/8/8/8/2rQK3`)

### Slow Tactical Tier (`[tactical_full][slow]`)

**File**: `StratChessTests/TacticalFullTests.cpp`
**Rationale**: Deeper regression coverage at depth 6 (~1.8 s total). Excluded from the default `run-tests` loop (`~[slow]`) to keep the fast feedback cycle under 5 s. Run via `.\build.ps1 extended-tests` or `run-tests "[tactical_full]"` before merging search changes.

**Approach**: Same `GENERATE(from_range(...))` / `TacticalTestHelpers.h` pattern as the fast tier, depth 6.

**Current positions (25)**: 2 mate-in-1 back-rank mates + 23 winning captures across diverse piece types (queen, rook, bishop, knight) and board regions. Every position was individually verified against the engine at depth 6 before committing. The two K+B against K+R rows accept a second move: Bc6+ forks king and rook and wins the same rook as Bxa8.

**⚠ Technical debt — position diversity**: the initial 25 positions are dominated by simple hanging captures. Multi-move tactics (mate-in-2, forks, pins, discovered attacks) proved hard to construct with a *unique* best move at depth 6 for this engine's current tactical strength. As the engine improves, replace simpler captures with positions from the WAC-25 set or crafted M2 suites. The selection invariant (unique best move at the target depth, or one named equal alternative, verified before committing) must be maintained.

---

## Component-specific coverage

Each item below is a standalone task. Do it when the corresponding feature is being modified — not ahead of time.

### `[search]` — AIPerplex helper unit tests

**Files**: `StratChessTests/IterationPolicyTests.cpp`, `StratChessTests/SearchIterationTests.cpp`
**Activation**: `STRAT_ENABLE_TEST_ACCESS`, applied to the `StratChessTests` target only by `CMakeLists.txt`.

Shared infrastructure (`AIPerlexTestFixture`, `SearchPlayerTestFixture`) lives
in `StratChessTests/SearchTestFixture.h`, included by every `[search]` file. Each fixture name must
match a `friend` declaration in the engine header it reaches into, so none of them can be renamed.

**Which evaluation a test runs on.** Search tests run on the default, the network, and the fixture's `evaluate()`
and `static_eval()` follow whatever the tuning selects. A test whose premise only classical scores produce calls
`use_classical_evaluation()` and says why: two quiescence tests on scaled or drawn endings, the quiescence
correction-history store test and four razoring tests. So does the contempt publish-before-spawn test, because only
the classical evaluation reads the published value. A changed network or `NnueScale` would break them
again. The strength-pick tests set `NnueEval=false` in their control search, because a limited search is classical.

`IterationPolicyTests.cpp` enters the production value interface directly, with encoded moves and
explicit thresholds. It requires no engine, Board, TT, clock or friend access. Independent expected
values cover ordered rejection/threshold boundaries, derived move changes and node ratios,
retained-state transitions, the one soft-limit extension, mate boundaries and soft-limit precedence.
Sequence tests create prior state through the same assessment used in production.

`SearchIterationTests.cpp` retains emergency fallback and null-move guard tests through the fixture,
plus public fixed-depth repetition-PV coverage. A public starting-position search stops inside its
depth-1 observer and asserts retained move/score/depth and no later snapshot. This test does not
prove observer-before-soft-limit clock sampling: that order is a source-review/header contract,
without clock injection. Public node-budget abort, aspiration/PV, lifecycle, UCI and SMP tests remain
independent protection for production scheduling and result selection.

### `[sort]` — Move ordering tests

**File**: `StratChessTests/SortTests.cpp`

Verify ordering priority: hash move → SEE >= 0 captures and promotions → killers → SEE < 0
captures → history scores, with MVV-LVA ordering within each capture tier.

The hash move is the top tier, and one case asserts that an *empty* hash move promotes nothing. That
is not a trivial case: an empty `Move` reads as `h1 → h1` under `Move`'s from/to equality, and it is
what made the removed previous-iteration PV tier provably dead rather than merely unused — it was fed
an empty move at every node, so it matched nothing, ever.

### `[see]` — Static exchange evaluation

**File**: `StratChessTests/SeeTests.cpp`

`See::see_ge` is boolean, so each case asserts a *bracket* — `see_ge(m, v)` true and `see_ge(m, v+1)`
false — which pins the exact exchange value through the boolean interface. A one-sided assertion
would pass against a `see_ge` that returned a constant.

Cases cover the mistakes hand-picked positions miss by construction: a **mid-swap** x-ray (the back
rook must be uncovered by a *recapture*, not by the root move — an x-ray test where the root move
does the uncovering passes against a battery-blind SEE), an en-passant victim that is not on the
destination square, and both directions of the rule that a king attacker terminates the swap.

Development used a throwaway python-chess fuzz over **pseudo-legal** captures and promotions, not
legal ones: `ScoreMoves` is fed `MoveGenerator::ComputeLegalMoves`, which is pseudo-legal despite the
name, so pinned-piece captures and king captures onto defended squares are live inputs. Not
committed — no Python dependency in the suite.

### `[board]` — DoMove/UndoMove completeness

**File**: `StratChessTests/BoardTests.cpp`. `BoardMoveTests.cpp` (`[board_moves]`), `BoardStateTests.cpp`
(`[board_state]`) and `BoardApiTests.cpp` (`[board_api]`) extend it with full move-type, position
state, and API coverage.

- En passant DoMove/UndoMove: captured pawn restored correctly
- Castling DoMove/UndoMove: rook and king both moved and restored
- Promotion DoMove/UndoMove: pawn replaced by promoted piece, restored on undo
- Zobrist hash: `get_zobrist_hash()` identical before and after a DoMove/UndoMove cycle, and equal to the key of a
  board set from the position's own FEN (`[board_api]`)

### `[time_mgr]` — Time management unit tests

**File**: `StratChessTests/TimeManagerTests.cpp`

**Formula tests (6 cases, no sleep):**
- Blitz midgame: `compute_budget(150000ms, 2000ms, 0)` → soft ≈ 6.6 s, hard ≈ 19.8 s
- Classical with movestogo: `compute_budget(3600000ms, 0ms, 20)` → soft = 3 min, hard = 9 min
- Increment-heavy time trouble: soft ≥ 100 ms (floor clamp enforced)
- Time trouble (remaining < overhead): no crash, soft ≥ 100 ms
- Zero increment, no movestogo: soft ≈ 2 s
- Invariant: `hard >= soft >= 100 ms` across 4 input combinations

**TimeManager timing tests (4 cases, short sleeps ≤ 60 ms each):**
- Two-arg `start(soft=20ms, hard=60ms)`: `should_stop_iteration()` fires after 25 ms, `should_stop_search()` still false; then true after 65 ms
- One-arg `start(20ms)`: both methods fire together (backward compat)
- `stop()` fires `should_stop_search()` immediately
- `elapsed()` increases monotonically

**Testing the abort path needs a node limit, not the clock.** `SearchLimits::fixed_nodes(N)` /
`go nodes N` exists for this: at `Threads=1` node counting is deterministic, so the abort lands at a
reproducible point and a test can assert on what the interrupted search produced. The clock cannot do
that. A zero budget is passed through verbatim and latches on its first check, but that check is
either the 1024-node poll or the end of depth 1 — always too shallow to reach the behaviour worth
asserting — and any non-zero budget is wall-clock dependent. Related: `[nodes]` cases in
`SearchTelemetryTests.cpp`, whose upper bound is deliberately loose because the poll cadence and the
node budget count different things (see the comment on the poll in `pvs()`).

A node-limit test must fail rather than hang when the mechanism regresses. Choose a depth cap the
search can actually finish: with no working limit, the only remaining bound is the one-hour fallback
clock, so a cap that is too deep turns a real defect into a CI timeout with no diagnostic.

It must also prove the budget ran out, with `spent_node_budget()`. `search_is_aborted()` cannot: `Search()` latches
the abort on every return. A cheaper tree otherwise finishes inside the budget and the test passes without an abort.

**The test that fails when `pvs()`'s unwind guard is removed is `Late move pruning: abort after depth-2 skips preserves the planted parent entry`
(`SearchLateMovePruningTests.cpp`).** The end-to-end one, `cmd_go: a node-limited search never reports a spliced pv`
(`[uci]`), no longer does: today's tree splices no PV at its budgets. It drives `go nodes N` over four budgets from `position startpos moves e2e4 e7e5 g1f3` and
replays every emitted PV. The budget that reproduced #310 was **10,000**: before the unwind guard it
reported `pv d7d5 e4d5 d5e4 …` at depth 5 — a black move from a square that by then holds a white
pawn. Budgets are not interchangeable, and one was found by sweeping rather than reasoned to; a new
abort defect will land at whatever budget it lands at, which is why the test checks several and why a
future one should be added rather than an existing one retuned.

### `[pv]` — PV legality

**File**: `StratChessTests/PVIntegrityTests.cpp`

`pv_replays_legally(root, line)` (`StratEngine/PVIntegrity.h`) is the invariant behind the Debug
assertion in `AIPerplex::emit_iteration_info`, tested directly because the assertion fires from inside
a search where the input that produced it is no longer reachable. Both halves of legality need their
own case: `ComputeLegalMoves` is pseudo-legal, so membership in it does not rule out leaving one's own
king in check, and `DoMove` executes any from/to/flags triple it is handed, so playing a move does not
prove the position offered it. The flag cases pin exact `Move` equality: membership checks must
reject a move whose capture or promotion flags differ from the generated move.

Two `[search][pv]` cases cover the abort paths the end-to-end UCI test cannot force
deterministically, both through `AIPerlexTestFixture`:

- **A `pvs()` frame that aborts at entry leaves an empty row 0** (`SearchTelemetryTests.cpp`). Seed
  row 0 (standing in for a completed aspiration retry), latch the abort with `Stop()`, run one
  node. The entry exit returns a fabricated `GameValues::Draw`, and an empty row is what makes
  `iterative_deepening()` reject it as INCOMPLETE instead of reporting `score cp 0`.
- **A stale row 1 is not spliced onto the emergency move** (`SearchIterationTests.cpp`).
  `PVTable::update` copies row `ply + 1`, so `handle_empty_move_emergency()` must clear row 1 first
  or publish a two-move line whose tail came from another position.

Both are red against the code before their fix — row 0 keeps its seeded move, and row 0 comes out
length 2 — which is the only reason they are worth having.

### `[bitboard]` — Bitboard helper tests

**File**: `StratChessTests/BitBoardHelperTests.cpp`

`Bits::` (`StratEngine/Utils/BitTools.h`) already carries compile-time `static_assert` coverage
for its bitwise primitives. These cases cover `BitBoardHelper` (`StratEngine/BitBoardHelper.h`),
the mutating wrapper the rest of the engine actually calls: `set_bits`/`clear_bits` at runtime,
including the precondition-violation paths (clearing unset bits, setting already-set bits), which
only run in Release (`#ifdef NDEBUG`) since the precondition is an `assert` and aborts a
Debug/sanitizer build — same pattern as the `Board(fen)` cases in `FenParsingTests.cpp`. Also
covers `print_bitboard`'s row/column mapping directly (bit index `i` at row `i/8`, column `i%8`)
for an empty board, a fully-set board, and single set bits, rather than relying on square-name
semantics.

### `[magic]` — Sliding-piece attack generation tests

**File**: `StratChessTests/MagicBitboardTests.cpp`. Landed with the PEXT magic-bitboard refactor,
replacing rotated-bitboard attack generation.

Hand-verified `RookAttacks`/`BishopAttacks` bitboards for open cross/diagonal (empty board),
corner squares with blockers, and fully-blocked-adjacent cases — independent of perft, which
only proves attack generation is *consistent* with legal move counts, not that any individual
attack bitboard is correct in isolation.

### `[uci]` — UCI command tests

**Files**: `StratChessTests/UCITests.cpp` (session/administrative commands: `parse_go`,
`cmd_position`, `cmd_setoption`, `cmd_ucinewgame`, `dispatch`, the command log) and
the commands that run search and report on it, by subject: `UCIEvalTests.cpp` (`cmd_eval`),
`UCIPerftTests.cpp` (`cmd_perft`, `run()` dispatch of `go perft`), `UCIGoReportingTests.cpp`
(`cmd_go` info lines, pv, score, node limits, timing, the measurement-contract lines) and
`UCIGoStopTests.cpp` (`cmd_go` stop and output integrity, `UciWriter` injection). Shared
infrastructure (`UciHandlerTestFixture`, its injected-writer output capture, the perft divide-line
parser, the `info`/`bestmove` line parsers) lives in `StratChessTests/UCITestFixture.h`, included by all.
**Access**: `UciHandlerTestFixture` (`STRAT_ENABLE_TEST_ACCESS`) drives private command
handlers (`cmd_position`, `cmd_setoption`, `cmd_ucinewgame`, `cmd_eval`) directly, without a
running `run()` loop or piped stdin.

The `cmd_eval` cases that read the term table or compare with `Evaluator` use `ClassicalEvalFixture`, which sets
`NnueEval=false`, because the network prints no table.

Its TT and configured-thread probes delegate to `AIPerlexTestFixture` on the handler's live
search service. Tuning changes use `SetTuning()`; the UCI fixture has no separate search friendship.

A test reads UCI output through the fixture's `output()`/`capture()`, backed by a `UciWriter`
injected at construction, never by redirecting `std::cout`: a search runs on its own thread, and
swapping `std::cout`'s buffer while that thread is still writing to it is a data race. `CinRedirect`
(stdin) is unaffected and stays local to `UCIPerftTests.cpp`.

Covers `parse_go()` parameter parsing, `cmd_position` move replay (including the MAX_PLY
overflow regression), `cmd_setoption`'s Threads persistence across `ucinewgame`, Hash option
advertisement, allocation reporting, replacement, persistence, malformed-input and in-search
refusal contracts, and the tuning options (`[tuning]` below).

The handler owns one concrete `AIPerplex` for its whole session. `ucinewgame` stops/joins any
search, retains that service identity, and calls `StartNewGame()` to clear per-game TT and heuristics.
Every `go` passes its own iteration observer to `Search()` and consumes the returned telemetry;
there is no stored observer or last-result channel. The `eval` cases assert that the printed term
breakdown sums to the same evaluator result, independently of the search service.

Also covers the mid-search refusal: `position` and `setoption` are rejected while a search
runs. The refusal cases start a real infinite search with no observer wired
(`start_silent_search()`), so it prints nothing and the refusal's output can be captured exactly.
One case pins the #245 ordering end to end: after `go depth 1` it waits for
`bestmove` with no `stop` and no join, and the next `position` must be accepted. The service-level
counterparts in `SearchServiceTests.cpp` pin `IsSearching()` false inside the completion handler,
and a `Stop()` delivered before the launch thread reaches `Search()` (held by a test-only launch
barrier); a lost stop exits the binary after 5 s instead of hanging on a join.

### `[fen]` — FEN parsing tests

**File**: `StratChessTests/FenParsingTests.cpp`

Cases that exercise `FenBatch::ClassifyLine`, `FENParser::ParseFEN`/`ValidatePositionAgainstFENMetadata`,
`Board::SetupFromFEN` and `Board(fen)` directly, with no `UciHandler` involved. Detail below, under
"Batch-mode FEN scoring". `cmd_position`'s FEN handling (repair reporting, replay rejection) stays in
`UCITests.cpp` under `[uci]`, since those cases go through the command layer.

### `[search]` — production search boundary

`SearchServiceTests.cpp` covers the concrete service rather than source shape: each `Search(root,
limits, observer)` call uses its supplied Board, observers do not persist into later calls, and an
earlier returned `SearchResult` remains usable after subsequent searches. New-game cases prove that
`StartNewGame()` clears the TT and per-game history/killers while retaining configured tuning.
Factory cases pin the two `PlayerType` values and the rejection of any other. Time/node abort checks stay deterministic where possible;
clock-sensitive behavior is validated separately with timed UCI probes and fixed-depth equivalence.

### `[argparse]` — External integer parsing

**File**: `StratChessTests/ArgParseTests.cpp`

`Engine::parse_int` is what every `argv` and JSON-key integer goes through. The cases that matter are
the rejections: `std::stoi` accepts trailing garbage (`"12abc"` → 12) and reports the rest by
throwing, which is how `perft run abc` used to kill the process with no message at all (#178).
Covers blank input, trailing text, embedded spaces, and one past each `int` boundary.

### `[tuning]` — Search tuning catalogue

**File**: `StratChessTests/SearchTuningTests.cpp`

`SearchTuning` is generated from `SearchTuning.def`, so its expectations are written out by hand
rather than read from the catalogue: a hand-kept baseline struct pins member types, order, size and
alignment at compile time, and every default is a literal. The domain cases test each bounded field
at both edges and one past, pin that comparison-only thresholds take any representable value, and
check the aspiration window's joint bound on both sides of `INT_MAX - Search_Init`. Rejection must be
atomic and name the field.

The UCI half pins each option name to its member and the exact advertised lines, the value grammar
(lowercase Booleans, unsigned decimals, overflow), and that unexposed names are unknown. Every
build advertises the same options, so the test binary sees what ships. `UCITests.cpp` covers the
service side: a changed value clears a
seeded TT marker while an invalid or same value keeps it, the setting survives `ucinewgame`, is
refused mid-search, and reaches the next search on one and two threads (pruning counters).

### `[config]` — Settings-file parsing

**File**: `StratChessTests/ConfigTests.cpp`

Each case writes a `game_settings.json` to a temp file and asserts what `Config::ReadConfigFile`
does with it: truncated JSON, valid JSON without a `"game"` key, and a key of the wrong type all
throw a *diagnosable* nlohmann exception, which `main` turns into a clean exit 1 rather than a
`0xC0000409` fail-fast. A missing file is deliberately **not** an exception — defaults are a usable
outcome, and the message says so.

Two guards against the suite passing for the wrong reason: a well-formed document must parse and
yield the expected depths, and a commented document must parse — `game_settings.json` ships heavily
commented, so a regression in `ignore_comments` would break the shipped file rather than a test.
A Search player without a `search_limits` block is rejected naming the player; a Human player is not.

**`cmd_eval` (issue #129 phase 1 — static-eval introspection)**:
- Works before any `position` command (default-constructed, empty `board_`) without crashing.
- **Honesty invariant**: the printed `static eval:` score is a real parse of the emitted
  number, asserted equal to `Evaluator().Evaluate(Board(fen))` for the same FEN — the property
  that makes the tool trustworthy for #117's tuner and #127's byte-identity check, since it
  proves `eval` never computes a parallel score.
- Output contains neither `bestmove` nor `info` — `eval` must not look like a search response.
- `white pov:` matches the stated sign convention: equals the side-to-move score when White is
  to move, equals its negation when Black is to move — checked against two positions with a
  whole-rook material imbalance so a sign bug can't hide behind a near-zero score.

**`cmd_eval` per-term breakdown (issue #129 phase 2)**: asserted on the *printed* table, not on
`EvalBreakdown` directly — a breakdown that is right internally and mis-rendered is still a
debugging tool that lies, and #117 reads the output rather than the struct. `extract_term_row`
matches rows on the first whitespace-delimited token, so changing the column widths cannot quietly
turn these into no-ops.

- **Extended honesty invariant**: for each of five positions (middlegame, symmetric startpos,
  endgame, Black-to-move, mop-up-active), every row's `net` equals its own `white - black`; the
  net column sums to the printed `sum (white pov)` line; that sum equals the `white pov:` line;
  and it equals a white-relative `Evaluate()` computed independently from a fresh `Board`.
- Game phase is reported and correct (`phase: 24/24` at full material, `phase: 4/24` for K+Q vs K)
  — it is not derivable from the rows, yet sets where between the mg and eg endpoints every
  tapered term landed, and gates mop-up. Replaced the `stage: <name>` line in issue #99.
- A term active for exactly one side shows it in the per-color split: mop-up in a pawnless K+Q
  vs K is positive for White and exactly 0 for Black. This is what pins the columns as carrying
  independent information rather than both being derived from `net`.

Batch-mode FEN scoring (`StratChessEvolved.exe eval <path>`) is a CLI subcommand, not a UCI
command. `evalrunner`'s per-line
classification (blank/comment/malformed/valid) is extracted into `FenBatch::ClassifyLine`
(`StratEngine/Utils/FenBatch.h`, header-only) and covered by `[fen]` cases in `FenParsingTests.cpp`
— this is what makes the guard a regression-tested invariant rather than a manually-verified one.
The two-tier form (field-count pre-filter, then `FENParser::ParseFEN`) collapsed to a single tier:
the pre-filter advertised "need at least 4" while the parser's regex actually demanded all six
fields, and `ParseFEN` now counts fields itself ahead
of its regex. The `[fen]` cases cover 4-, 5- and 6-field FENs, the halfmove/fullmove defaults
(0 and 1) they imply, and that EPD operations remain rejected.

They also cover the counter bounds (`GameState.h`): a halfmove clock past 150 or a fullmove counter
past 5899 is rejected with a diagnostic and leaves the board untouched, a value exactly at either
bound round-trips through `ExtractFEN`, and fullmove `0` loads as `1` — the one input the parser
repairs rather than passes through. A `position ... moves` list past 11797 plies is refused whole,
matching the illegal-token path (covered by `[uci]` cases in `UCITests.cpp`, since that path goes
through `cmd_position`). These bound the *input*; playing on from a position loaded at a bound is
legal and is covered by `[board_api]`.

The surrounding CLI plumbing (file I/O, stdout/stderr framing, line
numbering) remains covered by manual validation, matching the existing convention for
`perft`/`tactical` CLI runners in this file.

**Corpus tooling**: `Scripts/build_corpus.py` harvests, validates and
deduplicates FENs from perft/tactical JSON, `StratChessTests/*.cpp` literals, the openings PGN,
and optional self-play PGNs (`--pgn-dir`) into a single file consumable by `eval <path>` above.
It is the tool behind #127's score-identity corpus (8574 positions, byte-identical scores
before/after the `EvalContext` restructure) and is the reusable form of that workflow for any
future refactor claiming behaviour preservation (#131), as well as the seed of #117's Texel
tuning corpus. Requires `python -m pip install -r requirements.txt`; run with no arguments from a
clean checkout for an in-repo-assets-only corpus, or see `--help` for `--pgn-dir`/`--every-n-plies`/`--out`.
`Scripts/test_build_corpus.py` invokes that real default-root path from a temporary working
directory and requires at least one non-blank FEN, guarding against silently harvesting the wrong checkout level.

**Option-margin tooling**: `Scripts/bisect_uci_option.py` bisects a UCI spin option over a corpus
and reports, per position, the smallest value at which `bestmove` changes. The engine has neither
MultiPV nor `searchmoves`, so that is the only way to read the margin between the move the search
prefers and the runner-up, and it screens offline whether a candidate knob changes any decision at
all before a lab batch is booked. It consumes `build_corpus.py`'s output directly as well as a
`{"id", "fen", "expect"}` JSONL. Three failure modes it exists to encode, all of which produce a
plausible wrong number rather than an error, are described in the script's own docstring: a bisect
anchored only at the range maximum misses a position that flips and reverts, a baseline that does
not reproduce the move being displaced measures a decision that never happened, and two consecutive
searches at the same option value share a table unless `ucinewgame` is explicit. `--self-test`
drives the real pipe against a scripted stub engine — `FakeUciEngine.ps1` covers driver
misbehaviour, not an option-dependent `bestmove` — and covers monotone, non-monotone, unreachable,
mate-excluded and baseline-mismatch positions plus both bracket ends; `--self-check` asserts that
every corpus FEN is legal and every `expect` legal in it. `Scripts/test_bisect_uci_option.py` runs
both from a temporary working directory, so neither needs an engine build.

**Tactical solve counts**: `Scripts/measure_epd_solves.py` counts the EPD test positions (WAC-300, ECM) the
engine solves per node budget, and names those an option reliably changes. It is a source of search ideas, not
a gate: Elo-positive pruning lowers the counts (#1139). It runs every arm under several near-neutral option
changes, because a single run credits an option with positions that flip by chance (#1161).
`Scripts/test_measure_epd_solves.py` covers the EPD parsing, budget and reliability rules without an engine.

**Evaluation dataset**: `Scripts/measure_eval_error.py` samples the lab corpus without a contested
filter or loss conditioning and writes one JSONL row per position joining the engine's per-term
`eval` breakdown, the engine's own search score and a depth-20 oracle score (#593). It produces a
dataset, not a verdict — the questions are asked ad hoc against the rows, because the per-question
cut has been different every time and a built-in report once turned a fragile statistic into a
headline. Two traps it exists to encode, both of which yield a clean-looking wrong answer rather
than an error: `eval` prints the net column and `white pov:` from White's point of view but
`static eval:` from the side to move's, so joining the wrong line inverts every black-to-move row;
and a `ProcessPoolExecutor` worker still holding a live UCI subprocess does not exit, which looks
like a hang in the work rather than in teardown, so both engines are opened and closed inside the
batch task. `parse_breakdown` asserts the net column, the printed sum and `white pov:` agree on
every row, which is what makes a drift in the table's format fail on the first position instead of
in the output. `--self-test` is pure Python and runs without an engine, an oracle or a corpus;
`--engine-check` is the live check that the built engine still speaks the table, and asserts the
mirror of a position scores its exact negation. `Scripts/test_measure_eval_error.py` covers what the
self-test cannot reach without a file on disk — chiefly that the scan does **not** inherit Tier 1's
contested filter, the property the whole dataset rests on.

**Tablebase oracle**: `Scripts/check_syzygy_root.py` compares the root probe with python-chess on the full
3-4-5-man tables: results kept, wins played out to mate from the fifty-move limit, and the conversion rule
over every kept move and reply. Run it after a change to `Syzygy.cpp`, the root exclusion or Fathom; it
takes minutes and the tables are not in the checkout. `--self-test` needs neither engine nor tables.

### Full tactical suite in main executable

**Files**: `StratEngine/Tools/TacticalTestRunner.h/cpp`, `Tests/tactical_test_cases.json`
**Invocation**: run from `Tests/` directory: `StratChessEvolved.exe tactical test`
(defaults to `tactical_test_cases.json`) or pass a staging filename. The JSON is the source of truth
for the current cases and expected moves; do not duplicate its count or contents here.

**Stability mode**: `StratChessEvolved.exe tactical stability [N] [filename] [threads]` (N
defaults to 10, threads defaults to 1) runs the whole suite N consecutive times and fails
when any position misses in any run. It names a position whose result *flips* between runs, which
means the search is nondeterministic. The policy is unit-tested in `SuitePolicyTests.cpp`
(`[suite_policy]`). `Validate-PrePR.ps1` runs three repetitions at 1 thread and ten at 4; Nightly
runs 100 at each.

The optional `threads` argument reaches `AIPerplex::SetThreads()` before search; `AIPerplex` clamps
it to `[1, 32]`. Use it to validate Lazy SMP—for example,
`tactical stability 20 tactical_test_cases.json 4` must have no failing runs or flips.

**Acceptance**: every position passes. **A miss blocks until the PR names its cause.**
Most cases sit at or near the first depth that holds their move. That lack of headroom makes pruning
changes trip them, and it is also what lets the suite see defects: a flat node budget stopped the
churn and missed defects the fixed depths catch. How many plies a case lost does not tell a bug from
a cost, so find the mechanism: which feature hides the move when toggled, and at which node its line
is cut. Then:

- **A bug:** fix it and give it a deterministic unit test. The depth stays.
- **A known blind spot of a pruning feature whose lab run passed:** raise the depth to the first one that
  finds the move and still finds it at the next three. Put the cause in the case's `description` and in
  the PR.
- **Any other named cause**, such as an evaluation or move-ordering change: the owner decides.
- **No cause found:** the change does not merge. Never raise a depth just to clear a failure.

**Growing the suite**: new candidates never go straight into `tactical_test_cases.json`.
Stage them in `Tests/tactical_staging.json` (same schema, transient — never committed),
run `StratChessEvolved.exe tactical test tactical_staging.json` from `Tests/`, and
reconcile: for mate categories, an engine move that differs from the EPD key is only
accepted if `Scripts/verify_mate_key.py "<FEN>" <uci_move> <N>` prints `CONFIRMED`
(ground truth via python-chess, not manual analysis); for non-mate categories the
engine's move must strictly match the EPD `bm`. Once a candidate is confirmed, move its
entry into `tactical_test_cases.json` and delete it from the staging file.

**Depth stability is a hard requirement, not a preference.** A position whose best move changes
with search depth is not a regression test. Before promoting a candidate, run it at several depths
around its target—4–8 is a reasonable band—and require the **same** expected move at every one.
A position that only solves from depth 6 upward is fine; commit it with `depth: 6`, having verified
6 through 9. Prefer positions decided by a decisive material or mating margin: the ones decided by
a few centipawns are exactly what produces a razor-thin tie that any eval change can tip.

**`best_moves` asserts any objectively equivalent decisive continuation, not only the puzzle's
historical key move** — the suite checks chess truth, not this engine's preferences. Widen a list
only on external evidence, never because this engine also scores a move highly.

## Test Isolation Rules

- Each `TEST_CASE` constructs its own local `Board` (via the FEN constructor, or the default constructor + `SetupFromFEN`) — no shared global board state between tests.
- TT tests use a fresh `TranspositionTable(1)` (1 MB) per test — never the AIPerplex-internal TT.
- Every test engine gets a 1 MiB table (`.hash_mb = 1`, `UciHandlerTestFixture::small_hash_config()`,
  `PlayerCreationOptions::hash_mb`): zero-filling the default table per engine dominates suite time,
  most of all under sanitizers. Only a test of the default size itself uses
  `UciHandler::DefaultSearchConfig()`; tests of other sizes set them with `setoption name Hash`.

---

## Regression Protocol

When a bug is found and fixed:
1. Create a minimal reproduction FEN
2. Add a `TEST_CASE` that would have caught it (repetition, perft, eval, or tactical)
3. Describe the protected invariant in the test; keep bug history in the issue or PR body
4. Commit test and fix together

---

## Testing and debugging traps

The general method is mattpocock's `tdd` and `diagnosing-bugs` skills; these are the places it goes
wrong here.

- **Watch the new test fail.** Revert the fix, rebuild, and see it go red before claiming it guards
  anything. Mutate a real condition — `/W4 /WX` rejects `if (false)` around a block. A test that
  enters below the code under test (a fixture passing the value in by hand) passes against the
  broken code too; enter through the production path. Restore the fix with a commit or `git
  checkout`, not `Copy-Item`: a copy keeps the old mtime, ninja skips the rebuild, and the "fixed"
  run tests the broken code.
- **Release hides out-of-bounds reads.** `std::countr_zero(0)` returns 64 and indexes past the
  array without a sound. For a change to indexing, bitboard→square conversion or a documented
  precondition, run the affected tags from `.\build.ps1 tests -Config Debug` before pushing.
- **Every entry point.** The engine has seven `main()` branches, and Catch2 never calls `main()`.
  Automated checks start four: `uci` (bench, equivalence, matches), `tactical` and `game` (`Validate-PrePR.ps1`), and
  `perft` (Release CI). `unittest` only prints where the tests moved. After a change to startup,
  configuration or argument parsing, launch the other two, `eval` and `test-fen`, once each.
- **Horizon before eval.** A wrong move at game depth may be a refutation beyond the horizon.
  Re-search at depth + 6 before blaming evaluation.
- **An independent oracle for legality.** Perft for move generation (`Run-PerftCheck.ps1`), and
  python-chess for FEN and move legality.
- **Split before attributing.** Split a counter by cause before explaining its rise, and move one
  variable per experiment.
- **`run-tests` builds only the test binary.** A stale engine gets a warning, not a rebuild; build
  `main` before a UCI-level reproduction.

---

## Writing tests — mechanics

### Running the suite

The test binary lives under `build/<preset>/` and runs from any directory;
`Scripts/Get-BuildArtifact.ps1 -Target StratChessTests` resolves the path. Filter by tag with a
Catch2 argument:

```bash
build/windows-clang-cl/StratChessTests.exe            # all tests
build/windows-clang-cl/StratChessTests.exe "[eval]"   # one tag (see Coverage Map above)
```

`build.ps1 run-tests` excludes `[slow]`; `build.ps1 extended-tests` includes it. Both run four
parallel shards (`Scripts/Invoke-ShardedTests.ps1`), so a test must not share a fixed file path or
rely on another test having run. With an explicit tag, `run-tests` uses one process.

Framework is Catch2 v3 (its library target, not the amalgamated file), fetched and pinned by `FetchContent`, and compiled into each build tree's own `_deps`.

Adding a new `.cpp` needs no project edit — `CMakeLists.txt` globs `StratChessTests/*.cpp` with
`CONFIGURE_DEPENDS`, so creating the file is enough.

### Tactical test positions

`StratChessTests/TacticalTestHelpers.h` provides the shared `TacticalCase` struct and
`make_tactical_engine()` factory. Use the `GENERATE(from_range(kCases))` pattern — see
`TacticalTests.cpp`.

Constructing FEN positions (all four are bugs that have actually bitten):

- **Always append ` w - - 0 1`.** A FEN with fewer than four fields is rejected by the parser, so
  the position is never applied: `position` is declined and the engine answers for whatever the
  board still held. `Board::SetupFromFEN` returns `false` here — in a test, `REQUIRE()` it.
- **The side not to move may not be in check.** Such a position is illegal and is now rejected at
  load: `SetupFromFEN` returns `false`, and `Board(fen)` asserts in Debug builds — which is how a
  bad position announces itself, since the assert aborts the run. Adjacent kings are the same rule.
  Previously these loaded silently and the engine answered with a king capture (bug #45), so the
  older FEN constants carry hand-verification notes; keep writing them, they document intent.
- **Verify uniqueness against the engine**, not by eye:
  `(printf "uci\nisready\nposition fen FEN w - - 0 1\ngo depth N\n" | ./build/windows-clang-cl/StratChessEvolved.exe 2>/dev/null | grep "^bestmove")`
- In Git Bash use parentheses `(cmd; cmd) | pipe` for multi-command UCI pipes — braces `{ }` fail.

### Constructing AIPerplex in a test

The concrete configuration is complete at construction; its Board is supplied to every search
call:

```cpp
Board board(fen);
AIPerplex ai(AIPerplexConfig{.default_depth = depth, .verbose_logging = false});
Move m = ai.Search(board, SearchLimits::fixed_depth(depth)).best_move;
```

### Deep perft

Must run from the `Tests/` directory — the executable looks for `perft_test_cases.json` in the
working directory:

```bash
cd Tests
../build/windows-clang-cl/StratChessEvolved.exe perft test
```

Sources: `StratEngine/Tools/Perft.h/cpp` + `Tests/perft_test_cases.json`.

### Corpus move-generation sweep (perftcheck)

The breadth instrument. [perftcheck](https://grandchesstree.com/perftcheck) (Apache-2.0) drives the
engine over UCI with `go perft <depth>` and compares its divide output against a Stockfish/TGCT
oracle across **142,953 positions at depths 1–4** — roughly a thousand times the breadth of the
committed suite, which is where move-generation faults are actually found (#195).

```powershell
pwsh -ExecutionPolicy Bypass -File <abs>\Scripts\Run-PerftCheck.ps1
... Run-PerftCheck.ps1 -Limit 5000                       # bounded sanity run, seconds
... Run-PerftCheck.ps1 -ClassifyReport <report.json>      # re-read a past run, no engine needed
```

`perftcheck.exe` (~84 MB, not committed) lives in `StratChessSupport\EngineTesting\` beside
`fastchess.exe`; the script prints the download URL if it is missing. Cost per case is superlinear — the corpus is ordered roughly
simplest-first — so a `-Limit` run's rate does not extrapolate to the whole.

**A clean sweep does not mean zero failures.** The corpus contains positions the FEN parser correctly
rejects (pawns on rank 1/8, nine pawns, over 32 pieces); the engine resets to the start position and
answers for that, which the oracle scores as a mismatch. Those failures carry a fingerprint — an
actual node count equal to the start position's perft for that depth — and the script buckets them
mechanically, failing only on what is left over. Classify by that rule, never by eye: reading the raw
counts as move-generation discrepancies is exactly the mistake #200 had to correct.

**Result, 2026-08-05** (`8edd327`, edge cases included): 561,641 checks, **561,568 passed**, 73
failures over 19 distinct positions, **every one carrying the rejected-FEN fingerprint**, 23.4 min.
On every legally reachable position in the corpus at depths 1–4, `MoveGenerator` matches the oracle
exactly. Full detail and the failure classification: #198.

## Evaluator Test Access

The blended fixture probes map directly to `EvalTerm::Pawns`, `Rooks`, `Pst`, `Mopup`, `Bishops`,
`Mobility`, `Outposts`, `Castling`, `KingShelter`, `KingStorm`, `KingFiles` and `KingAttack`.
The public breakdown uses the production phase blending for each colour; test call sites stay intact.

`EvaluatorTestFixture` retains conditional friendship for observations absent from `Breakdown()`:
raw `ScorePair` endpoints and `KingPawnCover`, attack aggregates, king-zone/distance/danger helpers,
private constants, unscaled white-POV score and draw-score configuration. Its private context helper
and phase probe remain available for those internal tests; the friend declaration count is unchanged.

## AIPerplex Test Access

To test private search helper methods, `AIPerplex.h` contains a conditional friend declaration:

```cpp
#ifdef STRAT_ENABLE_TEST_ACCESS
    friend class AIPerlexTestFixture;
#endif
```

`CMakeLists.txt` defines `STRAT_ENABLE_TEST_ACCESS` for `StratChessTests` only; production does not
receive it.

The macro is intentionally absent from the `StratChessEvolved` target.

## Game Loop Test Access

`Game::TestAccess` (declared in `Game.h`, defined in `GameLoopTests.cpp`) builds a game around an
explicit FEN and scripted players, avoiding settings and log files. It makes game-loop outcomes,
including the fifty-move transition and a resignation, deterministic. Test-created games set
`owns_logging_ = false` so their destruction cannot drop loggers used by later tests.

## The terminal-result contract

A player reports a terminal result with a null `best_move` and `SearchResult::game_state`. Test both
sides: `GameLoopTests.cpp` verifies `Game::Run()` consumes it (including the score channel), while
`SearchTelemetryTests.cpp` and `HumanPlayerTests.cpp` verify each producer reports it correctly.

The verdict is per-call, and only an **aborted** search can carry the previous call's verdict out: any
search that completes a root frame overwrites it anyway. So the `[search]` cases that matter abort
before the first root frame finishes — `AIPerplex` via a node limit on a position whose depth-1
iteration costs more than one 1024-visit poll interval (asserted in the test, not assumed). A stale
terminal verdict makes `handle_empty_move_emergency()` return no move at all, so the case checks
`best_move` as well.
