# Syzygy root probe at 5 men or fewer — Design

**Issue:** #101 (step 1). Closes #596 once its KBN v K starts mate.

## Goal

1.31% of lab games (436 of 33,264) end with a result different from the tablebase value at 5-man entry,
54% of them in KRP v KR (#101 triage). That is headroom, not a count of preventable errors: it includes
adjudicated games and ignores the halfmove clock. The +2.3 Elo estimate built on it is a ceiling. With
`SyzygyPath` set, the engine drops root moves that lower the table result and, when it is winning, makes
progress towards the win. Without it, nothing changes.

## Review focus

- **D4 and D5**: which root moves survive, and the claim that a won root is always converted inside the
  fifty-move rule even though the search picks among the surviving moves.
- **D6**: making the root an exclusion frame at `MultiPV` 1, which today happens only at N > 1.
- **D7**: reporting a score the search did not produce.

## Prerequisite: the missed repetition after a double pawn push

Landed first, as #1169 and its own PR, because it is a bug on `main` without tables. Every double push sets
an en-passant square and hashes it, even when no capture is possible. The position after the push then never
matches its later occurrences, so `is_repetition` counts one too few. Confirmed on a build of `2f161b61`:
after `6qk/8/8/8/8/8/P7/K7 w - - 0 1` with `a2a4 h8h7 a1b2 h7h8 b2a1 h8h7 a1b2 h7h8`, depth 10 plays
`b2c3` at -1055; the drawing `b2a1` is found, at 0, when the start FEN carries no en-passant square.

The fix is where a position becomes permanent: a committed move, and FEN setup. If no en-passant capture is
**legal** there, its entry in `position_history_` is stored without the en-passant key. Only the position
right after an irreversible move can carry one, so one entry per move is enough. The TT key, `KeyAfter()` and
per-node code do not change. Rejected:

- **Setting the square only when it can be captured**, everywhere: cleaner in principle, but it adds work to
  every double push in the search and changes TT keys and the tree, so it would need a lab run.
- **A second identity used only by the root probe**: leaves the bug in every game without tables.

A double push made inside the search keeps the old key until it is played. Accepted.

Tests: the replay above, and one where the en-passant capture was legal and the position must not match.

## Scope

**This change will:**

- Vendor Fathom and build it as its own target.
- Add the UCI option `SyzygyPath` and a root probe at 5 men or fewer.
- Report table scores and `tbhits` for a probed root.
- Add a table fixture for CI and an oracle script for the full 5-man set.
- Teach the strength lab's preflight and the build-freshness check about the option and the vendored files.

**This change will not:**

- Probe inside the search; that is the next spike. `pvs()` changes in comments only.
- Use 6- or 7-man tables. If they are on the path, the 5-man limit still applies.
- Change evaluation (#1167, #1168) or TT reuse across halfmove clocks (#347).
- Add a `game_settings.json` key. `game` and `tactical` modes never probe.
- Add `ponder` or `searchmoves` support. The engine has neither, so there is nothing to interact with:
  `go ponder` is parsed as a plain `go` today and stays so.

## Decisions

### D1: Fathom is vendored, not fetched

`third_party/fathom/` holds the five source files and `LICENSE` unmodified at `jdart1/Fathom` commit
`c9c6fef0` (2025-12-23), with a short README naming the commit and the bump steps.

FetchContent was rejected because there is no version to pin. The only tag is `v1.0` from 2015, before
the C++ and race fixes we need, so the pin would have to be a commit. `strat_clone_dependency` clones
`--branch <tag>` and cannot take one, and the 15 CI cache keys would each need a new part. Vendoring
costs about 4,600 lines nobody here maintains, and in return needs no network and no change to the
dependency fetch or its cache keys.

**The Dependency releases workflow cannot track it**, whichever way it is consumed. It compares
three-part release tags and fails when a repository has none. Bumps are deliberate instead, like the LLVM
pin, and `Docs/Dependencies.md` says so. Comparing the pinned commit with upstream's head would be a
second mode in the checker; see Cost.

### D2: Fathom compiles as C++, in its own target

`add_library(fathom STATIC)` with the source property `LANGUAGE CXX`. Upstream supports this: it has
C++20 branches for its atomics, mutex and allocation. Enabling C was rejected because the depfile override,
the compiler cache and `CheckNinjaDepsRules` are set up for CXX only.

- Warnings are off for this target (`/w`, `-w`) and its headers are `SYSTEM` for ours. Under our flags it
  gives 8 warnings on clang-cl 23 and 1 on GCC 15, none a defect.
- It needs the engine's ISA flags: without `popcnt` clang-cl rejects it.
- It takes `/Brepro`, the sanitizer flags as Catch2 does, and a rule in `CheckNinjaDepsRules`.
- A `.clang-format` with `DisableFormat: true` in the directory keeps the format gate off it, and the
  coverage filter gains `third_party`. clang-tidy must skip it too.
- **Build identity.** Two lists of what a binary is built from miss it. `BUILD_INPUTS` in
  `compare_lab_configs.py` gains `third_party`, and `BuildFreshness.ps1` gains the directory and `*.c` for
  both binaries. Otherwise a later Fathom bump could leave a stale binary looking current.

### D3: One module owns Fathom, and its tables are process-wide

`StratEngine/Syzygy.{h,cpp}` is the only file that includes `tbprobe.h`:

- `SetPath(string_view) -> LoadReport`: the counts and warnings `UciHandler` prints.
- `ProbeRoot(const Board&) -> optional<RootVerdict>`: the moves to drop, the result (`Win`, `Draw`,
  `Loss` or `Unproven`) and the number of moves probed.

Fathom keeps its state in globals, so the tables belong to the process, not to an `AIPerplex`. `SetPath`
runs only from `setoption`, which is refused during a search.

**Loading.** `tb_init` only registers the files: 14 ms for the local 145. Each table is mapped on its first
probe.

**Thread safety.** `tbprobe.h` calls the older `tb_probe_root` not thread safe. We call `tb_probe_root_dtz`
and `tb_probe_root_wdl`, and in the source these write only their own stack and the caller's result;
first-use mapping is behind a mutex with an acquire/release flag. The design does not lean on that: only
the main thread probes, once per search.

**What `SetPath` must handle itself.** A trailing separator makes `tb_init` read past its buffer
(`tbprobe.c:899`, confirmed with ASan). So `SetPath` splits the value, drops empty parts and rejoins it.
The separator is `;` on Windows and `:` elsewhere. Clearing the path frees Fathom's directory list but leaves
its table index populated, so `ProbeRoot` checks the module's own enabled flag first.

**Counts.** Fathom keeps its counts private, and its maximum cardinality includes 6- and 7-man files. So
`SetPath` counts distinct material names of 5 men or fewer across all directories, and those with a DTZ file
beside a WDL file anywhere on the path. These are files found, not tables known to be readable.

### D4: Ranking the root moves

The probe runs at the start of `iterative_deepening()`, inside the move's time budget. It is skipped when
there is no path, more than 5 men, castling rights, or no legal move.

1. `tb_probe_root_dtz` with the halfmove clock, clamped to 100 because Fathom truncates it to 8 bits, and
   `hasRepeated` true when any position since the last irreversible move has occurred twice (a new `Board`
   accessor; `is_repetition` looks only at the current position). Both this and step 4 rely on the
   prerequisite fix.
2. If that fails, `tb_probe_root_wdl`.
3. If that fails too, or Fathom's legal moves differ from ours, no filter: the search runs as today.
4. A move whose position would be the third occurrence is re-ranked as a draw. Fathom does not see
   history beyond the flag, and this also finds a draw by repetition from a lost root.

**Only the moves sharing the best rank survive.** Fathom's ranks then settle the fifty-move cases:

| Root | Surviving moves |
|---|---|
| Won, clock allows it (DTZ + clock <= 99), nothing repeated | every such winning move |
| Won, but a position has repeated or the clock is tight | the winning move with the lowest DTZ |
| Cursed win (a draw by the fifty-move rule) | the move with the lowest DTZ, the best chance of an error |
| Draw | every drawing move |
| Blessed loss (also a draw), or a long real loss | the move that holds out longest |
| Other loss | every losing move |

### D5: The search picks among the surviving moves

Always playing the lowest DTZ was rejected. DTZ counts moves to the next capture or pawn move, not to mate,
so it gives material away to reset the clock, and in a drawn or lost root it says nothing about which move
sets the opponent problems. The search is better at both.

A win still converts. The first row keeps a move only while DTZ + clock <= 99, so the search can spend
slack but never the win. When the slack is gone only progress moves are left. After the first repetition
the rule becomes lowest DTZ at once, and from there DTZ falls on each of our moves, so no position comes up
a third time. That assumes the tables were on for the whole ending: with a path set mid-game, the opponent
may be able to reach a position that had already occurred twice. Rare, and accepted.

This also bounds #347 for these roots: a score cached under another halfmove clock can only change which
result-preserving move is played.

**Without DTZ files** the WDL ranking keeps the best result class as if the clock stood at zero. It can miss
that the running clock makes a win a draw, and it does not force progress, so a win may not be converted. The
engine says so when the path is set (D8), and D7 reports such wins and losses as `Unproven`.

### D6: Reuse root exclusion, made nestable

`td.root_excluded` already does what is needed: `pvs()` skips those moves at ply 0 and does not store the
partial result under the root key. `RootExclusionGuard` cannot be reused unchanged, because it asserts an
empty list on entry and empties it on exit. It will save the count and `root_rank_hint` on entry and restore
both on exit. The table filter holds one guard until after the emergency move, and `search_root_set()` nests
its own inside; its test counter reads `root_excluded[0]` and must read from the saved count instead.

What follows from that:

- **`MultiPV`**: `root_rank_count()` counts surviving moves only, so N lines can become fewer. Listing
  the dropped moves as well would need a second pass with its own scores, for analysis use only.
- **Root ordering at N = 1**: the root no longer stores its best move, so each depth sets
  `root_rank_hint` to the previous depth's move. Without it every depth starts on an arbitrary move.
- **Emergency move**: `handle_empty_move_emergency()` takes the first legal move and must now skip
  excluded ones. Otherwise a search with no time gives the result away.
- **`Threads` > 1**: helpers stay unfiltered. They only warm the TT, and the main thread picks the move. The
  known cost: where the search prefers a losing move, they spend their time below it.
- **`go infinite`**: filtered like any other search, and held until `stop` as now.
- **`UCI_LimitStrength`**: the probe is off, like razoring and ProbCut. A weakened player with perfect
  endgames would contradict its `UCI_Elo` calibration. `UciHandler` passes this through
  `AIPerplex::SetUseTablebases(bool)`. Whether to allow it is #1170.

### D7: Reported score, PV and `tbhits`

The search keeps its own scores for aspiration, time and mate stops. Only `IterationInfo` and
`SearchResult` carry the table result:

| Result | Reported score |
|---|---|
| Win / Loss | +20000 / -20000 cp, or the search's mate score if it has found one for the same side |
| Draw, cursed win, blessed loss | 0 |
| Unproven | the search's score |

The result follows from the best rank. From DTZ, above 900 is a win, below -900 a loss, exactly ±900 is
`Unproven` and anything between is a draw. A certain win ranks below 1000 after a repetition, so testing for
1000 would be wrong. From WDL alone, ±1000 is `Unproven` and the rest are draws.

`Unproven` at ±900 is DTZ + clock of exactly 100, where Fathom's DTZ can be one ply off and two moves can tie
while only one wins. No table data separates them. Leaving the search's score everywhere was rejected: a drawn KRP v KR would keep showing
about a pawn of advantage, to users and to any match runner adjudicating on score. All surviving moves share
one result, so every `MultiPV` line gets the same treatment.

The PV is the search's own line. Its first move keeps the table result; later moves are not checked.

`tbhits N`, the number of root moves probed, follows `time` and appears only for a probed root. Placed before
`time` it would break `Run-Bench.ps1`'s pattern.

### D8: Diagnostics

All are `info string SyzygyPath: ...` at `setoption`, and none stops the engine:

| Case | Message | Effect |
|---|---|---|
| Usable | WDL and DTZ files found, 5 men or fewer | on |
| A directory does not exist | names it | the others are still used |
| No tables of 5 men or fewer found | says tablebases are off | off |
| DTZ files missing for some WDL tables | results are kept only as if the clock were at zero, and wins may not be converted | D5 fallback |
| Empty value or `<empty>` | says tablebases are off | off |

The option is advertised as `option name SyzygyPath type string default <empty>`. The strength lab's preflight
rejects every string option, so without a change each later lab run would fail before its first game.
`validate_uci_options.py` will accept that exact line and leave it out of the settings map. The lab has no
tables, so an override is still refused, as an option it does not know; duplicates and other unsupported types
still fail.

A missing table shows up at probe time as a failed probe, and the search runs unfiltered. The guide says that
the full guarantee needs the tables for every ending reachable by capture or promotion. Three behaviours
of Fathom are accepted as they are:

- A file whose size fails Fathom's check (`size % 64 == 16`) is skipped, and Fathom prints its own
  `info string` to stdout. A file cut to a length that passes can be read past its end and crash.
- A file with a wrong header is reported on stderr and its probes fail.
- If the OS refuses to map a valid file, Fathom prints to stderr and exits. That is a clean exit with a
  diagnostic, which is what the threat model asks for.

### D9: Tests

**In CI**, `Tests/syzygy/` holds the WDL and DTZ files for the five 3-man endings and KBN v K: 12 files,
495,296 bytes, 93% of it the KBN v K DTZ file. A README records their origin, checksums and terms: the
generator's author allows free redistribution of all generated tables. They cover wins, draws, losses, promotions, #596,
and, with a raised clock, cursed wins
and blessed losses. Catch2 tests run on this set in every leg, including Nightly's sanitizers. Downloading
tables in CI was rejected as a network dependency.

**Locally**, `Scripts/check_syzygy_root.py` drives the engine over UCI on the full 5-man set, with
python-chess as the independent oracle.

## Assumptions I cannot verify from the code

- **Fathom's DTZ ranking is correct on real tables.** Not verified: no DTZ files are here. The oracle script
  settles it. The WDL half was checked: 5,200 random positions in 13 endings, 65,425 moves, en passant
  included, no difference from python-chess. An ASan/UBSan build over the same positions was clean.
- **DTZ + clock <= 99 is a certain win** although DTZ can be one ply off. Taken from the comment above
  `probe_dtz()`. The domain review simulated the rule with DTZ rounded as Fathom does: 0 losses in about 1.2
  million won roots inside the limit. The edge play-outs below test it on real tables.
- **Probe cost with DTZ files.** Not measured, nor is a cold disk. The spike's 13 us on average and 1.9 ms at
  most cover a failed DTZ attempt followed by WDL, with files cached. The cost is charged to the move's clock.

## Invariants

1. With no path set, search and UCI search output are identical to the baseline.
2. With WDL and DTZ files for the position, the move played keeps the table result under the fifty-move rule,
   at any time limit, including a search that finishes no depth. Exempt: DTZ + clock of exactly 100 (D7).
3. At least one root move always survives the filter.
4. A DTZ-ranked win (DTZ + clock <= 99) is converted before the fifty-move rule applies.
5. The root list is empty again after every search, and helpers never see a filtered list.
6. No `SyzygyPath` value, no missing file and no truncation Fathom detects crashes the engine.
7. `UCI_LimitStrength` play does not change when a path is set.

## Validation

Engine tier.

| Invariant | Evidence |
|---|---|
| 1 | `Compare-SearchEquivalence.ps1` IDENTICAL on the built-in set and `Tests/profile-screen.fen`, against `main` with the prerequisite fix |
| 2 | Oracle script: at least 200 positions in each of the eight endings in the #101 triage table, clocks 0 to 99, at depth 8 and at `nodes 1`, `Threads` 1 and 4: no result lost. Every root with full tables must also report the expected `tbhits`, and the D7 score for a clear win or loss, so a failed probe cannot pass on a lucky move. DTZ + clock of 100 is recognised from the oracle's own best rank before looking at the move played, and counted separately: a root with a certain win still fails if the move played ranks 900. The same positions and clocks without a path must lose some, or the check proves nothing |
| 3, 5 | Catch2: a one-survivor root; `MultiPV` above the survivor count; a filtered root with at least two survivors, aborted inside a later rank after one complete set, with count and hint restored; a stop before depth 1 with the first generated legal move excluded, giving depth 0, a surviving move, its one-move PV and its D7 score; then an unfiltered search. Iteration and final UCI lines agree on score and `tbhits` |
| 4 | Oracle script, against the defence that maximises DTZ: #596's five starts plus 15 more, all ending in checkmate; and KRP v KR, KQP v KQ and KBN v K started at DTZ + clock = 99, none drawn. Without the engine, for sampled won roots, every kept move and every reply: while there is slack and no repetition, best DTZ + clock is still at most 99; when the lowest DTZ is forced, the best DTZ is lower than before. A capture, pawn move or mate by either side ends the comparison, and the new phase is checked as a root of its own. Catch2 plays one KBN v K start on the fixture |
| 6 | Catch2: the same table in two directories counts once, a DTZ file without its WDL file does not count, and a path with only larger tables is off; trailing, doubled and lone separators, a missing directory, a file of a rejected size, WDL only, and a path set, cleared, then a 5-man search |
| 7 | Catch2: same nodes and ranked set with and without a path while limiting. Not the move played, whose pick is seeded at random |

Also in Catch2: a repeated position switches to the lowest DTZ, a move to a third occurrence counts as a
draw, castling rights disable the probe, each row of the D7 table plus a won root after a repetition, and on a
filtered root the first move searched at each depth is the previous depth's best.

Script self-tests: the preflight accepts a binary with the option against an older reference without it, with
empty overrides, and refuses a `SyzygyPath` override; a change confined to `tbchess.c` changes the lab's build
identity and makes both binaries stale.

No lab run: the lab has no tables, and +2.3 Elo is below what it resolves. No bench pass: no per-node code
changes. The equivalence script's inlining report is a partial check only: it lists functions that newly
appear out of line, and skips when there is no usable map.

## Cost

- **Size:** over 200 lines. About 450 of ours in the engine and tests, 150 in the oracle script and 50 in the
  lab and freshness scripts, plus 4,600 vendored in a commit of their own. The prerequisite is a small separate PR.
- **Blast radius:** Engine tier. `CMakeLists.txt`, `CheckNinjaDepsRules`, the coverage filter, the lint
  scope, `validate_uci_options.py`, `compare_lab_configs.py`, `BuildFreshness.ps1`, `Docs/CI.md`,
  `EngineGuide`, `EngineContracts`, `Architecture`, `Dependencies`, `TestDesign`.
- **Review:** one code review plus `search-reviewer` on the diff.
- **Download:** about 588 MB of DTZ files, once, on the dev machine.
- **Optional:** a commit-tracking mode in the dependency checker, about 40 lines with tests. It covers
  missing an upstream fix. Not recommended: upstream has had no commit since the pinned one, a year ago.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| Vendored, untracked, bump steps, C++ build (D1, D2) | `Docs/Dependencies.md`, comment in `CMakeLists.txt` |
| Process-wide tables, path normalisation, clock clamp (D3, D4) | comments in `Syzygy.cpp` |
| Why the search picks, and why wins still convert (D5) | comment on the filter |
| Nestable guard, ordering hint, emergency move (D6) | `Docs/EngineContracts.md` → The search service, whose `min(N, legal root moves)` also changes, and the root-exclusion comments in `pvs()` |
| Off while limiting; score override; `tbhits` (D6, D7) | `Docs/EngineContracts.md` → Telemetry and output |
| Option, diagnostics, what WDL-only gives (D8) | `Docs/EngineGuide.md` |
| Lab preflight accepts the disabled default; build identity includes `third_party` (D2, D8) | `Docs/CI.md` |
| Fixture origin, checksums, terms (D9) | `Tests/syzygy/README.md` |
| Oracle results and the KBN v K play-outs | `Docs/Changelog.md`, #101 and #596 |
