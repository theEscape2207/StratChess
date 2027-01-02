# Engine Contracts

**Purpose:** Record non-obvious obligations that engine changes must preserve, including interactions
and failure modes that signatures alone cannot explain. Read the relevant section before editing.

[Architecture](Architecture.md) owns responsibilities, state lifetimes and execution flows;
[EngineGuide](EngineGuide.md) owns usage examples and output definitions. Keep exact guarantees and
their exceptions here, with links to the relevant interface or tests. `CLAUDE.md` deliberately
repeats the aborted-frame tripwire; change both together.

| Editing… | Read |
|---|---|
| move encoding or formatting | [Moves](#moves) |
| `AIPerplex`, `SearchPlayer`, UCI, time management | [The search service](#the-search-service) |
| `pvs()`, `quiescence()`, `Sort.cpp`, pruning, contempt | [Search internals](#search-internals) |
| `game_settings.json`, `SearchTuning` or its consumers | [Configuration](#configuration) |
| telemetry producers, UCI output or diagnostic parsers | [Telemetry and output](#telemetry-and-output) |
| `CpuCheck.*`, `StartupCpuCheck.cpp`, or the ISA flags in `CMakeLists.txt` | [Startup CPU check](#startup-cpu-check) |

---

## Moves

- `Move` is a pure 2-byte value (from/to/flags). The moving and captured pieces are **not** stored:
  use `Board::GetEffectiveMovPiece(m)` (pre-move only) and `Board::GetCapturedPiece(m)`. After
  `DoMove`, identify the moved piece with `board.GetPiece(m.to())`. Which board state each formatter
  expects is in `MoveFormatter.h`.
- **The generators share one emission order.** `ComputeEvasions` (in check, exactly legal) is the
  legal subsequence of `ComputeLegalMoves` (pseudo-legal), in the same order, and the sorter breaks
  score ties by that order, so search is node-identical whichever list a node uses. Both come from the
  same masked helpers; a change to one helper's order changes nodes, which
  `[movegen]`'s pinned sequences catch. `ComputeCaptures` followed by `ComputeQuiets` is
  `ComputeLegalMoves` stably partitioned by capture-or-promotion, which staged `pvs()` frames rely on;
  `[movegen]` walks the perft suite to check it. `ComputeQuietChecks` is outside this: it lists discovered
  checks first, and razoring searches them in that order.
- **Every permanent move needs `Board::CommitPosition()` right after it.** Without the call, a
  repetition back to a double pawn push goes uncounted, silently, and a game longer than `MAX_PLY`
  overruns the undo stack. After it, the newest `position_history_` entry can differ from the Zobrist
  key on purpose: it leaves out an en-passant square nobody can legally capture on. Tests: `[repetition]`.

## The search service

- `ThreadData&` is the **first parameter of every search method**. The search runs on `td.board`,
  never the game board, and writes nothing back to it: the root verdict leaves via
  `SearchResult::game_state` and no other channel. The TT is a separate shared parameter — Lazy SMP
  helpers each get their own `ThreadData`.
- **A search board's TT prefetch target names a live table only inside `Search()`.** `Board` prefetches
  the child's bucket through an opaque `PrefetchTarget` that a copy carries, so the search binds it
  after copying the root (main and each helper board) and resets it to the dummy after the helpers
  join, on every exit. A stale prefetch never faults and changes no result, so only the
  `[tt_prefetch]` tests catch a missing bind or reset; `SetHash` may free the table once `Search()`
  returns.
- `SearchResult` carries best move, its PV, score, elapsed time, split node counts and the `GameStates` the
  player adjudicated at its own root. It is never `DRAW_50_MOVES`: the fifty-move rule is a fact about
  the committed position, and `Game::Run` adjudicates it. The returned value is the **post-join
  aggregate** and remains the authoritative record after later searches; Game owns combined totals.
- **`StartAsync(root, limits, observer, on_done)` is UCI's launch path.** It stops and joins any
  previous launch, then arms the stop handshake, copies the root and starts the thread; join-before-arm
  is load-bearing, because an unwinding `Search()` would otherwise clear the fresh arm. A `Stop()` made
  after it returns is never lost, even before `Search()` initialises. `IsSearching()` turns false
  when `Search()` returns, before `on_done` runs, so a client that sends `position` the instant it reads
  `bestmove` is accepted. An `infinite` launch that ends on its own (explicit depth, proven mate, the
  depth cap, no legal move) holds `on_done` until `Stop()`, because UCI forbids `bestmove` before
  `stop`; `IsSearching()` is already false during the hold, and `Wait()` returns only after a
  `Stop()`. Every `StopAndWait()` caller (`stop`, `quit`, `go`, `ucinewgame`, `perft`, destruction)
  releases it, so `bestmove` still goes out once. `on_done` must not call `StartAsync`, `Wait`,
  `StopAndWait`, `StartNewGame` or a configuration setter, or destroy the service
  (Debug-asserted). Those methods
  come from one controlling thread; only `Stop()` and `IsSearching()` are callable from any thread.
- **At `SetMultiPV(N > 1)` one iteration is the whole ranked set.** Each depth runs
  `min(N, root moves the tablebases kept)` full root searches (all legal moves without a
  tablebase verdict), rank k excluding ranks 1..k-1, then sorts the set
  by score. The sorted rank 1 is what `IterationPolicy` sees, so it drives the move run, the
  soft-limit scaling, the mate stop and `search_was_stable`, and the soft limit is read once per set.
  A depth counts only when every rank completed (the latched abort, not `StopRequested()`), so
  `ACCEPTED_INTERRUPTED` is never reached (asserted): ranks from two depths would be sorted against
  each other. **One exception:** when the first depth's set is cut after its rank 1 finished, that
  rank 1 is accepted as a completed depth 1 with no alternatives, the result `N = 1` would have
  given. So `SearchResult::alternatives` can be shorter than that count less one, and a consumer
  that needs a ranked set checks its size. Helpers stay `N = 1`. Tests: `SearchMultiPVTests.cpp`.
- **A tablebase verdict filters the root once, before the first depth.** `Syzygy::ProbeRoot` ranks the
  legal moves, and those below the best rank join the main thread's root exclusions for the whole
  search, so the emergency move also skips them. Helpers search the unfiltered root. An excluded root
  stores nothing at its key, so the TT cannot order it: `td.root_rank_hint` carries the previous
  depth's best move instead. Tables are process-wide, so `Syzygy::SetPath` is idle-only like `SetHash`.
  `SetUseTablebases(false)` skips this probe and the one below. Tests: `SyzygyTests.cpp`.
- **`UciHandler` loads the `syzygy` folder beside the executable once: at the first `uci`, after `uciok`.** Not if
  `SyzygyPath` came first or a search is running. An empty `SyzygyPath` loads it again and `none` is off, but
  `Syzygy::SetPath("")` itself means off. Only `main()` passes the folder in, so a handler built without one, as in
  tests, has no automatic tables. A script that measures the engine sends `SyzygyPath none`.
- **`pvs()` probes the tables below a root with more than `Syzygy::kMaxMen` men, never below a smaller one.**
  `Search()` sets `first_probe_ply_` before any helper starts: the root's men less `kMaxMen`, or `MAX_PLY` for a
  search that does not probe. Below a smaller root a table win would hide the way to mate, and the root probe has
  already kept the moves that hold the result. A node is answered at a halfmove clock of zero and without
  castling rights, which is all WDL tables speak for; quiescence never probes.
- **A search that does not probe must not read a table score from the TT.** `Search()` clears the table when
  `tt_may_hold_table_scores_` is set and it will not probe. The flag goes up before any thread starts and is refined
  only after the normal join, so an iteration observer that throws leaves it up. Clear the table through
  `clear_tt()`, which resets the flag with it.

## Search internals

- **An aborted frame keeps no results.** The guard is **per move iteration, not per recursive call**:
  `pvs()` may run a reduced null-window search, a full-depth re-search and a PV re-search for one
  move before reaching `UndoMove` and the one `IsAborted()` check that follows it. The board is
  restored first — returning earlier would leave it corrupt — and `IsAborted()` checked before any
  persistent write, so no TT store, PV row, killer or history write is reachable from a child that
  never finished. `best_value`, the best score over the children that *did* complete, is a valid
  lower bound and is what the root reports for an interrupted iteration. A write added above the
  guard has to justify itself the way the exemptions below do:
  - **Node counters** are incremented before the guard and stay incremented — they measure work
    done, not results kept.
  - **The quiescence stand-pat cutoff store** is reached before the node searches anything, so what
    it records owes nothing to a child. **The tablebase store** (`probe_tables_at_node()`) is exempt for the same reason.
  - **The pawn-structure cache** (`PawnCache.h`, one per thread) memoises a pure function of its
    key — the two pawn bitboards and a king square — so an entry written by an aborted frame is
    exactly what a recompute would give. It is never cleared, for the same reason.
  - **The network accumulators** (`Nnue::State`, one per thread) record the pieces each slot and cache entry was
    summed over, and the view key (king bucket and mirroring) that selected the weights, so one an aborted frame
    wrote is as valid as any other. Nothing clears or invalidates them: not a make, an unmake, a null move, a new
    root or a new game. Sums may be patched only from sums with the same key; breaking that gives a plausible wrong score.
  - **`cont_key[ply + 1]`** is scratch for the child about to be searched, overwritten before any
    other reader, so null move, ProbCut, razoring's check search and quiescence write it above the guard, as the move loop does.
    The rule every reader relies on is that `cont_key[ply]` names the move that led to the node at
    `ply`, in both searches and at any tuning: a search function that recurses without writing it
    hands the child's correction a key from an earlier branch. `corrected_static_eval()` asserts that the
    named piece stands on the named square, which catches most stale keys, not all.
  - **`seldepth`** is written at frame entry and kept from frames that never finished: it reports
    how deep the search went, and no search decision reads it.
- **A root search with excluded moves stores nothing at the root key.** That is a multi-PV rank after the
  first, and every rank of a root the tablebases filtered. It searches a smaller
  move set, so its score and best move are not the position's. `pvs()`'s root exclusion frame
  (`td.root_excluded_count != 0` at ply 0) keeps the probe, which never cuts at a PV root, the PV
  write, and the killer and history writes, which come from real moves in the real position. Both
  root-key stores are guarded on `any_exclusion`; every frame below searches its full move set and
  stores as usual. Root exclusion and singular exclusion share one test in the move loop and can
  never meet in a frame: singular verification needs `ply > 0`. `RootExclusionGuard`
  nests: each restores the count and hint it found on every exit, so the ranks of one depth keep the
  tablebase exclusions and nothing leaks into the next search's root.
- **A drawn score is context the Zobrist key does not carry.** With `contempt` non-zero, the score
  of a draw — repetition, fifty-move, stalemate, or a position the evaluator settles as drawn —
  depends on the root colour and the contempt value, and reaches parent entries through the terminal
  store in `pvs()` and the bare-king store in `quiescence()`. So `Search()` keeps the
  `(root_color, contempt)` pair its table was filled under and clears the table when the incoming
  pair differs *and* either side of the change is non-zero; a process at the default of 0 never
  clears. The sign comes from `td.board.GetCurrentColor()` against `root_color_`, not from ply
  parity, which matches only because every ply-advancing construct, null moves included, flips the
  side to move. Abort and time-limit unwind values stay `GameValues::Draw`: they are fabricated, not
  game results.
- **Every draw the search can report carries contempt, including the ones the evaluator settles.**
  Tinting only repetitions would steer the engine into the dead ending it can never come back from.
  `Evaluate()`'s `endgame_scale == 0` early-out returns `dead_draw_score_[side to move]`, which
  `Search()` sets once through `AIPerplex::publish_draw_scores()`, beside `root_color_`. A position
  with a non-zero scale never reaches that line, so contempt shifts nothing the evaluator does not
  already call drawn.
- **With `NnueEval` on, `Evaluator::FromNetwork()` keeps the dead-draw rule and drops every other endgame scale.**
  A scale of 0 returns `draw_score(td)`, as the classical path does: the network scores a wrong-bishop
  fortress at up to about +1.5 pawns with several rook pawns, though usually near zero. The partial scales (rook endings, opposite bishops) and the mop-up term are not applied,
  because the network already scores tablebase-drawn positions of those classes near zero. The UCI `eval`
  command calls the same function with `GameValues::Draw`.
- **`dead_draw_score_` has one writer, before any helper thread exists.** `Evaluator::SetDrawScores()`
  is private with `AIPerplex` its only friend, and the call sits above the helper-spawn block in
  `Search()`; below it, it is a data race the `[contempt][smp]` test exposes under tsan. Every other
  `Evaluator` — the UCI `eval` command's, the batch scorer's, every test's — is unconfigured and
  answers `GameValues::Draw`. Guarding each `Evaluate()` call instead costs ~1% nps.
- **At `contempt > 0` a static evaluation depends on `root_color_`, not on the position alone.** Its
  consumers — reverse futility, frontier futility and the quiescence stand-pat — shift by at most
  `contempt`. The TT entry caches a static eval, and serves it to pvs()'s `node_eval` and the
  stand-pat, but never a dead-draw one, the only result that reads contempt:
  `storable_static_eval()` stores `kNoStaticEval` whenever the eval equals `draw_score(td)`. The TT clear fires on every
  root-colour flip as well, so a GUI analysing both sides, or the tactical runner sweeping colours,
  discards the table each search: the guard working, not a TT bug.
- **With `CorrectionHistory` on, the static eval stays raw; the correction is added after every read.**
  `pvs()`'s `pruning_eval` is `corrected_static_eval(node_eval())`, computed once per frame and cached,
  and only razoring, ProbCut, reverse futility and frontier futility read it, plus quiescence's stand-pat with
  `CorrectionHistoryQsearch`, which keeps `raw_eval` for its stores. The TT's `static_eval` field never
  holds it. Two stored *values* do: frontier's fail-low floor, stored as UPPER, and with
  `CorrectionHistoryQsearch` quiescence's stand-pat cutoff (`beta` as LOWER) and a `best_value` the
  corrected stand-pat set (`CorrectionHistory.h`).
- **A probed TT entry may belong to another position** — through a key collision, or a slot whose
  two words racing Lazy SMP stores mixed. Its `best_move` is only a hint, matched against moves the
  engine generated; its `static_eval` is trusted like its value, at the same collision rate. The
  key check covers bits 16-63 plus the bucket index, all 64 bits from `Hash` = 4 MiB. A change that searches the hash move before generating (a staged move generator)
  must check it is pseudo-legal in this position first.
- **A main-search TT score has two consumers in `pvs()`**: the cutoff and, with
  `ReverseFutilityTtRefine` (default on), reverse futility's comparison (`tt_refines_reverse_futility()`). The
  refinement raises only the compared value, never `static_eval`, because frontier futility's
  fail-low floor reports `static_eval` and a raised one could clear the alpha it skipped under.
  Neither consumer checks the halfmove clock, though the key omits it (#347; #549 measured zero
  exposure in ordinary play). A rule-50 guard added for #347 must cover both while keeping the
  hash move usable.
- **Mate-distance pruning (`MateDistancePruning`) cuts on the distance from the root, and its bounds still hold at
  any ply.** The cut frame stores nothing, but its parent may store a bound built on the return. Relative to the
  cut node that bound says "mates in one at best" or "mated now at worst", which every position satisfies. Such an
  entry is nearly empty, yet sits at full depth, where the same-key rule can decline a shallower, more useful one over it; so a
  search in which the cut fired can differ later in ordinary windows too. A PV parent's null-window scout is never cut: after the
  first move its alpha is already too high. A singular verification needs no guard: its
  window stays outside the mate band at the default `SingularMarginFactor`. `quiescence()` has no such cut, because
  there stand-pat and delta pruning already end most of those nodes.
- **A ProbCut cut (`ProbCut`) stores a selective LOWER at depth − 3 and returns `beta`.**
  The value is one capture's depth − 4 search against `beta + ProbCutMargin`. Later readers reuse it
  without repeating that evidence: the non-PV TT cutoff at depth ≤ depth − 3, quiescence at any positive
  depth, reverse futility's TT refinement, and singular candidacy within `SingularTtDepthMargin`. The
  same-key policy can let it replace a deeper entry of an older generation (a previous-generation depth-5
  CUT entry ranks 768, a fresh depth-4 one 1024), and declines the store whole over a deeper entry of the
  same generation, the common case with `ProbCutTtSkipProvenOnly` on (the default): the cut still returns
  `beta`, and a later visit may repeat the probe. The cutting frame writes no killer, history, PV or
  correction entry, since its return sits above them; completed descendants of the probe keep theirs.
  An exclusion frame never tries ProbCut: its captures include the excluded move.
- **A razored frame (`Razoring`) returns `alpha` on quiescence evidence and stores nothing
  itself.** The null-window parent then sees exactly its `beta` and cuts, writing a LOWER at its full
  depth plus killer and history credit; a null-move parent stores LOWER at its depth. The verification's
  own QSEARCH entry at this key is what a revisit finds. A MAIN UPPER store here would answer later
  `pvs()` probes at this depth and quiescence probes at any positive depth on that same evidence.
  `razoring_eligible()` reads no eval while the flag is off, and an eligible frame caches
  `pruning_eval()`, so `Razoring=true` also changes correction learning and TT `static_eval` stores
  on frames it does not razor. With `RazoringChecks` on, the children of the checks it searches store ordinary
  QSEARCH entries, but a frame that is still cut stores nothing more at its own key. A frame that a check
  reopens is an ordinary frame from there on: it may store MAIN, and a cut credits the move that made it.
  Of the captures it searches only those delta-pruned at this frame's stand-pat, trusting the verification with
  the rest. That holds at equal stand-pat only: if the verification cut on an UPPER stored by a visit whose
  corrected stand-pat was lower, a check that visit pruned can reach alpha here, count as searched and stay
  hidden. Accepted (#1212); if a missed mate is ever traced to it, drop the delta filter.
- **A quiescence fail-low that delta-pruned a move claims no less than that move's `delta_bound + 1`**
  (`delta_bound` = stand-pat + `DeltaGain` + `DeltaPruningMargin`), in both the returned value and the
  stored UPPER. A pruned move is known only to stay below the alpha it was pruned under, and the floor
  makes a later UPPER cutoff fire exactly when that visit would prune the move itself; at `delta_bound`
  it would also cut a visit at `alpha == delta_bound`, which searches the move (#1138: a checking capture's
  child cannot stand pat). This is reuse agreeing with recomputation, not a bound on the true score.
  It holds at equal stand-pat only: quiescence correction is per thread and path-keyed, up to 512 cp
  apart between two visits, and a revisit with a higher stand-pat can still cut inside that drift, as
  the stand-pat cutoff store can. SEE-pruned moves take no floor: `see_ge()` is window-independent, so
  every quiescence visit to a key prunes the same ones.
- **TT clearing is a lifecycle operation.** `TranspositionTable::clear()` takes a table-wide mutex
  to serialize clears. Probes and stores are lock-free and do not take that mutex; callers must
  exclude concurrent stores. See [TranspositionTable.h](../StratEngine/TranspositionTable.h).
- **`ScoreMoves` applies one capture-tier policy to both its callers** — main `pvs()` and in-check
  quiescence. `See::see_ge(board, mv, 0)` splits captures into SEE >= 0 (above the killers, with all
  promotions) and SEE < 0 (below the killers, still above every quiet); `MoveHelper::Value()` scores
  within each. Moving the losing tier below the quiets is the tempting change and costs tens of
  percent in nodes: captures are never LMR-reduced, so it only lowers the move number of every quiet
  it steps over.
- **Capture SEE pruning reads the losing tier as a pre-filter.** `MoveSorter::IsLosingCaptureScore`
  (`[kLosingCaptureTier, kKiller1Score)`) picks the captures `pvs()` sends to `see_ge(-margin * depth)`;
  a capture outside it has SEE >= 0 and would pass that call anyway, so the read decides nothing. That
  holds only while `ScoreUnordered` is the one scoring path and a capture's tier is `see_ge(mv, 0)` on
  the board the loop reads. A change that scores captures some other way (capture history, #871) must
  keep every SEE < 0 capture in the tier, or the guard silently stops pruning it.
- **`See::see_ge` takes quiet moves but not castling.** A quiet's gain is 0, so the answer is whether
  the opponent can profitably take the piece on `to`. Castling is a precondition, because the rook's
  move is invisible to the swap list. Quiet SEE pruning excludes it, and its fail-low stores UPPER at
  alpha because it fires from the second legal move. Capture SEE pruning (`CaptureSeePruning`) claims
  alpha and stores the same way; its threshold is linear in depth, so a skipped capture is SEE-losing
  at every shallower eligible depth.
  Depth-3 late move pruning (`LateMovePruningDepth3`) takes over those skips, so it stores
  UPPER at alpha too. The default-on `LateMovePruningDepth2StoreUpper` gives completed effective-depth-2
  LMP fail-lows the same selective alpha floor and common MAIN/UPPER/ALL_NODE store with a searched
  move; searched cutoffs retain LOWER. Main search and quiescence reuse these selective bounds
  without matching skips, and the move can prevent IIR or staged generation on later visits.
  Disabling the depth-2 store returns entry alpha without storing that fail-low; searched cutoffs
  still store LOWER. At the default `FrontierFutilityMaxDepth=2`, a depth-2 fail-low whose every skip was
  frontier futility's has no LMP skip, so it stores frontier's floor as UPPER whatever this option
  says. History pruning (`HistoryPruningMaxDepth`, default 2) claims alpha and stores the same way
  with no depth-monotonic argument: history is not a function of the position, so a later visit, another
  move order, another thread or quiescence reuses the bound where the move would no longer be skipped.
  See the comment at the floor in `pvs()`.
- **`pvs()` orders its move list lazily.** `MoveSorter::ScoreMovesBestFirst` orders only
  `scored_idx[0]`; the loop calls `OrderRemaining(…, 1, n)` at the top of its body when `si == 1`,
  before any `continue`. Until then nothing may read `scored_idx[i]` for `i ≥ 1` — a new reader before
  the loop, or above that call, sees an unordered tail and changes the tree silently. Every entry
  point shares one comparator, so the order equals `ScoreMoves`' full sort.
- **Staged `pvs()` frames score their quiets late, and that is safe only at depth ≤ 2.** A no-hash,
  out-of-check frame at depth 1, or 2 while `singular_min_depth ≥ 2`, generates captures first and
  appends the quiets when the next entry falls below `MoveSorter::kGoodCaptureTier` (good captures and
  promotions outrank both killers and every quiet, so the order is unchanged). The quiets' history,
  continuation and killer scores are read then, not at frame start; they are equal only because no
  same-side `pvs()` frame can cut below this one in between. Widening the depth band, or letting a
  singular extension reach depth 1, changes nodes — `[search]`'s on/off test catches the depth-3 case.
- **A per-node callee of `pvs()` or `quiescence()` stays in `AIPerplex.cpp`.** Release ThinLTO
  stopped inlining `poll_search_limits()` once it moved to another file (#990), which adds a call on
  every node. Node-identical equivalence cannot see that, so `Compare-SearchEquivalence.ps1` and
  `New-OrderedBuildPair.ps1` list each function only the candidate's map has.

## Configuration

Usage, working-directory requirements and JSON examples live in
[EngineGuide](EngineGuide.md#configure-a-run).

- **`SearchTuning` is declared once, in `StratEngine/SearchTuning.def`.** Each entry carries the
  field's type, default, accepted domain, JSON binding, UCI name and build availability; the struct,
  `SearchTuningSchema::Validate` and the JSON reader are generated from it, and cross-field
  constraints (the aspiration window's doubling) are written out in `SearchTuningSchema.cpp`. A new
  field of an existing type is one entry plus its tests. Validation is all-or-nothing and applies at
  `AIPerplex` construction as well as to `game_settings.json`, which rejects an out-of-domain value
  naming the field; a field the catalogue marks unavailable (a compiled-out feature) may hold its
  default but never change, so such a feature's switch may be set false but never true.
- **UCI reaches `SearchTuning` only through the catalogue's UCI names.** `uci` advertises them
  (the same set in every build) and `setoption` applies one through
  `AIPerplex::SetTuning`, which validates the whole tuning and **clears the TT when the tuning
  changes** — stored scores came from the old pruning. It is idle-only like `SetHash`, so UCI refuses
  it mid-search. An applied value is echoed as `info string <Name> <value>`, so a match's protocol
  log shows what each engine ran (except the options `UCI_LimitStrength` overrides while it is on, below); an invalid value prints an `info string` and changes nothing, TT
  included; an unknown name stays silent. `ucinewgame` keeps the tuning. Any field without a UCI name
  is still reachable only through `game_settings.json` in `game` mode, or by rebuilding with a new
  default — and `Run-Bench.ps1`, `Compare-SearchEquivalence.ps1` and every match harness drive UCI.

## Telemetry and output

- **Diagnostic output is parsed input for scripts.** Preserve payload names, field order and
  histogram lengths in `SearchTelemetry::append_info` and `TTStats::append_info`; a deliberate
  schema change must update consumers and their tests together. Field meanings belong in
  [EngineGuide](EngineGuide.md#interpret-search-output). `SearchTelemetryTests.cpp` and
  `Compare-SearchProfile.ps1 -SelfTest` cover the producer/parser boundary.
- **Observation must not change the tree.** TT statistics and search profiling preserve search
  decisions with `STRAT_PROFILE_TIEBREAK_SEED` unset or zero. A nonzero seed deliberately changes
  tied move ordering and is a separate experimental input. Node counters are distinct from
  telemetry: iteration acceptance reads them. See [CONTEXT](../CONTEXT.md#search-telemetry).
- **At `MultiPV` N > 1 UCI prints one `info depth` line per rank, `multipv k` after `seldepth`.**
  A block is ranks 1..k of one accepted iteration, sharing its depth and counts; each line is its own
  send, so a client assembles a set by `depth` + `multipv`, and the input thread's `readyok` may
  land between two ranks. The final block repeats the accepted set with the final totals, so it equals
  the last iteration block in depth, scores and PVs; `bestmove` is its rank 1. A terminal root prints
  rank 1 alone with `pv 0000`, and only an emergency move prints a final line with no block before
  it. The tag is keyed on the configured N, read once in `cmd_go`: N = 1 output carries no
  `multipv` field, which keeps every script that parses it unchanged. Tests: `UCIMultiPVTests.cpp`.
- **While `UCI_LimitStrength` is on, the final block shows the move played.** The search ranks
  `max(user N, 4)` moves, but the tag and the printed ranks follow the user's N, in every block.
  When the pick is not rank 1, its line swaps with rank 1 in the final block, so `bestmove` stays the
  block's `multipv 1` move and the block no longer equals the last iteration's; a pick ranked
  beyond the user's N moves rank 1 out of the printed block. No alternatives (one legal move, the
  first-depth fallback, an emergency move, a terminal root) means no pick. The seed, level and user
  N are captured by value in `cmd_go`, because a previous search's completion can still run after
  `IsSearching()` clears. Tests: `UCIStrengthLimitTests.cpp`, `StrengthLimitTests.cpp`.
- **A root's tablebase verdict changes the reported score, never the search's.** `Syzygy::ReportedScore` maps it
  where an iteration is emitted and where the result is returned; aspiration, the soft limit and the
  mate stop read the raw score. Below a larger root the search has table scores of its own, in the band
  `defines.h` describes, and the same function maps them onto the same scale: `cp 20000` less the plies to the
  tables. They do not stop the iteration as a mate does.
- **`tbhits` follows `time`, and only when it is above zero.** For a probed root it is the root moves on every
  line. Otherwise it counts answered nodes: the main thread's on an iteration line, as `nodes` does, and every
  thread's on the final one. Tests: `SyzygyTests.cpp`.
- **While `UCI_LimitStrength` is on, the tablebases are not probed**: the `UCI_Elo` calibration predates
  them.
- **While `UCI_LimitStrength` is on, razoring, ProbCut and LMR at PV nodes are off,
  `ReverseFutilityMargin` is 100 and `CorrectionHistoryNonPawnWeight` is 256** (`UciHandler::effective_tuning()`). A limited search runs to a fixed
  pick depth, where a prune or reduction that trades shallow accuracy for plies only loses, and the
  `UCI_Elo` calibration predates all three and the smaller margin. The correction weight is the one tuned on
  the classical evaluation, which a limited search uses. The handler keeps the user's whole `SearchTuning` and derives the search's from it, so the user's
  values apply again once limiting stops. A later feature of that kind joins the same override. `MateDistancePruning`
  stays out: it changes only trees where a mate score enters a window, and random endings at fixed depth showed no clear direction.
- **While `UCI_LimitStrength` is on, the search evaluates classically whatever `NnueEval` says**, through the same
  override: the `UCI_Elo` table was measured with the classical evaluation, and a stronger one raises every level.
  So the classical evaluation cannot be removed until `UCI_Elo` is recalibrated on the network, at its final
  `NnueScale`, because the weakened pick works in centipawn gaps.
- **UCI stdout is the protocol channel.** General console logging stays disabled in UCI mode;
  command tracing uses the dedicated file-only logger, not the default spdlog logger. See
  [Logger.h](../StratEngine/Utils/Logger.h) and the [logging guide](EngineGuide.md#logging-and-runtime-files).

## Startup CPU check

- **No AVX2 or BMI2 instruction may run before the check.** The build is compiled with
  `-mavx2 -mbmi2`, so `CpuCheck.cpp` and `StartupCpuCheck.cpp` carry per-source
  `-mno-avx -mno-avx2 -mno-bmi -mno-bmi2`, include no STL and no `Common.h`, and call only plain
  library functions: a COMDAT they instantiate may link to an AVX2 copy from another object. The
  hook is an entry in the CRT's C initializer table (`.CRT$XIU`; constructor priority 101 on GCC),
  because `main` and the C++ initializers, `std::cerr`'s among them, already execute AVX2 code.
- **A dropped flag or a moved entry fails silently**: the build stays green and the engine runs on
  every CPU that has the features. After touching any of it, check the linked exe as the comment in
  [StartupCpuCheck.cpp](../StratChessEvolved/StartupCpuCheck.cpp) says.
- **The fatal line is stderr only**: no `uci` has been received yet. Tests: `CpuCheckTests.cpp`.

## Maintaining these contracts

Add an entry when a change introduces a non-obvious obligation or failure mode. State the rule,
its scope and exceptions, and link to the enforcing code or tests. Put usage examples and output
field definitions in EngineGuide, and ownership explanations in Architecture. Update the owning
contract and its linked context in the same PR; the CLAUDE aborted-frame tripwire is an explicit,
intentional duplicate, not a pattern for adding more copies.
