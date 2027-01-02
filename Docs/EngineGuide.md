# Engine guide

**Purpose:** Help a reader build, run and use the engine, complete a first search, and interpret
its output. This document owns practical usage examples and the diagnostic output reference.

[Architecture](Architecture.md) owns module responsibilities, dependencies and state lifetimes;
[EngineContracts](EngineContracts.md) owns non-obvious obligations when changing the engine.
[Workflow](Workflow.md) and [measure-strength](../.claude/skills/measure-strength/SKILL.md) own
validation and measurement procedures. Keep detailed field declarations and defaults in their
source headers and configuration catalogue; link to them from examples here.

## Build and run

StratChess is a C++23 UCI engine with an interactive game mode and diagnostic CLI commands.
Search uses iterative deepening, PVS, quiescence and Lazy SMP; see the
[search mechanism index](Architecture.md#search-mechanism-index) for implementation entry points.

Start with [README building instructions](../README.md#building) for platform prerequisites and
the first build. [Workflow](Workflow.md#part-3--the-environment) covers the development
environment; [Dependencies](Dependencies.md) covers dependency maintenance.

On Windows, from the repository root:

```powershell
.\build.ps1 main
Set-Location StratChessEvolved
& ..\build\windows-clang-cl\StratChessEvolved.exe
```

On Linux, after the README's build, run `../build/StratChessEvolved` from `StratChessEvolved/`.
Configuration and log paths resolve from the **working directory**, not the executable location.

### A first UCI search

Enter these commands into the running engine. Wait for `uciok` after `uci`, `readyok` after
`isready`, and `bestmove` after `go` before starting another example or quitting.

```text
uci
setoption name Threads value 1
setoption name Hash value 128
isready
ucinewgame
position startpos moves e2e4 e7e5
go depth 8
```

For a timed search use `go movetime 1000` (milliseconds); `go infinite` searches until `stop`.
`go nodes 10000` requests a node-limited search; its polling granularity and thread-count semantics
are documented in [SearchLimits.h](../StratEngine/SearchLimits.h). Send `quit` to exit.

### Game and diagnostic modes

Use the same executable with one of these argument lists:

| Arguments | Task |
|---|---|
| `game` | Play using `game_settings.json`; player type selects human or search |
| `perft run 3` | Count legal move paths from the starting position |
| `perft divide 3` | Split that count by root move |
| `perft test` | Run the built-in perft suite |
| `tactical test` | Run the tactical suite |
| `tactical stability 3` | Repeat the tactical suite to check stability |
| `eval positions.fen` | Score a file of FEN positions with the classical evaluation, whatever `NnueEval` says |
| `uci --log-commands` | Run UCI with received-command logging |

In UCI, `position fen <FEN>` sets an analysis position, `eval` prints its [evaluation](#the-eval-command),
and `go perft 3` prints per-root-move counts. These observations have different uses; consult
[Workflow](Workflow.md#what-validates-what) before choosing validation for a change.

A rejected `position` (unparseable or illegal FEN, illegal move, over-long move list, or neither
`startpos` nor `fen`), or one sent while a search runs, is reported as `info string position: …`
and leaves no searchable position: until the next accepted `position`, `go` answers
`info string go: no valid position` and `bestmove 0000` at once, and `eval` refuses the same
way. `ucinewgame` does not lift this. `go perft` still answers, for the start position after a rejected FEN. A FEN applied with repairs
(castling rights or en-passant square cleared) is accepted.

### The eval command

`eval` reports the static evaluation the search would use, before correction history and with draws worth 0
whatever `Contempt` is. The classical evaluation prints a table of its terms, then `static eval:` (side to
move) and `white pov:`. The network prints `evaluation: network` and the same two lines, without a table: no
terms add up to its score.

The network scores won endings against a bare king low: about 220 cp for king and rook, 130 for two
bishops and 75 for bishop and knight (medians). The low score is not a bug: at 60,000 nodes a move it won all
80 starts with king and rook and 73 of 80 with two bishops. Bishop and knight is a weak conversion without tablebases, 34
of 80, the same as the network before it.

## Configure a run

**UCI:** `uci` lists the options available in this build, including their defaults and ranges.
Apply `setoption` while idle. UCI starts from its own defaults and does not load
`game_settings.json`. For example, `setoption name Threads value 4` enables four search workers.
`Hash` budgets TT entry storage; allocation rounds down to a power-of-two bucket count, so a
request can allocate less than its nominal size. Read the engine's `info string hash` response
for the actual entry memory and bucket count. `MultiPV` (1..218, default 1) ranks that many best
root moves in one search, each with its own score and line; it is capped at the position's legal
move count (the moves the tablebases kept, with `SyzygyPath` in play), kept by `ucinewgame`, so a client sets it back to 1 for single-PV play. Each rank is a
full root search, so N > 1 costs roughly N times the nodes per depth. Under a clock a set the hard
limit cuts is discarded, so N > 1 spends more time per move and reaches less depth; and the search
stops on rank 1's mate score, so `go depth D` can end below D with every rank at that depth.

**Endgame tables need no setting.** Put Syzygy files in a folder named `syzygy` next to the engine's
executable, or in folders directly inside it. The 3-4-5-man set is the directories
[`3-4-5-wdl`](https://tablebase.lichess.ovh/tables/standard/3-4-5-wdl/) and
[`3-4-5-dtz`](https://tablebase.lichess.ovh/tables/standard/3-4-5-dtz/); copy both in as they are. The engine
loads them after its first `uciok` and answers `info string SyzygyPath: using <folder>`; without tables there it
says nothing. Only UCI mode does this.

`SyzygyPath` (string, default `<empty>`) overrides that:

| Value | Tables |
|---|---|
| never sent, empty or `<empty>` | the `syzygy` folder, if it holds tables |
| `none` | off |
| anything else | those directories only, without their subfolders, even if they hold no tables |

**To turn tables off, enter `none`.** Clearing the field, or a GUI's own "disable" or "reset", sends an empty
value or nothing, and both mean the `syzygy` folder again. Where a GUI only offers a folder picker, move the folder
away. A directory really called `none` is `./none`.

Separate directories with `;` on Windows and `:` elsewhere. On Windows a path is read as UTF-8 if that directory
exists, else in the system code page. With at most five men on the board and no castling rights, the engine
then keeps only the root moves that preserve the best result under the fifty-move rule, and searches those.
One case stays open: where the distance to the next capture or pawn move plus the clock is exactly 100,
the tables can be one ply off, so the result is not guaranteed. Larger tables are ignored, and a root is
searched unfiltered when a table it needs is missing, so the full guarantee takes the tables of every
ending a capture or promotion can reach. Give it both the WDL (`.rtbw`) and DTZ (`.rtbz`) files, about 1 GB for all
3-4-5-man endings: with WDL alone the clock is not considered and a win may not be converted. The answer
is an `info string SyzygyPath: ...` with the number of files found, not checked for damage, and names
each directory it could not read. If Fathom accepts none of the files, tables stay off and a line says so. Fathom, the probing library, adds an
`info string Incomplete tablebase file ...` line of its own for each truncated file. `ucinewgame` keeps the tables. Set the path
before the ending starts: conversion assumes the tables were on throughout. They are not used while
limiting strength.

With more than five men on the board the search looks up the endings it reaches, so the engine also judges the
trades leading to five men by their real result. Every search thread reads the files, so keep them on an SSD: a
thread waits for the disk, and the main thread cannot check the clock meanwhile.

`UCI_LimitStrength` (check, default `false`) with `UCI_Elo` (`907..2380`, default 907) plays
below full strength. `UCI_LimitStrength` takes exactly `true` or `false`; `UCI_Elo` clamps and
ignores bad input as `MultiPV` does; both are kept by `ucinewgame`. While limiting, the search ranks
at least four moves (`MultiPV` raised to 4, the user's N still deciding what prints), stops at the
pick depth `1 + int(level)`, and plays a move drawn from that set with Stockfish's weakened pick, so
low levels answer almost instantly. `go infinite` is analysis and is not capped at the pick depth; it
picks from whatever set it ends on, which a `stop` or a mate can leave shallower than the pick depth.
A mate the search proved is always played, never traded for a slower one. Razoring, ProbCut,
LMR at PV nodes and the network evaluation are off while limiting, whatever `Razoring`, `ProbCut`, `LmrPvNodes`
and `NnueEval` say, and `ReverseFutilityMargin` and `CorrectionHistoryNonPawnWeight` are fixed at 100 and 256; the
user's values apply again once limiting stops.

The Elo scale is measured against Stockfish 19 at its own `UCI_LimitStrength`, both engines at
60+0.6, `Threads=1`, the default `MultiPV`, 300 games a level on the dev machine; levels 10-19
were re-measured on 2026-12-20, the rest kept from 2026-11-22
([ledger](../Measurements/uci-elo-calibration.md)). A value means "scores 50% against SF19 set to
that `UCI_Elo` under those conditions", not a CCRL rating:

| Level (pick depth) | `UCI_Elo` | 95% interval |
|---|---|---|
| 0 (1) | 907 | 826-971 |
| 2 (3) | 1103 | 1049-1149 |
| 4 (5) | 1315 | 1271-1357 |
| 7 (8) | 1535 | 1498-1574 |
| 10 (11) | 1760 | 1724-1798 |
| 14 (15) | 2144 | 2105-2183 |
| 19 (20) | 2380 | 2343-2415 |

Read a value with these caveats:

- **Below 1320 it is extrapolated.** Stockfish goes no lower, and level 0 scored 8.5% against its
  1320; levels 0 and 2 carry the widest intervals.
- **Values between rows are interpolated**, not measured.
- **The anchor drifts.** Stockfish's `UCI_Elo` was fitted in 2023 at 120+1; at 60+0.6 it likely
  plays below its label. The intervals are match sampling only and do not cover that.
- **Other clocks are uncalibrated**, `go movetime` included. From level 14 up the clock, not the pick
  depth, bounds the search, so a faster machine or a longer clock shifts the top levels' values.
- **2380 is the scale's top, not full strength**: limiting always runs the weakened pick. Turn
  `UCI_LimitStrength` off for full strength, measured at about 3197 (3166-3226) on this scale on
  2026-12-31, with the network before the current one ([ledger](../Measurements/absolute-strength.md)).
- **More threads or a higher `MultiPV`** change play at the same `UCI_Elo`.

**Game mode:** edit [game_settings.json](../StratChessEvolved/game_settings.json). Under
`game.players.white` and `.black`, `search_limits` supplies per-move constraints (required for a
Search player), `search_tuning` supplies search parameters, and `threads` selects worker count.
`game.FEN` sets the starting position; absent, the game starts from the standard one. The file
supports C-style comments through nlohmann/json; PowerShell 7's `ConvertFrom-Json` also accepts
those comments.

[SearchTuning.def](../StratEngine/SearchTuning.def) is the catalogue of fields, defaults, ranges
and JSON/UCI names. JSON and UCI expose different subsets. See
[configuration contracts](EngineContracts.md#configuration) when changing that binding or handling
rejected updates, and [configuration ownership](Architecture.md#configuration-and-input-boundaries)
to locate the responsible modules.

`DeltaPruningMargin` (spin, default 200, 0..10000) is the centipawns a capture is credited with beyond the
material it takes. Quiescence skips a capture when the corrected eval, that material and the margin together stay below
alpha, so a larger margin prunes less. Promotions, evasions and positions with few pieces are exempt. Razoring's check
search reads the same margin.

`AspirationInitialDelta` (spin, default 25, 1..1000) is the half-width in centipawns of the window each
iteration after the first opens around the last accepted score. A score outside it widens the failing side,
doubling the delta per retry; after `aspiration_max_retries` (default 4) the full window opens.

`LmrCapSlack` (spin, default 1, 0..1) raises the LMR cap from `depth - 2` to `depth - 1`, so a
late quiet whose reduction sits at the cap is searched in quiescence; 0 restores the `depth - 2` cap.

`LmrCutNodeExtra` (spin, default 1, 0..1) at 1 reduces a late quiet one more ply at an expected cut
node, before the history shift and under the cap. Cut nodes alternate: a null-window child is the
opposite of its parent, while the root, PV frames and null-move and singular-verification children are
not cut. 0 adds no ply.

`LmrPvNodes` (check, default true) also reduces late quiets at PV nodes below the root, by one ply less
than `lmr_reduction()` gives and at least 1 (#1195). The exempt moves and the re-searches are the same as
at other nodes. `false` leaves every PV node unreduced, and `UCI_LimitStrength` turns it off.

`HistoryPruningMaxDepth` (spin, default 2, 0..3) and `HistoryPruningThreshold` (spin, default 0,
0..49152) gate history pruning. At a non-PV frame of depth 1..max with two non-pawn pieces and a window
outside the mate range, a quiet from the second legal move whose ordering score (butterfly plus
continuation history, the score LMR reads) is below minus the threshold is skipped, unless it checks,
draws on the spot, castles or is a killer, or every searched move so far was mated. 0 is
off and searches the same tree; threshold 0 skips any negative score but never an unseen move's 0.

`ProbCut` (check, default true), `ProbCutMargin` (spin, default 75, 0..1000) and `ProbCutMinDepth`
(spin, default 5, 5..256) gate ProbCut (#1013). At a non-PV frame of at least the minimum depth, not in
check, whose `beta` and `beta + margin` window lie outside the mate range, each capture that SEE says can
clear `beta + margin` from the corrected eval gets a quiescence search, and on a pass a depth − 4 search,
against that bar. The first to clear it cuts the frame: it stores LOWER at depth − 3 and returns `beta`.
An UPPER or EXACT main-search TT entry at least that deep and valued below the bar skips the attempt;
`ProbCutTtSkipProvenOnly` (check, default true) at false lets a LOWER one skip it too (#1087).
`ProbCut=false` removes ProbCut and nothing else. `UCI_LimitStrength` turns it off too.

`ReverseFutility` (check, default true), `ReverseFutilityMargin` (spin, default 75, 0..1000) and
`ReverseFutilityMaxDepth` (spin, default 3, 1..256) gate reverse futility pruning. A non-PV frame of depth
1..max, not in check nor a singular verification, with two non-pawn pieces and `beta` outside the mate range,
whose corrected eval minus margin × depth is at least `beta` returns `beta` unsearched and stores nothing. `ReverseFutilityTtRefine`
(check, default true) lets a higher LOWER or EXACT main-search TT value stand in for the eval.
`UCI_LimitStrength` fixes the margin at 100, the value its calibration played with.

`MateDistancePruning` (check, default true) cuts a frame below the root when no mate from there could change the
result: a faster mate is already known, or even being mated on the spot is good enough. It lets the search
finish the depth in which it finds a mate. It changes nothing until a mate score enters a window.

`Razoring` (check, default true) and `RazoringMargin` (spin, default 200, 0..1000) gate razoring
(#1014). At a non-PV null-window frame at depth 1–3, not in check, with alpha outside the mate range, whose corrected eval plus margin × depth is
below alpha, one quiescence search verifies; when it also fails low the frame returns alpha and stores
nothing. From depth 2 a frame whose side to move has a pawn on its relative 6th rank is exempt.
`Razoring=false` searches the same tree as a build without it.

`RazoringChecks` (check, default true) searches the checks the verification skipped before razoring cuts the
frame: quiet, non-castling checks (#1187), because the verification sees captures and promotions only, and
captures that delta pruning drops on their material gain (#1212). Each one that SEE calls safe
gets a quiescence search; the first to beat alpha stops the razor, and the frame is searched normally. It
applies at every razoring depth and does nothing while `Razoring` is off.

`NnueEval` (check, default true) evaluates with the embedded network instead of the classical terms (#856). An
earlier, weaker network won 96.7% of the points against them over 6,660 lab games at 10+0.1
([ledger](../Measurements/ci-per-change.md)). `false` brings the classical evaluation back.
`NnueScale` (spin, default 450, 1..4000) is the thousandths that turn the network's score into centipawns,
fitted to put `semiotic` on the same footing as the network before it, whose 460 was tested in the lab;
the pruning margins are written in centipawns, so it also changes how much is pruned. While
`UCI_LimitStrength` is on the search uses the classical evaluation whatever `NnueEval` says.

## Use the search service from C++

Inside a target that compiles the engine sources, include `AIPerplex.h` and supply a root position
and per-call limits:

```cpp
Board board;
board.SetupFromFEN("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");

AIPerplex ai(AIPerplexConfig{.default_depth = 20, .threads = 4});
SearchResult result = ai.Search(board, SearchLimits::fixed_time(std::chrono::milliseconds(1000)));
Move best = result.best_move;
```

Inspect `result.game_state` and whether the move is empty before playing it. The returned value
also carries score, depth, elapsed time, node counts and telemetry; see
[SearchResult.h](../StratEngine/SearchResult.h) for fields and
[SearchLimits.h](../StratEngine/SearchLimits.h) for other constraints.

To supply tuning, create a `SearchTuning` value and pass it through `AIPerplexConfig::tuning`.
For iteration updates, pass an `IterationObserver` as the third argument to `Search`.
[AIPerplex.h](../StratEngine/AIPerplex.h) declares the synchronous and asynchronous interfaces;
read [search-service contracts](EngineContracts.md#the-search-service) before integrating
`StartAsync`, callbacks or concurrent stop requests.

## Interpret search output

During search, UCI `info depth` lines describe accepted iterations: score, cumulative nodes,
elapsed time and principal variation (PV). The final `info depth` line is a summary with aggregate
counts and the accepted iteration's full PV. `seldepth` is the deepest ply the main thread reached
in that iteration, quiescence included, and never less than `depth`; `nps` is `nodes` per second of
`time`. `score cp` is in centipawns and `score mate` is a mate distance in moves,
from the root side's perspective. `bestmove` completes the search; `0000` indicates no move.
`hashfull` reports the fraction of sampled TT entries written since this search began, in
permille. Older occupied entries do not count; it measures neither total occupancy nor usefulness.

A probed root adds `tbhits`, the number of root moves probed, after `time`. A certain win
or loss shows `cp 20000` or `cp -20000` until the search finds the mate, and a draw, cursed wins included,
shows `cp 0`; the PV is still the search's. A win or loss on the exact edge of the fifty-move rule, or known
from WDL files alone, keeps the search's score.

Above five men `tbhits` counts the positions the search found in the tables: the main thread's on an
iteration line, every thread's on the final one, and no field while there are none. A win or loss found that
way shows `cp 20000` or `cp -20000` less the plies until the tables are reached (`cp 19991` is nine plies
away), and the PV ends there.

At `MultiPV` N > 1 each depth prints one line per rank, with `multipv k` after `seldepth`,
best first; the lines of one depth share its `seldepth`, `nodes`, `nps`, `hashfull` and `time`.
Assemble a set by `depth` and `multipv`, ignoring other lines that may arrive between ranks. The
final block before `bestmove` repeats the accepted set with the search's totals, and `bestmove`
is its `multipv 1` move. At N = 1 no line carries `multipv`.

While `UCI_LimitStrength` is on, the final block is the exception: the move played is swapped into
`multipv 1` with its own score and PV, so `bestmove` is still the block's `multipv 1` move, but the
block can differ from the last iteration's, and the true best line can drop out of it.

Iteration node counts describe the main worker. Final counts include helpers and work from a
rejected trailing iteration, so subtracting the last iteration's nodes from the final total only
isolates rejected work at `Threads=1`. Diagnostic counts describe work, not playing strength.

### Always-available telemetry

These payloads follow `info string`; zero-only categories can be absent:

| Payload | Meaning |
|---|---|
| `treenodes main N qs N` | Final main-tree and quiescence counts, summed over workers; together they equal the final UCI `nodes` |
| `singular eligible N verified N extended N verifynodes N` | Eligible singular candidates, verification searches, granted extensions and work inside verification searches |
| `singular multicut N` | Non-PV nodes that returned `beta` because the singular verification failed high at or above `beta` |
| `frontier skips N` | Moves skipped by frontier futility |
| `lmp skips N` | Moves skipped by late move pruning, at depth 2 and depth 3 (`LateMovePruningDepth3`). It takes precedence over quiet SEE pruning, so most depth-3 skips count here, not under `quietsee skips` |
| `quietsee skips N` | Moves skipped by quiet SEE pruning (`QuietSeePruning`, on by default; `QuietSeePruningMinDepth`, `QuietSeePruningMaxDepth` and `QuietSeePruningMargin` shape it) |
| `capturesee skips N` | Captures skipped by capture SEE pruning (`CaptureSeePruning`, on by default; `CaptureSeePruningMaxDepth` and `CaptureSeePruningMargin` shape it) |
| `histprune skips N` | Quiets skipped by history pruning (`HistoryPruningMaxDepth`; `HistoryPruningThreshold` shapes it). It takes precedence over quiet SEE pruning, so with it on, SEE-losing negative-history quiets count here, not under `quietsee skips` |
| `aspiration iterations N faillow N failhigh N fullwindow N failnodes N` | Iterations, failed windows, full-window fallbacks and nodes spent in failed windows |

For node units and comparisons across revisions, see [Workflow](Workflow.md#speed-and-nps).

Aspiration `failnodes` includes both main and quiescence trees but excludes the full-window
fallback's own work. Telemetry aggregates all workers; helpers also aspirate their first depth
around zero, so use one thread when interpreting iteration costs. Definitions and emission
conditions live in [SearchTelemetry.h](../StratEngine/SearchTelemetry.h).

### Enable additional counters

Configure CMake with `-DSTRAT_TT_STATS=1` for TT counts or `-DSTRAT_SEARCH_PROFILE=1` for search
profiles, then rebuild the executable. Run the following from the repository root in a
**Visual Studio Developer PowerShell**, so raw CMake can find the SDK, after one `build.ps1` run has
installed the pinned compiler the presets do not name
([Workflow → Raw CMake invocation](Workflow.md#raw-cmake-invocation-fallback)):

```powershell
$llvm = '<repos>/StratChessSupport/Toolchains/llvm-<Version>/bin'
cmake --preset windows-clang-cl -B build/windows-clang-cl-profile -DSTRAT_TT_STATS=1 -DSTRAT_SEARCH_PROFILE=1 -D CMAKE_CXX_COMPILER=$llvm/clang-cl.exe -D CMAKE_RC_COMPILER=$llvm/llvm-rc.exe
cmake --build build/windows-clang-cl-profile --target StratChessEvolved
```

The instrumented executable is `build/windows-clang-cl-profile/StratChessEvolved.exe`; pass that
path explicitly to diagnostic tools. This separate directory leaves the shipping build used by
bench and match scripts unchanged. The flags stay cached in the profile directory; the test
target always enables both regardless of these settings. For experimental setup, comparison
scripts and interpretation limits, use
[measure-strength](../.claude/skills/measure-strength/SKILL.md).

### TT statistics

`hashfull` samples entries written during this search; probe/store statistics help explain how
the table is used. A build configured with `-DSTRAT_TT_STATS=1` prints one line after each search:

```
info string ttstats mainprobes .. mainhits .. maincutoffs .. qsprobes .. qshits .. qscutoffs ..
                    stores .. declined .. filled .. refreshed .. evictstale .. evictcurrent ..
```

A hit is a key match; a cutoff is a hit the node returned on. `evictcurrent` counts stores that
overwrote a different position written during this search — the pressure a larger table would
relieve — and `evictstale` those that overwrote an older search's. The counting code is compiled out
of the default build; counter storage remains. Enabling TT statistics preserves the search tree.

**Read them from a game-like workload.** `bench` searches each position from a cleared or barely
filled table, so every `Hash` size reads low and near-identical — a false null. Use a self-play
game, or one long `go movetime` from a middlegame position, and compare sizes on the same workload.
[measure_tt_capacity.py](../Scripts/measure_tt_capacity.py) does that: it replays strength-lab games at fixed nodes per size.

### Search profile

A build configured with `-DSTRAT_SEARCH_PROFILE=1` prints per-node counters for
move ordering, LMR, node types, null move, pruning, quiescence and ProbCut after each search, each line only
when its first field is non-zero (`pruning`: when either field is):

```
info string ordering cuts N index I0/I1/I2/I3to5/I6plus latecut H/C/K/Q hashnodes N hashcuts N latenodes N latebands B/B/B
info string lmr reduced N reducednodes N researched N confirmed N researchnodes N
info string lmrhistory capped N less N more N killer N
info string nodetypes pv B/B/B cut B/B/B all B/B/B cutfaillow B/B/B
info string nullmove tried N cutoffs N failed N failnodes N
info string pruning rfp D1/D2/D3/D4/D5/D6plus floorbinds N
info string qsearch roots N delta N see N maxdepth N
info string correction rfp|frontier|qsearch reads D1/../D6plus nonzero D1/../D6plus sum D1/../D6plus sumsq D1/../D6plus
info string probcut eligible N ttskips N tried N qsearches N later N probes N cutoffs N failnodes N
info string razor tried D1/D2/D3 cuts D1/D2/D3
```

- `cuts` are `pvs()` fail-highs below the root, singular verification frames excluded. `index` bins the cutting move's legal index.
- `latecut` classifies cuts at index > 0 by the cutting move: hash move, else capture or promotion,
  else killer, else quiet.
- `hashnodes` counts cut nodes that had a hash move, and `hashcuts` those where it made the cut.
- `latenodes` counts the nodes, both trees, spent on the moves searched before a late cut.
  `latebands` splits it by the cut node's depth: 1-2, 3-6, 7+. A late cut nested inside another's
  earlier moves is counted once.
- `researched` counts reduced searches that beat alpha and ran again at full depth; `confirmed`,
  those that still beat alpha.
- `reducednodes` and `researchnodes` count the nodes inside the outermost search of each kind. A
  reduced search inside a re-search counts in both, so the two must not be summed.
- `lmrhistory` prints whenever `lmr` does, and its counts are over `reduced`. `capped` counts
  reductions whose base sat at the `depth - 2 + LmrCapSlack` cap, under whichever base
  `LmrLogDivisor` selects, the `LmrCutNodeExtra` ply included.
  `less` and `more` count ordinary quiet scores that moved R through `LmrHistoryDivisor`. `killer` counts a displaced killer's killer-tier score moving R.
  `Compare-SearchProfile.ps1` reports a side without the line as n/a, not 0.
- With `LmrPvNodes=true`, the default, the `lmr`, `lmrhistory` and `lmrcut` lines mix PV and non-PV frames, and an
  outermost PV reduction absorbs the ones nested in it. Do not compare these lines between the option on and
  off. `lmrhistory` reads R before a PV frame's ply comes off, so `capped` includes PV frames whose actual R
  is one below the cap.
- `lmrcut` prints whenever `lmr` does, and its counts are over `reduced`. `raised` counts
  reductions at alternation-cut frames that the `LmrCutNodeExtra` ply would raise (R with the ply
  above R without, whatever the option is set to). `altonly` counts those whose frame is not cut
  under the `nodetypes` Knuth-Moore labels; `kmonly` the reverse, reductions the ply would raise only
  under Knuth-Moore. `Compare-SearchProfile.ps1` reports a side without the line as n/a, not 0.
- `nodetypes` counts `pvs()` frames past the quiescence hand-off, by depth band and by
  expected Knuth-Moore type: PV when searched as one, otherwise what the parent expected (a cut
  node's first move and a null-move child fail low, every other null-window move cuts; a singular
  verification is all-node). `cutfaillow` counts expected-cut frames that searched moves and failed
  low.
- `nullmove`: `tried` counts attempts, `cutoffs` those at or above beta, `failed` those completed
  below it, so an aborted attempt is in `tried` only. `failnodes` counts the nodes inside failed
  attempts, a nested failure once.
- `rfp` counts reverse-futility cutoffs by the node's depth; the last bin is open. `floorbinds`
  counts frontier fail-low floors that raised a node's best value. A node without two non-pawn
  pieces is frontier-pruned but never reverse-futility pruned, so the line prints on either field.
- `roots` counts main-search leaves handed to quiescence, razoring's verifications included; `delta` and `see` count pseudo-legal moves
  each pruner skipped. `maxdepth` is the deepest quiescence frame entered; above the budget plus one
  only through checks. It combines across threads by max, not sum.
- `correction` prints only with `CorrectionHistory=true`, one line per consumer that read a corrected eval:
  `reads` counts frames whose reverse- or frontier-futility comparison read it, by depth (one per frame,
  however many moves frontier tests), `nonzero` those whose correction was not 0, and `sum` / `sumsq`
  the correction in cp and its square. The `qsearch` line (`CorrectionHistoryQsearch=true`) counts
  stand-pats and bins them by quiescence level (1 = the frame `pvs()` handed over), not by depth. Both are
  for the read-weighted mean and spread. `correction updates` counts admitted table updates and sums their
  |residual| (best value − corrected eval), and as `pawnonly` the |residual| the pawn table alone would
  have left on the same frames. `correction nonpawn` prints only at a non-zero
  `CorrectionHistoryNonPawnWeight`: per consumer read (the update's own read is not counted), the non-pawn
  tables' share of the correction, as reads that found it non-zero and a signed and an absolute sum.
  `correction after nomove|quiet|capture` splits the same reads by the move that led to the node (`nomove`:
  the root or a null move's child): `abs` sums |correction|, `addedabs` and `addedsq` the
  `CorrectionHistoryContinuationWeight` table's share before the clamp and its square, 0 at weight 0. Both shares are recomputed at the read,
  so at a frontier read they can differ from the cached correction by what the frame's children taught since.
  `Compare-SearchProfile.ps1` does not parse either.
- `probcut` prints only while ProbCut found an eligible frame, so never with `ProbCut=false`. Frames:
  `eligible` passed every guard, `ttskips` of those the TT skip turned away, `tried` ran a quiescence
  pre-test, `cutoffs` were cut. Captures: `qsearches` were pre-tested, `later` of them not a frame's first,
  `probes` passed and started a depth − 4 search. `failnodes` counts the nodes of tried frames that did
  not cut, a nested failure once. An aborted frame is in `tried` only.
- `razor` prints only while razoring tried a frame, so never with `Razoring=false`. By the node's depth:
  `tried` passed every guard and the margin and ran the quiescence verification, `cuts` of those returned
  alpha. An aborted verification is in `tried` only, as is a frame `RazoringChecks` reopened.

The counting code is compiled out of the default build. With the tie-break seed unset or zero,
profiling preserves the search tree. See [telemetry contracts](EngineContracts.md#telemetry-and-output)
before changing output or instrumentation.

A profile build also reads `STRAT_PROFILE_TIEBREAK_SEED` once at startup. A non-zero seed breaks
`MoveSorter` score ties by a seeded hash of the move instead of generation order, and the engine
prints `info string tiebreak seed N` before anything else; a value that is not an unsigned 32-bit
integer exits with a diagnostic. It is a neutral reordering, the noise source that
`Compare-SearchProfile.ps1 -Seeds` averages over. Unset or 0 leaves the build node-identical. The
test binary is a profile build too, so a seed left set in the shell reorders every search test.

## Versions and requirements

The engine reports its version in the reply to `uci`, as `id name StratChess <version>`:

| `<version>` | Meaning |
|---|---|
| `0.8.0` | A release build of version 0.8.0 |
| `0.8.0+3bd1ae39` | Built from commit `3bd1ae39`, after 0.8.0. Uncommitted changes are not marked |
| `0.8.0+unknown` | Built after 0.8.0 where Git could not name the commit, such as from a source archive |

The number lives in `project(... VERSION ...)` in [CMakeLists.txt](../CMakeLists.txt); only a
build configured with `-DSTRAT_RELEASE=ON` drops the `+` suffix. The version says which source a
binary came from. It is not the `info string benchcontract` number, which versions what a
measurement means.

The engine runs on x64 Windows with a CPU that has AVX2 and BMI2. It is a single `.exe` that links
the C++ runtime statically and takes the Universal CRT from Windows, so it needs Windows 10 or
later but no VC++ Redistributable or other runtime install. It imports only `KERNEL32.dll` and
Windows API sets. `Scripts/Test-StandaloneExe.ps1` checks both
and the files below.

At startup, before any engine code runs, the engine checks the CPU for AVX2 and BMI2. Without either it
prints one `Fatal:` line on stderr that names the missing feature and exits with code 1, instead of
dying on an illegal instruction. AMD Zen 1 and Zen 2 CPUs pass the check but run the engine well
below its normal speed: PEXT is microcoded on them.

Released builds are on the repository's GitHub Releases page as
`StratChess-X.Y.Z-windows-x64.exe`. To be notified, use Watch → Custom → Releases, or subscribe to
`https://github.com/theEscape2207/StratChess/releases.atom`. How a release is made:
[Releasing.md](Releasing.md).

### Supported UCI contract

Version numbers follow these compatibility rules. From 1.0, a breaking change is MAJOR. Before 1.0,
a breaking change, an additive feature or a measured strength gain is MINOR, and a fix is PATCH.
The rules cover:

- the `id` lines;
- the commands `uci`, `isready`, `ucinewgame`, `position`, `go` (with the parameters this guide
  documents), `stop` and `quit`;
- the `Threads`, `Hash` and `MultiPV` options: their name, type, range and default as advertised,
  and their `setoption` behaviour;
- the `UCI_LimitStrength` and `UCI_Elo` options, the same way, except that `UCI_Elo`'s range and
  what each value plays like are a measurement a recalibration may revise;
- the `info` fields that [Interpret search output](#interpret-search-output) defines;
- the `bestmove` line.

They cover the form of those lines, not the values: any release may change the score or move a
given search reports. A client that depends on score values pins a release and rechecks on adopting
a new one.

Every other advertised option, meaning the search tuning options `DeltaPruningMargin` …
`NnueScale`, is an **unsupported tuning control**. Any MINOR may rename or remove one, so a UI must not depend on it. `info string` lines
are diagnostics and not part of the contract.

## Logging and runtime files

For a UCI command trace, launch with `uci --log-commands` or
`uci --log-commands=logs/session.log`. Logging is opt-in, and received commands are flushed one
line at a time. Failure to open this command log produces a diagnostic on stderr and exits.
UCI output stays on the protocol channel; general console logging is disabled in UCI mode.

Without `--log-commands`, UCI mode needs no file beside the exe and leaves none: run alone from an
empty directory, it plays a search and the directory still holds only the exe. That is an observed
result, not a filesystem trace. `--log-commands` writes `logs/uci_commands_<pid>.log`, and
`--log-commands=<path>` writes that path verbatim, which may be outside `logs/`.

For an embedded service, enable verbose search logging at construction:

```cpp
AIPerplex ai(AIPerplexConfig{.verbose_logging = true});
```

Game mode enables this for search players. Debug search messages go to the file; info and higher
also go to the console. The default service leaves verbose logging disabled.

All paths below are relative to the working directory. `logs/` is created as needed; these files
are gitignored. Logger setup is best effort, so an unwritable location can leave general or search
logs absent. The explicit UCI command-log option reports failure as described above.

| File | Created by / when | Contents |
|---|---|---|
| `logs/multisink.txt` | `Logger::InitDefault()`, used by Game and verbose service setup | General messages, debug and higher; console sink starts at info |
| `logs/aiperplex.log` | Verbose `AIPerplex` construction initializes a shared sink | Iteration diagnostics and search summaries; each service gates its own writes |
| `logs/SimplePerfStats.txt` | `Game::Init()` | Per-move performance rows written by Game |
| `logs/gamelist.txt` | `Game::CreateGameMoveFile()` | Played moves |
| `logs/uci_commands_<pid>.log` | `uci --log-commands` | Received commands; an explicit path replaces this default |

Implementation: [Logger.cpp](../StratEngine/Utils/Logger.cpp),
[AIPerplexTelemetry.cpp](../StratEngine/AIPerplexTelemetry.cpp), [Game.cpp](../StratEngine/Game.cpp) and
[UCIHandler.cpp](../StratEngine/UCIHandler.cpp).

## Further reading and maintenance

- [Architecture](Architecture.md): locate responsibilities and follow execution/state flows.
- [EngineContracts](EngineContracts.md): preserve non-obvious obligations when changing behaviour.
- [Workflow](Workflow.md), [CI](CI.md), [TestDesign](TestDesign.md): choose and understand validation.
- [Measurements](../Measurements/README.md): recorded measurements and their provenance.
- [CLAUDE.md](../CLAUDE.md): contributor rules and required workflows.

Update an example or output definition in the same PR that changes its interface. Check examples
against source and keep parsed telemetry names aligned with their producers and consumers.
Before adding material, ask whether it helps a reader perform a task or interpret output; place
ownership explanations in Architecture and exact obligations in EngineContracts. Brief linked
context is useful; duplicated field catalogues, defaults and algorithm descriptions drift.
