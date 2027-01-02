# Changelog

All notable changes to StratChessEvolved are documented here. Format loosely follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), adapted for a project without
external releases: sections are dated rather than versioned. `Deprecated`/`Security` are
dropped — they essentially never apply to engine internals.

Every PR above Docs tier (`Get-ChangeTier.ps1`) adds an entry; a Measurements-only PR records
its result in `Measurements/` instead. What goes where:

- **Entry:** what changed in behaviour, why, the trade-offs and risks accepted, and what was
  removed.
- **Results:** one headline line with a pointer to its ledger row. Add a caveat only when it
  changes how the result reads, and state it once without repeating the entry's numbers — e.g.
  `Lab (GCC) +18.3 ±3.5 (ci-per-change); the lock cost is ~3× clang-cl's, so the shipping gain is smaller.`
- **PR body only:** validation evidence — equivalence, tests, codegen, tactical runs, reviews.
- **`Measurements/` ledgers:** the full measurement detail.

Dates up to and including #1075 are PR merge dates, verified against `gh pr list`/`gh pr view`. A handful of
entries couldn't be matched with confidence — those remain in the undated pocket below.

Newest first. Entry headings use `## yyyy-mm-dd: <title> (#<issue number>)`,
retaining the issue reference and any slice qualifier where applicable. Date a heading
the day its entry was written or last changed (Copenhagen); a later commit that changes the
entry, such as filling its lab result, re-dates it.

## 2027-01-02: Weaker non-pawn correction with the network (#1237, arm 1)

### Changed
- **`CorrectionHistoryNonPawnWeight` defaults to 128, from 256.** The weight was raised on the classical evaluation;
  with the network, 128 is stronger. Lab (GCC) SPRT [0, 3] passed, +8.34 ±3.42 at the stop (`ci-per-change`).
- `UCI_LimitStrength` keeps 256, because it plays the classical evaluation its levels were calibrated with.
  `NnueEval=false` on its own now runs at 128; set the option to 256 to get the old classical search.

## 2027-01-01: The delta-pruning margin becomes a UCI option (#1220, slice 1)

### Added
- **`DeltaPruningMargin` (default 200, unchanged).** It is the gain quiescence credits a capture with beyond its
  material before skipping it as hopeless, so a larger value prunes less. The value was derived for the classical
  evaluation, and the strength lab can now test others with the network.

## 2027-01-01: A found mate ends the search (#1231)

### Added
- **`MateDistancePruning` (default true).** After finding a mate, the search still searched every other root move to full
  depth, although only a faster mate could matter. An unfinished depth is discarded when its best move changed, so a mate
  could be found and not played. The search now cuts every line too long to hold a faster mate. WAC.241 (mate in 6) is solved
  at 12-17M nodes, where 60M was not enough.

### Trade-offs
- Lab (GCC) +1.35 ±2.35 at 10+0.1 (`ci-per-change`): a gain is not shown, and a loss beyond about 1 Elo is unlikely.

## 2027-01-01: The semiotic network replaces artemis (#1217)

### Changed
- **The engine evaluates with Viridithas' `semiotic` network.** Its weights depend on the side's king position (nine
  buckets, mirrored) and on the number of pieces (eight output buckets).
  Lab (GCC) +51.97 ±2.16 at 10+0.1 (`ci-per-change`). The speed loss is about four times larger on Windows, where
  1,000 games with the shipping compiler gave +34.16 ±12.28 (`local`).
- `NnueScale` defaults to 450, from 460: fitted to the new network, not tested on its own.

### Removed
- The `artemis` network. Only one network is supported at a time.

### Trade-offs
- About 14% fewer nodes per second with clang-cl on Windows, 17% with three engines running, and 4% with GCC.
- The executable grows from 6.4 to 25 MB, the repository by about 10 MB compressed for good, and each search thread
  by about 110 KB.
- The 3197 full-strength figure was measured with `artemis`.

## 2026-12-31: The network evaluation is the default (#856, PR 2)

### Changed
- **`NnueEval` defaults to true.** Lab (GCC) +586.18 ±17.67 at 10+0.1 (`ci-per-change`); at a 96.7% score, read that as
  very large rather than as an exact figure. `NnueEval=false` brings the classical evaluation back.
- Full strength is about 3197 on Stockfish 19's `UCI_Elo` scale, +381 [+296, +493] since 2026-12-22
  (`absolute-strength`). The shift includes the search changes made in between.

### Fixed
- Node-budget abort tests now check that the budget ran out. They checked the abort flag, which `Search()` sets on every
  return, so a search that finished early passed as an aborted one.

### Removed
- Tactical position BACK-002. White starts a rook up and a dozen moves score within 25 cp, so at 4 threads the network
  sometimes chose another winning move. BACK-001 and BACK-003 still cover the back rank.

### Trade-offs
- About 34% fewer nodes per second, on every search that is not strength-limited.
- Eight search tests keep the classical evaluation: seven whose premise only its scores produce, and one guarding a value
  only it reads. They no longer cover full-strength play.
- Move-quality and profile-screen baselines recorded so far belong to the classical evaluation.

## 2026-12-30: Network evaluation behind NnueEval (#856, PR 1)

### Added
- **The engine can evaluate with a neural network.** `NnueEval` (default false) replaces the classical terms with
  the pretrained `artemis` network, compiled into the executable. In 100 games at 10+0.1 the prototype won 99 and drew 1
  against the classical evaluation. The default waits for the lab.
- `NnueScale` (default 460) sets the network's one output scale, in thousandths.
- With the network on, `eval` prints `evaluation: network` and the score, without the term table.

### Trade-offs
- With the network on, the search runs at about 34% fewer nodes per second. The executable grows from 4.0 to 6.3 MB, each search thread
  holds 1.6 MB more even with it off, and the repository grows by 2.4 MB for good.
- `UCI_LimitStrength` games stay on the classical evaluation, because `UCI_Elo` was calibrated with it. The classical
  evaluation can therefore not be removed before a recalibration.
- The network scores won endings against a bare king low. A probe from one step before such endings won more often than
  the classical evaluation, so no fallback was added.

## 2026-12-30: ccache cap 400M on Windows Release (#1156)

### Changed
- The Windows Release leg of `build-and-test` and Nightly's `lint-deep-windows`, which share a cache key, cap
  ccache at 400M, down from 600M. Each saved archive shrinks by ~190 MB once trimmed, which eases the shared 10 GB
  budget. Evictions at this cap cost no hits when it was last used (evidence: triage comment on #1156). Accepted
  risk: older objects age out sooner, so a revert or a PR on an older `main` may recompile more. The other caps are unchanged.

## 2026-12-29: Razoring searches delta-pruned checking captures (#1212)

### Fixed
- **Razoring could cut a frame whose mate was a capture.** Its quiescence check delta-prunes a capture that cannot
  reach alpha on material, even one that mates, and `RazoringChecks` searched quiet checks only. In WAC-004 this
  hid `hxg6#`: with 4 threads at depth 5, about 0.3 to 0.7% of searches missed the mate in 2. `RazoringChecks` now also
  searches each delta-pruned capture that gives check and that SEE calls safe. SEE-losing checking captures stay
  unsearched, and quiescence itself is unchanged.
  This is a bugfix, not an Elo gain: it ships on a rule set beforehand that only a proven loss would stop. Accepted residue: a stored bound from a
  visit with a lower corrected stand-pat can still hide such a capture.
  Lab −1.50 ±3.06 (ci-per-change): no loss proven, but a small one is not ruled out.
- Tactical suite: WAC-004 is back at depth 5, from 7.

## 2026-12-28: ReverseFutilityMargin 75 (#1198)

### Changed
- **`ReverseFutilityMargin` defaults to 75, from 100**: a shallow node is cut once its eval stands 75 cp per
  remaining ply above beta, so reverse futility fires more often.
  Lab +4.84 ±3.53 at the stop (ci-per-change), SPRT H1; a run stopped early reads high.
- `UCI_LimitStrength` fixes the margin at 100, the value its `UCI_Elo` calibration played with: most limited levels
  search to a fixed depth, where a smaller margin gains no plies. The clock-bound levels (14 and up) give up the gain.
- Accepted risk: the known stalemate hole, where a shallow stalemate node is cut as a fail-high, gets slightly wider.
- `measure_epd_solves.py` centres its margin controls on 75, so its counts do not compare with earlier runs.

## 2026-12-28: Cross-path gate compares only the engine in Release (#1153)

### Changed
- `Test-ReleaseReproducibility.ps1 -Mode CrossPath` builds the engine alone in Release, was both targets. The
  Release leg was the slowest job in all 10 gated PR runs measured, and the test target was most of its build.
- Accepted: the Release `StratChessTests.exe` is no longer compared across trees, so a path that enters the test
  target only under Release flags or `NDEBUG` goes unseen. Debug still compares every object of that target.

## 2026-12-28: Speed-to-Elo figure raised to 2 Elo per 1% (#1019)

### Changed
- `Docs/Workflow.md` and `compare_lab_depth.py` convert speed at 142 Elo per doubling, about 2 Elo per 1% for
  small changes; it was a flat 1.7 per 1%, called an upper bound. The basis is now #1019's same-build run at 1.5x
  the clock (ci-calibration) instead of the August clang-cl migration. The two agree per doubling (142 and 133):
  1.7 was the average over a 23% gain, which understates small changes and overstates large ones.
- Ledger rows written with 1.7 keep it.

## 2026-12-28: Lab-depth speed conversion re-measured (#1201)

### Changed
- `compare_lab_depth.py` converts a depth delta to effective speed with a branching factor of 1.57, was 1.88. The
  old value overstated gains on current runs: +0.10 plies now reads as about +4.6%, not +6.5%.
- `--measure-ebf` samples depths 13-17, was 11-16, because lab games now search deeper.
- Accepted: the default fits current runs only. For an older run pass `--ebf`; #776's tree measured 1.88.

## 2026-12-28: Delay main cache cleanup before runner assignment (#1190)

### Changed
- The `cache-cleanup` environment holds the cleanup job for five minutes so a fast
  build's own restores can age out of the reader grace period without tying up a runner.

## 2026-12-28: LMR at PV nodes below the root (#1195)

### Added
- **`LmrPvNodes` (default true).** Late move reduction skipped every PV node, although the null-window searches of
  late quiets there held 72% of all nodes and 98% of them failed low. Those quiets are now reduced by one ply less
  than at other nodes, at least 1. The exempt moves and the re-searches are unchanged.
  Lab +21.43 ±2.64 (ci-per-change), about 1.2 plies deeper (lab-depth).
- Accepted risk: a reduced search can miss the move that should have replaced the PV move, and does so more often
  than at non-PV nodes (1.09% of reduced fail-lows against 0.61%). The root never reduces, because
  a miss there can change the move played.

### Changed
- `UCI_LimitStrength` turns it off, as it does razoring and ProbCut: most limited levels search to a fixed depth,
  where a reduction gains no plies. The clock-bound levels (14 and up) give up the gain.
- The profile's `lmr`, `lmrhistory` and `lmrcut` lines now include PV frames, so they do not compare with builds
  from before this change.

## 2026-12-26: Razoring searches safe quiet checks first (#1187)

### Added
- **`RazoringChecks` (default true).** Razoring trusts a quiescence search that sees captures and promotions only,
  so it also cut frames where a quiet check wins. With the option on, each quiet check that SEE calls safe is
  searched before the cut, and one that beats alpha sends the frame to its normal search. SEE-losing checks and
  castling checks are not searched.
  This is a tactical fix, not an Elo gain: finding the checks takes about 1% nps, and a loss of a few Elo is not ruled out.
  Lab −2.04 ±3.52 (ci-per-change), SPRT H0; it ships on a rule set beforehand that only a proven loss would stop.
- `MoveGenerator::ComputeQuietChecks()` lists the quiet moves that give check, directly or by discovery.

## 2026-12-26: `Compare-Bench` defaults to depth 15

### Changed
- `Compare-Bench.ps1` and `Compare-BenchLinux.ps1` default `-Depth` to 15. On a quiet machine tactical-4 can finish
  just under the 200 ms floor at depth 14, and one such search rejects the whole series: a 60-round run was lost at
  round 19. At 15 its shortest search is about 320 ms. A suite pass takes about half as long again, so a default
  two-arm run is still about 5 min.

## 2026-12-26: Main compiler cache retention (#1190)

### Changed
- After Build and test or Nightly finishes on main, cleanup frees shared storage by
  pruning older compiler archives per family and cache version. A five-minute grace
  period protects recent readers but cannot rule out a restore racing deletion.

## 2026-12-26: Tactical solve counts with noise controls (#1161)

### Added
- `Scripts/measure_epd_solves.py` counts the EPD test positions the engine solves per node budget and names those an
  option reliably gains or loses. Each arm also runs under six near-neutral option changes, because a 1 cp change to
  the reverse-futility margin alone recovers 11 of the 35 missed WAC-300 positions. A
  diagnostic, not a gate, and the EPD sets are not committed.

## 2026-12-26: Local builds use sccache 0.23.0

### Changed
- **The pinned sccache moves from 0.22.0 to 0.23.0**, a security release. Most of its advisories are in
  `sccache-dist` and none is in a part these builds use. The first build after the bump reconfigures and
  compiles cold.
- sccache now hashes `/showIncludes` (`mozilla/sccache#3156`), so entries written by 0.23 are safe across depfile
  modes and the rule against mixing them in one cache is gone. The `/showIncludes` override stays: a direct-mode
  hit still writes no depfile (`#3155`).

## 2026-12-26: A FEN's side to move, castling and en passant are part of its hash (#1171)

### Fixed
- **Moving between FENs in one session could give wrong scores.** A position set from a FEN was hashed by its pieces
  only, so two FENs that differ in side to move, castling rights or en-passant square shared transposition-table
  entries. Games sent as one start position plus moves were not affected, because there the missing part is
  constant; a GUI that sends the current FEN on every move could be.
- In game mode from the standard position, a return to the start position now counts as a repetition of it.

### Changed
- `Board::SetDefaultBoard` loads the start FEN instead of placing the pieces itself, and UCI uses it too.

## 2026-12-26: Skill gate covers measuring scripts

### Added
- **In Claude Code, the first run of a measuring script in a session is denied until skill `measure-strength` is
  loaded.** Long timing runs were started without the skill, so without the owner's go, and had to be
  redone. Naming a script in a search or git command, its `-?` help and its `-SelfTest` all pass.
- The gate interrupts once and does not prove a load: a plain retry passes. It misses a script started through a
  variable, a job, `cmd` or another script, and it does not cover Codex. Each shell command naming a `.ps1` costs one
  extra `pwsh` start.

### Changed
- `New-PullRequest.ps1` reminds about `search-reviewer` for static exchange, transposition table, correction
  history, iteration policy, search control, search limits, `TimeManager.h` and `SearchTuning.def`, and about `eval-reviewer` for
  `PawnCache.h`. These were reviewed areas with no reminder.

## 2026-12-25: One en-passant legality test (#1173)

### Changed
- Check evasions and the repetition key decide whether an en-passant capture is legal with the same read-only
  test, `MoveGenerator::LegalEnPassantPawns`, so they cannot disagree. No behaviour change.

### Removed
- `Board::has_legal_en_passant`, which generated all captures and played the en-passant ones on the game board
  to answer the same question.

## 2026-12-25: Syzygy tables load from a folder beside the engine (#1178)

### Added
- **Tables in a `syzygy` folder next to the executable, or in folders directly inside it, load without any
  setting.** Before, only a user who set `SyzygyPath` got their +15 to +19 Elo in games started just before five
  men. The load happens after the first `uciok`; without the folder nothing changes. Where to
  download the files: `Docs/EngineGuide.md`.
- `SyzygyPath none` turns tables off.
- On Windows, table paths may hold characters outside the system code page.

### Changed
- **An empty `SyzygyPath` now means the `syzygy` folder, not off.** Several GUIs send the empty default back
  although the user never touched it, so an empty value cannot mean off. A GUI's own "disable", or clearing the
  field, therefore brings the tables back: enter `none`, or move the folder where a GUI only has a folder picker.
- Tables count as loaded only if Fathom accepted at least one file. A path with only damaged files is now
  reported as off.
- The measuring scripts send `SyzygyPath none`, so a folder beside the binary cannot change a result.
  `check_syzygy_root.py` also fails if its run without tables reports a hit.

### Trade-offs
- WDL files without DTZ still load, with the warning: they won no more endings than no tables in a 600-position
  sample (445 against 443; 600 with both), but the probe inside the search reads only them.
- A path whose bytes name one directory in UTF-8 and another in the code page now opens the UTF-8 one if both exist.
- Builds since #1174 but before this one read `none` as a directory of that name, which is not guarded against.

## 2026-12-24: Syzygy tablebases inside the search (#1175)

### Added
- **With `SyzygyPath` set, the main search looks up every position it reaches with five men or fewer, so the
  engine judges the trades into such an ending by their real result.** Before, only a root with five men or
  fewer used the tables. Every search thread probes; quiescence does not.
- In 36,044 positions from the last six plies before five men, moves that lose the result fell from 520 to 77:
  a net 85.2% [81.5, 88.5] avoided. By #101's estimate of what such mistakes cost, up to about +1.7 Elo, a
  scenario and not a match result.
- A win found this way shows `cp 20000` less the plies to the tables, a loss the negative, and `tbhits` counts
  the positions found.

### Changed
- Table results have a score band of their own, below mate scores (`defines.h`). A win nearer the tables scores
  higher.
- The transposition table is cleared once when the game enters five men, because its table scores would hide the
  way to mate. That costs 5 ms at the default `Hash` and 38 ms at 1536.

### Trade-offs
- Still off by default. Without a path the search is identical and no slower: 0.00% nps [-0.19, +0.20].
- With tables, ordinary positions run at the same speed (-0.09% nps [-0.47, +0.30]). Near five men the same depth
  takes 35% less time overall, but 61% more when the position is already lost.
- The pruning guards still prune against table scores. Treating those as proven, like mates, cost 1.25 plies at
  equal nodes without clearly avoiding more mistakes.
- Scoring a win by its distance won no more games than a flat score: 299 of 300 each.
- Table results hardly age out of the transposition table, so a very long analysis of one position with six or
  seven men could slow down.
- Tables on against off gained +19.3 ±2.5 Elo in games started six plies before five men (`Measurements/local.md`,
  2026-12-24), root probe included. Against Stockfish 19 it was +14.7 [10.7, 18.7]. Over
  whole games that is roughly +3 to +4, an extrapolation: the lab has no tables.
- Not measured: games on several threads, and a cold disk.

## 2026-12-22: Syzygy tablebases at the root (#101)

### Added
- **UCI option `SyzygyPath`: with five men or fewer, the engine no longer throws away a certain tablebase
  result.** A result on the exact edge of the fifty-move rule stays uncertain.
  At the root it drops every move that does not keep the best result under the fifty-move rule, and the
  search picks among the rest. K+B+N v K, which it mostly failed to mate (#596), now converts.
- Checked on 2,000 random 5-man positions: no result lost with tables, 29 lost without at depth 8.
- A decided root reports `cp 20000`, `cp -20000` or `cp 0`, and `tbhits`.
- Fathom, the probing library, is vendored in `third_party/fathom/`. It is the first dependency whose
  updates no workflow reports.
- `Scripts/check_syzygy_root.py` checks the probe against python-chess on the full tables.

### Changed
- The lab's build identity and the freshness check include `third_party/`. The lab has no tables and
  refuses a `SyzygyPath` override.

### Trade-offs
- Off by default, and without a path the search is unchanged. Not measured in the lab.
- Root only: the search does not see tablebase results below the root.
- Not used while `UCI_LimitStrength` is on, because its calibration predates the tables.
- With WDL files alone the clock is not considered, and a win may not be converted.

## 2026-12-22: Repetitions back to a double pawn push are counted (#1169)

### Fixed
- **The engine could miss a threefold draw after a double pawn push.** The push hashes an en-passant
  square even when nothing can capture there, so the position never matched its later occurrences.
  Once a position is final (a played move or a FEN), its repetition entry drops the square unless the
  capture is legal. TT keys and per-node work are unchanged.
- A search that starts right after such a push now also scores lines returning to it as draws, so its
  tree changes.
- **A FEN whose en-passant square is occupied has that field cleared, with a diagnostic.** The capture
  was generated anyway and erased the piece standing there.
- Accepted limit: a double push made inside the search keeps the square until it is played.

### Changed
- `Board::ResetSearchDepth` is now `CommitPosition`, since it also settles that entry.

## 2026-12-22: Full-strength rating against Stockfish 19 (#1136)

### Added
- `Run-UciEloCalibration.ps1 -FullStrength` plays the unlimited engine against several Stockfish
  levels in one gauntlet, and `fit_full_strength.py` fits one rating and the paired shift against an
  earlier run. It keeps the 2026-11-20 scouting run's seed and opponent slots so the shared levels
  replay the same openings; the cost is that each opponent meets only 15 distinct openings.
- Result: about 2816 on SF19's `UCI_Elo` scale, up from 2648 (`absolute-strength.md`). The two
  runs met different opponents; the ledger's shift at the shared ones is the comparison.

## 2026-12-22: Every tactical suite position must pass (#1139, follow-up)

### Changed
- **`tactical test` and `tactical stability` fail on any miss.** Non-mate misses were tolerated up to 10%, so
  a run that needed a named cause could still report PASS. `main` already passes all 36.
- Accepted cost: a staging file with one unconfirmed candidate now exits 1; its per-position verdicts
  are unchanged.

### Removed
- The pass-rate parameter and the separate mate-category rule, which all-must-pass makes redundant.
  `category` stays in the JSON as a label the runner no longer reads.

## 2026-12-22: A tactical suite miss needs a named cause (#1139)

### Changed
- **The "two extra plies is a regression" rule is gone** (`Docs/TestDesign.md`). A missed case now blocks
  until the PR names why the move is hidden: a bug is fixed and its depth stays; a depth rises only for a
  pruning blind spot whose lab run passed. The old rule counted plies, so it
  treated #1130's harmless cost like #1137's real quiescence bug, and both depths were raised past it.
- Rejected: one flat node budget for every case. Its headroom hides seeded defects that the
  fixed depths catch, and one case flips at 4 threads. A larger set scored by pass rate was rejected too:
  razoring (+14.7 Elo) costs it about as many cases as a real defect does.
- Accepted cost: a pruning change can still trip the suite, and depths still mostly rise.

### Added
- Unit tests that late move reduction exempts checking moves, killers and evasions, three of the four
  seeded defects the unit tests missed. The fourth, quiescence not raising alpha on stand-pat, stays
  uncovered; it looks like a cost in nodes only.

## 2026-12-22: RazoringMargin 200 (#1130)

### Changed
- **`RazoringMargin` defaults to 200, from 250**: razoring takes a frame whose corrected eval is 200 cp per
  ply below alpha, so it fires more often. Lab +5.40 ± 2.58 (ci-per-change).
- Accepted cost: tactical suite case WAC-012 (mate in 2) is found from depth 7, not 5, and its depth is raised
  to match. That is past `Docs/TestDesign.md`'s one-ply limit; the owner accepted it, and #1139 is to
  replace the rule.

## 2026-12-21: Tests define their own main() (#1151)

### Changed
- **`StratChessTests.cpp` defines `main()`** and links `Catch2::Catch2`; `Catch2WithMain` is no
  longer built. Its `catch_main.cpp` sits in the shared Catch2 checkout, a git clone of its own, so
  `SCCACHE_BASEDIRS_GIT_ROOT` stripped that clone's root rather than the worktree's and the one
  compile missed in every new worktree. A new worktree now hits all 155 compiles in both configs.
  `main()` keeps Catch2's `LeakDetector`, whose destructor runs `Catch::cleanUp()` at exit.

## 2026-12-21: Worktrees share the sccache cache (#1140, slice 4)

### Changed
- **`build.ps1` sets `SCCACHE_BASEDIRS_GIT_ROOT=true`** in its own process, never user-wide: sccache
  strips each compile's worktree root from the hash, so a new worktree's first build hits what another
  tree stored (155/156 TUs; the miss is `catch_main.cpp`, #1151). Hits come from preprocessor mode,
  so every TU still preprocesses once per tree. A hit is right only while objects don't depend on the
  tree's path, which the cross-path gate checks; an absolute path in a string literal would be served
  to the next tree; the gate runs per PR only on build-configuration changes, and nightly.

### Results
- A new worktree's first `build.ps1 all`: ~30 s saved in Release, ~24 s in Debug
  ([`build-cache.md`](../Measurements/build-cache.md)).

## 2026-12-21: Local builds move from ccache to a pinned sccache (#1140, slice 3)

### Changed
- **`build.ps1` fronts clang-cl with sccache 0.22.0**, pinned in `Scripts/SccacheToolchain.psd1`
  and installed on first use into `StratChessSupport/Toolchains` (digest-checked, like the LLVM pin).
  The cache is a fresh `StratChessSupport/Sccache`, capped at 512M, on a server port of its own (4227).
  An existing ccache tree reconfigures onto the pin by itself, and so does a tree naming an older pin.
  A server whose version, cache directory or cap is not this build's is stopped before the build. A
  server that dies mid-build falls back to local compiles. Same-tree warm rebuilds stay at parity
  (spike A1). Sharing across worktrees is slice 4. CI keeps ccache.
- The `/showIncludes` depfile override now also matches sccache: it is what works around
  `mozilla/sccache#3155` (no depfile on a direct-mode hit). Keying it on the launcher keeps depfile
  modes from mixing in one cache (`#3156`).
- `Test-ReleaseReproducibility.ps1 -Mode Cache` runs on a private sccache server and cache, and reads
  hits from its JSON stats. The uncached modes set `STRAT_NO_COMPILER_CACHE`.

### Removed
- ccache from local builds, with `CCACHE_*` and the configure-time `CCACHE_DISABLE` wrapper (configure
  sends no compile through the launcher). This lifts the Windows ccache 4.14 pin.

## 2026-12-21: Cross-path determinism gate (#1140, slice 2)

### Added
- **`Test-ReleaseReproducibility.ps1 -Mode CrossPath`**: HEAD built uncached, Release and Debug, in
  two worktrees at different path lengths; every Debug object and lib (Catch2's included) and the
  Release exes must match. It is the gate a compiler cache shared across worktrees needs (slices 3–4):
  an absolute path baked into an object would otherwise be a wrong hit on a green build. Excludes the
  engine's ThinLTO bitcode objects, Debug exes and PDBs, and CMake's configure probes; fails if the
  trees' `STRAT_DEPS_SOURCE_CACHE` disagree. Falsified by dropping `-ffile-prefix-map`: 157 objects
  differ.
- CI job `cross-path-windows`, one parallel leg per configuration (`-Config`): per PR on build-configuration and LLVM-pin diffs (`classify` decides through
  `-CrossPathScope`), and nightly on every `main`. Accepted gap: a non-build change that bakes in a
  path surfaces at the next Nightly.

## 2026-12-21: Path-independent Windows build outputs (#1140, slice 1)

### Changed
- **clang-cl objects no longer depend on where the worktree lives**, the prerequisite for a
  compiler cache shared across worktrees. `-ffile-prefix-map`, `-ffile-compilation-dir=.` and
  `-gno-codeview-command-line` apply directory-wide, dependencies included; Catch2 gains `/Brepro`.
  Two trees of one commit at different paths now build identical Debug objects and libs and identical
  Release exes. The engine's ThinLTO bitcode objects still embed the absolute `source_filename`
  (no clang option remaps it), which never reaches the exe. `__FILE__` now reads `./StratEngine/…`.
- Links pass `/pdbsourcepath:<tree>`, so Debug PDBs point at the linking tree's sources and the
  debugger needs no mapping. Debug exes and PDBs therefore still differ between trees: a cache shares
  compiles, not links, and Release links write no PDB. Rejected: a fixed virtual root, which made them
  identical at the cost of a source-path mapping for every debugging session.
- `STRAT_TESTS_DATA_DIR` is relative to the test exe's directory, not an absolute literal that a
  shared cache could hand to another tree. The tests resolve it from the running exe, so they work
  from any working directory.
- `Get-Coverage.ps1` passes `-compilation-dir` to `llvm-cov`; without it the tree-relative names let
  test files into the engine totals and the HTML report found no sources.
- The shipping exe is byte-identical to before (publish build vs `a21e2d84`).

## 2026-12-21: Windows builds use the pinned LLVM 23.1.7 (#1143, slice 3)

### Changed
- **The shipping compiler is now clang-cl 23.1.7 from `Scripts/LlvmToolchain.psd1`, not the one
  Visual Studio bundles (22.1.3).** `build.ps1`, `Measure-CpuProfile.ps1` and every Windows CI job
  (`build-and-test`, Nightly `lint-deep-windows` and `coverage`, `release.yml`) build with it, and
  nothing falls back to VS's: an install or version failure fails the build. Clang 23 keeps
  anonymous-namespace names path-independent, which #1140's cross-worktree compiler cache needs.
- `CMakePresets.json` names no compiler; `build.ps1` passes the pinned `clang-cl` and `llvm-rc` at
  configure and drops every other LLVM directory from its PATH. An existing tree on another compiler
  is configured afresh, once, and a guard fails any build whose cache records an LLVM tool outside the
  pin. A Visual Studio configure of a tree `build.ps1` never configured is now refused (`cl.exe`).
- CI: a new `setup-llvm` action installs the pin and fails the job on error, with no Actions cache.
  `setup-ccache` hashes that `clang-cl` for `compiler_check` instead of VS's, so clang-22 objects
  saved under the unchanged keys miss rather than serving 23 builds.
- Lint stays on major 22, and `elo-reference-v2` (a VS-22 build) stays the reference: the two
  compilers search the identical tree.

### Results
- nps parity with VS clang 22.1.3 on the identical tree: +0.68% [+0.42, +0.95] vs merge-base
  (as built), slice B's ordered pair +1.14% [+0.72, +1.56] (`Measurements/local.md`, 2026-12-21).

## 2026-12-21: Installer for the pinned LLVM toolchain (#1143, slice 2)

### Added
- `Scripts/LlvmToolchain.psd1` pins LLVM 23.1.7 (archive digest, zstd window, member subset)
  and the `zstd.exe` 1.6.0 that decodes it. `Install-LlvmToolchain.ps1` and its library install
  that subset (~271 MB) into `StratChessSupport\Toolchains\llvm-23.1.7`, shared by every worktree.
  The install is digest-checked, stamped, renamed into place and safe against a concurrent install,
  and it fails hard at any step. Nothing calls it yet. Slice 3 switches `build.ps1` and CI to it.
  The first install took 26 s; a valid one is reused in under 1 s.

## 2026-12-20: Alignment check also fails on out-of-line STL atomics (#1143, slice 1)

### Added
- `Test-CodeAlignment.ps1` fails when any code symbol in the shipping linker map belongs to an
  MSVC STL atomic template (`_Atomic_storage`, `_Atomic_integral`, …), and names each one. A
  toolchain on which `-mcx16` stops taking effect turns every `std::atomic` operation into a call
  (−2.7% nps) with a green build and no diff; the CI Release leg, `release.yml` and
  `Validate-PrePR.ps1` now catch it.

## 2026-12-20: -mcx16 for clang-cl, ahead of clang 23 (#1143)

### Changed
- The clang-cl targets compile with `-mcx16`. Under clang, MSVC STL's `<atomic>` marks every
  function `target("cx16")`. Clang 23 refuses to inline such a callee into a caller without cx16,
  so every `std::atomic` load and store, and `TranspositionTable::probe` with them, became an
  out-of-line call: −2.7% nps on a pinned 23.1.7. With the flag, 23 matches 22's nps. VS's clang 22
  inlines them already, so the shipping build is unaffected.

## 2026-12-20: Quiescence delta-prune fail-low bound (#1138)

### Fixed
- A quiescence node that delta-pruned a capture and then failed low returned and stored its stand-pat
  as an UPPER bound, though pruning proves only that the move stays below the alpha it was pruned
  under. A later visit at a lower alpha, one that would search the move, cut on that entry instead.
  With 4 threads this hid WAC-004's hxg6#: a helper's narrow-window visit stored the post-Kxh7
  stand-pat, and main's lower-alpha visit and razoring's verification cut on it. The fail-low now
  floors at the pruned move's stand-pat + `DeltaGain` + `DeltaPruningMargin` + 1, in the return and
  the store, so a revisit cuts only where it would prune the move itself. SEE-pruned moves are
  unchanged, since SEE does not depend on the window. Accepted residue: a revisit whose corrected
  stand-pat is higher can still cut, as with the stand-pat cutoff store.
- Tactical suite: WAC-004 is back at depth 5, from the 7 that #1137 set.

### Results
- Lab (GCC) -0.69 ±3.05, does not pass at the cap (ci-per-change); shipped as a correctness fix under the
  predeclared harm veto (Elo + err < 0, not met), so strength is unresolved.

## 2026-12-20: Nightly fallout from razoring (#1014)

### Fixed
- Tactical suite: WAC-004 searched at depth 7, not 5. With razoring on, the GCC build misses Qxh7+
  at depths 5-6 (clang-cl still finds it), so the Nightly tactical-stability job failed every run.
- `Compare-SearchEquivalence.ps1` lists `razor` among its optional profile keys; its self-test
  failed once the razoring profile line landed.

## 2026-12-20: UCI_Elo recalibrated for levels 10-19 (#1133)

### Changed
- `UCI_Elo` anchors for levels 10, 14 and 19 were re-measured against Stockfish 19 on current main
  (ProbCut already off when limited). They moved to 1760, 2144 and 2380 (from 1767, 2127, 2355), each
  inside its old interval. The `UCI_Elo` maximum rises to 2380. Levels 0-7 keep their anchors.
- `fit_uci_elo_calibration.py --keep` adds earlier anchors below a partial re-run's fitted levels.

### Results
- 900 games at 60+0.6 (uci-elo-calibration, 2026-12-20).

## 2026-12-20: ProbCut off under UCI_LimitStrength (#1132)

### Changed
- `UCI_LimitStrength` turns ProbCut off, as it does razoring. A limited search stops at a fixed pick
  depth, so ProbCut's node saving buys no plies; a fixed-depth WAC screen showed it costing 7–11 of 300
  solves at depths 7–10 (about `UCI_Elo` 1450–1700) and nothing below. The calibration predates it.
  Accepted: the clock-bound top levels (14, 19) lose ProbCut's wall-clock gain too; per-level gating
  was rejected as a threshold to tune and recalibrate.
- `UciHandler` keeps the user's whole `SearchTuning` and derives the search's from it, replacing the
  razoring-only `user_razoring_`. Unlimited play is unchanged.

## 2026-12-19: Razoring (#1014)

### Added
- Razoring in `pvs()`, after reverse futility and before null move: a non-PV null-window frame at depth
  1–3 whose corrected eval plus `RazoringMargin` (250) × depth is below alpha runs one quiescence search
  and returns alpha, with no TT store, when that fails low too. Exempt: PV, in-check and exclusion frames,
  a mate-range alpha, and from depth 2 a side to move with a pawn on its relative 6th rank, whose quiet
  push quiescence would miss. `Razoring` defaults to true: strength lab +14.72 ± 6.06 (SPRT H1 [0, 3]) for
  depth 1–3; depth 2–3 at margin 150 passed too, at +5.59 ± 3.47.
- Search-profile `razor` line (tried and cut frames by depth), read by `Compare-SearchProfile.ps1`.

### Changed
- `UCI_LimitStrength` turns razoring off: limited levels search to a fixed depth, where razoring misses
  quiet follow-ups to a sacrifice and saves no plies, and the `UCI_Elo` calibration predates it.
- Tactical suite: 14 WAC positions searched 1–4 plies deeper, the shallowest depth each passes with
  razoring on (3 runs at 1 thread, 10 at 4, repeated).
- `search-reviewer` and the design-doc template ask for a change's effect on fixed-depth
  (`UCI_LimitStrength`) play.

## 2026-12-14: UCI scripts decode engine output the same on every Python (#1118)

### Fixed

- `bisect_uci_option.py`, `compare_lab_depth.py`, `measure_tt_capacity.py` and `uci_race_probe.py` read and write the
  engine's pipes as UTF-8, replacing undecodable bytes. They used the locale code page, which Python 3.15 changes to
  strict UTF-8. An undecodable byte now becomes a replacement character instead of stopping the script.

## 2026-12-14: Cheaper rebuilds after a tuning or search header change (#1120)

### Changed

- No header expands `SearchTuning`'s defaults any more; its constructor in `SearchTuning.cpp` sets them. After a changed
  default, ccache serves 57 of the 59 dependent objects instead of recompiling them. Adding, removing or retyping a
  field still recompiles them all. Trade-off: `SearchTuning` is no longer an aggregate or usable in `constexpr`, so set
  fields on a default-constructed value.
- `Config.h` and `UCIHandler.h` only forward-declare JSON and spdlog types, and the search test fixture no longer
  includes `PlayerFactory.h`, so search tests stop parsing the full `nlohmann/json.hpp`. `AIPerplex.h` no longer includes
  `SearchTuningSchema.h`: a caller of `SetTuning()` includes it itself.

CI Build step on the slowest leg, changed default: 138 s to 24 s (spike result on #1120).

## 2026-12-14: Sharded test runs, and gates that start the shipping engine

### Changed

- The fast and extended test tiers run as four parallel shards, locally and in PR CI on both platforms, through
  `Scripts/Invoke-ShardedTests.ps1`. Catch2 shuffles before it shards, so shards with different seeds skip tests and
  still pass; the script shares one seed and fails unless the tests that ran are, by name, the listed ones.
  Accepted risk: timing-sensitive tests now compete for cores. `run-tests` with a tag still runs in one process.
- Pre-PR self-play plays a whole depth-10 game in a temporary directory, not the first 60 s of a depth-15 one in
  `StratChessEvolved/`.
- The tactical stability check runs at 4 threads as well as 1, pre-PR and in Nightly. At 1 thread it could not see a
  Lazy SMP fault. Pre-PR drops from 10 single-threaded runs to 3; Nightly keeps its 100.

### Added

- PR CI's Windows Release leg starts the shipping engine: a UCI session from an empty directory, the DLL import
  check, and the tactical suite at 4 threads.

### Fixed

- Pre-PR self-play passed when the engine crashed, hung or played an illegal move after two moves. The game must now
  end by itself, exit 0 and log no error.

## 2026-12-14: Nightly runs the Python fixture suite on 3.14

### Changed

- Nightly's Python moves from 3.12, which gets only security fixes, to 3.14, the version on the dev machine. A
  failure there now reproduces locally. Nothing bumps this version automatically.

## 2026-12-14: Python packages pinned in requirements.txt (#1109, slice 1)

### Added

- `requirements.txt` pins `chess` at the unchanged 1.11.2. Nightly installs from it, and Dependabot opens a
  PR when a release is out. PR CI does not run the Python fixture suite, so a bump needs the local run in
  `Docs/Dependencies.md`.

### Removed

- The `python-chess` wrapper pin. It requires `chess<2`, so it would have blocked 2.0.0.

## 2026-12-14: Correction history keyed on the minor pieces (#1080, slice 2)

### Added

- UCI option `CorrectionHistoryMinorWeight` (0-256, default 128): a correction table keyed on both colours' knights
  and bishops together, for static-eval error that depends on how the two sides' minor pieces stand against each
  other. The per-colour non-pawn tables cannot see it. With no knight or bishop on the board the table is neither
  read nor taught. The risk accepted: an added table also speeds the learning loop, by a sixth here, and faster
  loops lost Elo at other settings (#1024, #1079). 64 KiB more per thread at any weight.

### Results

- Lab (GCC) +5.91 ±3.53 at the stop (ci-per-change), SPRT H1 at the third wave; a run stopped early reads high.
- Lab (GCC) +4.17 ±3.05 (ci-per-change), SPRT H1, against a control that gives the existing keys the same faster
  loop: the gain is not just the loop speed.

## 2026-12-13: Aspiration window narrowed to ±25 (#409, slice 3)

### Changed

- `AspirationInitialDelta` defaults to 25, from 50. The narrower window reaches the same depth in fewer nodes.
  The trade-off accepted: it fails more often, on 13.5% of iterations against 1.9% at depth 14 in #409's probe,
  and each failure costs a re-search.

### Results

- Lab (GCC) +7.27 ±3.48 at the stop (ci-per-change), SPRT H1 at the third wave; a run stopped early reads
  high.

## 2026-12-13: Aspiration window width as a UCI option (#409, slice 1)

### Added

- UCI option `AspirationInitialDelta` (1-1000, default 50): the initial aspiration half-width, so the strength
  lab can test a narrower window. The probe in #409 motivates ±25. The default is unchanged.

### Changed

- `aspiration_initial_delta` in `game_settings.json` is refused above 1000. Far larger values were
  accepted before. Wider windows are dropped as not useful: 1000 already fails on little but mate scores, and
  `aspiration_enabled` = false gives the full window.

## 2026-12-13: Correction history keyed on the last move (#1080, slice 1)

### Added

- UCI option `CorrectionHistoryContinuationWeight` (0-256, default 128): a correction table keyed on the last
  move's piece and destination, for static-eval error no position key can see. It takes the same bonus as the
  other tables and adds its share under the same cap. The risk accepted: an added table also speeds the
  learning loop, by a fifth here, and faster loops lost Elo at other settings (#1024, #1079).

### Changed

- Quiescence records the last move for each child it searches, as the main search does. The new table needs it
  at every stand-pat. One store per quiescence move, at any weight.

### Results

- Lab (GCC) +14.51 ±6.03 at the stop (ci-per-change), SPRT H1 at the first wave; a run stopped early reads
  high.
- Lab (GCC) +12.21 ±6.12 at the stop (ci-per-change), SPRT H1, against a control that gives the existing keys
  the same loop speed: the gain is not just the faster loop. The new table's corrections are also larger, and
  the run does not separate that from the key.

## 2026-12-12: ProbCut TT skip on proven entries only, default on (#1087, slice 3)

### Changed

- `ProbCutTtSkipProvenOnly` defaults to true: a LOWER TT entry no longer skips the ProbCut attempt, only an
  UPPER or EXACT one does. The risks slice 1 named are accepted: about twice as many speculative cuts, some
  of which pre-empt a singular verification.

### Results

- Lab (GCC) +19.06 ±6.10 at the stop (ci-per-change), SPRT H1 at the first wave; a run stopped early reads
  high.

## 2026-12-12: ProbCut TT skip on proven entries only, default off (#1087, slice 1)

### Added

- UCI option `ProbCutTtSkipProvenOnly` (default false). Today any main-search TT entry deep enough and
  valued below `beta + margin` skips the ProbCut attempt. At true, only an UPPER or EXACT one does: a LOWER
  entry leaves open whether the capture would clear the bar, yet LOWER entries cause two thirds of the skips.
  At false the search is unchanged. The risk when on is tactical: about twice as many speculative cuts, and a
  cut on a frame whose LOWER entry is below the bar then also pre-empts its singular verification. Strength
  is unmeasured: a lab run decides whether the default flips or the option is deleted.

## 2026-12-12: ProbCut margin 75 (#1088, arm C)

### Changed

- `ProbCutMargin` defaults to 75, down from 100: a capture's quiescence and depth − 4 search now
  need to clear `beta + 75` to cut.

### Results

- Lab (GCC) +3.29 ±2.62 (ci-per-change), fixed Max batch against margin 100, re-run after a Full run
  of the same arm ended inconclusive.

## 2026-12-11: UCI go and eval refuse after a position refused mid-search (#247, slice 1)

### Fixed

- A `position` sent while a search runs is still refused, and now also leaves no searchable
  position, as a rejected one does (#917). Before, the next `go` searched the board the client had
  already replaced, so a client that missed the `info string` got a legal-looking move for the wrong
  position. Not reachable from a conforming client, which sends `stop` and waits for `bestmove`
  first. Out of scope: `position` queued or applied mid-search instead of refused, and a checked
  `DoMove` for non-search callers.

## 2026-12-11: UCI go and eval refuse after a rejected position (#917)

### Fixed

- After a rejected `position`, `go` answers `info string go: no valid position` and `bestmove 0000`
  at once, and `eval` refuses, until the next accepted `position`. Before, both answered for the
  start position (or the FEN without its moves), so a client that missed the info string got a move
  for a position it never sent. `position` with neither `startpos` nor `fen` is now rejected too.
  `ucinewgame` does not lift the refusal. Perft is exempt: it is a developer command, and
  `Run-PerftCheck.ps1` classifies rejected FENs by the start-position counts it still returns. The
  `error`/`repaired` message prefixes are split to #1095.

## 2026-12-11: ProbCut margin 100 (#1088, arm B)

### Changed

- `ProbCutMargin` defaults to 100, down from 150: a capture's quiescence and depth − 4 search now
  need to clear `beta + 100` to cut.

### Results

- Lab (GCC) +5.24 ±3.56 (ci-per-change), SPRT H1 against margin 150.

## 2026-12-11: ccache cap 600M on tsan-linux (#1089 follow-up)

### Changed

- `tsan-linux` caps ccache at 600M, up from 400M: its entry sat at ~397 MB, so the leg evicted its
  own objects like the build legs did before #1089. No Nightly job shares its key.

## 2026-12-11: ccache cap 600M on the PR build legs (#1089)

### Changed

- `CCACHE_MAXSIZE` is 600M on `build-linux` and the Windows `build-and-test` legs, and on the Nightly
  jobs sharing their keys (`deep-perft`, `extended-tests`, `tactical-stability`,
  `lint-deep-windows`), up from 500M Linux / 400M Windows. Legs were landing at the cap with
  cleanups and ~40% misses on unchanged sources. Risk accepted: each PR run now writes ~0.6 GB more
  into the 10 GB `actions/cache` store, so LRU may evict `dep-sources-*` sooner.

## 2026-12-11: ProbCut margin 150 (#1088, arm A)

### Changed

- `ProbCutMargin` defaults to 150, down from 200: a capture's quiescence and depth − 4 search now
  need to clear `beta + 150` to cut.

### Results

- Lab (GCC) +3.36 ±2.63 (ci-per-change), against margin 200.

## 2026-12-10: ProbCut on by default (#1013, slice 3)

### Changed

- `ProbCut` defaults to true, at margin 200 and minimum depth 5. `ProbCut=false` restores the old
  search.

### Results

- Lab (GCC) +3.90 ±3.07 (ci-per-change), passing at the cap. It measures ProbCut with the static-eval
  TT stores and correction-history updates its eval read adds, which it cannot separate.

## 2026-12-10: ProbCut, default off (#1013, slice 2)

- New UCI options `ProbCut` (default false), `ProbCutMargin` (200) and `ProbCutMinDepth` (5, its
  minimum). At a non-PV frame, after null move, a capture whose quiescence and then depth − 4 search
  both clear `beta + margin` cuts the frame: it stores LOWER at depth − 3 and returns `beta`. With the
  option off the search is node-identical. It ships off so the strength lab can measure the option alone
  on the merging binary; a pass flips the default in a follow-up.
- The lab plan: arm 1 is margin 200, and only a non-pass leads on. Then a throwaway confirmation spike
  re-searches a sample of each margin's cuts with ProbCut off. Above 5% unconfirmed at 200, the second
  arm is 250; otherwise, at most 5% unconfirmed at 100, it is 100; otherwise the code is deleted, as it
  is after a second non-pass. The 5% is an owner-approved decision threshold, not a calibrated one.
- Trade-offs accepted: no material guard (`MATERIAL_PRUNING_MIN_PIECES`), since SEE only filters here
  and the cut comes from real searches; the TT skip takes any bound, trading missed cuts for probes never
  started; and the eval read goes through the frame's cache, so with the option on such a frame also
  stores its static eval and may update correction history, and the lab measures those effects with it.
- Search-profile builds print `info string probcut …` (`Docs/EngineGuide.md`).

## 2026-12-10: Start-StrengthLab.ps1 dispatches the lab and prints its Copenhagen end (#1083)

- `Scripts/Start-StrengthLab.ps1` replaces the raw `gh workflow run strength.yml` line in
  `measure-strength`. It finds the new run, prints its URL and converts `setup`'s UTC end
  announcement to Copenhagen time, so the agent copies an end time instead of computing one
  (#1069's was off by the zone offset). The estimate still has one source, `strength.yml`.
- It refuses a ref whose origin copy differs from the local branch, since the lab would measure
  origin's, and warns when main changed the lab harness since the ref forked, since the ref
  supplies the workflow too (a 2026-08-17 batch was lost to an old harness). It refuses while a
  lab run is pending, because a second pending run silently cancels the first. A run queued behind a running lab is reported as queued, without an end time.
- An end more than an hour away, or unknown, prints a reminder to end the session with a start
  prompt: idle sessions are compacted after ~55 min.

## 2026-12-10: Changelog headings carry the authoring date (#1081)

- A heading is dated the day its entry was written or last changed, not the merge day. The
  merge day is unknown while the PR is written, so every PR merged after midnight needed a
  follow-up date fix. Order comes from the entry's position and release membership from git
  tags; nothing read the dates. A lab-result commit re-dates the heading, which covers
  the usual overnight-lab case.
- Removed: `Sync-Master.ps1`'s merge-day check and its self-test case.

## 2026-12-10: Strength lab batch presets (#1075)

### Added

- `strength.yml` input `batch`: `full` (the default), `max` (the former Night batch, renamed
  away from Nightly), `normal` or `custom`. It sets `games`, `shards` and `sprt` together, so a
  dispatch no longer depends on recalling that the 5-hour batch is 36000 games on 20 shards. A raw
  value that contradicts the preset is refused, and `setup` states the slots held and the earliest
  end. Repairs and calibration now pass `batch=custom`.

### Changed

- `measure-strength`: Full is the default batch, Max is used when the owner says CI is free for
  ~5 h, and Normal sits between them. A Max batch needs the owner's go in the current session; an
  issue naming it sets the size, never the time. On 2026-12-09 an issue's "fixed Night batch" was
  dispatched in the daytime and blocked PR CI for ~5 h. A local match is now only for what the lab
  cannot answer: a clang-cl-only question, or a blocked lab.

### Removed

- `measure-strength/reference/why-the-lab-is-the-default.md`: its one live fact, the local ±10 Elo
  floor, moved into the skill.

## 2026-12-10: Remote branch deletion has one owner

### Changed

- `Remove-Worktree.ps1` no longer deletes the remote branch; `pr-closed-cleanup.yml` is its only
  deleter, and passes when the branch is already gone. Both used to delete it after a merge, and
  whichever ran second failed: the script exited before `-SyncMaster`, or the CI job went red on
  HTTP 422. Accepted: a branch pushed without ever opening a PR now stays on the remote.

### Removed

- `Remove-Worktree.ps1 -KeepRemote`, which had no callers.

## 2026-12-08: History pruning (#1015)

### Added

- `HistoryPruningMaxDepth` (default 2, 0 = off, 0..3) and `HistoryPruningThreshold` (default 0,
  0..49152). Within the band, at a non-PV frame with two non-pawn pieces and a window outside the mate
  range, a quiet from the second legal move whose ordering score is below minus the threshold is skipped,
  unless it checks, draws on the spot, castles or is a live killer, or every searched move so far was mated. A skipped fail-low claims alpha and stores UPPER, as quiet SEE pruning
  does; that claim rests on unsearched moves with no depth-monotonic argument, so the band stops at 3.
  Skips get no history malus. 0 is node-identical to the old search. `histprune skips N` counts skips.

### Results

- Lab (GCC) +23.65 ±2.65 (ci-per-change).

## 2026-12-07: Lab report leads with the Elo figure

### Changed

- The strength lab's report, posted as a PR comment and to the job summary, puts the pooled Elo ±
  error in its heading and the interval right under it (with arms, the cross-arm table), ahead of the
  setup and option tables. The full pool still follows at the end.

## 2026-12-06: LMR extra ply at expected cut nodes (#1059)

### Added

- `LmrCutNodeExtra` (default 1, 0..1): a late quiet at an expected cut node reduces one more ply,
  before the history shift and under the cap. `pvs()` now carries a `cut_node` flag, set by
  alternation; only LMR reads it, and never the TT. 0 restores the old reductions. The search
  profile's new `lmrcut` line counts the reductions the ply would raise, and where Knuth-Moore labels
  would disagree.

### Results

- Lab (GCC) +3.43 ±3.05 (ci-per-change).

## 2026-12-06: LMR cap slack on by default (#1016, slice 2)

### Changed

- `LmrCapSlack` defaults to 1: the LMR cap is now `depth - 1`, so a late quiet whose reduction sits at
  the cap is searched in quiescence. 0 restores the old `depth - 2` cap.

### Results

- Lab (GCC) +3.19 ±2.63 (ci-per-change).

## 2026-12-06: LMR cap slack option (#1016, slice 1)

### Added

- `LmrCapSlack` (default 0, 0..1) raises the LMR cap from `depth - 2` to `depth - 1`, so a late
  quiet whose reduction sits at the cap is searched in quiescence. The cap binds most reductions, so
  this is the lever the lab run tests; the default leaves the search node-identical.

## 2026-12-05: Correction history drops the forced eval (#1054)

### Removed

- `CorrectionHistoryForceEval` and the eval it forced at every main-search frame not in check or under exclusion. The table
  now learns only from frames that evaluate anyway: those reverse or frontier futility could prune, and
  those a TT entry already served. The option's lab arm read about 0, so it ships as a simplification that
  is non-inferior within the arm's error. It does not pass the usual ship rule.

### Results

- Lab arm B (`CorrectionHistoryForceEval=false`) -0.67 ±2.61 over 36,000 games (ci-per-change).

## 2026-12-05: Correction history grain accepts 2 (#1024)

### Changed

- `CorrectionHistoryGrain` accepts down to 2, from 4, so the lab can test a grain past the old minimum. The
  default stays 4.

## 2026-12-04: Correction history grain 4 (#1024)

### Changed

- `CorrectionHistoryGrain` defaults to 4, its minimum, down from 8: correction = entry / 4, so each entry
  moves the eval twice as far and the cap rises from 128 cp to 256 cp.

### Results

- Lab +12.51 ±4.29 vs grain 8, SPRT H1 [0, 3] after 13,284 games (ci-per-change). It stopped at the
  second wave, which biases the point estimate upward.

## 2026-12-03: Correction history non-pawn weight 256 (#1039)

### Changed

- `CorrectionHistoryNonPawnWeight` defaults to 256, its new maximum, up from 128: each non-pawn table adds
  twice its entry. A warm three-slot update now moves the correction up to 5× pawn-only's step (3× at 128).

### Results

- Lab +5.09 ±3.54 vs weight 128, SPRT H1 [0, 3] after 19,944 games (ci-per-change). It stopped at the
  third wave, which biases the point estimate upward.

## 2026-12-03: Correction history non-pawn weight 128 (#1039)

### Changed

- `CorrectionHistoryNonPawnWeight` defaults to 128, its maximum, up from 64: each non-pawn table adds its full
  entry. A warm three-slot update now moves the correction up to 3× pawn-only's step (2× at 64).

### Results

- Lab +10.70 ±4.31 vs weight 64, SPRT H1 [0, 3] after 13,284 games (ci-per-change). It stopped at the
  second wave, which biases the point estimate upward.

## 2026-12-03: Windows ccache keys clang-cl by content, not mtime (#1043)

### Fixed

- The Windows CI legs set ccache's `compiler_check` to clang-cl's SHA-256. Runner images reinstall VS, so an
  unchanged clang-cl had a new mtime on each image, and a leg on a different image from the cache's saver
  missed all 151 objects while staying green. If clang-cl cannot be hashed, the action warns and keeps mtime.

## 2026-12-03: Correction history non-pawn weight 64 (#1039)

### Changed

- `CorrectionHistoryNonPawnWeight` defaults to 64, up from 32: each non-pawn table adds half its entry,
  not a quarter. A warm three-slot update now moves the correction up to 2× pawn-only's step (1.5× at 32).

### Results

- Lab +12.06 ±6.00 vs weight 32, SPRT H1 [0, 3] after 6,660 games (ci-per-change). It stopped at the
  first wave, which biases the point estimate upward.

## 2026-12-03: ASan/UBSan leave the PR gate for Nightly (#1038)

### Changed

- `sanitize-linux` is removed from `build-and-test.yml`, taking the slowest required job off every
  Build/Engine PR's critical path. Nightly's `sanitize-extended` already runs the whole suite, fast
  tier and `[slow]`, under the same ASan + UBSan + `_GLIBCXX_DEBUG` build, and is now the only run of it.
- `strength.yml`'s `setup` refuses a run whose candidate or reference contains a commit a red
  `sanitize-extended` flags (any since the previous green verdict), until it also contains the
  green verdict that followed (`.github/scripts/nightly_sanitizer_gate.py`). A sanitizer-class fault is silent in the lab's
  Release build, so this is where a day's delay would cost.
- Why: across ~1,200 PR runs the job found nothing that `build-linux` did not also fail on, and no
  memory defect on record was found by a sanitizer. The Debug legs stay per PR and cover standard
  containers: GCC 15 defines `_GLIBCXX_ASSERTIONS` at `-O0`, Windows Debug has
  `_ITERATOR_DEBUG_LEVEL=2`. Accepted risk: a raw-array overrun, use-after-free read or UB reaches
  `main` and is found up to ~30 h later, with at most a few merges to bisect.

## 2026-12-03: Linux ccache caps raised

### Changed

- ccache caps: `sanitize-linux` 600M → 800M, `build-linux` (both legs) 400M → 500M, and the Nightly jobs
  sharing those keys with them. Each ran at or over its cap with 28-70 cleanups and 46-60% hits a run,
  so it evicted its own build. The repository cache store sits at its 10 GB limit, mostly superseded
  generations that LRU trims; the six per-run entries' caps now total 3.0 GB.

## 2026-12-02: Correction history non-pawn tables (#1026)

### Added

- `CorrectionHistoryNonPawnWeight` (0-128, default 32): two more correction tables, keyed on each
  colour's knights, bishops, rooks, queens and king. Each adds weight / 128 of its entry to the pawn
  table's, clamped to the same cap, and all three learn from one shared residual. Additive, not a mean:
  a non-pawn key changes with most piece moves, so its slot is often empty, and a mean diluted the
  correction to about a third. The keys are recomputed from bitboards at each read rather than kept in
  `Board`. Weight 0 computes no non-pawn key and is node-identical to the engine without it.
- A profile build's `info string correction` gains `updates` (|residual|, and a pawn-only one on the
  same frames) and, at a non-zero weight, `nonpawn` lines.

### Results

- Lab +15.50 ±6.19, SPRT H1 [0, 3] after 6,660 games (ci-per-change). It stopped at the first
  wave, which biases the point estimate upward. With all three slots warm, one update moves the
  correction up to 1.5× as far as pawn-only, so the run does not credit the gain to the keys alone.

## 2026-11-30: Depth-dependent null-move reduction on by default (#1012)

### Changed

- `NullMoveDepthDivisor` defaults to 4, so null-move pruning's R is `3 + min(depth / 4, 3)`;
  `NullMoveDepthDivisor=0` restores the fixed R = 3.

### Results

- Lab +17.18 ±6.13, SPRT H1 [0, 3] after 6,660 games (ci-per-change). It stopped at the first
  wave, which biases the point estimate upward.

## 2026-11-30: Correction history on by default (#1011)

### Changed

- `CorrectionHistory`, `CorrectionHistoryQsearch` and `CorrectionHistoryForceEval` default to true and
  `CorrectionHistoryGrain` to 8: lab arm 2's settings. The three parts ship as one combination; the
  run does not say which earned the gain. `CorrectionHistory=false` is still node-identical to the
  engine without it.

### Added

- Three options that act only while `CorrectionHistory` is true. `CorrectionHistoryQsearch` makes quiescence's
  stand-pat read the corrected eval; every TT store keeps the raw one, and quiescence never updates the
  table. `CorrectionHistoryForceEval` makes every main-search frame not in check compute its eval, so deep
  and PV frames teach the table. `CorrectionHistoryGrain` (range 4-64) sets correction = entry / grain,
  at most 1024 / grain cp. Arm 1 (the flag alone) moved few decisions: its corrections averaged +3.5 cp,
  and 57% of reads were 0. Grain 8 accepts a correction of up to 128 cp, which can prune a node by itself.
- A profile build's `info string correction` gains a `qsearch` line.

### Results

- Lab arm 2 (all three at grain 8): +58.55 ±2.73, a fixed 36,000-game Night batch (ci-per-change).

## 2026-11-29: Depth-dependent null-move reduction, default off (#1012)

### Added

- `NullMoveDepthDivisor` (default 0, off) adds `depth / divisor`, at most 3 plies, to null-move
  pruning's R: `R = 3 + min(depth / divisor, 3)`. Eligibility and every guard are unchanged. Failed
  null-move attempts held 24.6% of non-endgame nodes at depth 16, mostly at node depth 6 and above, so a
  deeper attempt is where a fixed R = 3 costs most. Off until its lab arm, `NullMoveDepthDivisor=4`,
  decides; a pass flips the default, a fail deletes the option. Risk accepted for the arm: a shallower
  null child misses more quiet threats.
- Profile at depth 16 on the six non-endgame bench positions, divisor 4 against 0 (one tree per
  side, mechanism only): nodes −51.4%, failed-attempt share 24.6% → 10.7% of nodes. The endgames'
  +11.0% is one position changing its best move late, not the term's cost.

### Changed

- `null_move_reduction`'s accepted range is now `[1, 256]` (was `[1, INT_MAX]`) so the depth term
  cannot overflow it. No configuration sets it above 3.

## 2026-11-29: Correction history, default off (#1011)

### Added

- `CorrectionHistory` (default false): a per-thread table, keyed on side to move and pawn structure,
  learns how far completed main searches land from the static eval and adds that correction (at most
  ±64 cp) to the eval reverse futility and frontier futility read. One corrected value is cached per
  frame, so frontier's skip test and its fail-low floor agree. The table learns at completed frames
  whose eval was already known, against the corrected eval, with a sign gate on the bound; it never
  forces an `Evaluate()`, never stores a corrected eval in the TT, and clears per game and on a tuning
  change. Off is node-identical. It ships only on a lab H1 crossing, which is not yet run.
- `Run-Bench.ps1 -UciOption` and `Compare-SearchProfile.ps1 -BeforeUciOption/-AfterUciOption` send
  search-tuning options before each search, refusing a run whose option the engine does not echo as
  accepted, so a screen can run a default-off arm. A profile build prints `info string correction`.

### Results

- Lab arm 1: -0.22 ±3.03 at the 26,568-game cap, no H1 (ci-per-change). The default stays off and the
  flag stays for arm 2.

## 2026-11-29: go infinite holds bestmove until stop (#991)

### Fixed

- `go infinite` could send `bestmove` before `stop` when the search ended on its own: an explicit
  `depth`, a proven mate, the depth-50 cap or a root with no legal move. UCI forbids that. The launch
  thread now holds `on_done` after an `infinite` `Search()` until `Stop()`, so one hold covers
  every way a search ends. Every `StopAndWait()` caller releases it. `IsSearching()` already reads
  false during the hold, so `position` and `setoption` are accepted then; the search has finished.

## 2026-11-24: Capture SEE pruning, default on (#944)

### Added

- `CaptureSeePruning` (default true) skips a capture at a non-PV node of depth 1 to
  `CaptureSeePruningMaxDepth` (4) when SEE says it loses more than `CaptureSeePruningMargin * depth`
  (100). `pvs()` previously never pruned a capture: a probe put 4.64% of the depth-12 tree under
  such captures at depth 1 alone. Linear, not quiet SEE's depth squared, because SEE moves in 100 cp
  steps. Recaptures, checking captures, promotions and sides below `MATERIAL_PRUNING_MIN_PIECES` men
  are exempt; a frame with a skip claims alpha and stores UPPER, as quiet SEE pruning does.
  `capturesee skips N` counts the skips. Strength lab, one 20,088-game batch per margin: 100
  +5.50 ± 3.54 Elo, 200 +3.55 ± 3.47; margin 100 ships.

## 2026-11-23: Launch guards for an unreviewed PR and a two-variable match

### Added

- `New-PullRequest.ps1` warns when a PR above Docs tier has no `Review:` line in its body, and an
  Engine-tier one no `Measurement:` line. It catches a PR opened before its review ran, such as
  one opened early to host a strength-lab run (#731).
- `Run-EloMatch.ps1` refuses, before any game, a match between two different binaries at different
  `option.Threads`: the Elo would mix the code change with the Lazy SMP gain. The same binary at
  two thread counts stays the documented configuration comparison. The skill rule it enforces is
  removed.

## 2026-11-23: Inlining report on the equivalence gate; lab preflight applies options (#997)

### Added

- `Compare-SearchEquivalence.ps1` lists the engine functions only the after build has out of
  line, read from the map each link writes beside its exe; `-BaselineRef` caches now keep it. On
  #990 slice 2 it names `poll_search_limits` and four more per-node functions the move
  un-inlined, all node-identical. The list informs; the exit code is still the node verdict.
- The strength lab's preflight sends each requested override to its engine and refuses the run
  when the engine rejects one, closing the cross-field gap the table check left open. An option
  applied without an echo (MultiPV, UCI_Elo, UCI_LimitStrength) is reported as unproven.

### Changed

- The map pairing moved from `New-OrderedBuildPair.ps1` into `Scripts/LinkerMapPairing.ps1`. Two
  per-build name parts no longer keep a function from pairing with itself: ThinLTO's `.llvm.<n>`
  suffix, and an anonymous-namespace hash printed with fewer than 8 digits.

## 2026-11-22: Baseline-tree script and memory notes moved to docs

### Added

- `Scripts/New-BaselineTree.ps1` builds a merge-base baseline the way `build.ps1` builds the
  candidate, in a detached worktree under `%TEMP%`, for `Compare-Bench.ps1` and
  `New-OrderedBuildPair.ps1`. It replaces a manual recipe with three traps: the worktree guard,
  `build.ps1` building the shell's tree, and a stale tree at another commit.
- `New-OrderedBuildPair.ps1` lists engine functions only one map has. A per-node helper that the
  baseline inlined and the candidate calls (#990) now shows up there.

### Changed

- Session-memory notes that were procedure moved into `EngineContracts.md`, `TestDesign.md` and
  the `measure-strength` references.

## 2026-11-22: AIPerplex file split, slice 2: root driver (#990)

### Changed

- `AIPerplex`'s root driver (`Search()`, iterative deepening, the multi-PV root set, aspiration
  and the empty-move emergency) moved to `AIPerplexRoot.cpp`. The class and the search are
  unchanged. `AIPerplex.cpp` now holds node search, the pruning predicates and the draw/score
  helpers, about 1,500 lines. `poll_search_limits()` stays with `pvs()` and `quiescence()`, its
  only callers: in another file ThinLTO stops inlining it, which adds a call on every node.

## 2026-11-22: AIPerplex file split, slice 1: telemetry and lifecycle (#990)

### Changed

- `AIPerplex`'s lifecycle members (construction, the launch handshake, configuration, new-game reset,
  the Lazy SMP helper loop) moved to `AIPerplexLifecycle.cpp`, and its logging and observer feed to
  `AIPerplexTelemetry.cpp`. The class and the search are unchanged, so a node-search change reads
  about 350 fewer lines.
- The telemetry file now owns the verbose logger outright. `Search()`, `iterative_deepening()` and
  the constructor reach it through three private `log_*`-style members, so no other file touches
  it.
- `New-PullRequest.ps1` and `open-pull-request` now route every `AIPerplex*.cpp/.h` file to
  `search-reviewer`, not just `AIPerplex.cpp/.h`.

## 2026-11-22: Version 0.10.0

### Changed
- `project(VERSION)` is 0.10.0, ahead of the `v0.10.0` tag. MINOR, for the new `MultiPV`,
  `UCI_LimitStrength` and `UCI_Elo` options and the measured strength gains from TT-refined reverse
  futility, depth-2 frontier futility and depth-2 LMP UPPER stores. Release builds report
  `id name StratChess 0.10.0`, others `0.10.0+<commit>`.

## 2026-11-22: `UCI_Elo` calibrated against Stockfish 19 (#985)

### Changed

- `UCI_Elo`'s range is now 907..2355 (was 1320..2600, provisional), default 907, and the Elo →
  level table is measured: seven levels played 300 games each against Stockfish 19 at its own
  `UCI_LimitStrength`, both at 60+0.6 and `Threads=1`. A value means parity with weakened SF19
  under those conditions, not a CCRL rating. The pick, the forced MultiPV 4 and the depth cap are
  unchanged; play with limiting off is untouched.
- Level 0 scored 8.5% against SF's 1320 floor, so 907 is an extrapolation; the owner accepted it, and
  extending the scale below level 0 stays a separate decision. 2355 is level 19, not full strength:
  from level 14 up the clock, not the pick depth, bounds the search.

### Added

- `Run-UciEloCalibration.ps1` (the gauntlet) and `fit_uci_elo_calibration.py` (the fit, its gates
  and the C++ initializer), so a recalibration reruns the same procedure.

### Results

- Levels 0/2/4/7/10/14/19 → 907/1103/1315/1535/1767/2127/2355, 95% half-widths 36 to 81
  ([`uci-elo-calibration.md`](../Measurements/uci-elo-calibration.md)).

## 2026-11-21: UCI `UCI_LimitStrength` / `UCI_Elo` (#985)

### Added

- The standard UCI strength pair, for the band between the UI's beginner levels and full strength.
  While limiting, the search ranks at least four moves, stops at the pick depth `1 + int(level)`
  and plays Stockfish's weakened pick from that set, ported to our centipawns. Default off: the
  search and its output are unchanged apart from the two `option` lines.
- The Elo → level table is **provisional** (1320 → level 0, 2600 → level 19, linear); a later slice
  calibrates it against Stockfish 19's `UCI_Elo`, replacing only the anchors and range ends.
- Departures from Stockfish: the search stops at the pick depth instead of running on to the clock
  (low levels move almost instantly; a delay is UI policy), and a proven mate is always played rather
  than traded for a slower one. The policy is a pure module (`StrengthLimit`) wired in at the UCI
  layer; the search service is untouched.

### Changed

- While limiting, the final `info` block before `bestmove` shows the move played as its
  `multipv 1`, so it can differ from the last iteration's block (#94's rule holds when not limiting).

## 2026-11-21: UCI `MultiPV` (#94 slice 2)

### Added

- The `MultiPV` spin option (1..218, default 1) puts slice 1's ranked set on UCI. At N > 1 every
  `info depth` line carries `multipv k` after `seldepth`, one line per rank, and the final block
  before `bestmove` repeats the whole accepted set with the search's totals; `bestmove` is its
  rank 1. At N = 1 the `go` output is unchanged and carries no `multipv` field, so every script
  that parses it is unaffected. It joins `Threads` and `Hash` in the supported UCI contract.
- No set-start rule under a clock: a set the hard limit cuts is wasted, so N > 1 in timed play
  spends more clock and reaches less depth. #985 owns measuring that loss.

### Fixed

- `setoption`'s numeric parse saturates instead of narrowing, so an absurd `Threads`, `Hash` or
  `MultiPV` value reaches the option's cap on every platform; on LP64 `4294967296` used to wrap
  to 0.

## 2026-11-21: Multi-PV root ranking (#94 slice 1)

### Added

- `AIPerplex::SetMultiPV(N)` makes one search rank its N best root moves (clamped to the legal
  count), each with an exact score and its own line, all from one completed depth. Rank 1 stays in
  `best_move`, `best_score` and `pv`; ranks 2..N arrive in `SearchResult::alternatives` and the
  per-depth `IterationInfo::alternatives`. It is the base for `UCI_LimitStrength` (#985), which
  picks among the set by each move's gap to the best. No UCI option yet: that is slice 2.
- Each rank is a full root search excluding the moves already ranked, seeded from the previous
  set's score at that rank. The set is sorted, so rank 1 can differ from the plain search's move
  when a later rank's own PV search scores higher. A depth counts only when every rank completed,
  except that a limit landing inside depth 1's set keeps that depth's rank 1 alone. Ranks after the
  first store nothing at the root key. Lazy SMP helpers keep running plain searches.
- `N = 1`, the default, is search-identical to before.

### Results

- `N = 4` searches 3.36× the nodes of `N = 1` on the bench positions at depth 12, and sorting
  changed rank 1 in 16 of 96 sets (`[.multipv-cost]`). The fixed-time depth loss is #985's to
  measure under its own clock.

## 2026-11-13: `Compare-Bench` defaults to depth 14

### Changed

- `Compare-Bench.ps1` and `Compare-BenchLinux.ps1` default `-Depth` to 14. As the search got
  faster, piece-endgm fell under the 200 ms floor at depth 13, so three regression checks in a row
  were refused and re-run at 14. A suite pass takes about 10 s on the dev machine, so a default
  two-arm run is about 5 min; the Linux phase estimate is raised to match.

## 2026-11-13: TT-refined reverse futility, on by default (#545)

### Added

- `ReverseFutilityTtRefine` (default true) lets reverse futility compare the larger of the static
  evaluation and a non-mate LOWER or EXACT main-search value from the node's own TT probe, of any
  stored depth. That value can only be shallower than the node, since a deep enough one already cut
  off. `static_eval` itself is unchanged, so frontier futility's floor is unaffected. The entry is
  read only at nodes eligible for reverse futility. `ReverseFutilityTtRefine=false` restores the
  previous search.

### Results

- Lab SPRT H1 [0, 3] at wave 3, +5.07 ±3.49 at stop (ci-per-change).

## 2026-11-12: Depth-2 frontier futility on by default (#634)

### Changed

- `FrontierFutilityMaxDepth` defaults to 2, so frontier futility now prunes at depth 2 as well.
  `FrontierFutilityMaxDepth=1` restores the previous search.

### Results

- Lab SPRT H1 [0, 3] at wave 3, +4.77 ±3.47 at stop (ci-per-change).

## 2026-11-12: Depth-2 frontier futility behind `FrontierFutilityMaxDepth`, default off (#634)

### Added

- `FrontierFutilityMaxDepth` (default 1, range 1-2) lets frontier futility skip quiet moves at depth
  2, with a 300 cp margin (200 plus 100 per ply above 1) on both the guard and the fail-low floor.
  At depth 2 a pawn push to the seventh rank is never frontier-skipped, because quiescence below
  the opponent's reply would promote it. The default leaves search node-identical. The option
  exists so the strength lab can measure the extension; it is promoted on an SPRT H1 and deleted
  otherwise.
- A depth-2 frame where frontier skipped every late quiet stores frontier's floor as UPPER even
  with `LateMovePruningDepth2StoreUpper=false`. A frame mixing frontier skips with LMP or quiet-SEE
  skips keeps their alpha policy.

## 2026-11-11: Store depth-2 LMP fail-lows at alpha (#940)

### Changed

- Completed depth-2 LMP skipped fail-lows now store selective UPPER bounds at entry alpha with
  their best searched move. Retain `LateMovePruningDepth2StoreUpper` as a tuning option, default
  true, for explicit rollback and paired controls; false keeps the no-store policy. Shallower
  search and quiescence can reuse these bounds without matching skips, accepting false-bound
  exposure and replacement pressure for the tested reuse benefit.
- Lab: accepted SPRT H1 [0, 3] at 13,284 games (the at-stop figure is not a gain estimate);
  [evidence and qualified bench cost](../Measurements/ci-per-change.md#2026-11-10----cae205d-depth-2-lmp-fail-low-upper-stores-972-13284-games).
  Accept the earlier flag-off as-built -0.32% nps, 95% interval [-0.57%, -0.07%], placement unruled;
  that overhead is excluded by the same-commit lab result and is not a production-binary speed measurement.

## 2026-11-07: Full lab runs stop at the first SPRT decision, in four waves (#963)

### Changed

- The ship gate is a Full lab run with `sprt=true`. It plays its 26,568 games as four waves of about
  1 h, and a pentanomial SPRT [0, 3] (α = β = 0.05) after each wave stops it at H1 or H0. A run with
  no decision by the cap falls back to `Elo − err > 0`. The #962 replay of 62 archived runs saved an
  estimated 29% of lab time and reached the same decision on all 62. Simulated at production wave
  sizes, the pass probability stays within 0.005 of the fixed Full rule's from −15 to +15 Elo.
- Every lab run now goes through the reusable `strength-wave.yml`, a fixed-size run as its one wave,
  with the same games, report and artifact names as before. Night, Normal and multi-arm runs stay
  fixed-size.
- Accepted: a run that stops early reports its Elo at the stop, which reads high near the bounds (a
  true +3 stopped early reads about +6), so its row records a decision, not a size. A discarded waved
  run is re-dispatched rather than rerun with `--failed`.

## 2026-11-05: Version 0.9.0

### Changed
- `project(VERSION)` is 0.9.0, ahead of the `v0.9.0` tag. MINOR, for the measured strength gains from
  quiet SEE pruning and depth-3 late move pruning. Release builds report `id name StratChess 0.9.0`, others `0.9.0+<commit>`.

## 2026-11-04: Lab batch repairs a shard lost to its runner, in the same run (#956)

### Added

- `strength.yml` replays up to 2 shards lost to their runners as small jobs from the batch's own
  toolkit, then pools one result from one run. Replaying adds roughly 15-30 min, and GitHub took about
  45 min to declare a powered-off runner lost. `aggregate` now pools a run
  whose `match` failed when attempt 1 repaired it fully, because the same openings complete the batch
  designed rather than selecting from it.
- `Sync-LabPgn.ps1` copies repaired runs, which stay red, by their `strength-<run>-repair` marker.

### Changed

- The shard's script moved to `.github/scripts/play_shard.sh`, shared by `match` and `repair`.
- `Measurements/README.md` has a short template for lab rows and a list of what they never restate.
- The manual repair is now a fallback, and batch sizes no longer need to divide evenly for it.

### Risks accepted

- A lost job's log is gone, so a fatal line played before the loss is invisible, and a failure that
  builds up over hours would not recur in a short slice.

### Results

- Live proof: a forced runner loss repaired and pooled 216 of 216 pairs (ci-calibration).

## 2026-11-03: Lab repair runs and standard batch sizes

### Added
- `pool_repaired_batch.py` pools a lab batch whose lost shard was replayed by a separate repair run. It
  refuses differing comparisons, wrong openings, a partial batch and mixed revisions.

### Changed
- An infrastructure-lost shard now gets a repair run after the batch ends, in place of
  `gh run rerun --failed`, which holds the lab for a full shard's duration. A repair took 29 min against
  about 4 h.
- `strength.yml` defaults to `games=20088` (18 x 558). The standard sizes, 558 and 738 x 18 plus 900 x 20
  at night, split evenly across a repair run.

## 2026-11-03: Late move pruning at depth 3 on by default (#895)

### Changed
- `LateMovePruningDepth3` now defaults to true, from index 8, as the lab rule declared before dispatch.

### Results
- Lab +12.47 ±3.02 against the flag off (ci-per-change); Threads=1 only.

## 2026-11-03: Remove-Worktree separates its two overrides

### Changed
- `Remove-Worktree.ps1 -Force` is gone. `-AcceptUnmerged` skips the ancestry check and keeps dirty files
  protected; `-DiscardChanges` passes `--force` and still requires a merged branch. Accepting a squash
  merge previously discarded uncommitted work, and the refusal message recommended exactly that.
- The squash hint now compares the merged PR's `headRefOid` with the branch tip. The old empty-diff check
  stopped working as soon as `main` moved on.
- An unregistered directory that still holds files is reported as such, no longer as empty and harmless.

## 2026-11-03: Late move pruning at depth 3, default off (#895)

### Added
- `LateMovePruningDepth3` (default false) extends late move pruning to parent depth 3, read after IIR's
  decrement, from `LateMovePruningDepth3MinIndex` (8). `LateMovePruning=false` turns off both depths. With
  the flag off the search is unchanged. The lab decides the default.
- A depth-3 fail-low that skipped a late move returns alpha and stores UPPER at alpha, unlike depth 2,
  which stores nothing: LMP takes over most of quiet SEE pruning's depth-3 skips, and those frames rely
  on the entry and its best move. Depth-1 frames and quiescence reuse a bound whose skips they would not
  repeat, the class #399 accepted, so the lab row measures the pruning and this bound together.

## 2026-11-02: Quiet SEE pruning on by default (#399)

### Changed
- `QuietSeePruning` now defaults to true, at depths 1-3 and margin 20.

### Results
- Lab +8.84 ±3.02 against the flag off (ci-per-change); Threads=1 only.

## 2026-11-02: Quiet SEE pruning in main search, default off (#399)

### Added
- `QuietSeePruning` (default false) skips a late quiet move at a non-PV node when SEE says it loses more
  than `QuietSeePruningMargin * depth^2` (20) within `QuietSeePruningMinDepth..MaxDepth` (1..3). With the
  flag off the search is unchanged. The lab decides the default; `quietsee skips N` counts the skips.
- `See::see_ge` now accepts quiet moves. Castling stays a precondition, because the swap list cannot see
  the rook's move.

### Risks accepted
- A fail-low after a skip returns alpha and stores UPPER at alpha, where late move pruning stores
  nothing. Copying LMP would newly drop 97.0% of depth-3 fail-low stores, as this guard fires from the
  second legal move. The UPPER bound rests on moves that were skipped, not searched.

## 2026-10-30: Refresh Matt Pocock skills to v1.3.2

### Changed
- Updated the existing Codex skill set to upstream v1.3.2: fresh-context subagents, stronger review
  and test guidance, dated chief-of-staff wiki memory, and wizard input / dotenv fixes. Refreshed
  GitHub tracker guidance while preserving body-file writes, script-mediated PRs and project labels.
  Provenance and integration impact: [skills upstream](agents/skills-upstream.md).

## 2026-10-28: Startup CPU check for AVX2/BMI2 (#928)

### Added
- The engine exe checks the CPU before any other code runs. Without AVX2 or BMI2 (or with an OS that
  does not save AVX state) it prints a `Fatal:` line naming the feature on stderr and exits 1,
  where it used to die on an illegal instruction with no message. AMD Zen 1/2, where PEXT is
  microcoded and slow, runs without a warning: there is no other build to point the user to.
- The check cannot live in `main` or in a C++ static initializer: the iostream initializers
  already execute AVX2 code (the linker takes this repo's COMDAT copy of `basic_ios::init`). It sits
  in the CRT's C initializer table (`.CRT$XIU`; constructor priority 101 on GCC), in two
  translation units built with `-mno-avx -mno-avx2 -mno-bmi -mno-bmi2`.

## 2026-10-27: Mate band spans every searchable ply (#305)

### Fixed
- `GameValues::Mate_Threshold` is now `Mate - MAX_PLY` (29744, was 29900). A mate more than 100 plies
  from the root scored below the old threshold, so the TT stored and probed it as an ordinary score
  without rebasing it to the node, and a probe at another ply returned the wrong mate distance. The
  threshold's other consumers (singular, qsearch's mate-cutoff refusal, null/reverse/frontier
  futility, late-move pruning, iteration stop, `mate N` reporting) now see mates at root distance
  101-254 too; a deep mate now ends deepening like a short one. Policies are unchanged.
- A `static_assert` in `Eval.h` bounds `|Evaluate()|` below the band from the live weights, so a
  retune that could make a static score read as a mate fails to compile.

## 2026-10-27: Release notes: Highlights and the generated PR list (#924)

### Changed
- `release.yml` drafts now carry only **Highlights** and **Integration impact** (Strength and Fixes
  repeated Highlights and are gone), and end with the PRs merged since the latest published
  release (`--generate-notes`), grouped by the new `.github/release.yml` with `uci-facing` first
  and Dependabot left out. `Docs/Releasing.md` says how to pick and word the 2-5 highlights.

## 2026-10-27: Build with Visual Studio's clang-cl on the runners (#924)

### Fixed
- `build.ps1` now puts Visual Studio's `VC\Tools\Llvm\x64\bin` first on `PATH` and refuses any other
  `clang-cl`. `vcvars64` appends that directory after the machine `PATH`, so on the Windows runner
  image the standalone LLVM 20.1.8 won the bare `clang-cl` lookup, and the Windows CI legs and the
  first `v0.8.0` draft were built with it rather than the clang (22.1.3 locally) that every local
  build and measurement uses. Each build now prints the compiler it uses.

## 2026-10-27: Release workflow and docs (#924, slice 3)

### Added
- `.github/workflows/release.yml`: a manual dispatch for an existing `vX.Y.Z` tag on `main`. It
  builds with the new `windows-clang-cl-publish` preset (`build.ps1 -Publish`, `STRAT_RELEASE=ON`)
  uncached, runs the fast tier, the alignment check and `Test-StandaloneExe.ps1` with the exact
  plain id, and stages a **draft** release. Staging only ever creates: a tag that already has a
  release, draft or published, fails without writing, so the workflow never changes a release the
  owner is reviewing or has published.
- `Docs/Releasing.md` (maintainer procedure), a Release section in `Docs/CI.md`, and the supported
  UCI contract and release subscription in `Docs/EngineGuide.md`. The `open-pull-request` skill
  now labels client-visible PRs `uci-facing`.

## 2026-10-27: Static C++ runtime, standalone exe (#924, slice 2)

### Changed
- Every Windows configuration links the C++ runtime and vcruntime statically (`/MT`, `/MTd`), so
  the engine runs without the VC++ Redistributable. Release takes the Universal CRT from Windows
  10+ (`/NODEFAULTLIB:libucrt.lib`, `ucrt.lib`); a fully static UCRT cost 1.6% nps. It imports only
  `KERNEL32.dll`, `api-ms-win-core-synch-l1-2-0.dll` (`WaitOnAddress`, for `std::atomic::wait`)
  and the `api-ms-win-crt-*` UCRT API sets. Set in
  `CMakeLists.txt`, not a preset, because a preset edit never reaches an existing build tree; one
  recipe serves measurement, CI and release. Each local tree and Windows ccache key misses once.

### Added
- `Scripts/Test-StandaloneExe.ps1`: an import allowlist plus a UCI search run from an otherwise
  empty directory, which must leave only the exe behind. `UciDriver.ps1` gains an optional launch
  argument for it.

### Results
- Hybrid CRT vs `/MD`: No slowdown, +0.13% [-0.04, +0.31] nps, node-identical
  (`Measurements/local.md`, 2026-10-27).

## 2026-10-26: Version in UCI id name (#924, slice 1)

### Added
- `id name StratChess <version>`, so a GUI can tell which build it runs. The number is
  `project(StratChess VERSION 0.8.0)`; ordinary builds append `+<8-char commit hash>` (`+unknown`
  without Git), and only `-DSTRAT_RELEASE=ON` reports the plain `X.Y.Z`. No dirty marker, no tag
  detection.
- The hash is read at build time into one generated `Version.cpp`, compiled into both executables and rewritten only
  when it changes: a no-op build stays a no-op (~0.05 s for the version step), and a new commit
  recompiles that one TU per target and relinks both. A configure-time hash was rejected because
  Ninja does not reconfigure on a commit, so the id would go stale.
- `MEASUREMENT_CONTRACT` and `info string benchcontract` are unchanged. The strength lab's binary
  hashes now differ between commits; its source-identity refusal is unaffected.

## 2026-10-25: nps and seldepth on info lines (#911)

### Added
- Both `info depth` lines now print `seldepth` and `nps`, in the UCI field order
  `depth D seldepth S score .. nodes N nps P hashfull H time T pv ..`. `seldepth` is the main
  thread's deepest pvs/quiescence ply in the accepted iteration, snapshotted with the PV and
  clamped to at least `depth`. `nps` is `nodes * 1000 / max(time, 1)`; on the iteration line, as
  with `nodes`, it counts the main thread only, so at `Threads>1` it jumps on the final line.
  The update is a compare-and-store per node.
- `Run-Bench.ps1` and `Compare-SearchProfile.ps1` parse the new shape. `Compare-SearchEquivalence.ps1`
  strips `nps` (wall clock) and `seldepth` (absent from older builds) as it strips `time`.

## 2026-10-25: Full PV on the final info line (#912)

### Changed
- The final `info ... pv` line, the one paired with `bestmove`, now carries the accepted
  iteration's full line instead of the best move alone. `SearchResult::pv` holds it, copied when
  an iteration is accepted: a later rejected iteration rewrites the PV table but not `best_move`.
  `Compare-SearchEquivalence.ps1` compares only the final line's first PV move, so a pre-change
  baseline still compares identical. No search change.

## 2026-10-24: Stability-scaled soft limit (#103)

### Added
- `StabilityTimeFloor` (default 50, 10-100; 100 = off): under a clock, the soft limit shrinks as
  the root move holds across completed depths: 100% through two, then linearly to the floor at six.
  #886 found the move changes at the next depth ~30% of the time after a change but 5-7% after six
  holds; the saved time returns to later moves through `compute_budget`. Movetime, depth, node and
  `infinite` searches (including `go infinite` with a clock) are never scaled, and the
  changed-move extension is unchanged. At 100 the search is identical to before.
  Lab +12.37 +/- 3.04 over the merge base (26,640 games, ci-per-change); time per move 0.91x, and
  moves under 2 s fall from 49% to 21%. Threads=1 only; F = 70 and a uniform-cut control untested.

## 2026-10-23: `StdAfx.h` renamed to `Common.h`, umbrella applied everywhere (#901)

### Changed
- The umbrella header is now `StratEngine/Common.h`; "StdAfx" named an MSVC precompiled header,
  and nothing here precompiles (#281). It now also carries `<chrono>`, `<cstddef>`, `<limits>`,
  `<mutex>` and `<stdexcept>`, which several files used without including. `Logger.cpp`,
  `Perft.cpp` and `TranspositionTable.cpp` now include it first, and direct includes it already
  provides were dropped from nine `.cpp` files.
- Headers keep their own includes and must compile standalone; tests do not adopt the umbrella.
  The rename commit is in `.git-blame-ignore-revs`.

### Removed
- The unused `BitSpan` alias.

## 2026-10-23: TSan `stop` scenario restored (#243)

### Changed
- `tsan-linux` drives `threads8-stop-midsearch` again (two `stop` rounds at Threads=8, via the
  driver's `@nowait`/`@sleep`/`@await` directives), so the externally requested abort is exercised
  under ThreadSanitizer alongside the `movetime` abort. It had been dropped because the GCC 13.3 /
  Ubuntu 24.04 TSan build never answered `stop`; the spike on `ubuntu-26.04` shows it does.

## 2026-10-23: Keep the StdAfx.h umbrella (#281)

### Changed
- Decided to keep the `StdAfx.h` umbrella rather than migrate to include-what-you-use: ccache
  makes untouched TUs hits regardless of include width, and the remaining fan-out comes from
  `defines.h` and `Compat.h`, which IWYU would not remove. `misc-include-cleaner` stays off, now
  recorded in both clang-tidy profiles. Comments only; no behaviour change.

## 2026-10-23: Search tuning layout

### Fixed
- Emit `SearchTuning` numeric members before Boolean flags to remove excess padding that failed
  Nightly Deep lint on Linux and Windows. The catalogue remains grouped by feature; defaults,
  bindings, UCI advertisement order and validation order are unchanged.

## 2026-10-22: Internal iterative reduction (#96)

### Added
- `InternalIterativeReduction` (default `true`) and `IirMinDepth` (default 4, 2-256): a non-PV,
  out-of-check node with no hash move, at `IirMinDepth` or deeper, searches one ply shallower and
  stores that depth. It is the one-line IIR, not the recursive IID pre-search. Lab +9.18 +/- 3.10
  over the merge base (26,640 games), confirming a screen where 4 beat 5 (+9.11 against +1.43).
  Off is node-identical to before.

## 2026-10-22: Split TTTests.cpp and UCIReportingTests.cpp (#890)

### Changed
- `TTTests.cpp` (1374 lines) is five subject files over a shared `TTTestFixture.h`;
  `UCIReportingTests.cpp` (1103) is four, with the `info`/`bestmove` line parsers moved into
  `UCITestFixture.h`. No test was rewritten, renamed or retagged; every file is under 500 lines.

## 2026-10-22: LMP move index 12 → 8, as a tuning option (#869)

### Changed
- Late move pruning starts at the ninth legal move instead of the thirteenth: lab +3.98 +/- 2.95
  over 12 (28,800 games). `LateMovePruningMinIndex` (UCI spin 1-64, JSON
  `late_move_pruning_min_index`, default 8) replaces the constant `kLateMovePruningMinLegalIndex`.

## 2026-10-22: Sync-LabPgn copies every successful lab run (#791)

### Added
- `Scripts/Sync-LabPgn.ps1`: lists the successful `strength.yml` runs missing from `StrengthLabPgn`,
  oldest first with days left before GitHub's 90-day expiry; `-Download` copies them and adds their
  README rows. The rule is every successful run, not only those a ledger row names. `measure-strength`
  runs it when a lab run completes.

## 2026-10-21: game_settings.json cleanup, last core coverage gaps (#878)

### Changed
- **Compatibility:** a Search player in `game_settings.json` must have a `search_limits` block; a
  missing one stops the game with a message naming the player. This replaces a hidden 15000 ms
  default. A Human player needs none.
- The `"setup"` key is gone: an optional `"FEN"` key alone sets the starting position, and absent
  or empty means the standard one. Only `"FEN"`-prefixed values were ever honoured; `"custom"`
  placement had no implementation.

### Removed
- The legacy player keys `max_depth`, `time_limit` and a top-level `depth`, with their deprecation
  warning.
- `FENParser::ToGameConfig`/`FromGameConfig`, `Config::GameConfig` and `Config::CheckBoardSetupData`,
  none of which had a caller.
- From the shipped `game_settings.json`: the custom-placement description and example, the FEN
  character table, and both players' `search_tuning` blocks, which only repeated the defaults.

## 2026-10-20: Shared dependency sources, private dependency builds (#860)

### Changed
- `cmake_minimum_required` and `CMakePresets.json` 3.25 → **3.30**, the first version where
  CMP0168 defaults to NEW. Under the old policy every local tree shared one `FETCHCONTENT_BASE_DIR`,
  including Catch2's compiled `catch2-build` and the population sub-builds. That put a latent race
  and mismatched `Catch2.lib` files behind the test binary, and the cache worked only through the
  OLD policy (#857). C++ module scanning (CMP0155) is turned off: there are no modules, and it would
  add an uncached scan step to every source.
- New `cmake/DependencySources.cmake`: `STRAT_DEPS_SOURCE_CACHE` holds one checkout per dependency
  and tag (`<cache>/_deps/<name>-<tag>`), cloned under a lock on first use and handed to FetchContent
  as its source directory. Every tree now builds its dependencies into its own `_deps`. A pin bump
  clones a new directory instead of updating a shared one in place.
- `build.ps1` and `Measure-CpuProfile.ps1` set the variable to `StratChessSupport\DepSources`
  through the environment, so an existing tree adopts it on its next build; `WslBuild.ps1` passes
  `$HOME/strat-wsl-dep-sources`. CI sets it per workflow and caches `build/dep-sources`; every
  `cmake-deps-*`/`win-deps-*` key became `dep-sources-*`, so the first run after this rebuilds
  ccache cold. `Deps\` stays for pre-#860 commits.
- spdlog's `EXCLUDE_FROM_ALL` moved into its declaration (CMake 3.28).

### Results
- Engine binary unchanged: identical SHA-256 on Windows clang-cl and on WSL GCC Release. The
  expanded compile and link commands are identical apart from the dependency paths, in all four
  configurations.
- Windows clang-cl Release, 3 runs each (median, range), before → after: fresh configure 6.2 s
  (6.1–6.4) → 4.1 s (4.05–4.06); cold build without ccache 33.8 s (32.8–34.1) → 31.9 s (31.1–32.0),
  now including Catch2's compile; no-op 0.11 s both.

## 2026-10-20: MoveSorter scoring context (#841)

### Changed
- `MoveSorter`'s scoring entry points take one `MoveScoringContext` (board, killers, history,
  continuation rows) instead of six loose parameters, built by `ThreadData::scoring_context` once
  per `pvs()` frame and once per in-check quiescence node. The history row is the board's side to
  move's. The score array is the `ScoredMoves` alias. The hash move stays a separate argument, so `ScoreAppended` still
  scores without one by signature. Killers and history are held by reference, so staged frames
  still read them when the quiets are appended. Search is node-identical.

## 2026-10-19: Drop the MSVC (cl.exe) toolchain

### Removed
- The `windows-msvc` and `windows-msvc-debug` presets, the cl.exe branch of `strat_configure_target`,
  and `-Compiler` from `build.ps1`, `Get-BuildArtifact.ps1`, `Run-Lint.ps1` and
  `Compare-SearchEquivalence.ps1`, along with the latter's `-AllowMixedCompiler` guard: only clang-cl
  builds remain, so there is no mixed pair left to refuse. No CI job built cl.exe, so it went
  untested, yet every build change still had to account for it. Configuring with cl.exe now fails
  with a message naming clang-cl. The engine binary is unchanged.

### Changed
- `CMakePresets.json` declares CMake 3.25, matching `CMakeLists.txt`.

## 2026-10-18: Changelog rule and check (#734, slice 3)

### Added
- `New-PullRequest.ps1` warns when a diff above Docs tier leaves `Docs/Changelog.md` untouched and
  the body's new `## Changelog` section does not say `none — <reason>`. A warning, not a failure:
  the escape is cheap, and a fail would block a PR on prose. CI workflows are Build tier, so they
  are covered; a Measurements-only PR is Docs tier and exempt.

### Changed
- What an entry holds is now a rule in this page's header: behaviour, why, trade-offs and removals
  in the entry; one headline result line pointing at its ledger row; validation evidence in the PR
  body only. Harvest (`.claude/plans/TEMPLATE.md`, `Docs/Workflow.md`) sends measured results to
  `Measurements/`, with the headline here. It replaces the "files touched, validation method"
  guidance, which pushed entries toward bloat. Existing entries are not trimmed.

## 2026-10-18: PR body built from the pull-request template (#734, slice 1)

### Changed
- `New-PullRequest.ps1` takes the PR body's structure from `.github/pull_request_template.md`.
  When no body is given, it scaffolds the body from the template, which replaces the hard-coded
  Summary / Test plan / Notes copy (that copy had already dropped `## Why`). When a body is given,
  the script prints one warning per template `## ` heading the body lacks and still opens the PR.
- The `open-pull-request` skill and `Docs/agents/issue-tracker.md` now point at the template
  instead of listing the sections themselves.

## 2026-10-17: Staged move generation in pvs() (#839)

### Changed
- No-hash, out-of-check `pvs()` frames at depth 1, and at depth 2 while `singular_min_depth >= 2`,
  generate `ComputeCaptures` first and append the new `MoveGenerator::ComputeQuiets` only when the
  loop reaches the first entry below `MoveSorter::kGoodCaptureTier`. Frames that cut on a good
  capture never generate or score their quiets. Behind the non-UCI tuning bool
  `staged_generation_enabled`, default on.
- Node-identical: the quiets' history, continuation and killer scores are read late, which equals
  frame-start only inside that depth band (`Docs/EngineContracts.md` → Search internals). An in-binary
  on/off test (13 positions, depth 7, default and `singular_min_depth` 1 and 2) fails when depth 3 is
  admitted; it does not see a broken singular bound, which only the eligibility unit test guards. `Compare-SearchEquivalence` identical
  (6 positions, depth 12).
- **Measured:** `Compare-Bench -Control`, 12 rounds, depth 13, ordered pair against `12bf7d1`:
  **Speedup, +3.10% nps [+2.86%, +3.34%]**; A/A control -0.15% [-0.44%, +0.14%]. Every bench
  position gained (+2.30% to +4.09%). Informational lab run (19980 games, against `12bf7d1`):
  +2.96 +/- 3.49 Elo, inconclusive.

## 2026-10-17: Pawn-structure cache (#837)

### Changed
- `eval_pawns` and `eval_king_pawn_cover` are served from a per-thread, direct-mapped
  `PawnCache` (`ThreadData::pawn_cache`) through a new `Evaluate(board, cache)`, used by the five
  search call sites. `Evaluate(board)`, `Breakdown()` and UCI `eval` stay uncached. Node-identical.
- One probe per evaluation. The tag is the two pawn bitboards; each colour's cover is stored in
  the same 64-byte entry keyed on its king square, so a king move rewrites only that colour's
  cover. Probe on `295fa5f` (bench, depth 13, 4,096 entries): pawn-only tag 87.8% hit, embedded
  cover 72.5%, against 74.5% for a pawns + both kings tag and 79.6% per colour with two probes.
- `eval_pawns` is split into a pawn-only structure pass and an exact per-passer blockade replay,
  the one part that reads non-pawn occupancy; both paths share `PasserBonus()`.
- A pawn-tag replacement empties both covers; the phase-0 and missing-king guards wrap only the
  cover. Cache writes are a documented aborted-frame exemption (`Docs/EngineContracts.md`).
- **Measured:** both terms priced at 7.37% nps [6.50, 8.23] (computed twice). `Compare-Bench
  -Control`, 12 rounds, depth 13, ordered pairs against `295fa5f`: **Speedup, +4.60% nps [+4.29%,
  +4.90%] at 1,024 entries (shipped)**; 4,096 +4.64% [+4.53, +4.76]; 16,384 +3.97% [+3.76, +4.18].
  A/A controls: [-0.23, +0.78], [-0.50, +0.11], [-0.40, +0.18]. 1,024 sits 0.04 points below
  4,096, inside either run's A/A interval, so the smaller table ships.
  `Compare-SearchEquivalence` identical (6 positions, depth 12). Informational CI strength lab
  against the merge base: **+10.78 +/- 3.50 Elo** (19,980 games, 10+0.1;
  `Measurements/ci-per-change.md`).

## 2026-10-17: Static evaluation in the TT entry (#832)

### Changed
- Each TT entry carries the side-to-move `Evaluate()` of its position in 16 bits taken from the key:
  word 0 is key bits 16-63 above the eval, the bucket index implying the low bits, so from
  `Hash` = 4 MiB a probe still checks all 64. `pvs()` seeds `node_eval` from a probed entry of
  either phase, and `quiescence()` takes its stand-pat from it out of check. Node-identical.
- Stores pass the frame's eval or `kNoStaticEval` (no default; all 8 sites). A same-key store
  without one inherits the stored eval; a declined store writes nothing. Dead-draw evals, the one
  `Evaluate()` result that reads contempt rather than the key, are never stored.
- Slot word 0 is now XORed with the payload word times `0x9E3779B97F4A7C15`, not the payload
  itself: plain XOR would accept a torn pair differing only in `value`, which sits under the eval
  bits. An exhaustive `[tt_torn]` test proves no torn pair differing in two or fewer payload fields
  decodes to a stored key; it fails for K = 3 and for plain XOR.
- `ttstats` gains `evalserved` / `evalcomputed`; `measure_tt_capacity.py` prints `evalsrv%`.
- **Measured:** `Compare-Bench -Control`, 12 rounds, ordered pair against `0fb63d0`: **Speedup,
  +5.73% nps [+5.65%, +5.82%]**, nodes identical; `Compare-SearchEquivalence` identical (6
  positions, depth 12). Served rate under game load (`measure_tt_capacity.py`, 20 lab games, 1.2M
  nodes, Hash 192): **24.7%** of evaluations, against the bench spike's 19.1% of repeat
  opportunities. Below the design's ~+10% equal-average-cost estimate. Strength lab against the
  merge base (run `38906169058`, 19980 games): **+14.82 +/- 3.53 Elo**, 18 of 18 shards favour
  the candidate.

## 2026-10-16: Weekly dependency and fastchess release checks (#836)

### Added
- A weekly and manually dispatched GitHub Action checks spdlog, nlohmann/json, Catch2 and
  fastchess using their committed pins. It maintains one tracking issue, leaves unchanged reports
  alone, and follows fastchess's established alpha release channel. Updates and validation remain
  manual; the checker changes no dependency versions.
- Report comparisons ignore newline formatting and prose-only edits, preventing deferred issues
  from reopening without changed dependency findings. New reports carry dependency, build-tooling,
  test and human-readiness labels; lookups filter by `dependencies` before matching the hidden marker.
- Offline fixtures cover numeric release ordering, prerelease filtering, pagination, issue reuse,
  read-only previews and failures before publication; they also run in the Linux Release PR gate.
  `Docs/Dependencies.md` and `Docs/CI.md` describe operation and issue lifecycle.

## 2026-10-16: Catch2 3.16.1 and dependency-update procedure

### Changed
- Bumped Catch2 from 3.16.0 to 3.16.1 in `CMakeLists.txt` and all 14 dependency cache keys
  across the PR, nightly and strength workflows.
- Expanded `Docs/Dependencies.md` with baseline capture, fetched-tag and runner-version checks,
  engine SHA-256 comparison, test-total comparison, shared-cache coordination and CI coverage.
  Corrected the cache-refresh explanation and added the reporter/listener callback tripwire.
- Verified Catch2 3.16.1 builds with the existing unity and SYSTEM-include settings; the fast
  tier passes with the same 813 test cases and 3,936,116 assertions as 3.16.0. The shipping
  engine's SHA-256 is identical before and after the update.

## 2026-10-16: Legal-only move lists at in-check nodes (#823)

### Changed
- `MoveGenerator::ComputeEvasions()` generates exactly the legal moves of a side in check:
  king moves to unattacked squares (king lifted out of the occupancy), and with one checker, captures
  of it and blocks; pinned pieces are skipped, en passant is tested exactly. It emits them in
  `ComputeLegalMoves()` order, so the search is node-identical. `pvs()`, `quiescence()` and perft
  use it in check; before, ~35 pseudo-legal moves per in-check node were scored, sorted and mostly
  rejected by `DoMove` (88% illegal, a third of all `DoMove` calls, #739).
- The generator helpers take origin and destination masks in place of `onlyCaptures`. `[movegen]`
  pins the exact emission order of both existing generators.
- **Measured:** `Compare-Bench -Control`, 12 rounds, ordered pair against `663e2c5`: **Speedup,
  +16.1% nps [+15.6%, +16.7%]**, nodes identical; per position +4.6% (piece-endgm) to +34.8%
  (kiwipete). Above #739's 8.5-11% ceiling, which left out generating the illegal moves and, since
  #825, their TT prefetches. `Compare-SearchEquivalence` identical (6 positions, depth 12);
  perftcheck 561,568 of 561,641, every failure a rejected FEN. No Elo claim.

## 2026-10-15: Compare-Bench Speedup judged per arm, on log contrasts (#827)

### Changed
- `Compare-Bench.ps1` contrasts are now means of per-round log nps ratios, printed as
  100 × (e^v − 1) %. Means of percentage ratios read above zero for identical arms (Jensen): three
  equal arms at ±30% noise read +9.9% against each other, every lower bound positive. With
  `-Control` the reference is the geometric mean of baseline and control.
- **Speedup** needs both per-arm lower bounds (vs baseline, vs control) > 0 and, when the A/A
  interval excludes zero, the lower one above the steady |A/A mean|. All gates compare log values.
  The A/A ±0.5% band is now a WARNING (own constant `$ControlBandPct`, `ControlBand` in
  `metadata.json`), not a veto; a clear gain no longer needs a 60-round rerun to earn the label.
  The report names the failed condition when the reference's lower bound is > 0.
- One predeclared Speedup on a `New-OrderedBuildPair.ps1` pair now confirms a speedup
  (`regression-check.md`); the plain series is optional.
- Replayed from raw CSVs: #825 spike (12 rounds) No slowdown → Speedup; #825 ordered 12 rounds
  Speedup → No slowdown (vs baseline [−0.01, +1.44]); #825 ordered 24 rounds No slowdown → Speedup.
  #725's raw data is gone. The other verdict thresholds are unchanged.

## 2026-10-15: Early TT prefetch from the predicted child key (#825)

### Changed
- `pvs()` and `quiescence()` prefetch the child's TT bucket ahead of their pruning guards (after delta pruning in qsearch), from
  `Board::KeyAfter(move)`, a prediction exact for every move but en-passant captures. `DoMove`'s
  prefetch stays as the fallback. This is the variant #776 measured at −1.43% and dropped; it wins
  now because #822 removed most of the work the late prefetch hid behind, and because both helpers
  are force-inlined (left to the inliner, `KeyAfter` stayed out of line and gained nothing).
- Search equivalence identical; ordered-pair bench, 24 rounds with control: +1.02% nps
  [+0.76, +1.28] vs baseline, +1.20% [+0.96, +1.44] vs control. Elo unmeasured.
- `KeyAfterTests.cpp` compares the prediction with `DoMove`'s key at every move of depth-3 walks.

## 2026-10-12: InCheck tests one square instead of building the attack map (#822)

### Changed
- `Board::InCheck()` and `WaitingSideInCheck()` share `king_attacked()`, which asks
  `MoveGenerator::AttackersTo` about the king's square instead of building the attacker's whole
  `GetAttackBoard`. Answers are identical (search equivalence identical, perftcheck clean);
  bench +1.57% nps [+1.24, +1.89], against a CPU-profile ceiling of ~10%.
- `InCheckTests.cpp` compares both against the attack map at every node of depth-3 walks, and
  each walk's node count against python-chess.

## 2026-10-12: Lab tooling: wall-clock script, pooled revisions, PR retitling (#818)

### Added
- `Compare-WallClock.ps1`: #636's fixed-depth wall clock as a script. `Threads=1`, depth 14 over
  `Tests/profile-screen.fen` by default, in chunks of 10 with the first build alternated per
  chunk; reports the mean per-position time ratio ± 2 SE, totals, the order split, #636's
  lab-declined gate and a ledger line, with the quiet-window phase plan. Refuses a build that
  answers other positions than it was given, or a 0 ms search.

### Changed
- `pool_pentanomial.py` prints `Revisions: candidate <sha>, reference <sha>` from the match logs'
  `Results of` lines, and refuses a batch whose logs name different revisions or only some name
  any. `Measurements/README.md` now copies a lab row's revisions from that line.
- `New-PullRequest.ps1 -Title` on an open PR replaces a differing title, and the update path
  says which of title and body it changed. Before, a changed `-Title` was silently ignored, so
  #813 merged as "default off" after the default flipped.
## 2026-10-12: Nightly drops duplicate lint-script self-tests

### Changed
- `nightly.yml` `lint-deep-linux` no longer runs "Validate lint scripts"; `lint-tree` runs the same
  step on the same runner and LLVM. Saves ~19 s per Nightly.

## 2026-10-12: Script self-tests fail on any error

### Fixed
- `Run-EloMatch.ps1 -SelfTest`: its 11 `Get-MatchVerdict` cases threw a StrictMode error on an
  undefined optional key and were skipped while the script exited 0. They now run and pass.
- `Validate-PrePR.ps1` (changed-script and `-AllSelfTests` paths) and the CI "Validate lint
  scripts" steps run self-tests with errors terminating, so an uncaught error fails the self-test
  whatever its exit code.

## 2026-10-12: Log-based LMR reduction base (#809)

### Added
- `LmrLogBase` / `LmrLogDivisor` (`SearchTuning::lmr_log_base` / `lmr_log_divisor`, hundredths,
  default 100 / 150): R = 1.00 + ln d · ln m / 1.50, then the unchanged `max(1, ·)`, `d-2` cap
  and history shift. It replaces the sqrt base, which #730 measured on the cap for 99.0% of
  reductions; the triage probes put 55% of reduced-search nodes at depth ≥ 5, where a log base
  moves off it. Lab: +15.1 ± 3.2 Elo on 24,984 fresh-opening games against the sqrt base. The
  screen, discarded after losing a shard, ranked the arms by aggressiveness: 0.75 / 2.25 −4.1,
  1.00 / 1.75 +14.3, 1.00 / 1.50 +15.2. `LmrLogDivisor=0` restores the sqrt base.

### Changed
- `resolve_limits()` clamps the root depth to `MAX_PLY - 1`; no deeper search could complete.
  `game_settings.json` now rejects a search depth ≤ 0, which the clamp would read as 255.

## 2026-10-11: Nightly coverage report (#156, slice 2)

### Added
- `nightly.yml` `coverage` job (Windows clang-cl): runs `Get-Coverage.ps1`, writes the total and
  per-file table to the step summary and uploads the annotated-source HTML. Report-only; a ratchet
  is a later decision, made from these figures. `Get-Coverage.ps1 -Markdown <file>` writes the table.

## 2026-10-11: Measured test coverage (#156, slice 1)

### Added
- `STRAT_COVERAGE` CMake option (clang-cl only, refused elsewhere), the `windows-clang-cl-coverage`
  preset, `build.ps1 -Coverage` and `Scripts/Get-Coverage.ps1`: LLVM source-based coverage of the
  test binary. Fast-tier baseline **79.3% of engine lines**, 83.3% of branches (a few lines vary
  between runs, from thread timing); the instrumented tests run in ~6 s. Report-only; the nightly
  job is slice 2.

## 2026-10-11: Nightly ccache and off-the-hour schedule (#807)

### Changed
- `nightly.yml` builds reuse `build-and-test.yml`'s ccache keys, except `extended-tests` Debug,
  kept uncached as the one daily from-scratch build. First run (38131532660) against the
  uncached one (38128748003): `sanitize-extended` Build 288 → 7 s (job 6m19 → 1m49),
  `extended-tests` Release 180 → 2 s, perft and tactical builds ~60-80 → 11-12 s, the
  `lint-deep-windows` database step 97 → 59 s (its ThinLTO link is uncached).
- Cron `0 3` → `23 1` UTC: GitHub's schedule queue had started the top-of-hour slot 6-7 h late.

## 2026-10-11: Singular negative extension removed (#803)

### Removed
- Singular negative extension, its `SingularNegativeExtension` option and `info string singular
  negext` telemetry (added default-off in #798). Lab at 2 plies **-2.87 +/- 3.06 Elo** at 26,640
  games (run 38093323606), after -1.46 at 1 ply; the pre-registered rule deleted it. The hash move's
  depth adjustment is back to a 0/1 singular extension.

## 2026-10-11: Design records named by plan kebab name (#801)

### Changed
- `Docs/Workflow.md` → Design records: records are `<issue> - <plan kebab name>`, e.g.
  `798 - singular-negative-extension.review.md`, instead of the issue title cut to ~80 characters,
  which broke mid-word and had to be truncated by hand. Existing records keep their names.

## 2026-10-11: Singular negative extension, default off (#798)

### Added
- Singular negative extension (slice 2 of #721), runtime int option `SingularNegativeExtension`,
  plies 0-2, default 0 (off). At a non-PV node with non-mate `beta`, when the singular verification
  fails high below `beta` and the hash move's TT bound still reaches it, the hash move is searched
  that many plies shallower, with no re-search. Lab at 1 ply **-1.46 +/- 3.54 Elo** at 19,980 games
  (run 38079265803, `Measurements/ci-per-change.md`), so it stays off; 2 plies is #803.
- `info string singular negext <n>`, printed only when non-zero.

### Changed
- The singular extension flag became a signed hash-move depth adjustment, `[-2, +1]`.

## 2026-10-11: Worktree shell note

### Changed
- `CLAUDE.md` → Shell Notes: run Bash commands bare from the worktree, and write scripts and bodies
  with Write rather than heredocs. The worktree guard refused about 50 such commands across the
  2026-10-09/10 sessions, and each refusal cost a full-context retry.

## 2026-10-11: Code review sized to the diff (#779)

### Changed
- `open-pull-request` §1: three code-review modes. **Inline** for a trivial, already-verified fix.
  **Light**, one subagent on a cheaper model (Claude `sonnet`, Codex Luna 6), for other diffs
  without a hard trigger. **Full**, the existing two subagents on the session model, for
  Engine/Build tier, new executable files, deletion or guard changes, and changes to what a
  measurement means. The mode replaces only `code-review`'s dispatch step. Nearby debt is checked in
  every mode, and a stale comment slipping past now and then is accepted. `eval-reviewer` and
  `search-reviewer` are unchanged and stay on the session model.

## 2026-10-10: Singular multi-cut, on by default (#795)

### Added
- Singular multi-cut (slice 1 of #721), runtime option `SingularMultiCut`, default true. When a
  non-PV node's singular verification fails high and `singular_beta >= beta`, two moves reach the
  cutoff, so the node returns `beta` (fail-hard, no TT store) instead of searching every move. Never
  at a PV node or with a mate-range `beta`. Lab **+8.38 +/- 3.55 Elo** at 19,980 games (run
  38061055145, `Measurements/ci-per-change.md`); bench nodes -22.3%, nps unchanged.
- `info string singular multicut <n>`, printed only when non-zero; the `singular eligible` line is
  unchanged.

## 2026-10-10: Separate engine documentation ownership

### Changed
- Renamed `Docs/Engine-Readme.md` to `Docs/EngineGuide.md`: practical build/run, configuration,
  C++ usage and diagnostic output. Preserved telemetry field definitions and corrected logging
  setup and file-creation guidance against the current implementation.
- Architecture now owns the module/source map, state lifetimes and flows; EngineContracts owns
  exact obligations. Purpose statements, boundary links and maintenance guidance preserve that
  split. Removed duplicate algorithms, copied structs, stale limitations and historical figures.
- Updated README/CLAUDE navigation, Workflow runtime-file routing, the measurement skill and
  search-profile script help. Clarified lock-free TT probes/stores versus mutex-serialized clearing.
- Refreshed limit resolution/polling, TT prefetch lifetime, lazy move ordering, history-adjusted
  LMR and the Windows stack reservation in the architecture map.
- Kept the counter-build example in a separate profile directory, clarified evidence links and
  preserved README maintenance guidance in a source comment following PR review.

## 2026-10-10: Compare-SearchEquivalence accepts a profile build again (#792)

### Fixed
- `Scripts/Compare-SearchEquivalence.ps1` did not list `lmrhistory` among the `STRAT_SEARCH_PROFILE`
  lines, so a profile build compared against a default build always reported DIFFERENT (found by
  spike #792). The `-SelfTest` now reads the profile line names from `SearchTelemetry.h`, so a new
  profile line the list misses fails it.

## 2026-10-10: Lab run history and measured EBF in compare_lab_depth

### Added
- `Scripts/compare_lab_depth.py --history <StrengthLabPgn dir> [--runs ...]` prints one row per lab
  run: time control, game length, draw rate, plies before and after a decisive game's score reaches
  ±2.00, plies before ±1.00, how games end, and mean depth per engine, then game length on the
  openings every run played. It replaces the ad hoc scripts behind the Aug-Oct analysis: games grew
  from 111.6 to 123.6 plies on the same 9,990 openings, mostly in the balanced phase.
- `--measure-ebf <exe>` measures the effective branching factor from node counts on the run's own
  openings instead of the default 1.88. The default mode also prints each engine's depth mean,
  median and p10-p90.

### Fixed
- The last move's comment, which also carries the end reason (`{+M1/1 0.000s, White mates}`), was
  skipped. #776's depth delta reads +0.133 with it (was +0.132).

## 2026-10-10: TT bucket prefetch in DoMove and DoNullMove (#776)

### Changed
- `Board::DoMove` and `DoNullMove` prefetch the child's TT bucket (`prefetcht0`) once every hash
  update but the side flip is applied, so the key is exact and nothing is duplicated. `Board` holds
  an opaque `PrefetchTarget` (`{base, mask}`, default a 64-byte dummy with mask 0, so no branch);
  `AIPerplex` binds it to its own table after copying each search board and resets it after the
  helpers join. The search is node-identical (`Compare-SearchEquivalence` IDENTICAL at depth 12).
- `Compat.h`'s `StratPrefetch` uses `__builtin_prefetch` on clang and GCC: clang-cl compiles
  `_mm_prefetch(p, _MM_HINT_T0)` to `prefetcht2`.
- `New-OrderedBuildPair.ps1` also holds `Board::DoMove` and `DoNullMove` at identical addresses.
- `Scripts/compare_lab_depth.py` reads a lab run's effective speed from the depth its games reached:
  #776's games searched +0.13 plies deeper, about +8.7% effective speed against the bench's +3.2%.
- Variant C (the search predicts the key with `Board::KeyAfter` and prefetches before `DoMove`) was
  measured and abandoned: −1.43% [−1.54%, −1.31%] nps on an ordered pair. B, on an ordered pair with
  all four hot functions pinned (`Compare-Bench -Control -Rounds 60 -Affinity 4`), measured
  **+3.19% [+3.03%, +3.35%]** against the baseline. The run's A/A failed (−3.13%) because the
  control arm alone ran slow, and two reruns showed no standing offset, so the owner accepted the
  baseline comparison. CI lab: **+16.58 +/- 3.07 Elo** against the merge base (26,640 games, 18 of 18
  shards favour it).

## 2026-10-09: Design records kept beside their reviews (#788)

### Changed
- `StratChessSupport\Reviews\` is now `DesignRecords\`. Closing a plan (skill `exec-plan`) copies
  the plan and its `.progress.md` ledger there before deleting them, and a design review (skill
  `cross-agent-review`) copies the doc as reviewed beside its review. Files are named
  `<issue> - <Title>`, and a redesign freezes a `v1` record before the rewrite. The naming and
  lifecycle rules are in `Docs/Workflow.md` → Design records.

## 2026-10-09: Ordered build pair aligns a second resized hot function (#784)

### Changed
- `New-OrderedBuildPair.ps1` places cold spacers (pinned functions from translation units off the
  search path) before each resized hot function after the first. Their sizes add up exactly to the
  previous hot function's size change, and they go in the order file of the image whose function
  is smaller. A change that resizes both `pvs()` and `quiescence()` can now get a
  placement-controlled pair. The placement check is unchanged and still decides. #776's prefetch
  failed the pair before this change and passes it with one 64-byte spacer.

## 2026-10-09: Workflow guards scoped to CI configuration diffs (#781)

### Changed
- `Test-WorkflowTimeouts.ps1` and `Test-WorkflowCcachePaths.ps1` take `-BaseRef`: they check
  nothing unless the diff touches a workflow (timeouts) or a YAML file under `.github/` (ccache
  paths). CI's `classify` and `Validate-PrePR.ps1` pass it; nightly runs both over everything.
- The scope decision is one library, `GuardScope.ps1`, shared with `Test-ScriptTraps.ps1`. A
  change to a guard, `Get-ChangeTier.ps1` or `GuardScope.ps1` runs the guard's self-test and
  checks everything, as does a failed diff. `Test-ScriptTraps.ps1 -SelfTest` covers its decisions.

## 2026-10-09: Script trap guard scoped to changed scripts

### Changed
- `Test-ScriptBinding.ps1` is now `Test-ScriptTraps.ps1` and also fails on one variable spelled two
  ways in one scope (write-powershell rule 2), which shipped in four scripts.
- With `-BaseRef` it checks only the changed `.ps1` files, untracked ones included, so a diff
  without one checks nothing. It checks every script when it or `Get-ChangeTier.ps1` changes, or
  the diff fails (now an explicit `DiffFailed` on `Get-ChangeTier.ps1`'s result). Nightly runs the
  whole tree. Its `-SelfTest` covers the scoping against a throwaway git repository.
- `Validate-PrePR.ps1` runs it ahead of the fast paths, so a Tooling-tier script change is now
  checked locally; it ran on Build and Engine tiers only.
- `Run-EloMatch.ps1`: `$book` is now `$bookPath`, the one existing hit.

## 2026-10-09: Get-Worktrees -Prune fix

### Fixed
- `Get-Worktrees.ps1`: a `$mainCheckout` flag overwrote `$MainCheckout`, since variable names are
  case-insensitive. From the second worktree on, `git -C` ran against `False`, so drift lines
  vanished and `-Prune` crashed on any populated directory. It also failed when every file was ignored, because
  `Mandatory` rejected the empty list (`[AllowEmptyCollection()]`).
- `write-powershell` rule 2 now covers a same-scope overwrite, not just a function local shadowing
  a parameter, and `reference/traps.md` §2 carries an AST audit snippet.

## 2026-10-09: CpuProfiles support folder (#775, slice 5)

### Changed
- `Docs/Workflow.md` → Support folders: a `CpuProfiles\` row for kept CPU-profile traces and
  their binaries, starting with #775's TT-prefetch profile. The spike's result went to #776.

## 2026-10-08: Support-folder table and Changelog date check

### Changed
- `Docs/Workflow.md` → Support folders: the `StratChessSupport` table, and how to move `Deps\`
  without stranding build trees (#768 broke the spdlog clone).
- `Sync-Master.ps1` warns about a Changelog header added in the last 10 merges whose date
  differs from its Copenhagen merge day; the cleanup scripts' `-SyncMaster` runs it.

## 2026-10-08: Absolute nps by toolchain (#753, slice 2)

### Added
- `Measurements/local.md`: one-off absolute nps on `main` @ c5879027e. GCC/WSL is -6.9% and
  MSVC -23.4% against clang-cl. Node counts are identical across all three toolchains.
  Trend only.

## 2026-10-08: Validation and agent guidance

### Changed
- Local pre-PR hot-code alignment runs for both Build and Engine tiers, including mixed
  build/source changes; self-tests cover tier selection, Force, and failed builds.
- `AGENTS.md` supports skill instructions without a Skill tool and distinguishes adapters
  from standalone skill entries. The design template defers its trigger to `CLAUDE.md`.

## 2026-10-08: Local caches and test assets move into StratChessSupport

### Changed
- The sibling folders beside the main checkout move under `StratChessSupport\`, dropping the
  `StratChess` prefix: `Deps` (FetchContent, `build.ps1`, `Measure-CpuProfile.ps1`), `Ccache`
  (`build.ps1`), `Equivalence` (`Compare-SearchEquivalence.ps1`) and `EngineTesting`
  (`Run-EloMatch.ps1`, `Run-PerftCheck.ps1`, `analyze_external_quality.py`). Docs updated to match.
- An existing build tree keeps its configured `FETCHCONTENT_BASE_DIR`; reconfigure it with
  `-D FETCHCONTENT_BASE_DIR=<repos>/StratChessSupport/Deps` or delete it. A `-BaselineRef` older than this change builds with its own `build.ps1`,
  which still uses the old `StratChessDeps` and `StratChessCcache` paths.
## 2026-10-08: Cross-agent review files live in StratChessSupport\Reviews

### Changed
- Skill `cross-agent-review`: a design doc, plan or PR review is a file in `StratChessSupport\Reviews\`
  beside the main checkout (`pr-<n>.review.md`, `<artifact>.review.md`), kept after landing. It used
  to sit beside the artifact in the worktree, and PR reviews had no channel; #766's landed in `build/`.
- `Docs/Workflow.md`: PRs are not sent by default; the owner may route one. `exec-plan` no longer
  deletes a `.review.md` with the plan.
- `Docs/agents/issue-tracker.md`: body files go in the harness scratchpad, else the worktree's
  gitignored `build/`; Codex found `.codex/` read-only in its sandbox.

## 2026-10-07: GCC nps comparison in WSL (#753, slice 1)

### Added
- `Scripts/Compare-BenchLinux.ps1`: builds two refs with GCC Release in WSL Ubuntu-26.04 (the
  strength lab's toolchain) and runs `Compare-Bench.ps1 -Control` on them inside WSL under `pwsh`,
  with binaries and outputs on ext4. Reported as a trend: there is no GCC ordered pair.
- `Compare-Bench.ps1` reports each arm's median aggregate nps, and `-TrendOnly` replaces the
  verdict with the interval.
- `Scripts/WslBuild.ps1`: the WSL build library, moved out of `Measure-CpuProfile.ps1` and shared
  with it; compile flags are a parameter (`-g` for profiling, none for the bench).

## 2026-10-07: Windows search stack headroom (#737)

### Changed

- Both Windows executables reserve 8 MiB of stack across MSVC and clang-cl configurations,
  giving recursive search more headroom. Initial stack commitment and Linux link settings stay
  unchanged; the reserve is a precaution, not a proven worst-case bound.
- Quiescence ordering comments qualify scratch lifetime by whether the compiler leaves the helper
  out of line. Nearby historical comments were corrected separately.
- Validation: both shipping PE headers report an 8 MiB reserve and unchanged 4 KiB commitment;
  Windows extended tests, tactical stability, self-play and UCI search/stop at Threads=1/4 passed.
  Linux Debug builds and fast tests passed without the Windows linker option. Release reproducibility
  compared 110 byte-identical artifacts. No Elo or nps study was required by the triage scope.

## 2026-10-07: Citation check in PrePR; coding standards leave CLAUDE.md

### Added
- `Scripts/Test-Citations.ps1` (was `Test-AgentDocs.ps1`) also fails on a broken Markdown link or
  anchor, and on a C++ comment citing an issue or PR. `Validate-PrePR.ps1` now runs it on every tier;
  the nightly job stays as the backstop.

### Changed
- `Docs/agents/simplify.md` becomes `Docs/CodingStandards.md` and absorbs CLAUDE.md's Development
  Guidelines; it is the code reviewer's one standards source. CLAUDE.md keeps a pointer and the
  dependency-approval rule.
- 97 code comments that cited an issue or PR now describe the code instead.
- CLAUDE.md drops lines a skill already carries or that restate default agent behaviour.

### Removed
- `Engine-Readme.md`'s pointer to delta/SEE pruning constraints `EngineContracts.md` never held.

## 2026-10-07: Coding-standards docs pruned; code review reads EngineContracts

### Changed

- `open-pull-request`: the Standards reviewer now receives `Docs/EngineContracts.md` for a diff
  under `StratEngine/`.
- `Docs/EngineContracts.md`: dropped entries that are trivial, describe code without constraining
  it, or repeat a header or source comment (`Move` equality, `MoveFormatter`, `IterationPolicy`,
  continuation, late move pruning, quiescence ordering) or `Architecture.md` (`AIPerplex`
  ownership, `Board` metadata); trimmed history from the contempt entries.
- `CLAUDE.md`: keeps only the aborted-frame tripwire, now naming both exemptions; drops the x64
  note, two stale guidelines and the `.ps1`-editing note `write-powershell` already carries; adds
  standard-library and clarity-over-micro-optimisation guidelines. `Measure-UciLatency.ps1` moved
  to `measure-strength`.

### Removed

- `Docs/Developer Guidelines.md`: duplicated `CLAUDE.md` or gave no actionable guidance.
- `Docs/Roadmap.md`: untouched since July; its targets and decision framework predate the issue
  tracker and Lazy SMP, and its label list repeats `Docs/agents/triage-labels.md`.

## 2026-10-07: Measure-CpuProfile.ps1 -Linux, the strength lab's profile (#740, slice 2)

`-Linux` profiles GCC 15 Release builds plus `-g` in WSL Ubuntu-26.04 with
`perf record -F 1000 -e cycles:u` and `perf report --no-children --sort sym`, into the same area
table. Each ref is exported with `git archive` (a dirty worktree through a temporary index), built on
WSL's ext4 and deleted; WSL is driven through a generated LF `.sh` with `wsl --exec`. perf cannot
write to `/mnt/c` ("Bad address"), so it records on ext4 and the file is copied out. No `-Callers`.

- **Acceptance (79c3217 → origin/main 5a7e94e, depth 13, 2 baseline runs):** TT locks 35.7% → 0.0%
  (baseline spread 0.9), the lock-free TT of #748. Nodes identical across all 3 runs.

## 2026-10-07: Agents announce quiet windows before measurements (#743)

### Changed

- Measurement guidance requires a concise chat estimate of quiet duration and local end time at
  launch, identifies quiet steps in plans, and waits for go before long runs or deliberately quiet
  retries after unstable short results. Latency and CPU profiling follow the same route.

## 2026-10-07: `build.ps1` no longer fails a correct build after a `CMakeLists.txt` edit

### Fixed

- An edit to `CMakeLists.txt` that changes no compile or link command makes ninja regenerate
  `build.ninja` and leave both executables alone. Their mtime then stayed behind `CMakeLists.txt`,
  so `build.ps1` failed with "older than CMakeLists.txt even after building it" and no compiler
  error, until someone deleted the executables. When `CMakeLists.txt` is the only newer source,
  `build.ninja` is newer still and still builds the executable, the build now gives the executable
  `build.ninja`'s mtime (`Test-StaleOnlyByRegeneration`). A newer source file, a regeneration that
  never happened, a renamed target's orphan or a `CMakePresets.json` edit still fails.
- `Get-BuildArtifact.ps1` reads the same mtimes, so once `build.ps1` has built an executable it no
  longer reports it stale. One a verb did not build still warns, as before.

## 2026-10-07: Catch2 v3.16.0, and a dependency-handling doc

### Changed

- `Catch2` v3.15.3 → v3.16.0 in `CMakeLists.txt` and the thirteen `actions/cache` keys. spdlog
  v1.17.0 and nlohmann/json v3.12.0 are already current upstream.
- Validated: `StratChessEvolved.exe` is byte-identical to the build before the bump, because Catch2
  links only the test binary. The fast tier still passes with the same 790 test cases and 295,810
  assertions, and Catch2's unity batches compile cleanly under clang-cl.

### Added

- `Docs/Dependencies.md`: the bump procedure, what each dependency's bump must prove, and the
  tripwires in its consumption settings. `Workflow.md` and `CI.md` point to it.

## 2026-10-06: Lock-free transposition table (#747)

`TranspositionTable` no longer takes a per-bucket `std::shared_mutex` on every probe and store. At
`Threads=1` the locks cost 9.4% of CPU on clang-cl and 32.9% on Linux/GCC (#719). Each 16-byte entry
is now two relaxed `std::atomic<uint64_t>` words, `key ^ payload` and `payload`, and a probe accepts
a slot only if the two words decode to its key. The bucket layout, the replacement policy and the
Threads=1 search are unchanged. The lock array is gone: 16 MiB on Windows and 112 MiB on Linux at
`Hash=192`.

Racing stores can lose an entry, or leave a slot holding one word from each store. Such a slot decodes
to a pseudo-key, which under the random-Zobrist model matches a probe no more often than a stored key
does. The owner accepted that residual risk at design review. A probed move stays a hint, matched
against generated moves. `entry_count`/`pv_count` are removed: without the bucket lock they could not
be kept exact, and only tests read them. `clear()`'s early-out reads a `written_since_clear` flag.

- **Equivalence:** identical node counts and best moves against 79c3217 (6 positions, depth 12).
- **nps (clang-cl, ships):** +3.28% [+2.61, +3.95] on the placement-equalised pair with an A/A control
  (Speedup), against the 9.4% ceiling. **Linux GCC 15:** +10.0% (paired median of 12 rounds, context
  only), against a 1.49× ceiling.
- **Codegen:** no `lock`-prefixed instruction or fence in `pvs`, `quiescence`, `probe` or `store` on
  either toolchain.
- **Tests:** deterministic mixed-pair tests and a `[tt][smp]` four-thread stress test. Both fail with
  the XOR removed, and the TT tests are TSan-clean on GCC 15.
- **Tactical stability, `Threads=4`:** 36/36 in all 10 runs, the same as before.
- **Strength lab, `Threads=1`:** +18.31 +/- 3.54 Elo over 19,980 games against 79c3217. The lab
  builds GCC, where the locks cost about 3× the CPU share they do on clang-cl, so the shipping gain
  is smaller.

## 2026-10-06: Strength lab records runner CPU use

Each match shard runs `.github/scripts/cpu_sampler.sh` beside fastchess. Once a minute it records
busy and steal across all vCPUs, busy per vCPU and the load average into `cpu.tsv` in the shard
artifact. `summarize_cpu.py` pools the shards into a "Runner CPU use" table in the lab report and PR
comment. It is evidence for sizing `concurrency` and `threads`: the runners' 4 vCPU are 2 physical
cores with SMT (`lscpu`). A missing sample file is reported and never fails a run.

## 2026-10-06: Strength lab summary prints interval bounds and shard agreement

`pool_pentanomial.py` now prints, under each pooled figure, the interval's bounds and whether it
spans 0, the shards favouring the candidate by score (the `Measurements/README.md` rule), and, when
the interval spans 0, the games the estimate would need to exclude it. The shard table is in
numeric order with each shard's score and side. A multi-arm run opens with one table across the
arms, with a rough note on how far selection may inflate the best: little when it leads the next
arm by more than 2 sigma, otherwise the expected maximum of the tied arms (a heuristic from three
screen-to-confirmation pairs). These were counted by hand for every ledger row until now.

## 2026-10-06: Strength lab `threads` input (#747 slice 3)

`strength.yml` takes a `threads` input, default 1, set as UCI `Threads` on both engines in place of
the hard-coded `option.Threads=1`. `setup` refuses `threads` × `concurrency` above the runner's
4 vCPU, so `Threads=4` runs at concurrency 1. The comparison preflight resolves and records the
chosen value and checks it against each engine's advertised `Threads` domain. Default runs are
unchanged; the only newly refused dispatch is `concurrency` above 4 at `Threads=1`.

## 2026-10-06: Measure-CpuProfile.ps1, a before/after CPU profile of two refs (#740)

`Scripts/Measure-CpuProfile.ps1 -Before <ref> -After <ref>` codifies the hand-run profiles of #719
and #725. It builds a `/Z7` clang-cl variant of each ref, then samples the bench positions under
VSDiagnostics, interleaved before/after/before. xperf self time is grouped into #719's areas, and the
output is a markdown table with the baseline's spread as its noise floor. `-Callers <regex>` splits
one symbol by caller from the butterfly view. `-Reanalyse <dir>` rereads saved traces.
`Scripts/QuietWindow.ps1` prints the phase plan and the QUIET NEEDED / Machine free banners, for
reuse by the other measuring scripts (#743).

- **Acceptance (#725 rerun, 2a6062b → 1f93312):** move ordering 23.4% → 17.5% (−5.9; #725
  published −6.8), sort symbol −7.1 (−7.8). The baseline arm lands within 1.3 points of #725's in
  every area; the after arm differs by up to 3.1 (evaluation). Within-run spread was ≤0.6, but
  one build moved about 1.3 points between sessions, so compare arms of one run only.
  `-Callers '_Sort_unchecked'`: pvs 77% → 53%, quiescence 22% → 47%.

## 2026-10-06: Lazy move ordering in pvs() (#725)

`pvs()` now brings only its first move into order before searching it
(`MoveSorter::ScoreMovesBestFirst`, one linear pass), and sorts the rest (`OrderRemaining`) only when
the loop reaches the second move. `ScoreMoves` keeps its full sort for in-check quiescence. All three
share one scoring loop and one comparator, so every node searches the same moves in the same order.

- **Why:** in a throwaway probe at `2a6062b` (8 bench positions, depth 13), 70.5% of scored `pvs()`
  nodes searched at most one move, and 17.0% searched all of them. On a comparison-count proxy,
  "pick one, then sort the rest" costs 0.475× a full sort; pure selection 0.91×; picking 2 or 3
  first is no better. The probe's diff, driver and raw output are in the design doc's appendix at
  `f1c6f98` (`.claude/plans/pvs-lazy-move-ordering.md`).
- **Unchanged search.** `Compare-SearchEquivalence.ps1` against `2a6062b` was identical (6 positions,
  depth 12), as was a pair of `-DSTRAT_SEARCH_PROFILE=1` builds under `STRAT_PROFILE_TIEBREAK_SEED=7`.
  GCC 15 and clang-cl candidates gave identical nodes and best moves on the 8 bench positions at
  depth 13.
- **Speed:** `Compare-Bench.ps1 -Control` gave a Speedup verdict twice. On the `build.ps1` pair it
  was +7.40% nps [+7.22%, +7.57%] (A/A −0.11%). On the `New-OrderedBuildPair.ps1` pair, over 60 rounds,
  it was +7.19% [+7.13%, +7.26%] (A/A −0.34%). Every position gained, from +2.65% (tactical-4) to
  +9.18%. No Elo run: the tree is node-identical, so only speed can move strength.
- **Profile (#725 comment):** the `std::sort` symbol fell from 15.3% to 7.5% of Windows samples and
  move ordering from 22.6% to 15.8%; on Linux GCC 15 ordering fell from 21.4% to 14.0%.
- **Not done:** lazy ordering in in-check quiescence (0.82× proxy on a fifth of the sort work, and the
  score array would have to live across the first child's recursion). Deferring the scoring itself
  (staged generation) would change scores, since the first child writes history and killers.

## 2026-10-05: Quiescence capture ties keep generation order (#727)

`MoveSorter::SortMovesByValue` now sorts with a stable insertion sort over precomputed MVV-LVA
values, instead of `std::sort`, and its unused `count`/`start` parameters are gone. `std::sort` left
equal values in an order its standard library chose: libstdc++ is stable only up to 16 elements, and
MSVC STL up to 32. A capture list of 17–32 moves could therefore search differently on Linux GCC
and on Windows clang-cl.

- **Cause confirmed at `cbfce87`.** Kiwipete at depth 13 was 8,666,705 nodes on Windows clang-cl and
  8,666,711 on GCC 15. With this change applied, GCC 15 gave 8,666,705, and all 8 bench positions
  matched Windows.
- **Shipping search unchanged.** `Compare-SearchEquivalence.ps1` against the merge base on Windows
  (depth 13, 6 positions) was identical. On the 8 bench positions at depth 13, node counts and best
  moves were identical across Windows main and candidate, GCC 13, and GCC 15.

## 2026-10-05: History-adjusted LMR reductions (#730)

A late quiet's LMR reduction now shifts by its ordering score (butterfly plus 1- and 2-ply
continuation history) divided by `SearchTuning::lmr_history_divisor` (UCI `LmrHistoryDivisor`,
default **64**, 0 = off). The shift is applied after the `depth - 2` cap and clamped to `[1, cap]`,
in the new pure `lmr_reduction()` in `AIPerplex.h`. Default 0 was node-identical to the merge base
(`Compare-SearchEquivalence.ps1`, 6 positions, depth 12). The profile build prints a new
`lmrhistory` line, and `Compare-SearchProfile.ps1` reports it, showing a build without the line as
n/a.

- **Reach probe (depth 12, 200 positions, one seed).** The base reduction sits on its cap for 99.0%
  of reductions, and late quiets carry small scores. The first guesses, 4,096 to 16,384, reached
  0.0005-0.14% of reductions, so the lab arms were 512, 256 and 64 (2.2%, 3.4% and 5.8%).
- **Lab, three arms against the merge base** (run `37289918389`, 6,660 games each): 512 +2.5 ± 6.2,
  256 +3.6 ± 6.3, **64 +10.2 ± 6.3**. 64 is best of three, and its interval is not corrected for
  that selection.
- **Screens at 64.** At depth 12 with 8 seeds, nodes rose 23.7% ± 1.9% and late-cut work 23.9% ±
  2.9%. The adjustment reduced less on 5.7% of reductions and practically never reduced more. At
  fixed depth 14 the wall clock was 1.65× ± 0.13 per position. The extra tree cost time at fixed
  depth but gained in timed games, as with singular extensions.
- 64 was the strongest and smallest divisor tested, so smaller divisors are unmeasured.

## 2026-10-05: `StratEngine/Tests/` renamed to `StratEngine/Tools/` (#251)

The directory holds production code — `Perft` behind UCI `go perft` and the CLI `perft` mode,
`TacticalTestRunner` behind the CLI `tactical` mode — not tests. The CMake glob comment no longer
cites the retired `.vcxproj` files. The Release engine binary is byte-identical before and after.

## 2026-10-04: CPU profiling recipe (#719)

`Docs/Workflow.md` → Profiling: where the time goes. Linux uses `perf` in WSL Ubuntu-26.04 with GCC
and `-g`. Windows uses `VSDiagnostics` (no elevation) plus `xperf` on a clang-cl tree built with
`/Z7`. That tree is needed because a public-symbols-only PDB misattributes the samples of
LTO-internalised functions.

The first profiles found two areas out of range:
- the TT's per-bucket `shared_mutex`, at 32.9% of CPU on Linux and 9.4% on Windows (#250);
- move ordering's full `std::sort`, at 15.9% on Windows (#725).

## 2026-10-04: SEE pruning margin knob (#398, slice 1)

`SearchTuning::see_pruning_margin` (UCI `SeePruningMargin`, default 0, domain `[0, 900]`): quiescence
SEE pruning now drops captures with `SEE < -margin`. Non-negative because `read_uci()` refuses a
sign; a negative `threshold` field would have bound from JSON and been ignored over UCI. Default 0 is
node-identical to the previous build (`Compare-SearchEquivalence.ps1`, 6 positions, depth 12). The
knob exists so the strength lab can screen margins 100 and 200 from one binary; no default changes
here. Tests pin the boundary at SEE -100 and -200 (kept at the margin, pruned one centipawn under)
and the +200 floor on a capture-promotion's SEE, which is why no margin needs a promotion guard.

Frequency probe (profile build, 8 bench positions, depth 12, Threads=1), margins 0 / 100 / 200:
total nodes 13.57M / 14.37M / 16.24M, qsearch nodes 4.12M / 4.58M / 6.39M, SEE prunes 1.76M /
1.83M / 1.33M, fixed-depth wall time 6.4 / 6.8 / 7.5 s at unchanged nps (2.11M / 2.13M / 2.16M).
The trees differ, so the restored share is read as prunes per qsearch node: 0.43 / 0.40 / 0.21, a
6% drop at 100 and 51% at 200 — far above the 5% park threshold, so the lab screen goes ahead.
Best move changed on 2 positions at 100 and 2 at 200. Node counts bound cost only; strength needs
the lab.

## 2026-10-04: Shared-/ORDER relink script (#717)

`Scripts/New-OrderedBuildPair.ps1` replaces #555's hand recipe for the relink that confirms a
`Compare-Bench.ps1` Speedup and escalates a Slowdown or Unresolved verdict. It reruns each built
tree's own link command (from `ninja -t commands`) into an output directory, and first proves the
relink faithful: the plain relink must be byte-identical to the tree's shipping exe. Engine functions
are then paired across the two maps, with anonymous-namespace hashes normalised and exception
funclets folded into their parent's size. The equal-size ones are pinned in baseline order, and
resized hot functions are placed right after them. The script fails unless every pinned function,
`pvs` and `quiescence` start at identical addresses. `metadata.json` records the paired, pinned and
matched counts and which hot functions trailed as resized. The tree's shipping exe, map and PDB are never written.

`Get-MapCodeSymbol` moved from `Test-CodeAlignment.ps1` into the shared `Scripts/LinkerMap.ps1`, and
now also reads the object column.

Validated on an A/A pair (`d48b066` in two worktrees: 1,211 of 1,211 paired functions pinned and matched, 18 s)
and on #711 against its base `ff6f5cc`, whose change resized `pvs`. There, 1,203 of 1,217 paired
functions were pinned, all of them matched, and both hot functions started at the same address.
`Compare-Bench.ps1` accepted both ordered pairs as node-identical. Pinning funclet names, as a first draft did, left 911 of 2,682
entries misplaced: `/order` moves sections, and funclet numbers differ between trees.

## 2026-10-04: Paired nps comparison script (#715)

`Scripts/Compare-Bench.ps1` replaces the hand-run paired `Run-Bench.ps1` series of the
measure-strength regression check. Agents had written nine one-off harnesses for it between
2026-09-14 and 2026-10-04, each with a different order and pass rule. The script runs a discarded
warm-up round, then a fixed number of rounds with balanced run order. Two arms alternate, and
`-Control` rotates all six orders of three arms, adding a byte-identical baseline copy.
`-Affinity` is optional. It keeps raw CSVs and `metadata.json`, and rejects the comparison on
any difference in nodes, best move or positions, or on a search under the time floor. The
verdict comes from a 95% Student-t interval over per-round aggregate deltas:

- **No slowdown** when the lower bound is ≥ −0.5%.
- **Slowdown** when the upper bound is < 0.
- **Unresolved** otherwise.
- **Speedup** when the lower bound is > 0, only with `-Control` and only while the whole A/A
  interval lies within ±0.5%. It is pending until a rerun after a shared-`/ORDER` relink agrees.

The `-SelfTest` covers schedule balance, warm-up exclusion, aggregation, the interval, the verdict
and every rejection, including per-arm noise that cancels in the baseline mean, falsified against a mutated warm-up
filter and an unguarded Speedup check. No engine change.

## 2026-10-04: Value-only iteration policy (#706)

`IterationPolicy` owns main-thread iteration acceptance, raw-metric derivation, retained-result
updates and soft-limit/mate continuation through two pure value transitions. `AIPerplex` keeps
search execution, clock acquisition, observer/logging side effects and emergency/SMP ownership;
soft-limit sampling still follows observer publication.

Eight policy tests previously constructed a Board, engine, 1 MiB TT, evaluator and worker state and
used friend access; quality tests supplied derived comparison/ratio fields themselves. Focused
tests now enter the production policy with encoded moves and scalar observations. Previously
untested move-change/node-ratio derivation, retained-state transitions and the one-extension rule
have independent expectations. Four representative mutations (second extension, move/ratio
derivation and interrupted last-move update) each fail those tests. No review-time or suite-time
saving is claimed. A public observer-stop test preserves depth-1 move/score/depth and rejects later
publication; clock ordering remains a source-review/header contract without clock injection.

Before syncing #712, single-thread search equivalence against `ec14213` was exact across 114 compared
lines, six positions at depth 12. Shipping clang-cl benchmarks used eight positions at depth 13, `Threads=1`, six
baseline-then-candidate pairs per series and discarded the first pair. All per-position main/qs/total
nodes and best moves matched. The kept aggregate nps deltas averaged -0.88% (sample SD 2.38 percentage
points; range -4.96% to +1.04%). Following the code-placement attribution recipe in #555, temporary
matched-order relinks gave identical PVS, quiescence, TT-store, SEE and move-ordering addresses;
the repeat averaged +2.34% (SD 1.09 points; range +0.84% to +3.50%). The negative result did not
survive placement attribution; no slowdown is demonstrated, and neither series establishes a speed
gain. Canonical shipping settings and both executables were restored byte-for-byte. Depth 12 was
discarded for falling below the 200 ms timing floor. The change makes no direct strength claim and
requires no Elo run.

After syncing #712, equivalence against `ff6f5cc` again matched all 114 lines. The same six-pair
shipping benchmark averaged +1.18% (SD 1.72 points; range -0.40% to +3.52%). Matched-order relinks
averaged -0.54% (SD 1.93 points; range -3.82% to +1.23%); pinning both engines to logical processor
2 averaged -0.40% (SD 0.69 points; range -1.23% to +0.26%). All position-level nodes and moves
matched throughout. These short-series spreads straddled zero and initially left the performance
gate inconclusive.

Claude's follow-up review and controlled shipping-binary measurement, supplied by the owner on
2026-10-04, closes that gate with **no slowdown**. It compared baseline `ff6f5cc`, candidate
`71a6e76` and a byte-identical baseline copy over 60 rounds at depth 13 on all eight bench
positions, pinned to logical processor 2. Round 1 was discarded; order rotated through all six
permutations. Claude verified fresh builds were byte-identical to the earlier measured binaries,
and every run retained identical position-level node counts and best moves.

| Comparison | Mean nps delta | 95% CI | Median |
|---|---:|---:|---:|
| Candidate vs baseline | +0.43% | [-0.01%, +0.88%] | +0.13% |
| Candidate vs baseline copy | +0.24% | [+0.06%, +0.42%] | +0.21% |
| Baseline copy vs baseline (control) | +0.19% | [-0.19%, +0.57%] | -0.02% |
| Candidate vs average of both baselines | +0.33% | [+0.06%, +0.60%] | — |

All eight positions were nonnegative (+0.06% to +0.76%); run slot had no observed effect, and
medians agreed with the means despite one noisy baseline round. Interpret the small positive
delta as placement noise, with no speedup or Elo claim. Claude found no correctness issues;
the owner accepted this evidence and requested marking the PR ready. The CSVs remain in Claude's
session scratchpad under `bench/`; these statistics are attributed to that report.

The subsequent #711 cleanup was integrated, preserving its naming and emergency handling with
the unchanged policy transitions. Fresh shipping equivalence against `6ef0884` matched all 114
lines across six positions at depth 12, `Threads=1`. The timing result above predates that sync;
the sync was checked for correctness without starting another timing series.

---

## 2026-10-04: Singular extension defaults retuned (#702)

`SingularMinDepth` defaults to 6 (was 8) and `SingularMarginFactor` to 1 (was 2): lab +20.07 ± 3.58
Elo on held-out openings (run 37154126192), picked from two multi-arm screens
(`Measurements/ci-per-change.md`). `SingularTtDepthMargin` stays 3.

---

## 2026-10-03: Singular extensions on by default (#95)

Singular extensions ship enabled: lab +22.90 ± 3.60 Elo (run 37020636422, `Measurements/ci-per-change.md`).
The `STRAT_SINGULAR_EXTENSIONS` CMake option, the `STRAT_SINGULAR_DEFAULT_ON` define and
`kSingularExtensionsCompiled` are gone; `singular_extensions_enabled` is a plain runtime Boolean
defaulting true. Every build now advertises `SingularExtensions` (default true) and the three
`Singular*` tuning knobs over UCI. The search tests now run the shipped configuration, singular
extensions included.

---

## 2026-10-02: Singular tuning knobs over UCI (#699)

A build compiling singular extensions in now advertises `SingularMinDepth` (1–256),
`SingularTtDepthMargin` (0–256) and `SingularMarginFactor` (0–1000) beside `SingularExtensions`, so
the strength lab can compare settings of one binary through `candidate_uci_options` without a
rebuild per point. The shipping build advertises none of them and refuses them as unknown.

To allow that, "unavailable" in `SearchTuning.def` now means "holds its default" for any field, not
only "a Boolean held off": `Validate` rejects an unavailable field that differs from its default, and
an unavailable Boolean must still default off. Both depth knobs' domains narrowed from `INT_MAX` to
`MAX_PLY`. The shipping build is node-identical to the merge base.

---

## 2026-10-02: Profile screen checkpoint/resume (#666, first slice)

`Compare-SearchProfile.ps1` checkpoints each validated search in a persistent run directory and
prints a copyable `-RunDirectory` resume command. Complete reruns reuse all searches; configuration
changes and corrupt results are refused. Full binary hashes, ordered position occurrences and
disjoint seed schedules identify the experiment, while a process-held lock prevents concurrent use.
Temporary writes and private engine working directories are cleaned after success/failure and on
resume. Completed checkpoints remain until the user records the measurement and deletes the run.
Refusals before experiment acceptance omit misleading resume advice, and unrelated directories are
rejected before creating a lock. Named helpers separate the contract, manifest, checkpoint validation
and search/commit steps; executable pinning and default run retention are documented in command help.

Recovery self-tests cover interruption, exact missing-request replay, numerical report identity,
configuration/corruption refusals and cleanup. A current-source clang-cl profile smoke run retained
3 of 32 searches, resumed exactly 29, and reproduced every original numerical report; a completed
rerun reused all 32. The manifest and transcripts occupied 78,385 bytes at depth 8. Windows binary
pinning and cross-process run ownership were verified. The idle-sleep guard is a subsequent slice.

---

## 2026-09-30: The TT advises transparent huge pages on Linux (#676)

On a Linux host whose THP mode is `madvise` (ubuntu-26.04 runners, WSL, most current distributions)
the TT and its lock array, 240 MiB at the default request on libstdc++, were backed by 4 KiB pages.
`TranspositionTable` now allocates both through `HugePageAllocator`: on Linux an allocation of at
least 2 MiB is 2 MiB-aligned and advised `MADV_HUGEPAGE`; smaller ones, such as the 1 MiB test
tables, are not rounded up. Other platforms keep the previous storage types: large pages on Windows
need a privilege no account has by default (#684), and the shared types benched 1.6% slower on the
shipping build with identical nodes (#685).

WSL Ubuntu-26.04, GCC 15.2, default hash: engine construction 83 → 21 ms; bench nps at depth 12
+3.5% with one binary toggling the advice, +6.9% median against `origin/main` (10 alternating rounds
each, ranges disjoint); `tactical stability 10` 36 → 8 s. Node counts and best moves identical.
On ubuntu-26.04 runners the Nightly `tactical-stability` step fell from 470–477 s to 116 s.

Rejected: `MAP_HUGETLB`, which needs a reserved hugetlbfs pool that no default host has, and
`GLIBC_TUNABLES=glibc.malloc.hugetlb=1`, per-process configuration every runner and user would have
to set. Under the common `defrag=madvise` the first touch of an advised region may compact memory
synchronously, so a fragmented host can see a slower table build; that cost falls at construction or
`setoption Hash`, never during search.

---

## 2026-09-30: Nightly Linux jobs on ubuntu-26.04 (#476, step 3b, PR #683)

The seven Linux jobs in `nightly.yml` run on ubuntu-26.04 (GCC 15.2); `lint-tree` and
`lint-deep-linux` use the image's LLVM 22, removing both apt.llvm.org install steps. The
`Run-Lint.ps1` parallel-overlap self-test raced `pwsh` startup against a 500 ms sleep; its fake
workers now wait (capped at 10 s) for a second active worker under `STRAT_TIDY_TEST_BARRIER`.
Accepted cost: `tactical-stability` rose to ~477 s from 93–169 s, all in default-TT construction
under THP `madvise`, until #676 removed it.

---

## 2026-09-30: lint-linux on ubuntu-26.04 with the image's LLVM 22 (#476, step 3a, PR #681)

`lint-linux` runs on ubuntu-26.04 and calls the image's `clang-tidy-22` / `clang-format-22` instead
of installing LLVM 22 from apt.llvm.org, removing the job's only apt-mirror dependency. `LLVM_MAJOR`
still pins the major: an image without 22 fails the step rather than switching majors. The job
drops its ~20 s install step.

---

## 2026-09-30: sanitize-linux on ubuntu-26.04 (#476, step 2b, PR #680)

`sanitize-linux`, the gate's slowest job, moves to ubuntu-26.04 / GCC 15.2 with a `-gcc15` ccache
key. It was held on 24.04 by the THP slowdown (#676) until #679 shrank test tables to 1 MiB. Warm
job 142 → 76 s.

---

## 2026-09-30: Every test engine uses a 1 MiB hash (#677, PR #679)

Zero-filling the 192 MiB default TT for each test engine dominated suite time, most under ASan and
on THP-`madvise` hosts. Fixtures, direct `AIPerplex` construction, `CreatePlayer` and the UCI
reporting tests now use 1 MiB; only the default-geometry test in `UCITests.cpp` keeps the full size.
`PlayerCreationOptions` gains an optional `hash_mb`; unset keeps the engine default, so `Game.cpp`,
UCI and the lab are unchanged. The rule lives in `Docs/TestDesign.md` → Test Isolation Rules.
`sanitize-linux` fast tier 91 → 71 s.

---

## 2026-09-30: tsan-linux on ubuntu-26.04 (#476, step 2a, PR #675)

`tsan-linux` moves to ubuntu-26.04 / GCC 15.2 with a `-gcc15` ccache key; `setarch -R` stays.
`sanitize-linux` was held back: 26.04's THP `madvise` mode slowed its fast tier 91 → 112 s.

---

## 2026-09-30: build-linux on ubuntu-26.04 (#476, step 1, PR #674)

`build-linux` (Debug and Release) moves from ubuntu-24.04 / GCC 13.3 to ubuntu-26.04 / GCC 15.2,
with ccache keys `ccache-linux-gcc15-{release,debug}`. Removed: the GCC >= 13 floor comment, since
#476 keeps no compiler-compatibility case. Trade-off: a cold GCC 15 Release build is ~9% slower than
GCC 13 (#676 comment).

---

## 2026-09-30: Continuation history orders quiet moves (#664)

Quiet moves were ordered by the butterfly `history[side][from][to]` table alone, which knows nothing
of the position's recent moves. Each thread now also keeps a continuation-history table indexed by
(piece, to-square) of the previous move and of the move two plies back, against the (piece,
to-square) of the quiet. A quiet scores its butterfly entry plus both continuation entries; the sum
stays below the killer tier. The table takes the same gravity bonus and malus as the butterfly
table, is aged by halving once per search, and lives on the heap (1.1 MB per thread). A null move
writes a sentinel key, so the child reads no continuation row.

`continuation_history_plies` (JSON tuning only, default 2) sets how many rows are read and written;
0 is node-identical to the previous engine.

Validation:
- `Compare-SearchEquivalence.ps1` at `continuation_history_plies=0` against `origin/main`: IDENTICAL.
- Four `[search]` tests: the gravity bound, a continuation entry outranking a larger butterfly
  entry, the null-move sentinel, and no table writes at 0.
- CI strength lab, 19,980 games at 10+0.1 against merge base `481aa97`: **+6.90 ± 3.60 Elo** (2
  plies). One ply alone measured +0.78 ± 3.58.
- Neither the depth-12 profile screen nor the fixed-depth wall clock predicted that. At depth 12 on
  `Tests/profile-screen.fen`, late-cut work fell 1.9% ± 2.7% (2 plies). Over the same 200 positions
  at depth 14, 2 plies took 6.2% ± 4.9% longer; on the 8 bench positions it was 5.2% faster in 9 of
  9 rounds.

## 2026-09-29: Opposite-coloured bishops with one or two pawns against none are scaled (#599)

`EndgameScale()` gave full value to K+B+P(s) vs K+B with the bishops on opposite colours. #618 found
lab games where the engine traded a won position into this ending. At depth 18 it scored the ending
+227 to +402, where the oracle scores it about 0.

`OppositeBishopsScale()` now scales it: 4/16 with one pawn, 8/16 with two. It applies only when there
is one bishop each on opposite colours, no other pieces, and the pawns are all on one side. The
defender must be pawnless: K+B is two men, which keeps the bound that quiescence's delta and SEE
guard (`MATERIAL_PRUNING_MIN_PIECES`) relies on. OCB with more pawns, a defender pawn, or an extra
piece stays unscaled; #660 found no repeatable wrong move there. Both constants are judgement values,
not tuned.

Validation:
- `[eval]` tests check the class four ways at its exact value, plus five complements. Reverting the
  classifier fails the class tests.
- The bench shows identical nodes and no measurable nps change.
- Decision replay at depth 18: the 4 in-scope #618 opportunities are recovered, 3 of them by the
  scale. All 17 won in-scope games keep a winning move.
- Reviews: eval-reviewer LGTM; design reviewed cross-agent.

Measurement: strength lab against `0c01b00`, **+1.23 +/- 3.54 Elo** (19980 games), non-regression.
In those games the candidate, as the side with the pawns, reached the ending 4 times, never by its
own move. The reference reached it 35 times and drew 21. Detail: `Measurements/ci-per-change.md`.

---

## 2026-09-28: History malus and gravity-bounded updates (#651)

`ThreadData::history` only rewarded: a quiet move that cut gained depth² up to a clamp, and quiets
searched before it lost nothing, so the table counted cuts rather than cuts per try and saturated at
`HISTORY_MAX`. Now a quiet cutoff also penalizes every quiet searched before it at that node
(a per-frame bitmap of moves whose child search completed, so pruned, illegal and excluded moves take
no malus). Both updates use a gravity step, `entry += delta - entry * |delta| / HISTORY_MAX`, which
keeps `|entry| <= HISTORY_MAX` without a clamp. Aging divides by 2, so negative entries decay too. A
quiet promotion that cuts no longer gets a bonus, which had landed on a rook or queen's entry for the
same squares. No runtime switch: bonus size, `HISTORY_MAX` and the aging cadence are unchanged.

Validation: 6 tests in `SearchHistoryTests.cpp`, each falsified by mutation; `search-reviewer` LGTM;
Engine-tier pre-PR gate passed. Measurement: strength lab against `5205819`,
**+13.20 +/- 3.61 Elo** (19980 games), gain. On the 200-position screen at depth 12, nodes fell 2.2%
and speed per node fell 2.5%, so fixed-depth wall clock was about neutral. The lab, not the tree,
carries the case: the first-move cutoff rate did not move, and why the change gains is not established.

## 2026-09-28: KBN conversion test disabled (#657)

`[endgame_conversion][slow]` gated on depth 12 alone, and the unmodified engine mates 0, 3, 4, 5 and 3
of its five starts at depths 10 to 14, so the gate measured where one depth lands. The case now
`SKIP`s with a pointer to #657, which tracks the redo.

## 2026-09-28: Profile screen grown to 200 positions and recalibrated

`Tests/profile-screen.fen` now holds 200 positions: the 4 book positions left out for tripping the
short-PV stop that #652 removed, 56 more from the 8moves_v3 book and 20 strength-lab endgames (24
endgames in all, up from 4). On the old positions, #652 changed 1 of 3,872 seeded searches, so the
earlier band was never inflated by it. The larger set narrows the default screen
(`-Seeds 8 -Depth 12`, about 24 min) to ±2.3% late-cut work and ±1.4% nodes, from ±3.6% and ±2.1%.
A 5% late-cut change is now caught 97% of the time, up from 77%. `Measurements/profile-screen.md`
records the calibration.

## 2026-09-28: Deepening no longer stops on a short PV (#652)

`should_stop_early()` stopped iterative deepening whenever the root PV was shorter than
`depth - depth/2`, reading that as a forced line. A PV also ends at any terminal node, an in-search
twofold repetition included, so the rule fired on repetition lines. For example, `go depth 16` on the
perpetual check `6k1/6p1/8/8/4Q3/2q5/r4PPP/6K1 w` stopped at depth 11. In timed play it fired after
the soft-limit gate too. In the lab PGNs, 1-3% of all moves were 0.00 moves played in under a quarter
of the side's median time, at a median depth of 9 against 12 for the rest. That is a proxy: the PGNs
carry no PV length. Now only a mate score, or a limit, ends deepening. Rejected alternatives:
excluding draw scores (contempt shifts them, and a 0 score is not proof of a repetition) and tagging
why a PV ended (machinery to keep a rule with an unproven premise). `assess_iteration_quality()`'s
short-PV rejection of interrupted iterations is unchanged.

Validation: a new search test on the perpetual failed before the fix (depth 11 of 12) and passes after
it. Engine-tier pre-PR gate passed. Measurement: strength lab against `f58f052`, **+2.89 +/- 3.48
Elo** (19980 games), non-regression; kept under the pre-agreed rule (keep unless the 95% interval
lies wholly below 0). In the same games, fast 0.00 moves fell from 2.10% of the reference's moves
(median depth 9) to 0.36% of the candidate's (median depth 20).

## 2026-09-28: Profile-screen noise calibration (#653)

Profile builds read `STRAT_PROFILE_TIEBREAK_SEED`, which breaks `ScoreMoves` ties by a seeded hash
of the move. It is a neutral ordering perturbation. Unset or 0 leaves the build node-identical,
checked on 38 positions at depths 12 and 16. `Compare-SearchProfile.ps1 -Seeds N` runs each side
under seeds 1..N and prints a Screen block: the mean per-position log delta of late-cut work and of
nodes, with ±2 standard errors taken from the seed spread. `Tests/profile-screen.fen` holds 120
calibrated positions. `Measurements/profile-screen.md` records the result. One run per side is
noise at about ±11-23% of late-cut work. With eight seeds per side at depth 12 (disjoint seeds,
about 16 minutes), the noise threshold is ±3.6% late-cut work and ±2.1% nodes. At that setting a
real 10% change is caught every time and a 5% change 77% of the time. Amplifiers: root best-move changes and LMR re-searches
(inherent), and the #652 short-PV stop, which neutral seeds trigger (a discontinuity).

## 2026-09-25: Search profile comparison script (#637)

`Scripts/Compare-SearchProfile.ps1 -Before -After` runs two `-DSTRAT_SEARCH_PROFILE=1` builds over
the same positions at a fixed depth (default 16), `Threads=1`, one process per position. It prints
before, after and delta for every #637 measure: nodes per iteration and effective branching factor,
aspiration, ordering, LMR, node types, null move, pruning, quiescence and best-move stability. Each
table is printed pooled, for the endgame and non-endgame groups (non-pawn material at most 13 per
side), and per position. It refuses a transcript missing a required profile line (a default build or an
older one), and a malformed line, naming the side and position. The built-in position set moved from `Run-Bench.ps1`
into `Scripts/BenchPositions.ps1`, which both scripts read.

Validation: a profile build compared with itself at depth 16 printed zero deltas on every row, and
its pooled rows reproduce #636's baseline (first-move cuts 93.1%, latenodes 33.0%, researchnodes
11.2%) and the first node-type baseline (cut frames 90.9%, null cutoffs 35.7%, 0.94 qs nodes per
root). Both orders of a default/profile pair are refused. `Run-Bench.ps1` rows are unchanged by the
move. Closes #637.

---

## 2026-09-24: Search profile counters: node types, null move, pruning, quiescence (#637)

A `-DSTRAT_SEARCH_PROFILE=1` build prints four more lines after each search. `info string nodetypes`
counts frames by depth band and expected Knuth-Moore type, tracked per ply, plus expected-cut frames
that failed low. `info string nullmove` counts attempts, cutoffs, completed failures and the nodes
inside them. `info string pruning` gives reverse-futility cutoffs by depth and frontier floors that
bound. `info string qsearch` gives main-search leaves, delta and SEE skips, and the maximum quiescence depth.
`Compare-SearchEquivalence.ps1` compares them only when both builds print them.

First baseline, depth 16 on the 8 `Run-Bench` positions (59.8M nodes): 1.4% of expected-cut frames
fail low; null move cuts on 35.7% of 1.43M attempts, and failed attempts hold 24.4% of all nodes;
reverse futility fires only at depths 1-3; 2,945 floor binds against 13.04M frontier skips; 0.94
quiescence nodes per leaf, maximum quiescence depth 20.

Validation: node-identical, default against `origin/main` and profile against default. nps, 5 kept
paired `Run-Bench` series: +0.04% (sd 0.39, range −0.46% to +0.46%); relinked with a shared
`/ORDER`, +0.53% (sd 0.51, range −0.31% to +1.05%), with `pvs` and `quiescence` at the merge base's
size and address. No slowdown. Second of two PRs for #637 items 3-7.

---

## 2026-09-24: Search profile counters: move ordering and LMR (#637)

A build configured with `-DSTRAT_SEARCH_PROFILE=1` prints two more lines after each search:
`info string ordering` (fail-high index bins, the late cut's move type, hash-move presence, and the
nodes spent before a late cut, by depth band) and `info string lmr` (reductions, re-searches,
confirmations, and the nodes inside each). The shipping build compiles the counting out; every write
site is `if constexpr`. `Compare-SearchEquivalence.ps1` compares the two lines only when both builds
print them, so a profile build checks against a default one.

Validation: default build and profile build both node-identical (equivalence IDENTICAL against
`origin/main`, and default against profile). A profile build at depth 16 on the 8 `Run-Bench`
positions reproduces #636's baseline table to every printed decimal. nps: 5 kept paired `Run-Bench`
series against the merge base read −0.32% (sd 0.34, range −0.76% to +0.07%). `pvs` and
`quiescence` are unchanged in size and moved 192 bytes; relinked to identical hot addresses with a
shared `/ORDER`, the delta read +0.09% (sd 0.82, range −1.13% to +0.89%). No slowdown. First of two PRs for #637 items 3-7; items 4-7 follow.

---

## 2026-09-24: Aspiration window telemetry (#637)

Every build now prints `info string aspiration iterations .. faillow .. failhigh .. fullwindow ..
failnodes ..` after each search: windows entered, fails by side, full-window fallbacks started, and
both trees' nodes spent in windows that failed. Counted once per window, so always compiled;
node-identical to the previous build, nps unchanged within noise. #637's other per-iteration items
(nodes per iteration, best-move stability) need no counter: at `Threads=1` they are read from the
`info depth` lines. First part of #637; the per-node profile counters and the comparison script
follow.

---

## 2026-09-22: UCI protocol output routed through an injectable writer (#605)

`UciWriter` (`StratEngine/UciWriter.h`) owns UCI's output: a line sink plus the mutex that
serialises `send()`, replacing a static function that wrote `std::cout` under a function-local
mutex. `UciHandler` takes one by `shared_ptr` at construction (`nullptr` ⇒ a stdout writer),
captured by value into the `go` observer and completion callback so neither can outlive a destroyed
writer regardless of destruction order; `Testing::Perft::divide` gained a sink parameter, closing a
lock bypass where it wrote `std::cout` directly. `cmd_perft` still stops and joins any running
search first — per-line atomicity does not stop a completion handler from interleaving lines into
the divide transcript (PR #606).

The two UCI test files' 85 `std::cout` redirection sites (`CoutRedirect`, `capture_cout`) are
migrated to an injected `CaptureSink`, and both helpers are deleted: a test now reads output
through the fixture's `capture()`/`output()`, never by swapping `std::cout`'s buffer while the
search thread may still be writing to it. No protocol byte changed and no per-node work was added,
so validation is the existing suite plus `Compare-SearchEquivalence.ps1` — no bench pass or Elo
match.

---

## 2026-09-22: A position dataset for evaluation questions (#593)

`Scripts/measure_eval_error.py` samples positions from the lab corpus with **no contested filter
and no loss conditioning** — the one population Tier 1, Tier 2 and #481 cannot measure — and joins
each to the engine's per-term `eval` breakdown, the engine's own search score, and a Stockfish
depth-20 score. It writes one JSONL row per position and stops there; the questions are asked
afterwards against that file.

It carried a statistics and verdict layer to begin with. Every finding that survived review came
from ad-hoc queries over the rows instead, and the built-in report produced a headline that had to
be withdrawn, so the layer is gone. Per-term correlation in particular cannot find a *missing* term:
a term that is absent has zero variance and is cleared by construction.

Three engine findings came out of the first dataset, filed rather than recorded here: king safety is
inert against its own design bound (#598), `EndgameScale` misses most drawn-despite-material endings
(#599), and a class of evaluation error survives depth 20 and 16x the oracle's nodes (#600). The
epic-level version — that no term has the dynamic range to separate a level position from a clearly
better one — is on #110.

No engine change and no Elo measurement.

## 2026-09-21: Mop-up aims at the bishop's corner in KBN vs K (#572)

`eval_mopup` rewarded driving the losing king toward **any** corner, which is correct for K+Q vs K
and K+R vs K, where every corner mates. Bishop and knight mate only in a corner of the **bishop's**
colour, so in half of all positions the one term that converts a won pawnless ending was steering at
the corner where no mate exists. Across a 19,980-game lab corpus 42 games reached K+B+N vs K and none
of the 18 that were not adjudicated away ended in a mate.

For that class alone the centre-distance component is now **replaced** — not supplemented — by
`MOPUP_KBN_CORNER_WEIGHT * MatingCornerProximity(...)`, one absolute difference that equals
`7 - Manhattan distance to the nearer mating corner` (`AbsDiff(file + rank, 7)` for a light-squared
bishop, `AbsDiff(file, rank)` for a dark one). Kept together, a wrong corner keeps its full
centre-distance bonus: a8, a7 and b8 all score 60 while b7 scores 40, a plateau with no improving move.
The class test runs behind the existing `mopup_active` early-out, so no node that is not already a
mop-up pays for it; it requires the winner to hold exactly one bishop and one knight, no rook and no
queen, and the loser to hold nothing but its king.

New `[endgame_conversion][slow]` tier (`EndgameConversionTests.cpp`, ~5 s): five KBN vs K starts — two
of them #572's tablebase-confirmed positions with the halfmove clock zeroed — played out by the
production search on both sides at depth 12. Reverting the corner component turns the tally from
**4 mated / 0 material lost** into **0 mated / 2 material lost / 3 clock expiries**: the old build
hands over the knight at ply 99 and the bishop by ply 115, reproducing both halves of #572
deterministically, including the material losses the issue had only inferred from game outcomes.

**The conversion is improved, not solved, and the gate says so.** No corner weight or search depth
converts all five starts — weight 10 / depth 12 fails the second, weight 20 the third, depth 16 the
fourth, and cost about 10 minutes against 5 seconds — because the term supplies the destination, not the knight
manoeuvre. So the test asserts in aggregate (no material loss, no stalemate, at least four of five
mated) and `WARN`s while the fifth is unconverted, rather than gating on whichever start happens to
convert today. The residual technique gap is #596; #572 closes with this.

No Elo match: the evaluation changes only in pawnless B+N-versus-bare-king positions, 42 of 19,980 lab
games and 24 of those adjudicated away, which no SPRT can resolve. Confinement instead —
`Compare-SearchEquivalence.ps1 -BaselineRef origin/main` is IDENTICAL across its six default positions
(102 compared lines), and over a pawnless mop-up set K+Q vs K, K+R vs K, K+Q+Q vs K, K+B+B vs K and
K+N+N vs K are all node-identical while K+B+N vs K diverges at depth 1, as intended. K+B+N vs K+B also
diverges, from depth 7 — its tree reaches the class once the defending bishop is captured, which is
the term working rather than the gate leaking. Bench over three paired runs: 2.37 M nps against
2.38 M, inside a ~3% per-build spread — no measurable cost, as expected behind the early-out.

## 2026-09-21: Most of Tier 2's faulted moves are horizon, not a missing evaluation term (#481 step 3)

The last open step of #481: when an outside judge faults a move, is the engine's own evaluation of
the better move higher or lower than its evaluation of the move it played? Higher means the
knowledge was there and the search did not deliver it; lower means the search worked and the
evaluation is wrong.

The instrument needs no engine change. Play each move, search the resulting position to the depth
the engine reached in the game, negate, compare. The published re-scope had named PV membership for
this, which does not separate the two categories — a move can be searched at full depth, scored
slightly lower and never appear in a PV — and had assumed #484's export carried the engine's PV,
which it does not; both were corrected on the issue before any compute was spent. `MultiPV` (#94,
`wontfix`) and `searchmoves` were both checked and neither is needed: with a single root move there
is no reduction relative to siblings, so a one-move root search and a search of the child at `D−1`
return the same value.

Each build was rebuilt from its own commit so the engine being asked is the one that played the
move. Re-searching the played move reproduces the score written during the game to a **median of
0.0 cp** — exact on 58% of rows, against a predeclared tolerance of 25 — which also puts the lab's
GCC/Linux build and this clang-cl/Windows one at the same fixed-depth scores.

On **4,129 rows** at game depth the verdict is flat: the engine prefers its own move 49.9% of the
time, the oracle's 20.1%, median gap −11 cp where the judge sees 211. That reading is consistent
with an evaluation that cannot separate them, and equally with a refutation beyond the horizon, so
**1,200 rows were re-scored six plies deeper** — median depth 15, past the depth-12 judge that
faulted them. **Half change class.** Search failure rises 20.4% → 53.5%, evaluation failure falls
50.3% → 25.8%, and the effect scales with the size of the mistake: 47% at 150–250 cp against 78% at
≥ 400 cp.

So the dominant cause is depth, not a missing term — and root move ordering and pruning are excluded
by construction, because this test forces the alternative to be searched. What survives is a named
minority: **310 rows, 25.8%**, still rate the wrong move higher after outsearching their judge, by a
median of 39 cp against a judged 196. That is the population an evaluation-error instrument should
be pointed at, and it replaces the assumption #593 was resting on.

Not quotable, and said so in both documents: the engine's gap stays an order of magnitude below the
oracle's even six plies deeper, which looks like a badly scaled evaluation but conflates
under-reporting with the fact that centipawns are not comparable between engines.

Cost: 67 s + 68 s for the full population and 363 s + 383 s for the deep sample, `--jobs 12`. The
throwaway scan scripts are not kept. `Docs/MoveQuality.md` gains **T5** and drops the paragraph
saying attribution was unanswerable from the export; `Measurements/move-quality-tier2.md` gains the
tables. A stale sentence demoting an earlier, removed T5 was deleted rather than rewritten — a
document states what is true now.

## 2026-09-21: The contested filter inflates Tier 2's phase gap but does not create it (#481 step 1)

The last of three mundane explanations for Tier 2's phase profile. The ±150 cp contested filter
selects on the engine's own score, so it is not independent of the quantity being measured, and it
bites unevenly by phase. Scoring every structurally eligible row of shards 0–1 with the filter lifted
— **249,552 rows over 2,220 games in 11.8 minutes**, one population from which the engine-contested,
oracle-contested and unfiltered views are all rebuilt — leaves the ordering intact. The filter keeps
94.8% of opening rows against 48.6% of endgame rows, but the endgame rows it discards carry *more*
loss than the ones it keeps, so it understates the endgame and widens the gap: `opening − endgame`
is 24.0 cp filtered against 18.7 cp unfiltered. The durable claim narrows from the ~2.5× the
published cells imply to **non-endgame play costing 1.7–1.9× the endgame**.

`Measurements/move-quality-tier2.md` gains the three-rule table, the loss-by-score-band table behind
the mechanism, and the engine-versus-oracle disagreement counts. `Docs/MoveQuality.md` takes the
conclusions: the three explanations are now stated as settled rather than as two-of-three, the
Tier 2 limit on the filter carries the measured size, and a stale forward reference to #483 in the
`noise` paragraph is replaced by the figure #483 produced.

Two further changes to `Docs/MoveQuality.md` at the project owner's request. **Inline corrections are
removed** — Finding 1's struck-through retraction and Finding 3's "not the ones #128 predicted" now
simply state what is true, on the rule that a document records current knowledge and its history
belongs in PR bodies and here. And a new **Outcomes** section records what the scans have changed in
`StratEngine/`: drawish-material scaling (#128, +1.98 ± 3.48 Elo over 19,980 games, an interval
containing zero), the mate-conversion fix (#571, ~0.02 Elo behind the lab's adjudication and taken
regardless), and the opposite-coloured-bishop scale factor the scan argued *against*. The pattern it
records is that the delivered value has so far been correctness the lab's adjudication hides from
Elo, rather than Elo. It is a short section by design, and deliberately uncomfortable while it stays
short.

Two fixes the owner spotted in the same read: a reference to "this table" that no longer had a table
after #588 moved the numbers to `Measurements/`, and the #483 forward reference above.

Spike artifacts are throwaway and stay in the session scratchpad; nothing from them is proposed for
the repository.

---

## 2026-09-21: Tier 2's phase profile survives a judge eight plies deeper (#483)

Tier 2 judges the engine with Stockfish at depth 12, roughly the engine's own search depth, so a
myopic judge scoring a myopic engine could have manufactured T2's phase ordering out of position
width rather than play quality — and unlike the contested-filter confound #481 tracks, no change of
population can detect it, because it is a property of the judge. Spike #483 re-scored a
phase-stratified sample at depth 20: 12,000 rows, 2,000 per build and phase, 3,766 games, under a
row-isolated protocol giving each depth its own `ucinewgame` so neither inherits the other's hash.

Every phase gains +6.8 to +10.1 cp at the deeper judge. That is a level shift, not the
phase-differential distortion the confound needed, and the ordering survives: endgame 22.3, middlegame
42.2, opening 48.0 for the candidate. The opening-to-endgame gap is unmoved (26.1 → 25.8 cp). The
opening-to-middlegame margin is not: it thins ~31% pooled (6.6 → 4.5 cp) and stops excluding zero for
the reference build, so T2's monotone claim is now quoted as *non-endgame play costs roughly twice
the endgame* rather than as the opening being worst specifically.

Three findings changed in `Docs/MoveQuality.md`. T2 separates its three mundane explanations, two now
excluded and one — the contested filter — still open, and drops the claim that #481's step 1 "settles
it"; step 1 excludes the selection confound only. T3's "floor of unmeasured size" becomes a
measurement: re-scoring moves a row's loss by 23.0 / 25.7 / 16.4 cp by phase, the size of the ACPL
means themselves, part of it systematic rather than instability. The Limits section's unsourced
"losses under ~30 cp are within its instability" becomes 13.6–21.3 cp among rows the shallower judge
scored under 150 cp. T1 is strengthened in passing — blunder rates rise at depth 20 rather than
dissolving — and T4 holds, the opening still agreeing less than the middlegame.

Two things fell out that were not the question. Full row isolation reproduces the published cells to
0.6 cp in the opening and middlegame and 2.3 cp in the endgame, bounding how much Tier 2 rests on the
within-game hash chain #582 measured. And depth 12 costs 46 ms per search cold against the 2.44 ms it
costs warm in the production protocol — a 19× gap that invalidated this spike's own pre-run estimate,
caught by the pricing pilot before the run committed. 47 minutes end to end on a 24-core box, inside
its 60-minute budget; the tooling was throwaway and is not kept.

## 2026-09-21: The Tier 2 opening bucket is not a book-exit artifact (#590, #583)

The lab's games start from an EPD book position at fullmove 9, so Tier 2's finding that the engine
plays worst in the opening could have been an artifact of the rows just after book exit rather than
a property of the engine. Spike #583 split every cell by plies since book exit and measured the
reverse: opening ACPL rises 27.2 → 33.2 → 45.7 cp across the `0-3`, `4-9` and `10+` bands, on
disjoint intervals in both builds, and `10+` — 63% of the bucket — sits ~11 cp above the middlegame.
The rows nearest the book position are the cheapest in the report, so they were diluting T2 by
roughly 5 cp rather than producing it. Four shards, 4,437 games, 330,237 contested rows, 23.5 minutes
of local CPU.

`--by-book-exit` is kept rather than deleted with the spike, because #481 scans a different
population and will want the same split. Its counters live in a dict of their own rather than as a
third element of the phase key: the shared-key version broke six tests that sum `cells`, and a row
counted twice in a dict every consumer sums is a wrong number nothing catches — the same reasoning
that removed #582's endpoint negation. The default report is byte-identical to its predecessor on a
controlled 40-game comparison, band counts reconcile against phase counts per cell, and the self-test
covers both band edges and the `unknown` case.

The table is run data, so it goes under this run's row detail in
`Measurements/move-quality-tier2.md` and `Docs/` takes only T2's exclusion — the split #588 applied.
What the spike does not settle, and the finding now says: the band is distance from the corpus's
fixed starting position, which is also time spent in the phase.

## 2026-09-21: The Tier 2 path-dependence limit carries a measured size (#588, #582)

`Docs/MoveQuality.md` asserted that Tier 2 scores are path-dependent inside a game and that
re-scoring a row in isolation "will not always reproduce it", with no size attached — a reader could
not tell a rounding concern from a protocol constraint. Spike #582 measured it by halving a game's
searches, sharing the one oracle result each repeated position's two readers want from opposite
sides: external ACPL moved in 11 of 12 phase cells, mean +0.28 cp, and `reference|opening` moved
past its published 95% half-width on both shards tested. Repeated runs are byte-identical, so the
drift is the scoring protocol rather than sampling or machine load.

The limit takes the numbers and a link — no table, and no ledger row. #585 had just split this file,
and a per-run profile table belongs in `Measurements/move-quality-tier2.md`, one table per run and
carrying no verdict, which is not a shape a protocol-bias figure fits: it describes the instrument
rather than a run. #481 is the consumer. Its reproduction gate is binary, so a deterministic
non-zero bias of any size rules out the single-pass scan it was considering, and the spike's
prototype was deleted with its branch as filed.

## 2026-09-20: Move-quality method split from its data, and routed from the skill (#486, #584)

`Docs/MoveQuality.md` was both the instrument and the ledger: 445 lines in which the method for
reading a scan sat interleaved with the run tables of three particular runs, which are append-only
and grow without bound. #448 separated data from method the same way for the Elo measurements,
though it dissolved the method into the `measure-strength` skill and left nothing in `Docs/`; here
the method stays put, on the `Docs/MoveQualityExport.md` precedent #486's triage identified. The
numbers move to `Measurements/move-quality-tier1.md` and `move-quality-tier2.md`.

The split is by durability rather than by tier, which turned out to be the cheap option rather than
the expensive one. The operative test is mechanical: a finding that **pools both builds** of a run
describes the engine and stays in `Docs/`; a finding that **compares the two builds** describes that
run and moves to its `Row detail`. Eleven of the twelve pool, and only T5 compares, so only T5
moved. Several of the eleven do rest on a single run's table, which bounds how much weight they
carry without making them run-local. Finding 1 and the Tier 2 finding that retracts it therefore
stay in the same file, so the retraction needed no engineering.

Three rules were embedded inside the data and are now in `Method`, where they apply to every future
run rather than to the run they happened to be written under: score bands in a class table are
exclusive and the cumulative row is the one to quote; a clock bucket is what the mover had when it
started thinking, not what was left afterwards; and the cross-build gap is an upper bound rather
than an estimate of disagreement. The level-material rules — that `RvsR`/`OCB` name no stronger
side and resolve colour from the entry score's sign, and that the rows stay pooled-only because a
per-build split measures the builds' scales — moved with them.

`Measurements/README.md` gains the two ledgers and a carve-out, because they do not fit the shape it
prescribes: a move-quality run is a wide profile rather than a narrow row, and it carries no
`Verdict` — a profile is a diagnosis, not a decision about shipping. What still binds is the
`Row detail` obligation and the one-ledger rule, which is what carries the caveat that the
level-material rows come from post-#128 runs and are not comparable ply-for-ply with the baseline's.

#584 is the second half and the reason the first half was worth doing now: nothing under
`.claude/skills/` mentioned the scan at all, so `measure-strength` — the skill that routes every
piece of strength work — ended at a pooled Elo with no path to the tool that says where it came
from. The only pointer was one sentence in `Docs/CI.md`, 376 lines in. The skill now carries a
`Where the result came from` section and names the two new ledgers in `Recording`. Its frontmatter
`description` is deliberately unchanged: widening it would alter when the skill triggers everywhere,
and a reader who wants the scan has just measured something and is already inside it.

Eight inbound references were repointed or confirmed. The two `ci-per-change.md` rows split, which
the issue had treated as one case: the 2026-09-02 row cites raw corpus counts and now points at the
Tier 1 ledger, while the 2026-09-01 row cites Finding 3 and still points at `Docs/`. The two scanner
docstrings put this on the Tooling tier rather than the Docs tier, and both scripts are engine-inert,
so the build and test legs correctly skip; `analyze_move_quality.py --self-test` passes and the real
validation was resolving every link, anchor and cited path by script.

## 2026-09-20: Reading the margin at which a UCI spin option changes bestmove (#575)

`Scripts/bisect_uci_option.py` bisects a UCI spin option over a FEN corpus and reports, per
position, the smallest value at which `bestmove` changes. #574 used that technique once, against
`Contempt`, and retired in ~25 min of local CPU a question two 19,980-game lab runs (6 h, two null
intervals) had failed to settle; its probe was written under a "do not keep the script" non-goal.
This is the durable form, scoped to the genuinely novel part — the fixed-depth UCI driving, the
python-chess replay and the misbehaving-engine double already existed.

The engine advertises four spin options (`ReverseFutilityMaxDepth`, `ReverseFutilityMargin`,
`FrontierFutilityMargin`, `Contempt`) and has neither MultiPV nor `searchmoves`, so bisecting the
option is the only way to read the margin between the move the search prefers and the runner-up.
The intended use is screening: whether a candidate knob changes any decision at all, offline and
for free, before a lab batch is booked.

Three traps are encoded because each produced a wrong number before it was caught. A bisect
anchored only at the range maximum cannot see a position that flips at an interior value and
reverts by the maximum, so quartile samples are probed before any position is called unreachable —
on #574's corpus those were 9–12% of all flips, and a 250-position validation run here found two
more against the shipping engine. A baseline that does not reproduce the move being displaced is
reported as its own bucket rather than folded into the denominator. `ucinewgame` + `isready`
precede every search: `AIPerplex::SetTuning()` clears the table on a tuning change but skips the
clear when the value is unchanged, so two consecutive searches at the baseline value would
otherwise share a table. Two silent-garbage modes abort the run instead of producing a row — a
transcript that never reached the requested depth, and a `setoption` the engine did not
acknowledge, the latter being what makes a null result trustworthy.

A mate score is the one legitimate short transcript: the search ends where the mate is found, so
those positions are excluded (#571) rather than rejected. That distinction was found by running
against the real engine, not by the fixtures.

Validated end to end at depth 10 over 250 corpus positions: two reported thresholds were
reproduced exactly by hand with fresh engine processes (411, and a non-monotone 344 that reverts
by 1000). `--self-test` covers the bisection against a scripted stub engine over the real pipe,
`--self-check` the corpus invariants; `Scripts/test_bisect_uci_option.py` runs both without an
engine build. Local CPU only — no CI minutes, no lab batch.

## 2026-09-19: A stated basis for Release identity, and a tripwire under the alignment flag (#513)

Two properties of the shipping image that were previously assumed are now asserted.

**Release reproducibility.** `Scripts/Test-ReleaseReproducibility.ps1` builds twice into the same
build directory and byte-compares this project's objects and both executables: `-Mode Determinism`
(two uncached builds) and `-Mode Cache` (an uncached reference, a cold build that populates a private
cache, then one served from it — the reference is uncached because cold-cached against warm-cached
compares a cache entry with the copy it was made from, and passes whatever the cache returns). #381
established that comparison for Debug and left it a procedure; nothing implemented it, and Release
had no basis at all. Measured over both modes at `0b170d3`: **102 of 102 artifacts byte-identical**.

Release could not inherit Debug's basis. On the engine target `/Brepro`'s compile half is **inert** —
under ThinLTO the compiler writes bitcode with a content hash, so there is no COFF `TimeDateStamp` to
zero — and identity rests on frontend determinism, with the linker-side half settling the PE header.
The compile flag stays regardless: the non-LTO compile edges do emit COFF and do need it. Out of
scope deliberately, and named rather than pattern-excluded so a new unreproducible artifact fails:
CMake's own configure probes (3 of the 105 files in the tree, reproducible in neither configuration)
and the dependency `.lib`s, which are built outside the preset tree and never see `/Brepro`.

`build.ps1` now only defaults `CCACHE_DIR` when the caller has not set one. Without that, a caller
controlling cache state measures the shared cache instead of the one it prepared — which is how the
first green `-Mode Cache` run was caught reporting zero cache hits.

**Hot-code alignment.** `Scripts/Test-CodeAlignment.ps1` requires `pvs` and `quiescence` at
`%64 == 0` in the shipping image, reading the linker map `CMakeLists.txt` now emits on every link of
the engine target. `-falign-functions=64` (#578) appeared in the build file and in two documents and
**nowhere in `Scripts/` or the tests**; it can be lost two silent ways — clang-cl dropping a spelling
it stops translating (#84), or link-time codegen ceasing to honour `align 64` — each leaving a green
build, a correct engine, and layout variance back where #555/#556 found it.

Falsified against a real build rather than fixtures alone: with the flag removed the two functions
land at `%64 = 16` and `48` and the aligned share falls from 92.7% to 22.9%, reproducing #578's
figures from an independent parser, and the check exits 1.

Emitting the map on every link rather than reconstructing it by a throwaway relink costs a file read
instead of 7.9 s, and keeps the map a description of the build that shipped. The executable is
byte-identical with `/MAP` and without — verified, and kept true by the reproducibility gate above.
The check runs in `Validate-PrePR.ps1` on Build tier and on the Windows Release CI leg; it is in CI
as well because the failure that needs no diff is a toolchain upgrade, which no local gate observes.

## 2026-09-19: clang-cl pins hot-function alignment at 64 bytes (#578)

`/clang:-falign-functions=64` in `strat_configure_target`'s clang-cl branch. Spike #578 measured it
against stock `main`: no measurable nps cost (+0.94% median over 9 paired node-identical runs, a sign
not separable from layout noise in either direction), and the layout swing under three cold-code
perturbations bounded at ~0.2% where the unaligned build read ~0.5-1%. Price is a +1.6% image from
the padding, on both `StratChessEvolved` and `StratChessTests`.

Functions only. `-falign-loops` reaches the clang-cl frontend but leaves no trace in the IR, so under
the shipping target's LTO — where codegen runs inside `lld-link` — it cannot take effect, while still
applying to the non-LTO test binary that nothing measures. It removes only the part of #556's swing
that lives within a cache line; a size change still moves hot code across cache sets and pages, so
the `/ORDER` relink escalation stands and #555 stays open.

## 2026-09-18: Quiescence refuses a mate score as a TT cutoff (#571)

`quiescence()` would take a cutoff from any usable entry, mate scores included. Every PV leaf probes
there, so any iteration could report a mate it had never searched — a depth-1 root, whose children
all go straight to quiescence, is only the extreme case; #571's `M37/10` and `M31/9` rows came the
same way. `should_stop_early()`, which only ever asked whether the score was a mate, then ended
iterative deepening on it, and the move played had been chosen by that shallow search, so the mate
distance was free to grow: over a 19,980-game lab corpus it grew in 432 of 2,078 conversions, and
one K+R vs K was drawn by repetition.

Adding the mate-range test to the entry's `usable` condition fixes it at the probe. The distance an
entry carries is sound — the table normalises it on store and denormalises it on probe — so what is
refused is sound information, and that is the trade: a horizon node proven mated in the table now
returns stand-pat and re-derives the mate instead of grafting it. The alternative #571 suggested —
a minimum depth on the mate exit, or requiring the PV row to hold the mate — leaves the table
information in place but fixes only the report, one consumer at a time, while the probe is where
the unproven mate enters. Guarding the origin is why `should_stop_early()` needs no change: with
quiescence guarded, a mate reaching the root is one the search found, and a depth guard there would
only delay a correct exit.

`pvs()` is deliberately left asymmetric — a non-PV node may still cut off on a mate entry. What
keeps that off the root's reported score is the pair of PV properties, now noted at the re-search
itself: a PV node takes no TT cutoff, and every alpha-improving move is re-searched full-window,
unconditionally on beta. The K+R vs K position from the lab game now converges by exactly one move
per own-move and mates instead of repeating.

Cost is not resolvable by measurement and is argued from the code: the test is a branch on an
already-loaded field, on the TT-hit path only, and the bench moves 129 nodes of 6.85M (0.002%).
Three paired `Run-Bench.ps1` runs show no nps effect, which at that sample size bounds it rather
than proving it zero.

Validation: `[tt]`/`[qsearch]` suites, with both new cases — one per sign of the mate score —
falsified against the unfixed engine; paired `Run-Bench.ps1`; UCI replay of the lab position before
and after. The corpus-wide 20.8% is not re-measured here.

---

## 2026-09-18: Contempt covers the draws the evaluator settles (#452)

`Evaluate()`'s `endgame_scale == 0` early-out returns `dead_draw_score_[side to move]` instead of
the constant `GameValues::Draw`, and `AIPerplex::Search()` sets that pair once through
`publish_draw_scores()`, beside `root_color_`. `Evaluator::SetDrawScores()` is private with
`AIPerplex` its only friend, so the compiler enforces the single-writer rule the thread-safety
argument rests on instead of a comment asserting it. `draw_score_for(eColor)` is now the single place
the contempt sign is expressed; `draw_score(const ThreadData&)` is a thin caller of it. A position
whose scale is non-zero never reaches that line, so contempt cannot shift anything the evaluator
does not already settle as drawn — tinting an evaluation that merely landed on zero would put a step
in the middle of the scale.

**The gradient this closes.** Contempt previously tinted search-detected draws only, so at
`Contempt=20` a repetition scored `-20` while a liquidation into a dead ending scored `0`. Both are
draws, and the engine preferred the one it can never come back from — a gradient pointing the wrong
way, and the named confound on the #452 lab bar. The pooled result of run `35309731763` was
`+0.77 +/- 3.58` Elo over 19,980 games, inconclusive against that bar; the PGNs showed contempt
changing the *score* of a detected draw in 99.3% of the candidate's threefold games without
measurably changing how *often* one was reached. This removes the first thing that would have to be
ruled out before reading that as the answer.

**Where the value lives was a cost decision, and it was measured.** Three shapes that ask the
question per evaluation each cost about 1% nps at a default that tints nothing: a
`Evaluate(const Board&, int)` overload (the value stays live across `BuildContext()` inside the
hottest function in the engine), the same guard reading `ThreadData` instead of `tuning_`, and a
search-side `IsDeadDrawn()` re-scan behind a `contempt == 0` test. Reading it on the
`endgame_scale == 0` branch that was already being taken is free: eight alternating depth-13 bench
pairs, node counts identical every pair, **-0.12%** with the two ranges fully overlapping
(2,422,881-2,444,291 baseline against 2,421,366-2,442,235).

The price is that `Evaluator` is no longer literally stateless. `dead_draw_score_` is written only
by `SetDrawScores()` before any helper thread exists and is read-only for the rest of the search,
exactly as `AIPerplex::tuning_` is; calling it mid-search would be a data race, which the access
level now rules out.
Every other `Evaluator` in the process — the UCI `eval` command's, the batch scorer's, every test's
— is its own instance that nobody configures, so it still answers `GameValues::Draw`. The Lazy SMP
sharing contract in `Eval.h` and `Docs/EngineContracts.md` now states the weakened form. A second
consequence recorded there: at `contempt > 0` a static evaluation is no longer a function of the
position alone, since it depends on `root_color_`.

**Still ships disabled.** `Compare-SearchEquivalence.ps1` reports IDENTICAL across six positions at
depth 12 against the merge base, so at `Contempt=0` the search is node-for-node what it was. Five
new `[contempt]` assertions cover the classes `EndgameScale` calls drawn: bare kings, a lone minor,
two knights (mate exists but cannot be forced, so the engine should still decline it) and the
wrong-coloured-bishop fortress — which is why the code and docs say "a position the evaluator
settles as drawn" rather than "material class": that last one is decided by the defending king's
square, and the same material is a win for White once it is evicted. A fractional-scale pawnless
rook ending pins that the test is `== 0` and not "drawish", and the starting position pins that a
symmetric zero is never tinted.

**And it stays disabled.** The follow-up lab run measured `Contempt=20` at **-0.85 +/- 3.60** Elo
over 19,980 games against the same commit at its default, an interval that contains zero, so the
pre-registered outcome for #452 is unchanged. The gradient closed above was named in advance as the
most likely way a flat contempt term misfires; it is gone — the candidate now scores
insufficient-material draws at -0.20 in 853 of 871, against 0.00 in the previous run — and the class
composition moved sharply for it, with insufficient-material draws falling 1988 to 871 and threefold
rising 3076 to 3685 over identical openings. The Elo did not move. Row and method:
`Measurements/ci-per-change.md`.

---

## 2026-09-18: Remove assess_iteration_quality CASE 4 (SCORE_DROP) (#567)

`assess_iteration_quality()` loses its fourth case, the `RejectionReason::SCORE_DROP` test that
rejected an interrupted iteration whose score had collapsed to a drawn value from a previously
decisive one. The `SCORE_DROP` enumerator, its `log_rejection` arm and the now-orphaned
`score_draw_threshold` tuning field go with it; `MOVE_CHANGED`'s log line renumbers R5 to R4.

Its premise was retired by the #237 arc, not here: `pvs()` now clears its PV row *before* both
abort exits, so the fabricated `score=0` the case was written against reaches the root with an
empty `current_move` and is caught by CASE 1 INCOMPLETE. What still reached CASE 4 was a genuine
drawn score — a result, not a symptom. It could not change the move played, because `MOVE_CHANGED`
was tested after it and `state.last_iteration_move` is written at one site alongside
`state.best_move`, so its only unique branch was already playing that same move.

**The reported score is not inert under match conditions.** Adjudication consumes exactly the score
the engine reports, so revealing a true draw where the old code reported a stale decisive one can
change the outcome of an adjudicated game. A post-pass over the 19,980-game lab corpus
(run `35336326192`) bounds this: reporting the drawn score at all 30,395 candidate sites would move
**2 games**, one in each direction. Rare enough to ignore for Elo, worth knowing when reading a lab
result that straddles this change.

---

## 2026-09-17: Strength lab per-engine UCI options; contempt on drawn scores (#564, #452)

The CI strength lab takes `candidate_uci_options` and `reference_uci_options`, whitespace-separated
`Name=Value` pairs forwarded to that engine alone as fastchess `option.Name=Value`. A feature that
ships default-off is now measured by dispatching it, so the binary that plays is the one that
merges, where the only alternative had been a probe branch changing a default. Because the engine
follows UCI convention and ignores an unknown name, a malformed value and an out-of-domain value
alike in silence, `.github/scripts/validate_uci_options.py` asks each staged binary for its own
option table in `build` and fails the run before any shard starts — a typo would otherwise configure
the candidate exactly like its reference and spend three hours reporting a null result. `Threads` is
reserved, a repeated name is rejected, a value equal to the engine's default warns, and spin values
must be unsigned decimal digits, which is all `SearchTuningSchema`'s `read_uci` accepts. Both
strings are recorded in the run summary beside the side they applied to.

`SearchTuning` gains `contempt` (UCI `Contempt`, default 0, domain `[0, 100]`): how many centipawns
below equality a *search-detected* draw scores for the side the engine is playing, so it declines a
repetition in a position it believes equal instead of being indifferent between repeating and
playing on. Repetition, the fifty-move rule and both stalemate paths route through one
`AIPerplex::draw_score()`; the fabricated values an aborted or time-limited frame unwinds with stay
at `GameValues::Draw`, because they are not game results. The sign comes from the node's side to
move against the root colour rather than ply parity: the two are equivalent today, since every
construct that advances a ply also flips the side to move, but that is an invariant of the search
and not of the draw score, and parity would invert silently if it ever stopped holding.
`assess_iteration_quality`'s SCORE_DROP test still compares for equality, now against `-contempt`
instead of literal zero — the root's own drawn value, since the root's side to move is the root
colour and a deeper draw arrives negated once per ply. A band around zero was the tempting shape and
is wrong: it would also reject every genuine evaluation inside `(-contempt, +contempt)`. `Search()` clears the TT when the `(root colour, contempt)` pair its contents
were produced under changes and either side of that change is non-zero.

**Ships disabled**, and the default is not changed here: whether contempt is worth Elo in peer
self-play is unknown and is the separate, pre-registered question the option now makes measurable.
At the default the change is inert — `Compare-SearchEquivalence.ps1` reports IDENTICAL across six
positions at depth 12 against the merge base, and an alternating depth-14 bench reproduces the node
counts exactly with no nps difference outside the host's own noise.

---

## 2026-09-16: Search tuning catalogue; validated tuning; UCI tuning options

`SearchTuning` is now generated from one catalogue, `StratEngine/SearchTuning.def`: each entry
declares a field's type, default, accepted domain, JSON binding, UCI name and build availability.
`Config::SearchTuningConfig` and `PlayerFactory`'s field-by-field `map_tuning` are deleted — the
config holds a `SearchTuning` directly — and `SearchTuningSchema` provides `Validate` and
`ParseJson`. The generated struct keeps the previous members, order and layout (compile-time
checked), so search reads the same fields.

Compatibility change: `game_settings.json` tuning is now validated. A wrong type or an out-of-domain
value (for example `min_pv_ratio` above 1, a zero depth threshold, or an aspiration delta whose
doubling over the retries would overflow) stops the game with a message naming the key, where it
was previously accepted or silently converted. `AIPerplex` validates at construction too. Seven
keys join the JSON block: `singular_extensions_enabled` (true only in a build compiling the feature
in), the three reverse futility settings, the two frontier futility settings and
`late_move_pruning_enabled`. Defaults are unchanged.

UCI now advertises and accepts those settings as `ReverseFutility`, `ReverseFutilityMaxDepth`,
`ReverseFutilityMargin`, `FrontierFutility`, `FrontierFutilityMargin` and `LateMovePruning`, plus
`SingularExtensions` in a build compiling it in, so a match can compare settings of one binary
through `Run-EloMatch.ps1 -CandidateOptions`. The option lines and the parser come from the
catalogue. `AIPerplex::SetTuning` applies a validated tuning while idle and clears the TT when it
changes; an invalid value is reported with an `info string` and changes nothing.

---

## 2026-09-15: Legacy player stack retired; player types renumbered (#559)

Deleted `AIBasic`, `ABIterative`, `AIAgent`, `PlayerAiBase`, `PlayerAiIterBase`, `PlayerBase` and
`Utils/Subscriber.h`, plus what only they used: `MoveSorter::SortMoves`/`SortMovesIter`,
`SearchControl::SetDefaults` and the non-buildable `StratEngine/Archived/` snapshots. Production only ever ran `AIPerplex`, but the built-in fallback player type
was still 3 (`AIAgent`). `IPlayer` loses `ENewPVLineMove`, which only the legacy agents fired and
`Game` only logged. It now has three implementations: `HumanPlayer` (renamed from `PlayerHuman`),
`SearchPlayer` and the test `ScriptedPlayer`.

**Breaking:** `PlayerType { Human = 0, Search = 1 }` in `PlayerFactory.h`, and the default is
Search. Any other `"type"` value, including the former AIPerplex value 6, throws
`unknown player type N; valid: 0 (Human), 1 (Search)` at game start. UCI, bench and match paths
never read the player type. The legacy tests went too, after confirming AIPerplex tests already pin
the root-verdict reset, the pre-root-frame abort and the stop latch.

Search unchanged: `Compare-SearchEquivalence.ps1` identical on 6 positions at depth 12. Bench, 5
alternating passes against `7689501`: +0.03% median paired delta (spread 2.4-2.5%).

---

## 2026-09-15: Async search launch moved into AIPerplex (#557)

`AIPerplex` owns the UCI search thread: `StartAsync`, `StopAndWait`, `Wait`, `IsSearching`.
`UciHandler` loses `search_thread_`, `searching_`, `configured_threads_`, `init_ai()`,
`stop_and_join()` and `friend` access, and constructs the service eagerly. `StartAsync` stops, joins,
arms the stop handshake, copies the root and starts; join-before-arm is load-bearing. `IsSearching()`
turns false when `Search()` returns, before the completion handler sends the final `info` lines and
`bestmove`, which keeps #245 fixed (`searching_` used to clear after those `info` lines, just before
`bestmove`). The UCI test fixture uses a 1 MiB table; refusal tests run a real silent search. New
service tests pin the completion order, a `Stop()` delivered before `Search()` initialises (launch
barrier, 5 s deadline then `std::_Exit`) and the root copy; each was falsified.

Search unchanged: `Compare-SearchEquivalence.ps1` identical on 6 positions at depth 12. Bench, 5
alternating passes against `e464913`: −0.14% (spread 2.1-2.5%). `Measure-UciLatency.ps1` medians
unchanged (`go depth 1` 0.73→0.68 ms, `stop` 0.52→0.47 ms). Local TSan (WSL, needs `setarch -R`)
clean on `[uci]`/`[service_api]`/`[smp]`. `sanitize-linux` fast tests 77 s vs 51-82 s on main.
No review findings rejected. Third of three changes in the search telemetry / async launch plan.

---

## 2026-09-15: Search trigger counters regrouped into SearchTelemetry (#556)

`StratEngine/SearchTelemetry.h` holds one struct per trigger counter (`SingularStats`,
`FrontierFutilityStats`, `LateMovePruningStats`, plus `TTStats`), each with `static constexpr bool
compiled`, `add` and its own `info string` payload; `ThreadData` and `SearchResult` each hold one
`SearchTelemetry`. Reset, cross-thread sum and formatting are one call each. The sum is bounded by the
per-search thread count, never `helper_tds_.size()`, which is not shrunk when Threads drops.
`Compare-SearchEquivalence.ps1` now compares every `info string` line.

Search and output unchanged (equivalence identical; `pvs`/`quiescence` disassembly identical after
address normalisation; `ThreadData` offsets unchanged). As built, bench measured −3.90% (9 passes):
code placement, not work — every hot function moved 144 bytes earlier, and with both builds linked by
`/ORDER` to identical hot addresses the delta was +0.60%. Layout sensitivity is tracked in #555.
Rejected review findings: an equivalence run on singular/ttstats variant builds (the Catch2 wording
pin covers it); plan line references (they describe `origin/main`).

---

## 2026-09-15: Futility cost probe removed

The #498 probe (`STRAT_FUTILITY_PROBE`, its 27 `ThreadData`/`SearchResult` counters, the aggregation and
the `info string futilityprobe` line) is deleted. It existed to size futility pruning before a guard was
written; both guards have shipped (#87) and nothing reads it. The shipping build compiled it out, so
search is unchanged: `Compare-SearchEquivalence.ps1` identical on 6 positions at depth 12. Bench,
5 alternating passes against `origin/main` `e00fea6`: median 2,361,264 vs 2,371,886 nps (−0.45%),
inside run-to-run spread of 3-5%. First of three changes in the search
telemetry / async launch plan.

---

## 2026-09-15: Depth-two late move pruning (#547)

At a depth-2 non-PV null-window node (not in check, not an exclusion frame, window outside mate
range), a quiet move from the 13th legal move onward is skipped. Captures, promotions, both killers,
the hash move, checking moves and immediate repetition or fifty-move draws are never skipped; the
check and draw exemptions need make/unmake, so the index counts legal moves, not quiet ones. A
completed fail-low that skipped a move returns entry alpha and stores nothing, because an UPPER bound
would rest on moves never searched; a searched cutoff still stores LOWER.
`SearchTuning::late_move_pruning_enabled` turns it off for tests. Skips are reported as
`info string lmp skips N`.

Deliberately untuned: index 8 had more cutoff exposure in the triage trace and was not tried, and
quiet-only counting or a history threshold would each be a separate experiment. Local screen: wall
time to fixed depth −29.0% at depth 12, −18.7% at depth 14 (nps −3.4%). Strength lab against merge
base `30a5d46`: **+16.48 ± 3.50 Elo** over 19,980 games, gain (`Measurements/ci-per-change.md`).

---

## 2026-09-14: TT age advances once per search (#544)

`TranspositionTable::newSearch()` (was `newSearchIteration()`) runs once in `AIPerplex::Search()`
instead of once per iterative-deepening depth. The 8-bit age used to move ~14 per move and wrap every
~18 own moves, so replacement treated older searches' entries as recent at random. It now wraps after
256 searches without a `clear()`. With per-depth ages gone, the two-ply PV bonus would block a deeper
same-key store for the whole search, so a same-phase store with greater depth now wins before the
ranking is consulted.

Declined stores rose from 1.90% to 5.84% of stores in a 20-game capacity replay. That is the existing
policy applying within a search: quiescence results no longer displace main entries, and shallower
results no longer displace deeper ones. Strength lab against merge base `19ff12b`: **+1.11 ± 3.48
Elo** over 19,980 games, non-regression (`Measurements/ci-per-change.md`).

---

## 2026-09-13: Main nodes count only searched moves; measurement contract 2 (#402)

`pvs()` incremented `nodes_searched` before `DoMove()`, so it counted pseudo-legal moves `DoMove()`
rejects and moves frontier futility skips; `quiescence()` counted only legal searched edges. The
increment now sits after the skip, so both trees count one legal move edge actually searched, and
`MEASUREMENT_CONTRACT` is 2. Contract 1 and 2 node counts and nps are not comparable.

Run-Bench at depth 12, Threads=1: best moves, qnodes and skip counts identical; main nodes −15.6% to
−42.7% per position (−27.5% overall: 9,223,698 → 6,689,834, of which 1,652,819 skips); wall clock
flat over four interleaved pairs (3,647–3,714 ms before, 3,637–3,656 ms after, one 4,262 ms
outlier). Reported nps falls mechanically. With node counts stripped, every `info depth` score and PV,
`bestmove` and qs count matched on `Compare-SearchEquivalence`'s six positions. `go nodes` and
`assess_iteration_quality()`'s `min_nodes_threshold` read the new unit, so node-limited and
interrupted searches can stop at a different point.

---

## 2026-09-13: TT capacity sweep: `Scripts/measure_tt_capacity.py` (#442)

Replays strength-lab PGN games through a `-DSTRAT_TT_STATS=1` build at several `Hash` sizes and
prints the ttstats counters per size. Each game is searched by two processes, one per side, so table
ageing matches play; every search is `go nodes N` at Threads=1, so machine load does not matter.

First use, 20 games from run 34657777302 shard 1, 1.2M nodes per search (mean completed depth 13.5,
against the lab PGN's 13.1), 2304 searches per size:

| Hash | MiB | depth | hit% | cut% | evictcurrent/stores | evictstale/stores |
|---|---|---|---|---|---|---|
| 64 | 64 | 13.47 | 50.40 | 22.03 | 0.03% | 56.2% |
| 192 | 128 | 13.49 | 50.79 | 22.25 | 0.01% | 42.7% |
| 256 | 256 | 13.45 | 50.98 | 22.42 | 0.00% | 21.6% |
| 512 | 512 | 13.44 | 50.92 | 22.36 | 0.00% | 5.8% |

Capacity does not matter at the lab time control: from 128 to 256 MiB the cutoff rate moves 0.17
points and depth not at all, and a single search never pressures the table. A larger table only
keeps older searches' entries, which the cutoff rate shows are barely reused. That answers #442's
capacity half without a lab run.

## 2026-09-13: TT probe/store counters behind `STRAT_TT_STATS` (#532)

`hashfull` says how full the table is, not whether that occupancy earns anything. A build configured
with `-DSTRAT_TT_STATS=1` now prints `info string ttstats` after each search: main and quiescence
probes, hits and cutoffs, and stores by outcome — declined, filled, refreshed, and evictions split
into entries written during this search versus an older one, using `hashfull`'s age window. Counters
live per thread in `ThreadData` and are summed in `Search()`, following `STRAT_FUTILITY_PROBE`.

`TranspositionTable::store()` now returns a `TTStoreOutcome` the call site records, since the table
has no per-thread state; a parameter, `thread_local` or atomic counters were rejected. The default
build ignores the value. The three-way TT cutoff test shared by `pvs()` and `quiescence()` became
one helper. The test binary always compiles the counters in. `Docs/Engine-Readme.md` records how to
read them and the workload trap: `bench` barely fills the table, so compare `Hash` sizes on a game or
a long `go movetime`.

Validation: `Compare-SearchEquivalence.ps1` against `origin/main` IDENTICAL for both the default and
the stats build (90 lines, 6 positions, depth 12). `Run-Bench.ps1` depth 14, 4 interleaved rounds,
aggregate nps: main 2.92–2.96M, default 2.99–3.09M, stats 2.93–3.14M — no slowdown; the default's
lead is not claimed as a gain.

## 2026-09-12: Compact transposition-table storage (#442)

The four-way TT bucket drops from 96 to 64 bytes and is now `alignas(64)`, so a probe touches one
cache line instead of two or three. Storage becomes a private 16-byte `PackedEntry` — key 8, value 2,
depth 2, move 2, metadata 1, age 1 — with phase, bound and node type sharing the metadata byte and
three bits left reserved for #347. `TTEntry`, `probe()` and `store()` are unchanged, so no search
call site sees the packed form; the old `sizeof(TTEntry)==24` capacity tripwire moves to
`sizeof(PackedEntry)==16`, joined by assertions on every offset and on the bucket's 64/64 size and
alignment.

**Capacity is unchanged at the shipped default, and that is why this is a pure speed change.** `Hash`
budgets entry bytes and rounds the bucket count *down* to a power of two, so the 192 MB default lands
on 2^21 buckets under both layouts — identical entries, 64 MB less memory. Capacity only moves at
requests that cross a power of two (1, 256, …), which is the case the evidence below does not cover.
Exact-fit requests are now every power of two from 1 to 1024 MB; the 192 default is not one of them,
and neither is the 1536 cap, which allocates 1024 MB.

**Evidence.** The CI strength lab measured **+5.69 +/- 3.42 Elo** at equal capacity against merge base
`b53d457` (19,980 games at 10+0.1, run `34637995614`). That merge base predates frontier futility
pruning (#504), which cuts the TT's share of total work, so the shipping value is lower: re-measured
after the rebase, `Run-Bench.ps1` at depth 13 shows **+1.59% nps** with identical node counts —
roughly +2.7 Elo at this project's ~1.7 Elo per 1% nps, below what a 20,000-game lab run resolves, so
no second run was bought. A separate run bundling the layout with `Hash=256` came back
**+0.09 +/- 3.34** and isolates nothing; both rows are in `Measurements/ci-per-change.md`. Whether
extra capacity is worth anything is left to the probe counters of #532, not to more games.

## 2026-09-11: Frontier futility pruning at depth 1 ships (#504)

At a depth-1 non-PV node, a quiet later move is now skipped when the parent's static evaluation plus
200 cp still does not reach alpha. This is #87's Stage 2, the move-level alpha-side counterpart of
reverse futility. The CI strength lab measured it at **+23.39 +/- 3.46 Elo** against its merge base
`0d9ae52` (19,980 games at 10+0.1, run `34596140552`, all 18 shards favouring the candidate).
"Extended" (depth-2) futility is a separate experiment and is not part of this change.

The guard sits in the `pvs()` move loop in two halves:

- **Before `DoMove()`**, on the parent position: at least one legal move already searched, not a
  capture, not a promotion, not either live killer, not the hash move. Only this half reads the
  static evaluation, because after the move `td.board` holds the child.
- **After `DoMove()`**: a checking move is never skipped, and neither is one that draws on the spot
  by repetition or the fifty-move rule. Without that second exemption, a side the margin calls lost
  could have every drawing move skipped and fail low where it really holds a draw. The board is
  restored before the skip.

Excluded outright: PV nodes, nodes in check, exclusion frames, depth above 1, and mate-range alpha.
There is no zugzwang floor. A pruned quiet move is assumed to gain little, and zugzwang only makes
that more true.

The static evaluation is now a lazy node-local value shared with reverse futility, so a node that
reaches both guards evaluates once.

A node that skipped a move floors its fail-low at `eval + margin` before its return and its TT
store. The floor binds less often than it looks: quiescence fails high at exactly its beta, so a
fail-low child already hands the node exactly alpha. It matters when a searched child returns below
alpha: a draw, or a TT hit whose stored value lies past the child's bound. Storing that floored UPPER bound is a selective-search heuristic, like
null-move's stored bound, not a reproducibility guarantee: a skipped move can later become a killer.

The guard was developed behind a three-level `STRAT_FRONTIER_FUTILITY` gate: `0` compiled no guard,
`1` compiled it in with `SearchTuning::frontier_futility_enabled` off, and `2` turned it on. After
the strength result the gate was removed, as reverse futility's was, and the guard is unconditional.
`SearchTuning::frontier_futility_enabled` survives, defaulting to `true` and unreachable over UCI, so
tests can turn the guard off. The level rows below are the equivalence and wall-clock checks run
while the gate existed.

**Measured at fixed depth 12, `Threads=1`, clang-cl, over the `Run-Bench.ps1` set.**

| Build vs merge base `ff702a7` | Compare-SearchEquivalence | Wall clock |
|---|---|---|
| level 0 | IDENTICAL | median +0.00% (5 rounds) |
| level 1 | IDENTICAL | median +0.05% (5 rounds) |
| level 2 | 3 of 6 positions diverge | **median −7.72%** (9 interleaved rounds, range −17.4% to −5.4%, all 9 faster) |

The level-2 row is the final binary, with the draw exemption. Before that exemption the same gate
measured −9.29%, with nearly the same skip count, so the exemption's `check_draws()` call costs
about 1.5 points of the gain.

That passes the pre-registered gate: median −3% or better, and at least 8 of 9 rounds faster.

Node counts barely move: main 9,229,827 → 9,223,698, quiescence 2,620,683 → 2,618,907. **That is
expected, and it is why wall clock is the verdict.** A skipped move is still counted as a main-tree
node, because `pvs()` counts before `DoMove()`. The quiescence call it avoids is not a q-node either;
it would have stood pat and returned alpha. So the saving is real work that neither column can show, and
bench nps is inflated by roughly the same amount. Quote the fixed-depth wall clock, not nps.

To make the guard visible, the engine now prints `info string frontier skips N` when it fired, and
`Run-Bench.ps1` shows the count per position and in total. The guard skips about 18% of main nodes:
1,652,819 of 9,223,698 at depth 12. At depth 16 (measured before the draw exemption) it was
12,291,463 of 68,982,297, with a 3-round interleaved wall-clock median of −11.8%. How the node counters
should treat skipped and illegal moves is left to #402.

The tactical suite passes 36/36, and stability mode (10 runs, and 20 runs at 4 threads) has no
failing run and no flip.

---

## 2026-09-11: Strength runs accept shared, validated CMake defines (#505)

The manually dispatched strength lab now accepts whitespace-separated `-DNAME=VALUE` arguments,
validates them before any build, and passes the same argument array to the candidate and reference
configure steps. The job summary records the exact defines (or `none`), so a measurement of a
compile-time-gated feature no longer needs a throwaway branch or a build-log audit to establish what
was compiled. Reserved `CMAKE_*` variables cannot override the reported GCC/Release toolchain, and a
failed setup or build is reported without claiming that rejected or incomplete configuration was
applied to both engines.

---

## 2026-09-10: clang-cl dependency records survive a ccache hit again (#519)

The defect #510 found is fixed. When ccache sits in front of clang-cl under Ninja, `CMakeLists.txt`
now sets `CMAKE_DEPFILE_FLAGS_CXX=/showIncludes` and `CMAKE_CXX_DEPFILE_FORMAT=msvc` — the path CMake
itself used for clang-cl until commit `ed0f48e` (13 February 2026) switched to GCC-style depfiles for
`#embed`. Include notes then travel on the compiler's stdout, which a cache hit replays, instead of
in a depfile ccache never stores (ccache #1775; PR #1780 is an incomplete draft). Nothing else is
scoped: no launcher, no MSVC, no Linux build sees it, and this project cannot compile `#embed`
anyway — `/W4 /WX` rejects it as a C23 extension.

`cmake/CheckNinjaDepsRules.cmake` runs from the build graph, ahead of both executables' object
compiles, and fails the build unless the generated clang-cl C++ rules have `deps = msvc`,
`/showIncludes` in the command and no `depfile =` binding. It asserts what CMake *generated*, not the
variables we set, because the internals it rides are undocumented and a silent return to GCC depfiles
looks exactly like the defect. It is in the graph rather than in a validation script because bare
`ninja` and `cmake --build` — the invocations that bypass `Assert-ArtifactFresh` — are precisely the
ones that need it. `build.ps1` is unchanged.

Measured on both clang-cl presets, all three entry points: 112/112 ccache hits on a warm clean build,
112 Ninja dependency records with **zero** empty ones, both `Eval.cpp.obj` rows retaining 51
dependencies, and the cached executables byte-identical to the uncached ones. The reported
edit → revert → same-edit-again sequence now recompiles 96 objects on each leg and returns the
executable to the matching hash each time. Warm clean builds land at 5 s (Release) and 3 s (Debug)
against a ~31–37 s uncached baseline; the durable claim is preserving #515/#517's saving, not those
numbers. Residual risk and the three removal conditions:
`.claude/plans/retained/ccache-showincludes-dependency-records.md`.

---

## 2026-09-10: ccache `base_dir` probed and rejected; a hit erases Ninja's dependency record (#510)

`base_dir` is not adopted, and the probe that settled it turned up a larger defect in the wiring
#515 had just landed. Both are recorded in `Docs/Workflow.md` → Compiler cache; the defect is #519.

Three findings against `base_dir`, on ccache 4.14, two worktrees under `.claude/worktrees/`:

- **It delivers nothing alone.** The working directory stays in the hash, so cross-worktree hits are
  0 of 24 with `base_dir` set and 24 of 24 once `hash_dir = false` joins it (12.7 s → 6.7 s). #510
  and #511 are therefore one decision, not the independent pair the epic assumed.
- **Its `/FI` rewrite is wrong for clang-cl.** ccache rewrites the forced include relative to the
  source file's directory; clang-cl resolves it against the working directory and `-I` paths. The
  translation units under `StratEngine/Tests/` and `StratEngine/Utils/` get `/FI..\Compat.h`, which
  resolves to nothing — 6 of 30 fail preprocessing and are never cached.
- **The depfile 2×2 the issue specified is moot.** There is no cached dependency file at all.

That last one is the defect. CMake passes the depfile flags as `-clang:-MD -clang:-MF<path>` and
ccache's parser does not decode the `-clang:` prefix, so it stores `embedded entry #0 .o` and nothing
else. Every hit therefore replays the object and leaves Ninja with an empty dependency record, with
no diagnostic — reproduced in one worktree with no `base_dir`, i.e. the shipped configuration. Fresh
tree, fresh cache: changing `BISHOP_PAIR_BONUS_MG` from 30 to 77 recompiled 11 translation units and
changed the executable; reverting it served 11 hits; making the *same* edit again recompiled nothing,
reported `ninja: no work to do` and left the executable at its baseline. `build.ps1` fails such a
tree — `Assert-ArtifactFresh` exits 1 — so the sanctioned path is loud rather than wrong, but the
failure is stuck until the build directory is deleted, and `ninja` driven directly skips the check.

Step 1 of the probe cleared the blocking question it was there to answer: the `/FI` header reaches
the dependency channel by content like any other include, so the speculative wrong-hit class does not
exist. `Docs/CI.md` records separately that CI is unaffected (#514).

---

## 2026-09-10: ccache fronts the local clang-cl build, with a self-repairing launcher lifecycle (#515)

`build.ps1` now compiles the clang-cl presets through ccache when it is installed. Measured on a full
`all` build of this branch: **44.1 s** with ccache off PATH, **12.5 s** on a wiped tree against a warm
cache. The wiring itself is one cache variable — CMake already emits `${LAUNCHER}` into every compile
edge — so the payoff needed nothing from #510 or #511, which the epic had framed as prerequisites.
They are upside (cross-worktree hits), not gates.

The work is the lifecycle. A tree records the launcher decision at configure time and `build.ps1`
configures only when `CMakeCache.txt` is missing, so installing ccache never reached an existing tree
— it silently kept not caching, which is the state this repository was in — and removing ccache would
leave a configured tree failing on its first compile edge. `Docs/CI.md` forbids a `build.ps1`
parameter for this, so the transition is detected: every build compares tree against machine and
reconfigures in place when they disagree, saying why. Ninja then rebuilds once, because the launcher
is part of every command line — 12 s warm, not 45 s. All four states are covered as a pure decision
function in `build.ps1 -SelfTest`, and both repairs were exercised end to end.

The launcher is recorded as the **bare string `ccache`**, never a resolved path. `Get-SharedDepsCache`
— the function `Get-SharedCompilerCache` is modelled on — returns a resolved absolute path, so
copying it faithfully was the way to get this wrong: the ccache install is a versioned WinGet package
directory with no shim, and a 4.14 → 4.15 upgrade would strand every configured tree on a path that
no longer exists.

Three smaller findings, all measured rather than assumed:

- `CCACHE_COMPILERCHECK=content` costs +1.4 s of a 12 s warm build — ccache has no inode cache on
  Windows, so hashing the compiler is not amortised across the 121 invocations. Taken anyway, because
  `mtime` can serve objects from a compiler replaced in place.
- An **invalid** `compiler_check` value is far worse than any valid one: ccache runs an unrecognised
  value as a *command*, fails it once per compile, exits 0 and caches nothing — 42 s with no error
  anywhere the build shows. Same silent-degradation class as the clang-cl flag mistranslations.
- `CCACHE_DISABLE=1` around the configure call alone: CMake's `TryCompile-<random>` directories are
  named freshly each time, so their ~14 entries could never be hit again (+0 cache files with it set,
  +2 without).

`windows-msvc` is deliberately not wired — conservatism plus 78.5 MB per generation, not a
correctness requirement, since #511's MSVC mangling hazard is cross-worktree only. CI is untouched:
`Get-SharedCompilerCache` returns `$null` under `GITHUB_ACTIONS` and the workflows keep their own
ccache setup and keys. Cap is `CCACHE_MAXSIZE=1G`, roughly 18 generations of the two presets.

Correctness was gated on artifacts, not on wall time: SHA-256 over every `.obj`/`.lib`/`.exe` of a
cache-served build matches a build configured with no launcher, 112 of 112. The three excluded files
are CMake's own configure probes, which are regenerated per configure and reproducible in neither
build.

Cross-agent review found one real ownership bug and it is fixed here: reconciling on *whether* a
launcher was configured, rather than on which one, meant that removing ccache from PATH would have
unset a developer's own `sccache` or wrapper. The comparison is now by value — only the exact string
`ccache` is owned, anything else is reported once and left alone — with both foreign cases in
`-SelfTest` and exercised end to end. Three smaller ones with it: discovery requires
`-CommandType Application`, since Ninja runs the launcher directly and a PowerShell alias or function
named `ccache` would satisfy a bare `Get-Command` and then fail on every edge; a caller's
`CCACHE_DISABLE` is restored rather than deleted, verified by a build that stays uncached at 43.9 s;
and the reuse claim is narrowed to what was measured — a wiped or reconfigured tree at the same
source path, **not** a new worktree, whose absolute `$in` and `$INCLUDES` paths still miss.

The review's fourth point, that `CCACHE_DISABLE` misses the CMake regeneration Ninja launches from
inside `cmake --build`, did not survive measurement: CMake keeps `try_compile` results in its cache,
so a touched `CMakeLists.txt` regenerates with 0 new probe directories and 0 new ccache files. Every
configure that actually runs the probes goes through the wrapped path.

`.claude/plans/ccache-launcher-lifecycle.md` is deleted with this PR. Every durable item it held now
lives in `build.ps1` comments, in `Docs/Workflow.md` → Compiler cache, or in this entry.

---

## 2026-09-09: Reverse futility follow-ups: one zugzwang floor, two fail-hard regression tests (#87)

The two `search-reviewer` observations deliberately held out of the shipping PR, so that the binary
which merged was byte-for-byte the one the strength lab measured.

`has_two_non_pawn_pieces()` ran twice on any node eligible for both null-move pruning and reverse
futility. `pvs()` now establishes that zugzwang floor once and hands it to both guards, which take it
as a parameter instead of recomputing it. The two cheap preconditions both guards share — not a PV
node, not in check — lead the expression, so a node neither guard can reach still never pays for the
popcount. `Compare-SearchEquivalence.ps1` reports IDENTICAL across 90 compared lines at depth 12, and
the bench pass over 6 positions at depth 13 finds no measurable nps change: median 2.843 Mnps before
against 2.832 Mnps after, a 0.4% gap inside a 2% round-to-round spread. The value is one call site
and one stated concept, not speed.

The two regression tests pin what the fail-hard return buys the rest of the search, so a later
fail-soft conversion — returning `eval - margin * depth`, which is what several engines do — fails
loudly rather than quietly changing what a parent may conclude. One drives the exact frame null-move
pruning opens and shows the cut child hands back `beta - 1`, one below the cutoff that would
otherwise reach `tt.store(... LOWER, CUT_NODE)`. The other drives a node whose children are all cut
and shows the killer and history tables untouched, and no `LOWER` bound stored. Both were falsified
against a temporary fail-soft build: both fail there, alongside the two cutoff tests that already
existed.

With those landed, `.claude/plans/in-progress/reverse-futility-pruning.md` is deleted. Every durable
item it held now lives in source comments, in this changelog, in `Measurements/ci-per-change.md` or
in an issue (#502 for the margin and depth band, #504 for #87's unlanded Stage 2). The remaining
review observation — that the zugzwang floor may be too strong for a guard that hands the opponent no
free move — is recorded in the measurement row as something the lab run does not settle.

---

## 2026-09-09: Reverse futility pruning ships (#87)

The CI strength lab measured the feature at **+44.62 +/- 3.66 Elo** against its merge base `12d5e19`
— 19,980 games at 10+0.1, GCC/Linux both sides, `Threads=1`, run `34288048348`, all 18 shards
favouring the candidate on score. That is the strength result the gate below was waiting for, so the
gate is gone: `STRAT_REVERSE_FUTILITY`, `kReverseFutilityCompiled` and
`STRAT_REVERSE_FUTILITY_DEFAULT_ON` are all removed and the guard is unconditional.

What survives is `SearchTuning::reverse_futility_enabled`, now defaulting to `true`. It is not
reachable over UCI; it exists so a test can turn the guard off and search the same node normally,
which is what several cases in `SearchFutilityTests.cpp` do. The test target no longer needs a
compile definition to see the feature.

Removing the three-level option also removes the level-1 build, which was the only thing
`Compare-SearchEquivalence.ps1` could compare a disabled-but-compiled-in binary against. That check
has served its purpose: it proved the guard added no behaviour before it was switched on, and there
is no longer a configuration in which the guard is meant to be inert.

Margin `100 * depth` and band `depth <= 3` ship exactly as measured. Neither was swept, and a sweep
is its own experiment against this row rather than a refinement of it.

**The tactical suite found a cost the earlier entry missed.** With the guard on, WAC-001 — a mate in
2 — is missed at depth 5 and found at depth 6 and above, so the suite's `depth` for that position is
now 6. The delay is exactly one ply: verified at depths 5 through 9, and the move is found reliably
at every depth above the old target. A local sweep places the boundary precisely — band `<= 1` or
margin `>= 200` keeps depth 5 green, while band `<= 2`, band `<= 3` and margin `150` do not — so this
is the aggressiveness of the shipped parameters, not a defect in the guard. Both alternatives prune
strictly less than what the lab measured, which is why neither was adopted here: the shipped binary
is the measured one. Which positions and depths the guard costs, and whether a different margin buys
them back without giving up the gain, is its own investigation.

## 2026-09-08: Reverse futility pruning, behind its own gate (#87 Stage 1)

A shallow non-PV node whose static evaluation stands a margin above beta is now reported as a
fail-high without being searched. Stage 0 (#498) said the surface was worth the evaluation it costs;
this is the candidate built against it.

The guard sits exactly where the probe measured — after the TT probe, after `in_check`, before the
null-move attempt — and every gate that makes it safe is in one testable predicate: non-PV, not in
check, **not an exclusion frame**, depth inside the band, beta outside the mate range, and the same
two-non-pawn-piece zugzwang floor null move already uses (#66), now a shared helper rather than two
copies. The exclusion-frame gate is the one that is not obvious: a singular verification search's
fail-low is what grants the extension, so a futility cutoff inside one would make the extension
follow from the margin rather than from a search.

It returns **beta and stores nothing**. The evidence is one static evaluation, not a search, so a
fail-soft return would hand the parent a score nothing produced and a TT store would let a
speculative bound answer a later, deeper probe.

Candidate parameters: margin `100 * depth`, band `depth <= 3`. The band is where the surface is —
#498 found 95.4% of eligible frames at depths 1-3 — and holding both knobs still is what keeps a
strength result attributable.

**Measured at fixed depth 12, `Threads=1`, clang-cl, over the `Run-Bench.ps1` set: wall clock
-38.5%** (paired per-round median over 9 interleaved rounds, range -41.5 to -37.2%). Main-tree nodes
13,004,919 → 9,229,827; quiescence nodes 4,691,063 → 2,620,683. Wall clock rather than nps, because
the change alters the node count on purpose and an nps comparison would be comparing two different
searches. That is the cheap falsification this feature had to survive; it is **not** a strength
result, and the SPRT it still needs has not been run.

`option(STRAT_REVERSE_FUTILITY)` has three levels: `0` ships and leaves no code at all, `1` compiles
the feature in with the runtime flag off, `2` also starts with it on. Level 1 exists because "the
flag off is node-identical" is a claim about a build that *has* the branch and does not take it —
`Compare-SearchEquivalence.ps1` reports IDENTICAL against `origin/main` across 90 compared lines, six
positions at depth 12. The whole 36-position tactical suite passes in the shipped configuration.

**Correction (2026-09-09):** this entry originally claimed the tactical suite also passed with the
feature **on**. It did not. With the guard enabled, WAC-001 — a mate in 2 — fails at its then-target
depth of 5, which is a mate-category failure and therefore fatal to the suite. The claim was not
verified when it was written. See the entry above for what the failure actually is and how it was
resolved.

## 2026-09-08: Futility cost probe (#498)

Stage 0 of #87. `pvs()` computes no static evaluation on an ordinary node, so every futility variant
would have to add one, and that cost is first-order enough to decide whether the feature is worth
building at all. This lands the instrument that answers it, not the feature.

`option(STRAT_FUTILITY_PROBE)` has three levels: `0` runs no probe code and is what ships, `1` counts
the nodes and moves a futility guard could act on, `2` also performs the `Evaluate()` call one would
need, summing the results into a counter the harness **prints** — an accumulator nothing observes
may be deleted along with the call feeding it, turning a cost measurement into a measurement of
nothing. The two live levels exist to separate the cost of *deciding* from the cost of *evaluating*;
only the second is a cost a real guard inherits. Level 0 measures at **+0.24% nps against
`origin/main`** (median of 9 interleaved rounds, range −0.57 to +1.77%), i.e. inside the noise.

**The probe decides nothing, and that is checked rather than asserted**:
`Compare-SearchEquivalence.ps1` reports IDENTICAL against `origin/main` for all three levels, six
positions at depth 12. Counters reach the harness as one `info string futilityprobe` line, emitted
only when the probe fired, so the shipped build's output is unchanged.

What it measured, at depth 12 and `Threads=1` over the `Run-Bench.ps1` set: **2,956,678
reverse-futility-eligible frames**, 84% of them at depth 1, and 4,467,251 frontier-eligible quiet
moves at parent depth 1 alone. Against the run's 13,004,919 counted main-tree edges that is **0.227
added evaluations per counted node** — a ratio, not a fraction of frames, because `nodes_searched`
counts move edges before legality while the probe counts `pvs()` frames. The added `Evaluate()` call
costs **3.8% nps** (paired per-round median over 9 interleaved rounds).

**Counting the overlaps per band rather than in total is what made them readable**, and it reversed
two conclusions a single scalar had produced. Null-move overlap is not 3% — it is **zero at depths
1-2, where null move cannot run, and 30-36% in every band from depth 3 up**. LMR overlap is not 5.7%
spread thinly — it is **zero at depths 1-2 and 94.75% at depth 3**, because `lmr_min_depth` is 3. So
frontier futility's opportunity is depths 1-2, where 6.12M candidate moves have no LMR overlap at
all; at depth 3 it would mostly re-prune what LMR already reduces. That is a Stage 1 design input the
aggregate figures actively hid.

The measurement is per-round paired, not build-by-build. This box drifts several percent over
minutes, and an earlier build-by-build pass put a slow period entirely on one build, which reads as
that build's cost.

## 2026-09-08: Tier 2 blunder evidence export (#484)

`Scripts/analyze_external_quality.py --worst-jsonl PATH` writes every row it counts as an oracle
blunder as a JSONL record, instead of only the twenty the report prints. The point is attribution:
a later stage needs to *replay* the mistakes, and re-running a 95-minute corpus to find them again is
the thing this removes. `--source-run` records a run identifier in the manifest; it is never inferred
from a directory name. `Docs/MoveQualityExport.md` is the artifact contract.

**Every exported row is one blunder event the report already counted**, and the module fails its own
import if that stops being true — the export threshold is asserted equal to `amq.BLUNDER_CP`, and the
clamp constants to the analyzer's. That identity is what lets the file's footer reconcile against the
report rather than merely accompany it: `eligible_rows`, `exported_rows` and the per-`{build, phase}`
cells are read off the same counters the table is built from. Report and `--json` output are
byte-identical with the option on and off, and no oracle search is added.

Failure ordering is the part worth knowing. The destination is checked before the oracle starts, so
hours of searching cannot end on a path that was unusable from the outset. The footer means "scoring
finished" and is written before the report is built — so an interrupted scan leaves a footer-less
file the reader rejects, while a failed report leaves a complete, usable one. There is no overwrite,
resume or append; the file is opened with exclusive creation.

One counter records what the export cannot see. `finite_clipping_misses` counts eligible rows where
the ±1000 cp clamp hid a loss that would otherwise have qualified — the size of the blind spot, which
by construction cannot be recovered from the artifact itself. The last two plies of every game remain
outside the population, unchanged.

Scores are typed rather than projected: each endpoint carries the raw `cp`-or-`mate` score alongside
the legacy clamped value, both from the *original mover's* point of view. That perspective is the
failure this work could hide — a slip inverts every loss without failing anything else — so it is
pinned by a fixture asserting a Black row reads `-30 → -900`, which the wrong side reads as no loss
at all. Each record replays: `setup_fen` plus `moves_before_uci` reproduces `before_fen` exactly.

Landed as five packages (A0–A4) against a design retained in `.claude/plans/retained/` for the
sampling and replay stages it also scopes. 136 Python tests; verified against the real oracle for
export-on/off parity.

## 2026-09-07: MoveQuality.md: record the oracle-reuse result, and trim (#414 follow-up)

Adds the third oracle-lifetime architecture to the cost section and shortens the document by 76
lines, from 502 to 426, without dropping a number.

**Persistent workers lose too.** Twelve long-lived worker processes, one Stockfish each, pulling
games one at a time from a shared queue with `ucinewgame` between them, scored a shard in 310 s and
330 s against the per-game restart's 288 s — at **96% worker occupancy**, ~10 s idle per worker. The
earlier `--batch 24` result confounded engine lifetime with scheduling granularity; this one holds
granularity fixed, so it rules scheduling out and leaves engine reuse itself as the ~13% cost. All
three architectures produce byte-identical reports. Removing 99% of the NNUE loads made the scan
slower, so process startup is not why it scales sublinearly with `--jobs`; the unmeasured candidate
is `ucinewgame` clearing a 64 MB hash against the memory bandwidth twelve NNUE searches saturate.

The trim targets restatement, not content. The three separate process-lifetime paragraphs collapse
into one subsection and one table; Tier 2's two tables merge into one with the intervals inline; the
level-material addendum's two runs share a table instead of repeating their prose; the two eval
calibration tables become one; and Finding 1's retraction stops restating what Tier 2's T1 and T2
already say. Every measurement, interval and issue reference is preserved.

## 2026-09-07: Tier 2: external-engine ACPL adjudication of strength-lab PGNs (#414)

`Scripts/analyze_external_quality.py` replays a strength-lab corpus under an outside engine
(Stockfish 19 at depth 12, kept in `EngineTesting/` outside the checkout because it is GPL-3) and
reports ACPL and blunder rate per phase per build against *its* judgement. It imports Tier 1's
parser, phase buckets, blunder threshold and contested filter from `analyze_move_quality.py`, so
both tiers' tables describe the same rows and differ only in who grades them. Loss per move is
`max(0, oracle(before) − oracle(after))` from the mover's view, clamped to ±1000 cp so a mate score
cannot saturate a mean, with game-clustered bootstrap intervals. A `noise` column — mean loss over
rows where the played move *was* the oracle's first choice — gives the oracle's error bar on itself.

One oracle process per game, closed in a `finally`: it clears the hash between games and, more
importantly, lets the process pool shut down. A worker still holding a live `SimpleEngine` never
exits and the parent waits for it forever, which is indistinguishable from a finished run whose
report never prints.

`--batch N` scores N games per process, sending `ucinewgame` between them instead of restarting.
Six one-shard runs alternating `--batch 1` and `--batch 24` produced byte-identical reports, so the
two are the same experiment — but batching measured **18% slower** (mean 340 s against 288 s) and
fourteen times more variable, because a few chunky work units leave workers idle at the tail.
Removing 96% of the NNUE loads cost time, which rules process startup out as the reason the scan
scales sublinearly with `--jobs`. The default is therefore one process per game; the knob stays so a
different machine can be measured rather than assumed.

First full pass, run 33989392373, 1,492,860 contested plies: **it retracts Finding 1 of
`Docs/MoveQuality.md`**. Self-reported blunder rates understate the oracle's by 13× to 48×, and the
phase profile inverts — external ACPL climbs 16.9 → 33.9 → 40.3 from endgame to opening, so the
engine plays worst where its own annotations say it is strongest. Numbers, intervals and the
Tier 2-specific limits are in `Docs/MoveQuality.md`; #481 tracks the opening result and the
selection-effect confound that has to be excluded before acting on it.

## 2026-09-06: Singular tests searched deeper than they assert (#479)

`SearchSingularTests.cpp` ran its eligibility cases at depth 8, which is what `singular_min_depth`
ships as — not what any of them asserts. Every one of those gates is depth-independent, and the
fixture can lower the gate, so they now run at depth 4 with `singular_min_depth` lowered to match.
The tag was the fast tier's most expensive by an order of magnitude: **~19 s to 1.7 s** locally in
Debug, and no singular case is in the tier's ten slowest any more. It cost more under the sanitizers
that gate correctness — `sanitize-linux` spent **+71 s** in "Run fast tests" once this file landed —
which is where the saving actually matters, since it is paid on every PR.

Every eligibility gate was re-falsified at the new depth: patch the gate out, confirm the matching
test goes red, against an unmutated control that must stay green. Two came back green, both
pre-existing rather than caused by the shallower search:

- **The extension test was confounded.** It compared node counts between a run granted the extension
  and one denied it via a huge `singular_margin_factor`, but that factor also changes the
  verification's window, so the two verifications cost different amounts and the comparison summed
  two effects. It passed at depth 8 because the extension's share happened to be the larger one.
  `singular_verification_nodes` is now subtracted from both sides, leaving only the work the extra
  ply caused — and the test now fails when `child_depth` stops honouring the extension, which the
  depth-8 version did only by luck of magnitude.
- **`hash_move != EmptyMove()` in the eligibility conjunction is unfalsifiable**, because the
  `first sorted move == hash_move` term next to it already excludes an empty hash move. Both terms
  are wanted; only the pair can be tested. Noted at the test, as with the three hardening changes
  already documented there.

## 2026-09-06: Singular extensions, compiled out of the shipping engine (#95)

`AIPerplex::pvs()` can search a transposition-table move one ply deeper when a reduced-depth
verification search proves every alternative fails below a depth-scaled margin. **The feature is
compiled out of the shipping engine** — `option(STRAT_SINGULAR_EXTENSIONS)`, OFF — so that build is
node-identical to the previous one and pays nothing for carrying it. A runtime flag alone measured
−1.33% nps for code that never ran, and the end state is unconditional-on or deleted, so a permanent
flag would be the wrong shape. Every gate is `if constexpr` rather than `#ifdef`, so the disabled
branch stays parsed and type-checked and cannot rot.

Two defines, because the targets want opposite answers: `STRAT_SINGULAR_EXTENSIONS` compiles the
code in (experimental engine, and always the test binary), `STRAT_SINGULAR_DEFAULT_ON` starts it
enabled (experimental engine only). The test binary deliberately gets the first without the second,
so every existing search test keeps exercising the shipped configuration while the singular tests
enable it for themselves. Enabling it for real is a separate change that cannot merge without a
match.

The exclusion state is `ThreadData::excluded_move[ply]`, mirroring the existing
`last_move_was_null[ply]`, set only by an RAII `ExcludedMoveGuard`. A verification search re-enters
`pvs()` at the *same* ply, so an exclusion frame skips the PV-row clear, the TT probe and store,
null-move pruning, and the excluded move itself; a node whose only legal move was excluded fails low
instead of adjudicating checkmate or stalemate. The verification is issued before the move loop,
because the loop learns a move is legal only from `DoMove()` returning true — by then the board
holds the child, and the verification must search the parent.

Measured, shipping build: **node-identical** to the fork point (`Compare-SearchEquivalence.ps1`,
90 lines, 6 positions, depth 12) at **−0.40% nps**. The cost went −3.44% (as first written) →
−1.33% (enable flag made the first term of every hot-path test, since `excluded_move[MAX_PLY]` is
otherwise cold and was being read per node by searches that can never have an exclusion frame) →
−0.40% (feature compiled out). The remainder is the unconditional ply backstop below: one compare
per node, kept because it is a recursion bound in its own right, not part of the feature.

Measured, flag on (recorded here because it decides what the follow-up must fix, not because it
ships): the trigger is selective — 0.18 verifications per 1000 nodes, extension granted on 7.9% —
but fixed-depth cost rises sharply: **+23.8% nodes** over the six bench positions, and **+43.5% wall
clock** when measured before the `origin/main` merge.

`singular_verification_nodes` counts the node edges spent inside verification searches directly, so
the split is measured rather than inferred: **verification is 20.9% of the added nodes; the extended
subtrees and their knock-on effects are the other 79.1%.** The cost is therefore dominated by the
extensions themselves, not by proving them — so tuning must target how many extensions are granted
(the margin) at least as much as how many verifications run. The effect is not uniformly additive
either: one position searched ~797k *fewer* nodes with the feature on, the extensions having changed
ordering in its favour.

Also fixes a latent bug independent of the feature: `pvs()` had no absolute ply backstop, relying on
depth falling on every recursive call to bound the recursion. An extension holds depth flat, so it
now carries one at `ply >= MAX_PLY - 1` (matching `quiescence()`'s), placed first so it bounds the
`excluded_move[ply]` read — `pvs()` writes `last_move_was_null[ply + 1]`, which is what sets the
limit at `MAX_PLY - 1`. `Docs/EngineContracts.md` gains the fact that `SearchTuning` is unreachable
over UCI, which is why the two configurations are two builds rather than a setoption.
## 2026-09-06: Retained-plan state named (#400)

`.claude/plans/retained/` holds plans kept because something still cites them:
`tsan-lazy-smp.md`, `public-repo-and-strength-lab.md`, `elo-baseline-measurement.md`,
`full-build-test-ci-github-actions.md` and `validation-change-tiers.md`. With `not-started/` and
`in-progress/` already carrying their own verdicts, the top level had come to mean
"retained-by-definition" without saying so, leaving a future prune pass to re-derive it per file.
It now holds only `TEMPLATE.md` and plans in flight.

15 inbound references rewritten across `Docs/Changelog.md`, `Docs/CI.md`, `Docs/Workflow.md` and
`.github/workflows/{build-and-test,strength}.yml` — audited, not bulk-rewritten, since most plan
paths cited from the changelog point at harvested files that are deliberately git-history links.
`Docs/Workflow.md` → Design document lifecycle now describes all four states plus deletion in one
table, and states that a retained plan becomes deletable again once its last citation goes.

`in-progress/` is materialised with a `.gitkeep` so all three states exist in the tree rather than
appearing only when first used. `selftest-coverage-rule.md` is deleted: #395 is closed, nothing
cites it, and every Harvest row was verified in place — the one item with no destination in the
tree, D5's unverified assumption that the self-test set would pass on Linux, is now a comment on
#395.

---

## 2026-09-05: Minor-piece outposts (#112)

`Evaluator::eval_outposts` pays a knight or bishop for standing on a square a friendly pawn defends
that no enemy pawn on an adjacent file can still advance to attack. Nothing else in the evaluator
asked that question: the PST sees only piece type and square, and safe mobility prices the squares a
piece can move *to* while removing only what enemy pawns cover right now — so a supported white
knight on d5 with no black c/e-pawn scored the same as one a black e7-pawn can challenge with ...e6.

The detector is three tests: relative rank 4-6, `ctx.pawn_attacks[us]` covers the square, and no
enemy pawn sits in the piece's own passed-pawn span minus its own file. The span is taken in the
PIECE's forward direction, so a pawn already level with or behind the minor cannot disqualify it,
and the file mask drops same-file pawns, which can block the piece but never attack it. It is a
structural proxy, not a proof of safety: it models a pawn advancing down its own file and nothing
else, so a blocked or pinned challenger still disqualifies and a pinned friendly pawn still
supports. No new table, cache, attack generation or mutable state — the support test is applied to
the knight and bishop bitboards before the scan, so the loop body usually runs zero or one times per
side.

Weights are phase-neutral and untuned: 15/20/25 cp for a knight on relative rank 4/5/6, 8/12/16 cp
for a bishop. They are a first-cut hypothesis, deliberately without a second mg/eg axis; #117 owns
tuning. The term is its own `EvalBreakdown` row and its own UCI `eval` table row, so it cannot hide
inside mobility.

Validation: term-level cases in `EvalTermTests.cpp` drive each condition from one frame, including
both adjacent files, the same-file and already-passed pawns, blocked and pinned challengers, a
pinned supporting pawn, the a-file no-wrap case, both boundary ranks and two knights summing. Two
deliberate mutations — dropping the file mask, and using the enemy's span — were each caught by the
suite. Every outpost FEN is round-tripped through `Board::ExtractFEN` first: an illegal FEN leaves
the board EMPTY, which scores zero outposts and would have satisfied most of these cases for the
wrong reason (it did, once, before the guard). Full fast suite, Debug suite and lint pass.

Speed: four interleaved same-toolchain Release `Run-Bench.ps1` passes at `Threads=1`, aggregate nps
2.73M before and after — inside the ±0.4% spread of the runs themselves, so the detector's cost is
below what this instrument resolves. Node counts differ between the two builds, as they must for an
evaluation change, so wall clock is quoted alongside: 6,572 ms before against 6,482 ms after over
1.26% fewer nodes.

Strength: **+8.05 ± 3.63 Elo** against the merge base over 19,980 games at 10+0.1 (run
`33989392373`, row in `Measurements/ci-per-change.md`) — a 95% interval of [+4.4, +11.7], with 14 of
the 18 shards scoring above 50%. The untuned weights above are net positive as they stand; the
knight/bishop split and the `mg == eg` choice are unmeasured and left to #117.

Part of the #110 eval epic.

## 2026-09-05: Collapse evaluator selection to one concrete evaluator (#457)

`EvalManager` (the `EvalTypes` enum, its factory) and the unused `EvalSimple` evaluator are gone;
`EvalComplex` is renamed `Evaluator`, a standalone, non-`final` concrete class holding the same
material-plus-PST-plus-terms behaviour verbatim. `AIPerplex`, `PlayerAiBase` and `UciHandler` now
own their evaluator by value instead of through a `unique_ptr` to the old base, which is free for a
stateless type and removes a null state nothing could ever produce. `AIPerplexConfig::evaluator`,
`PlayerAiBase::SetEvalEngine`, `Config::PlayerConfig::eval`, and both shipped `"eval": 2` keys in
`game_settings.json` are removed; a stale `"eval"` key in an external config file is now silently
ignored under the parser's existing unknown-key policy rather than read into an enum. The
evaluator's `GetType()` goes too, and with it the `Evaluation:` row `getDescription()` and
`search_description()` printed: the row reported a choice that no longer exists, and keeping it
would have meant printing a class name nothing in the tree defines. Both descriptions now end after
the `Depth:` row. Tests lost their SIMPLE/NONE-selection-only cases;
`EvalProbe` now derives from `Evaluator` directly to reach the protected PST helpers. `PlayerConfig::eval`
defaulted to `0` (`NONE`), so a legacy AI built from a config block with no `"eval"` key got a null
`Eval` pointer and crashed the first time `Quiescent()` dereferenced it; the value member makes that
state unrepresentable, fixing a real latent crash rather than only refactoring around it. An out-of-tree
config still carrying `"eval": 1` now silently runs the Complex evaluator instead of Simple. Pure
refactor otherwise: `Compare-SearchEquivalence.ps1` against `origin/main` confirms identical
per-iteration output and best moves at `Threads=1`.

---

## 2026-09-04: Stalemate at the quiescence horizon (#234)

Out of check, quiescence generates captures only, so an empty move list said nothing about legality
and a stalemate at the horizon kept the static score of a position that is a draw. In KQ vs K at
depth 1 that made Kd1-c1 — stalemate — the best-scoring move, three centipawns of mop-up ahead of
the alternatives; the engine now plays Qf2-c5. `quiescence()` runs an exact legal-move probe before
stand-pat, gated on the side to move having nothing but its king, so the list is at most eight king
steps. Both halves of that shape are load-bearing: reading the gate off the incremental material
score rather than the occupancy bitboard, and keeping the MoveList out of quiescence's frame, are
each worth about 2% of nps. As landed the bench is unchanged over 16 paired runs (median +0.05%,
8 of 16 negative), with identical node counts on every position.

---

## 2026-09-03: King safety: shelter, storm, king-file openness and attack pressure (#97)

Four middlegame-only terms, landed as four PRs. PR 1 (#453) moved the non-pawn attack generation into
one pass reduced to counts in `EvalContext::attacks`, behaviour-preserving and exactly equivalent.
PR 2 (#454) added shelter, storm and king-file openness — one scan over the king's three clamped
files, indexed by the pawn's own relative rank with index 0 reserved for "no such pawn", tables at
half the literature magnitude because shelter, king-file openness and `ISOLATED_PAWN_PENALTY` all
fire on the same missing shield pawn without knowing about each other. PR 3 (#455) added
`eval_king_attack`: a quadratic in a weighted attacker/zone-square count, capped at 120 rather than
the literature's 300-500 so the attack term cannot dwarf the halved pawn-cover tables. PR 4 (this
one) ablated the middlegame king PST, which the four terms made redundant.

**Measured**: the feature is **+32.81 +/- 3.79** Elo against `king-safety-pre` (run `33708253431`),
and flattening the mg king PST on top is a further **+18.54 +/- 3.62** (run `33752507529`). Both rows,
with what they do and do not attribute, are in `Measurements/ci-per-change.md`. Local SPRTs could not
resolve any of it: ~5,900 games across four runs, all inconclusive.

The cost is structural and was accepted: **-5.5% nps for PR 2, -3.1% for PR 3's surviving inputs**,
against a 2% budget for the whole feature. King flight squares were designed in, implemented,
benched at ~3% nps on their own — as much as the two surviving attack inputs together — and cut on
that measurement. A king-square-tagged pawn cache was expected to refund most of the overrun; #131
measured it at -0.7% to -0.3% and closed, so nothing refunds it. The ablation is what decides the
terms earn it, and it says they do.

`eval_castling` survives unmeasured: shelter does not subsume it (an uncastled Ke1 with d2/e2/f2
scores the same shelter as a castled Kg1 with f2/g2/h2), so it was not dropped on an argument. What
remains open is tracked in #460 — the three-term overlap on one shield pawn, and the two ablation
configurations no run covered.

## 2026-09-02: A fake engine for `UciDriver.ps1`, and self-tests that reach a covered file

`Invoke-UciSearchToBestMove` is the only code in `Scripts/` that talks to a live engine, and a
successful bench pass exercised exactly one of its paths: the happy one. The 600 s ceilings, the
"exited before bestmove" break, the async stderr drain and the non-zero exit check were reached by
nothing. The failure that made this worth fixing is quiet — a regression in the shutdown sequence
repaired during #256 Task 7, where `quit` batched behind `go` loses the pending-stop race, yields a
truncated measurement while reporting success.

`FakeUciEngine.ps1` speaks enough UCI to be driven and misbehaves on demand, selected by an
environment variable. It is launched through a two-line `.cmd` shim because the driver sets
`ProcessStartInfo.FileName` to its `ExePath` and the arguments to a fixed `uci`, and .NET refuses a
`.ps1` as an executable. `Test-UciDriver.ps1` asserts the diagnostic for each of six modes, and then
mutates a copy of the driver — deleting the stderr drain, deleting the end-of-output break, batching
`quit` behind `go` — and asserts each case then fails, each mutation first checking that the text it
replaces is still there. `Invoke-UciSearchToBestMove` gained a defaulted `-TimeoutMs` so a timeout
case costs seconds; no caller changed. The whole self-test runs in ~22 s against no engine build.

Two things the fixture found. `[Console]::In` is a *synchronized* reader whose `ReadLineAsync` runs
synchronously, so a timed poll on it silently becomes an untimed one — the fixture reads from a
plain `StreamReader` over the raw handle instead. And the driver's failure path reads the engine's
stderr to end of stream, which any surviving grandchild holds open; a real engine has none, but the
fixture's lifetime is now the test's to set.

`Validate-PrePR.ps1` ran the `-SelfTest` of a changed script and nothing else, so editing a
dot-sourced library ran nothing at all. Its exemption table is now `$SelfTestCoverers`, read both as
the Build-tier exemption list and to resolve a changed file to the script that covers it — which
also means `BuildFreshness.ps1` edits now run `build.ps1 -SelfTest`. Each entry is a claim that
another script covers this one, and the claim is now verified whatever the covered file's tier: the
check had been reachable only for Build-tier entries, so a Tooling coverer losing its `-SelfTest`
would have removed coverage without a word.

## 2026-09-02: Pawnless rook against rook is a scaled class

`EndgameScale()` walked past pawnless K+R vs K+R: with one rook each and no minors,
`PawnlessRookScale()` fell through to `ENDGAME_SCALE_MAX`. Material is level in that class, so the
whole surviving score is positional — PST, rook file and mobility on a four-man board — and over 400
positions taken from strength run `33429454765` it read a median of 22 cp and a maximum of 64.

That run also settled what the score is worth. The class is reached in 901 of 19,980 games (4.5%),
and it separates completely: not one of the 368 games entering it below +100 was decisive, nor was
any of the 224 entered dead level, while all 309 entering at ≥ +250 were won — the latter scored
from a leaf where the rook has already fallen and the material is no longer the class. So the low
band, the one a scale acts on, is the one whose magnitude predicts nothing.

`ROOK_VS_ROOK_SCALE` is a quarter, joining the two existing drawish rook classes rather than clamping
to zero: #128's bar for an exact zero is that no defence loses, and a third of the games passing
through this class are decisive. It is left by winning the rook, so a zero would remove the activity
ordering that gets there. The same 400 positions now read a median of 5 cp. Node counts and best moves
on the bench suite are unchanged, so the classifier costs nothing measurable.

`Scripts/analyze_move_quality.py` gained the class as `RvsR`. A level-material class names no
stronger side, so `material_classes()` now returns `None` for one and the caller resolves it from the
sign of the entry score; an exact zero resolves to no side at all and is counted on its own line,
where the drawn rate is the only defined statistic. The rule it replaces gave every zero to White,
along with White's colour advantage. `Docs/MoveQuality.md` carries the numbers as a dated addendum,
their replication on run `33568346899`, and why a level class's rows stay pooled-only even so: split
by build they measure the builds' scales rather than their play. Closes #436.

## 2026-09-01: Elo ledgers move to `Measurements/`, one file per table

`Docs/EloLog.md` held four tables whose only structural separation was a heading, and every row
buried its data — games, LLR, bounds, book, verdict — inside a paragraph that then restated the
verdict in prose. Two rows written the day before had to be edited twice to remove sentences that
`INCONCLUSIVE` and the error bar already said.

The four tables are now four files under a top-level `Measurements/`, because a measurement record
is append-only data written by a script, not documentation. A row is a narrow table row carrying
only the mechanical facts plus a verdict from a closed vocabulary, and its forensics live in a dated
section beneath the table. The existing 44 rows were converted mechanically with their Notes text
preserved verbatim — the historical prose is the record — and a check asserted that every Notes,
candidate, reference and Elo cell survived the split.

`Run-EloMatch.ps1` classifies the verdict itself rather than leaving it to whoever reads the console
output, and inserts the row into the table rather than appending to the file, which is what let the
"the local table stays at the end of this file" rule be dropped. A new `-SelfTest` covers the
classification, including the two cases the format exists to prevent: a cap-stopped SPRT and a fixed
batch whose error bar spans zero must not come out as gains.

`Docs/EloMeasurement.md` is deleted. Its setup record and anchors are `Measurements/README.md`
alongside the recording convention; its interpretation and sizing material folds into the
`measure-strength` skill, which is what actually gets loaded before a measurement, with the depth in
two `reference/` files. `Docs/MatchRunnerUpgrade.md` stays in `Docs/` — it is a chore procedure a
person follows, not a record — with its links repointed. Closes #227, closes #437.

## 2026-09-01: The match harness classifies fastchess diagnostics by wording

Both harnesses scanned the match log for the keywords `illegal|disconnect|stall|loses on time`,
minus a negative filter for `Illegal PV move`. Two defects followed. The tolerated class was named
after #310's defect, which is fixed, so `strength.yml`'s `pv_warnings` counter has read 0 for
months while the PV warnings the engine does emit — 52 and 29 `PV continues after threefold
repetition` in two shards of run 33429454765 — went unreported. And the keyword sweep matches engine
output echoed into the log, so an `info string` containing the word "illegal" would fail a shard and
discard 1110 sound games.

Both scans now key on fastchess's own message strings, read out of the release tarball's `app/src`
and identical in `strength.yml` and `Run-EloMatch.ps1`: a PV-compliance list (reported, never fatal)
and a failure list (fatal), the latter also covering malformed moves and unresponsive engines, which
the keyword sweep missed. A third scan reports anything else fastchess flagged, so a wording added by
a future release cannot pass as neither tolerated nor fatal — the failure mode the first defect was.

Verified against two real 1110-game shard logs, four mock-engine logs provoking each class under
both fastchess versions, and a synthetic log carrying one of each: PV warnings counted (52/29, was
0), real failures caught, the benign `info string` no longer fatal, the unknown wording surfaced.

The mock engine is committed as `.github/scripts/fastchess_probe_engine.py`, because the wordings
cannot be checked by a run that happens not to emit them. `Docs/MatchRunnerUpgrade.md` records the
four output checks a version bump is gated on and the traps found running them; `EloMeasurement.md`
carries a pointer to it rather than the procedure, which is read far more often than it applies.

## 2026-09-01: fastchess pinned to v1.8.2-alpha

The match runner moves from v1.8.0-alpha (Jan 2026) to v1.8.2-alpha, in the strength-lab workflow
and in the local `EngineTesting\fastchess.exe` the `Docs/EloMeasurement.md` setup record pins.

Everything this project does with fastchess is text-scraping: `Run-EloMatch.ps1`'s Elo/Games/LLR/
verdict patterns and its harness-failure scan, and `pool_pentanomial.py`'s `Ptnml(0-2)` parse. All
were calibrated against 1.8.0 output, so the bump was gated on a 20-game self-play SPRT run under
each version: the result block is unchanged, every pattern still matches, and 1.8.2's own
`Elo: 29.02 +/- 52.57` is reproduced exactly by the pooling formula. That triple joins the
`--self-test` cases. The Linux tar still extracts to a subdirectory, so the fetch step is unchanged.

Notable upstream fixes: a deadlock/crash when engines report node counts, tightened `bestmove`
extraction, `-march=native` gating, and a new `-strict` flag (nonzero exit on any warning) that is
deliberately *not* enabled — the engine draws PV-compliance warnings (`PV continues after threefold
repetition`) that the harness-failure scan tolerates on purpose, and `-strict` would turn every one
of them into a failed match.

The warning wordings the scan keys on were checked against the release's own `app/src`, unchanged
since 1.8.0, and provoked directly under both binaries with a mock UCI engine: an illegal reported
PV is tolerated, an illegal move played is a hard failure, on both versions alike.

---

## 2026-08-31: Scaled rook endings, the wrong-bishop fortress and the mop-up gate (#128, part 2)

The rest of #128, on top of the exact-draw classes below.

**Scaled pawnless rook endings.** `PawnlessRookScale()` gives KR+minor vs KR a scale of 4/16 and KR
vs K+minor 12/16. Neither is drawn by material, so both are scaled rather than clamped — the search
should still prefer the better version of the ending. Measured over 19,980 games (run `33215162562`,
`Docs/MoveQuality.md`): 262 games (1.3%) reach pawnless KR+minor vs KR at >= +250 and score 0.645;
209 (1.0%) reach pawnless KR vs K+minor at >= +100 and score 0.720. The second gets much the lighter
discount because a scale acts on the positions where the evaluation already claims an advantage, and
that subset — >= +250 — scores 0.801, i.e. usually converts. Reading the cumulative 0.720 as if it
described those positions is how the first cut arrived at 8/16. Both factors are strength
parameters, not rules, and are subject to the SPRT.

**The wrong-coloured-bishop rook-pawn fortress.** `WrongBishopFortress()` returns a scale of 0 for
the canonical case: the attacker's only pieces are one bishop and pawns on a single rook file, the
defender is a bare king, the bishop cannot cover the promotion square, and the defending king already
stands on it or beside it. The only class in the classifier decided by a square rather than a count,
and the reason is that the same material is a win with that king outside the corner — a
piece-count-only rule would clamp won positions to zero.

**The mop-up gate now asks what force the defender has (#118 item 5).** `MOPUP_MAX_LOSER_PHASE` is
gone: a lone queen is phase 4, so pawnless Q+R vs Q passed the old gate and was paid for chasing a
king it could never corner. The defender may now hold anything but a queen. Everything mop-up exists
for still qualifies, KQQ vs K included. `EvalContext` did not need the piece-count field the design
deferred to this step — the gate is one bitboard test on boards `BuildContext` has already loaded.

The obvious wider rule, "no queen and no rook", was built first and reverted. Switching mop-up off is
not a neutral withdrawal: `eval_pst` suppresses the winner's king PST exactly when mop-up is active
(item 4), so removing a class from the gate hands it back a **centralizing** king table. On K+Q vs
K+R that turned a +4 cp reward for walking the winning king toward the cornered loser into an 8 cp
penalty — the item 4 defect reinstated across K+R+R vs K+R, K+Q+R vs K+R and K+R+B+N vs K+R, all won
by exactly that walk. A rook cannot check a queen away from a corner; only a queen can.

**Quiescence stops delta and SEE pruning near a scaled class.** Both pruners assume the evaluation is
*additive in material* — that a child's value is this node's score plus the material the move wins. A
scale is a *multiplier* on the whole score, so a capture that enters or leaves a scaled class moves
the child by a fraction of the position's value instead, in either direction, and neither pruner has
a bound. A pruned move leaves no trace: a node whose every move was pruned is stored EXACT or UPPER,
so the fabricated score is served to every later probe.

Five reachable cases, all verified against the built engine:

| Position (side to move) | Move | Bound | True value | Class entered/left |
|---|---|---:|---:|---|
| `4k3/8/8/8/7r/5N2/8/R3K3 w` | `Nxh4` | 776 | 824 | leaves KR+minor vs KR |
| `8/8/8/3k4/7r/5n2/p7/R1K5 w` | `Rxa2` | -226 | -84 | enters KR vs KR+minor |
| `k7/1N6/8/P1K1B3/8/8/8/8 b` | `Kxb7` | -269 | 0 | enters the fortress |
| `8/kB6/8/P1K5/P7/P7/P2B4/8 b` | `Kxb7` | -547 | 0 | enters the fortress, eight men |
| `4k3/8/8/8/1n6/3n4/8/3R2K1 w` | `Rxd3` | SEE -180 | 0 | enters K vs K+N |

The last needs no scale factors at all — the exact-draw classes from part 1 are enough to produce it,
so that one has been live on `main` since then.

The guard counts the **weaker side's pieces**, `MATERIAL_PRUNING_MIN_PIECES`, because that is what
every scaled class constrains: each strips one side to a king plus at most one piece — a bare king
for the drawn classes and the fortress, king and rook for the scaled rook endings. A parent is one
piece above that, so four is the first safe value.

Counting total men instead looks equivalent and is not, which is what the fourth row above shows:
rook pawns inflate the man count without touching the defender, so a fortress with four of them
reaches eight men and escapes a man-count guard while still sitting one capture from a scale of zero.
The defending king is bare at any pawn count, so counting the weaker side closes the whole family
rather than moving the boundary.

### Validation

- `[eval]` regression cases for each new class, both colors and both sides to move, plus the
  complements that must keep their score: the fortress with the defending king out of the corner,
  with the other bishop, with a knight pawn, and with a second bishop; KRR vs KR, KR+BN vs KR,
  KR+N vs KR+N and KR+N+P vs KR against the scaled classes. Both scaled FENs joined the #125 mirror
  battery — they are the only entries whose score passes through a *fractional* scale, so a sign
  error in the scaling arithmetic has nowhere else to show up.
- The fortress cases place the defending king on the promotion square *and* on each square beside
  it, and include doubled rook pawns. Those are what the widened `KingDistance <= 1` condition
  bought over "on the promotion square", so narrowing it back has to fail.
- The #118 item 4 test keeps its defending rook, which is what makes it fail if the item 5 gate is
  ever widened past the queen.
- Falsified: each of the three changes stubbed out in turn makes its own cases fail and nothing
  else's.
- Release and Debug suites both pass.
- Five `[qsearch]` cases, one per row of the table above, each placing alpha one centipawn above the
  bound that would discard the move, and each asserting the capture beats that bound before
  asserting it survives — so a scale retune fails on the premise rather than looking like a pruning
  bug. All five fail with the guard neutered. The eight-man fortress case fails specifically under a
  man-count guard while the other four pass, which is what pins the choice of metric.
- The threshold itself is pinned from **both** sides, which the survival cases alone cannot do —
  every one of them has a smaller side of one or two men, so lowering the constant would have left
  the suite green. Raising it to five fails the two boundary cases; lowering it to three fails the
  case one man below the boundary; four passes everything.
- Two existing quiescence fixtures were below the guard and would have gone vacuous; both moved
  above it so they keep exercising the pruners they were written for.
- `Run-Bench.ps1` at depth 12, interleaved before/after, **twenty-four pairs over two batches: nps
  medians -0.26% and +0.32%, elapsed-time median -0.32%, per-pair spread about +/-5%.** Both medians
  sit inside that spread, so this **bounds** the cost rather than measuring it: below what this
  machine resolves, and well under 1%.
  Node count is reported alongside nps deliberately — disabling a pruner changes the tree, so nps
  alone would not capture the whole cost. It does here: **14,173,767 vs 14,173,805 nodes**, a
  difference of 38 out of 14.2M, all in `rook-endgm`, which keeps its best move. Seven of the
  eight bench positions are identical. So the tree is effectively unchanged on this set and the
  time column is the whole story.
  What the bench does **not** cover is the region the guard actually acts on. Its footprint is the
  sparse-but-lopsided ending — a side down to three men — and the bench is almost entirely above
  that, so the bound above says the change is cheap where the engine spends its time, not that it is
  cheap where the guard fires. Positions like KR+3P vs KR or KQ vs KR now run quiescence with both
  pruners off despite scoring at full scale; that is wider than safety strictly requires, and it is
  the deliberate price of keying on a count rather than on the class list.
  Paid deliberately either way: the alternative is a transposition table that can be handed a bound
  no position ever had.

### Measured

All of #128 against `b3ab55a`, the last commit before any of it: **+1.98 +/- 3.48 Elo** over 19,980
games at 10+0.1 (run `33429454765`, `Docs/EloLog.md`). The interval contains zero, so this is a
non-regression and not a gain — which is the result the change was sized for. The exact-draw classes
are a rules correction and were never conditional on a match; what needed showing is that they, the
two rook factors, the narrowed mop-up gate and the disabled quiescence pruners together cost nothing,
and the row bounds any regression at about 1.5 Elo. The gain the 3.3%-of-games figure suggests does
not appear at this time control: a correct score at a leaf is worth what the search does with it.

## 2026-08-31: Score material that cannot mate as a draw (#128, part 1)

`EvalComplex` had no concept of drawish material: a bare minor against a lone king scored ~+300 and
two knights ~+580. `EndgameScale()` (`StratEngine/Eval.cpp`) classifies the position from per-color
piece counts and returns a fixed-point scale over `ENDGAME_SCALE_MAX`; `Evaluate()` applies it to the
white-POV score before the side-to-move sign, so a scale of 0 yields exactly `GameValues::Draw`.
Recognised as drawn: bare kings, K+minor vs K, and K+NN vs K, in either orientation.

Everything else is left at full value, including opposite-coloured bishops and minor-versus-minor.
Scaled rook endings, the wrong-coloured-bishop fortress and the mop-up gate re-expression (#118 item
5) are the remaining parts of #128.

Why this first: measured over 19,980 games (run `33215162562`, `Docs/MoveQuality.md`), **656 games
(3.3%) reach K+minor vs K with the stronger side reporting >= +250, and all 656 are drawn**. 7.0% of
games end by insufficient material, and in 665 of those the better side's last reported score was
>= +150 — with a pawn still on the board six plies earlier in 44.1% of them.

`Evaluate()` returns `GameValues::Draw` before computing any term when the scale is zero — nothing
positional can move a score about to be multiplied by nothing, and these are the endings the engine
now has to play out. `Breakdown()` still computes every term, so the UCI table is unaffected.

`EvalBreakdown` gained `endgame_scale` and `endgame_adjustment`, and the UCI `eval` table an
`endgame` row plus a scale line. The row is net-only: the scale acts on the white-minus-black score,
not on either side's pieces, so its per-color columns print dashes.

### Validation

- `[eval]` regression cases per `Docs/TestDesign.md`, each drawn class asserted for both colors and
  both sides to move. Falsified against the unfixed code: with the classifier stubbed out, three of
  the new cases fail.
- Release and Debug suites both pass.
- `Run-Bench.ps1` at depth 12, interleaved before/after, seven pairs: **3,007k vs 3,014k nps
  (+0.25%)** — no measurable cost. Bench node counts are identical, so this is a clean speed
  comparison; the bench positions never reach a scaled class.

  The first implementation did cost 1.0–1.3%, and where that went is the useful part. It was not the
  classification: it was building two 5-`int` count structs in `BuildContext` on every leaf, adding
  register pressure to an already-large hot function. Reading the bitboards directly, testing
  `pawns|rooks|queens` first and popcounting only past that early-out, removes the materialisation
  and the cost with it. Two short-circuits tried *before* that diagnosis — a bitboard early-out
  guarding the call, and a single comparison on the already-computed phase — both measured no better,
  because both still built the structs.

  A probe that stubbed the classifier to a constant appeared to show the cost was elsewhere. It was
  not evidence: a constant scale lets the compiler fold the entire scale application away, so the
  probe measured a build with both halves gone.

## 2026-08-30: Prune PR-scoped caches when the PR closes (#427)

`delete-merged-branch.yml` renamed to `pr-closed-cleanup.yml` and given a second job. Nothing
referenced the old filename.

A cache written on `refs/pull/N/merge` is restorable only by another run on that same PR, so at
close it becomes unreachable and waits for LRU or the 7-day TTL. Measured before the change: **122
entries, 21.7 GB — 56% of a 39 GB store — against 101 reachable entries on `refs/heads/main`, with
every one of the 16 PRs holding them already merged or closed.** That backlog was deleted by hand in
the same piece of work; the job keeps it from returning.

The job runs on every close, not merges only: PR #422 was closed unmerged and still held 1.0 GB.

### Validation

- The endpoint the issue proposed does not exist. `DELETE /actions/caches?ref=…` answers **422
  Missing required query parameter key** — `key` is required, and deleting by key prefix would take
  the `refs/heads/main` entries that serve `restore-keys`. The job lists by `ref` and deletes by
  cache **id** instead, re-asserting `.ref` per entry so scoping does not rest on the query
  parameter alone.
- Pipeline run verbatim against live refs before landing: 122 entries deleted across 16 PRs, then
  re-run on an emptied ref to confirm a clean `exit 0` rather than a failure — the case of a
  Docs-tier PR that writes no caches at all.
- Scoping check after the sweep: 101 entries left, all on `refs/heads/main`, `cmake-deps-…` and
  `win-deps-…` among them.
- `actions/cache/usage` lags — it still reported the pre-sweep total afterwards. Enumerate
  `/actions/caches` for a current figure.

---

## 2026-08-30: ccache close-out: kill criterion read, degradation path tested (#385)

Closes #92 and #377. No functional change — this is the evidence the ccache work was justified, plus
the one fallback path that had never run.

### Validation

- **Eviction arm: pass.** Both FetchContent entries survived the week on `refs/heads/main`, accessed
  the same day they were checked. LRU eviction is active — per-run ccache entries from six days back
  are gone — and it takes those rather than the deps entries, because `restore-keys` touches a deps
  entry on every Build-tier run and an object cache only on the run after the one that wrote it. The
  risk was real and the ordering is what defused it.
- **Wall-clock arm: pass.** Build-step medians on `main` merge runs, warm samples only, each labelled
  with its `--show-stats` hit rate:

  | Job | Before | After | Δ |
  |---|---|---|---|
  | `sanitize-linux` | 235 s | 20 s | −215 s |
  | `build-and-test (Release)` | 198 s | 49 s | −149 s |
  | `build-and-test (Debug)` | 167 s | 37 s | −130 s |

  Threshold was ≥20 s on `sanitize-linux`. Summed job seconds for a Build-tier run fell from
  ~1500–1850 to ~520–650. Warm hit rates run 64–100%; the two or three cold runs per job (0–38%) are
  wide `.cpp`/header changes, excluded rather than averaged in. The Linux "before" pool is 5 samples
  and the Windows one 7 — 3 post-#378 plus 4 pre-#371, whose medians agree — short of the 8 the
  method asked for, which is stated rather than papered over.
- **Windows degradation path: pass** (throwaway PR #422, closed unmerged). The download pointed at a
  nonexistent asset with the `ccache-bin-…` cache key busted alongside it, so the download was
  actually attempted rather than skipped over a restored binary. Both legs green, `::warning::ccache
  download failed …` emitted, both stats steps skipped, builds back at 241 s and 187 s, no object
  cache written. The five Linux jobs were the control and stayed warm.

### Changed

- `Docs/CI.md` records the measured verdict in place of the "revert if…" criterion, corrects the
  footprint arithmetic (six new entries per run, not one 2.4 GB generation), and carries the
  vacuous-test trap for anyone re-running the degradation test.
- Both ccache design documents deleted. Their Harvest rows were re-verified present in
  `.github/`, `Docs/CI.md`, `Docs/Changelog.md` and #281 first; #380 and #383 superseded the
  Release-only and not-byte-reproducible rows, and `Docs/CI.md` carries the superseding facts.

## 2026-08-29: LMR depth clamp keeps one main-tree ply

### Changed

- The LMR reduction is clamped to `max(1, depth - 2)` instead of `depth - 1`, so the reduced
  null-window search always keeps at least one main-tree ply rather than dropping straight into
  quiescence. `max(1, ...)` on the bound keeps `R >= 1` independent of `lmr_min_depth`: `R == 0`
  would make the alpha re-search repeat an identical search.
- The clamp is not a corner case. `R_raw = floor(sqrt((depth - 1) * (move_number - 1)))` saturates
  the old bound whenever `move_number >= depth` — every LMR-eligible move at depth 3, the 9th move
  onward at depth 8 — so the reduced tree changes shape at nearly every node. Node counts cannot
  read this: the sign flips between depth 10 and depth 12.
- Worth **+9.64 +/- 3.63 Elo** over the merge base (19,980 games, 10+0.1, run `33215162562`);
  `Docs/EloLog.md` carries the row. Closes #363.

## 2026-08-28: SEE pruning in quiescence

### Added

- Quiescence prunes a capture whose static exchange is losing, out of check only. The guard sits
  immediately after delta pruning in the move loop and reads
  `!in_check && tuning_.see_pruning_enabled && MoveHelper::IsCapture(move) && !See::see_ge(td.board, move, 0)`.
  Threshold is exactly zero — no margin, which #398 owns. `IsCapture()` is load-bearing rather than an
  optimisation: it keeps non-capturing promotions out of the test, which SEE scores at -100 on a
  defended square.
- `SearchTuning::see_pruning_enabled`, gating the pruning only and never the SEE capture tiers in
  `ScoreMoves`. Turning it off must leave the search node-identical, which is what makes
  `Compare-SearchEquivalence` a real gate here: ordering legitimately changes the tree, so nothing
  else in this area can be proved that way. The `!in_check` guard is correctness rather than tuning
  and is deliberately outside the flag.

### Changed

- The poll-gate and abort tests pin `see_pruning_enabled = false` in their fixture. `BUSY_FEN` had
  ~1024 poll ticks of headroom at depth 1 and the pruning cut it to 1008, so the tests began failing
  on their own tripwire rather than on a defect. Pinning the flag makes the production path they
  exercise independent of search tuning; the shipping engine is now within 2% of making that path
  unreachable regardless.

Strength: **+18.41 +/- 3.62 Elo** over 19,980 games at 10+0.1 against the merge base, 18 shards x
555 pairs, pooled Ptnml(0-2) [694, 2073, 3696, 2535, 992], score 52.65%. The 95% interval
**[+14.8, +22.0]** excludes zero by five standard errors, and every one of the 18 shards has more
winning pairs than losing ones, so no slice carries it. Row in `Docs/EloLog.md`. A concurrent local
SPRT was interrupted at 946 of 2000 games and is recorded as stopped, not as a second number.

**The fixed-depth bench rows are confounded and measure neither a cost nor a gain.** The candidate
reads +3.8% nodes at depth 12, but the two builds return different scores there and so seed
different aspiration windows and root orders — the rows compare two different searches, not one
search with and without pruning. A control run with `aspiration_enabled = false` narrows the
depth-12 gap sharply and reverses the depth-16 one, which is what disqualifies these rows in either
direction. The isolated pruning effect is a large reduction in quiescence nodes at a small increase
in main-search nodes; the strength number above is the measurement that decided the change.

Validation: two falsification-checked tests. One pins the in-check exemption on a position with
exactly one legal move, itself a losing capture — deleting `!in_check &&` makes quiescence prune the
only evasion and store a fabricated mate as EXACT, and that test alone goes red. The other pins that
the flag reaches the quiescence loop, so it cannot decay into dead code. A capture-promotion can
never be pruned by arithmetic rather than by the `IsCapture()` guard alone: the destination is the
back rank, any victim there is worth >= 300, so `swap = 100 - victim <= 0` always.

Known limitation, recorded rather than fixed: SEE ignores pins, so a pruned move carries no proof it
could not beat alpha. On `4k3/8/4p3/3n4/8/8/8/3RK3 w - - 0 1` the recapturing pawn is pinned and
`Rxd5` wins a piece, but SEE scores it losing and quiescence skips it — costing one ply of horizon,
recovered by the main search at the next depth.

## 2026-08-27: SEE-based capture ordering

### Added

- `See::see_ge(board, move, threshold)` (`StratEngine/See.{h,cpp}`) — static exchange evaluation as a
  swap list on a mutated occupancy. Boolean rather than int-valued: both consumers want the same
  predicate, and the boolean form stops as soon as the answer is decided. X-rays are traced, pins are
  ignored (standard), a king attacker terminates the swap, promotions are credited once at the root,
  and en passant clears the victim rather than toggling `move.to()`.
- `MoveGenerator::AttackersTo(bitboards, square, occupancy)` — attackers of one square of both
  colours against a *supplied* occupancy, which is what lets SEE uncover x-rays as pieces leave.
  `GetAttackBoard` could not answer this: it builds a whole-side board and says nothing about which
  piece attacks what. A new query, not a new generator, so move generation is unchanged.

### Changed

- `MoveSorter::ScoreMoves` selects the capture tier with `see_ge(board, mv, 0)` instead of the sign of
  `MoveHelper::Value()`. Two of the three old tiers were unreachable in every position — `Value()`
  weights the attacker at 1/16, so every capture scored at least 44 — so this populates the losing
  tier for the first time rather than sharpening a heuristic. Order is now hash → SEE >= 0 captures
  and all promotions → killer0 → killer1 → SEE < 0 captures → history quiets.
- Non-capturing promotions get the tactical tier explicitly. They fail `IsCapture()`, so they were
  falling through to history and ranking against ordinary quiets with no credit for the queen made.
  Deliberately not SEE-tested: SEE scores a queen promotion onto a defended square at -100 and would
  file it below the quiets, when the pawn was promoting anyway.

Bench over 8 positions, `Threads=1`, against `main` @ `6a265bc`: **9-14% fewer nodes** (-12.0% at
depth 10, -8.9% at 11, -14.1% at 12). The series is not monotone, so the range is the estimate and
the depth-12 figure is not. nps flat, so the tree is smaller rather than the code faster. All eight
best moves are preserved at every depth — a stability signal that the reordering did not destabilise
the search, not evidence of the gain.

Strength: `-Sprt Gain [0, 10]`, 500 games at 10+0.1 against the same reference, **inconclusive at the
game cap** — +32.05 +/- 22.83, LLR 1.99 of 2.94. Unlike the #401 row it is not a stalled test: the
LLR climbed steadily, the 95% interval [+9.2, +54.9] excludes zero and LOS is 99.7%, all of which is
what an SPRT looks like when the true effect sits at or above the tested band. Merged on that
evidence plus the node reduction, without buying the ~1000 further games a verdict would cost. The
point estimate is not a size and must not be quoted as one. Row in `Docs/EloLog.md`.

The order landed here is **not** the one the design approved. That order — SEE-equal captures below
the killers, SEE-losing below the quiets — was implemented and measured at **+56%** nodes. Captures
are never LMR-reduced wherever they sit, so demoting one saves no depth while lowering the
legal-move number, and so weakening the reduction, of every quiet it steps over. `update_history`
clamping to `[0, HISTORY_MAX]` with no penalty path makes this worse rather than safe: a zero-scored
quiet is unmeasured, not judged better than a losing capture. Killers are the exception — already
LMR-exempt — so letting them alone jump a losing capture reorders cutoffs without moving any
ordinary quiet. Full matrix in `.claude/plans/in-progress/quiescence-move-ordering-and-see.md`.

Validation: three falsification-checked `see_ge` cases (mid-swap x-ray, en-passant victim off the
destination square, king-terminates-swap), three ordering cases in `SortTests.cpp`, and a throwaway
python-chess fuzz over 54,513 **pseudo-legal** captures and promotions with 0 mismatches — including
2,251 moves that are pseudo-legal only, which is the class `ScoreMoves` actually receives and a
legal-moves-only fuzz never reaches. python-chess supplies no SEE, so the fuzz reference is an
independent *implementation*, not an independent *specification*: it catches board-representation
bugs, and a shared misreading of king-termination or en-passant semantics would appear in both. The
falsification-checked hand cases are what cover that. No `Run-PerftCheck`: `AttackersTo` adds no
generated move.

---

## 2026-08-27: quiescence orders evasions by history, not by piece weight

### Fixed

- Since #311 made quiescence legal while in check, an in-check node handed its **whole legal
  evasion list** to `MoveSorter::SortMovesByValue`, whose second parameter is named `captures`.
  `MoveHelper::Value()` scores a quiet move as `-PieceHelper::Value(mover) / 16`, so every quiet
  evasion sorted below every capture and the heaviest quiet sorted last. The king is worth 10000
  against the queen's 900, so a king evasion scored -625 to a queen interposition's -56 — and a
  king walk is very often the only legal reply, so the move most likely to be best was searched
  last. Closes #320.
- The in-check path now orders through `MoveSorter::ScoreMoves`, the scorer `pvs()` already uses,
  so quiet evasions are scored by **history** and a king evasion rises on measured merit. The hash
  move is deliberately `Move::EmptyMove()`: quiescence must not mine `best_move` in either phase,
  because `store()` inherits a same-key entry's move across a phase change (`TranspositionTable.h`).
  Ordering is extracted into `AIPerplex::order_quiescence_moves()` so the decision is directly
  testable.
- `SortMovesByValue`'s `captures` parameter renamed `count`, plus an assert that the sorted range
  really is captures-and-promotions. Nothing checked between #311 and #320, which is why the defect
  survived; the assert is what catches the next recurrence.
- `MoveHelper::Value()` caps a **king**'s LVA weight at a queen's instead of taking it from the
  king's 10000 cp notional value. At 10000 it scored `KxR` as `500 - 625 = -125`, which `ScoreMoves`
  filed in the *losing*-capture tier below every quiet evasion — the best move in the position,
  searched last. Capped, `KxR` scores 444 and sits among the winning captures, behind an equally
  valuable capture by a cheaper attacker.
  It is capped rather than dropped, and the distinction matters: a *legal* king capture is unopposed
  and would deserve the victim outright, but move generation is pseudo-legal — `GenerateOfficerMoves`
  masks the king's destinations against own pieces only — so `Value()` is also reached for king
  captures `DoMove` will reject, and it has no legality information with which to tell them apart.
  Dropping the term entirely would order an illegal king capture ahead of every legal move.
  The defect was already live in `pvs()`; routing quiescence through `ScoreMoves` is what made it
  visible. Both sorters are fixed together, so this PR is deliberately **not** node-identical
  with its base.
- `ScoreMoves` now breaks score ties on generation order. `std::sort` is not stable and equal scores
  are common — an in-check node with a cold history table scores every quiet evasion 0 — so the
  whole tied block was permuted arbitrarily, and differently across stdlib versions.

### Changed

- `.claude/plans/in-progress/` added for plans whose implementation has started; both
  `ccache-*-ci.md` moved there under #385. Naming the remaining top-level state is #400.
- `CONTEXT.md` created at the repo root — a glossary, starting with move classification. The
  categories overlap in ways that have already produced a defect: a king capture of the checking
  piece is both a king evasion and a capture of the attacker, and an en passant capture of a
  checking pawn does not land on the square its victim occupies.

### Validation

- Five new `[qsearch]` tests, three **falsified first** rather than written after the fact. The two
  king-capture tests bracket the cap from both sides and neither alone pins it: dropping the cap
  fails "a legal capture outranks an illegal king capture" (the illegal `Kxe2` displaces `Rxe2`),
  and removing the king branch entirely fails "capturing a contact checker outranks fleeing" (`KxR`
  sinks below every quiet). Reverting the in-check branch to `SortMovesByValue` fails exactly the
  ordering test and no other. Debug and Release suites green.
- This PR is **stacked on #401** and measured against it, not against `main`. Routing quiescence
  through `ScoreMoves` moves an illegal king capture to the front of the sorted list, which — while
  `pvs()` reduced by list index — also shifted every legal move's LMR reduction. Measuring against
  `main` would have bundled an ordering change with an accidental pruning change.
- Measurement, both against the #401 branch tip @ 22572d5, 10+0.1, `Threads=1`:
  - `-Sprt Custom -Elo0 -10 -Elo1 0` — **H1 accepted at 1082 games**, +12.53 +/- 15.06. A decision,
    not a size: it says "not a regression", and its interval still contains zero.
  - CI strength lab, **19,980 games** (18 shards x 1110, pooled over 9990 pairs) — **+24.47 +/- 3.66
    Elo**, score 53.52%. This is the estimate. Both rows in `Docs/EloLog.md`.

  The reference is the #401 tip rather than `main` for the reason above. It has since gained two
  test-only commits, which changed the candidate's SHA under a rebase but not the shipping binary.

Design: `.claude/plans/in-progress/quiescence-move-ordering-and-see.md`. First of three PRs; #86
follows with SEE ordering and SEE pruning.

---
## 2026-08-27: LMR reduces by legal moves searched, not by list index

### Fixed

- `pvs()` drove both LMR terms — the `lmr_min_move_index` gate and `sqrt(si - 1)` — from the sorted
  list index. That list is pseudo-legal, so every illegal move sorted ahead of a legal one inflated
  its index and made LMR engage earlier and reduce harder: how hard a move was reduced depended on
  what the generator emitted before it. A new `move_number` counts legal moves searched and is what
  both terms read; `si` only walks the list. Closes #401.

### Validation

- A deliberate behaviour change, so equivalence is not the gate. `Compare-SearchEquivalence.ps1` at
  depth 12 is DIFFERENT on 6 of 6 positions with node deltas +17 to +1170 and identical PVs and
  scores — the defect was pervasive and small. `Run-Bench.ps1` +0.3% nodes, nps flat.
- SPRT `[-10, 0]`, 500-game cap: inconclusive, -4.86 +/- 23.26, LLR never left zero — read as "not
  resolvable at this sample size", not as a measured regression. Row in `Docs/EloLog.md`.

### Notes

- #363 is blocked on this: it asks whether the reduction is correctly tuned at the `lmr_min_depth`
  boundary, and this change alters which nodes reach that boundary.

---

## 2026-08-26: pvs() uses a TT bound only to cut off

### Fixed

- `pvs()` narrowed `alpha`/`beta` from a TT bound but classified the result against the
  `original_alpha` captured before the probe, so a node could search under one window, report
  under another, and store the bound itself as `EXACT`. The same defect PR #392 fixed in
  `quiescence()`; the fix is the same shape — an entry is used when it already resolves the node
  against the caller's window, never to narrow it. Closes #393.

### Validation

- `Compare-SearchEquivalence.ps1` against `origin/main`: **identical** across 90 compared lines,
  6 positions at depth 12. Every call site passing `is_pv_node = false` also passes a null window,
  so `beta == alpha + 1` wherever the narrowing was enabled and neither bound had room to move —
  the defect was reachable through `pvs()`'s own signature but not through the search. No SPRT: an
  unchanged tree has nothing to measure.
- Bench 2.92M → 2.94M nps, one run each, node totals identical.
- Three regression tests. One is a falsifier — against the unfixed code the seeded node returned
  and stored 154, the planted bound, where its own search returns -46. The other two are
  non-regression guards on the cutoffs the fix keeps, and pass either way by construction.

---

## 2026-08-26: the lint Gate analyses changed headers

### Added

- A changed `.h` now selects **one** translation unit that includes it, from an include graph over
  the tracked sources. Previously a header-only diff selected nothing, reported green, and waited
  for Nightly `lint-tree`. clang-tidy already reports header findings through `HeaderFilterRegex`;
  it just needed an includer to reach them from.
- One unit rather than the dependent set: `defines.h` and `Move.h` reach 44-55 of 62 units, which is
  a whole-tree run. The cover is 14 units with every header in the repository changed at once, and
  1-3 for real changes. Engine units are preferred over test units (no Catch2, so faster). A header
  no unit includes is reported as uncovered rather than silently skipped.

### Fixed

- `Run-Lint.ps1` crashed on any change touching exactly one file — PowerShell unrolls a one-element
  array on return, so `$files.Count` threw under `Set-StrictMode -Version Latest`. Pre-existing, and
  it only stayed hidden because most changes touch two or more files.

### Validation

- Falsified end to end: a `performance-unnecessary-value-param` trigger planted in `ArgParse.h` is
  caught with the header as the only changed file (1 unit, 2.5 s, one finding); reverting it leaves
  the same scope passing clean.
- Nine self-tests, covering transitive includes, shared cover across headers of one component, the
  engine-over-test preference, profile eligibility, uncovered headers, and the header-name
  uniqueness the name-keyed graph depends on.
- `.ninja_deps` was the obvious source for this mapping and does not work: the lint job configures
  but never builds, so no deps log exists. `run-clang-tidy` and `clang-tidy-diff` do not solve it
  either — see PR for why, and #282 for the `--fix` hazard found on the way.

---

## 2026-08-25: quiescence may use MAIN TT entries (#337, PR #392)

### Changed

- `quiescence()` cuts off on a `SearchPhase::MAIN` entry at `depth >= 1`, where it previously used
  `QUIESCENCE` entries only. Since #319 a quiescence store landing on a main entry for the same key
  is declined, so at those keys quiescence had **no** cache: probe, refuse to read, re-search, be
  declined, repeat. The keys are the frontier nodes `pvs()` stores at depth 1, hence the endgame bias.
- A MAIN entry covers a full-width ply plus the quiescence below it, so its bound is valid here.
  `pvs()` returns at `depth <= 0` before computing a key, so no depth-0 MAIN entries exist.
- The probe is **cutoff-only** — it never narrows alpha or beta. Narrowing is invisible to the
  classification at the bottom of `quiescence()`, which measures against the alpha captured before
  the probe, so the node could return the TT's bound as its own `EXACT` score. Found by
  `search-reviewer` on PR #392; pinned by two `[search][tt][qsearch]` tests. The same shape survives
  in `pvs()` — **#393**.
- `best_move` is still never read from the TT by quiescence, so `store()`'s cross-phase move
  inheritance stays inert.

### Validation

- SPRT NonRegression, 500 games at 10+0.1 vs `main` @ `3840612`: **+35.56 +/- 23.25, LOS 99.87%**,
  inconclusive at the cap. `Docs/EloLog.md` carries the row.
- `Run-Bench.ps1` depth 12, `Threads=1`: total nodes −4.7%, with `rook-endgm` **−41.4%** and
  `tactical-5` **−23.2%** — the two positions #319 regressed, which was the falsification test.
- **`closed-mid` costs +163%**, reproduced at depths 10-13. Shipped open as **#391**; four probe
  rules were compared and none removes it without giving back the endgame win.
- The Elo figure predates the cutoff-only fix, which moved the bench by +0.05% — below anything a
  match resolves, so it was not re-run. That +0.05% also refutes the review's hypothesis that the
  narrowing explained #391: `closed-mid` is unchanged to six figures with it gone.

---

## 2026-08-24: ccache on the Windows Debug build; `/Z7` (#380)

### Changed

- `CMAKE_MSVC_DEBUG_INFORMATION_FORMAT` is `Embedded`, so Windows Debug builds `/Z7` rather than
  `/Zi`. ccache cannot cache `/Zi` — a PDB is shared mutable state with nothing self-contained to
  store — and this is what lets the Debug CI leg use the compiler cache.
- `cmake_minimum_required` 3.24 → **3.25**, the minimum for CMP0141. Without that policy
  `CMAKE_MSVC_DEBUG_INFORMATION_FORMAT` is inert and `/Zi` arrives via `CMAKE_CXX_FLAGS_DEBUG`.
  Deliberately no further: raising the baseline flips every policy in between at once (#382).
- `build-and-test` runs both legs through ccache, one cache entry each.

### Removed

- Edit and Continue as a stated reason to keep MSVC (`CLAUDE.md`, `CMakePresets.json`,
  `Docs/Workflow.md`). E&C requires `/ZI` and both compilers built Debug with `/Zi`, so it was never
  enabled. MSVC stays for interactive debugging, as the fallback when the VS Clang component is
  missing, and because it honours flags clang-cl accepts and silently drops.

### Why

- #377 cached Release alone and moved the Windows job by ~5 s: it is a two-leg matrix, both legs must
  finish, so caching one hands the floor to the other. Debug was the floor at ~156 s.

### Validation

- `/Z7` costs nothing measurable, which is what made it unconditional rather than CI-only: build time,
  total object size and the linker-produced `StratChessEvolved.pdb` are unchanged against `/Zi`, and
  the suite is identical. Debugging is unaffected — the linker still emits the executable's PDB.
- **The gate is the byte-identical comparison #381 restored, not #379's object-level substitute:**
  Debug cold cache versus warm, **0 of 92 artifacts differ**, at a 98/98 hit rate. Local Debug build
  28.7 s cold → 2.0 s warm; suite 502/7515 from the warm-cache binary.
- Debug remains reproducible after the `/Z7` switch: 0 of 92 artifacts differ across a rebuild.

---

## 2026-08-24: The Windows build is reproducible (#381)

### Added

- `/Brepro` on the compile and link lines of both MSVC-frontend branches of `strat_configure_target`.
  ELF needs no equivalent — the GCC builds were already reproducible, which is what let #375 gate on
  binary hashes in the first place.

### Why

- Every COFF object carries a `TimeDateStamp` and every PE image a header timestamp, so two clean
  builds of one commit produced different bytes. That cost a validation gate: #375's byte-identical
  cold-versus-warm comparison, the check that a ccache build produces what an uncached one does, was
  simply unavailable on Windows — it would have gone red against an unmodified tree. PR #379 had to
  fall back to comparing objects rather than binaries.
- Both halves are load-bearing: the compile flag settles the objects, the link flag settles the
  image, which the linker stamps independently of them.

### Validation

- **Two clean builds of one commit, same build directory, three configurations:**

  | Configuration | Before | After |
  |---|---|---|
  | Release | 61/90 objects, 2/2 executables differ | **0 / 0** |
  | Debug (`/Zi`) | 90/90, 2/2 | **0 / 0** |
  | Debug (`/Z7`, as #380 will build it) | 90/90, 2/2 | **0 / 0** |

- `Run-Bench.ps1` before/after, clang-cl Release, depth 12, `Threads=1`: **node counts and best moves
  identical in every position** (21,457,322 total both), which is the equivalence check and rules out
  any code-generation change. nps 2,884,436 → 2,930,127 and wall clock 7,439 → 7,323 ms, i.e. within
  noise in the favourable direction.

### Notes

- **Compare rebuilds in the same build directory.** `/Z7` embeds each object's own path in its
  `debug$S` record, so a Debug comparison across two differently-named build directories reports
  differences a rebuild in place never has. This was measured wrongly that way first.

---

## 2026-08-24: ccache on the Windows Release build (#377)

### Added

- `build-and-test (Release)` runs clang-cl through ccache, with its own `actions/cache` entry
  (`ccache-windows-clang-cl-release`) capped at 400M. `.github/actions/setup-ccache` gained a Windows
  install step for the `windows-x86_64` asset of the same pinned release, so one action still holds
  every version and hash.
- The launcher reaches CMake as the `CMAKE_CXX_COMPILER_LAUNCHER` environment variable rather than a
  `-D`, because the Windows leg goes through `build.ps1` and that wrapper takes no pass-through for
  cache variables. `build.ps1`, `CMakeLists.txt` and the presets are untouched; a local build is
  bit-for-bit the same command lines as before.

### Notes

- **Release only.** ccache cannot cache `/Zi`, and Debug carries it on every translation unit;
  Release carries no debug-information flag at all, so it needed no decision about one. Making Debug
  cacheable means `/Z7`, which is a change to how the shipping toolchain builds.
- **The prize is bounded by the Debug leg**, and turned out to be almost nothing. `build-and-test` is
  a two-leg matrix and both legs must finish, so caching Release moves the job down to Debug rather
  than to a warm-cache build time — and #378, merged first, had already taken ~90 s off the Release
  leg's cold build and closed the gap. Two attempts on one commit: cold ccache 148 s Release / 161 s
  Debug, warm ccache **58 s** Release / 156 s Debug. The Release build falls by 90 s; the job falls by
  about 5 s. #377's "316 s → 175 s" ceiling assumed Windows leaves the critical path. It does not, and
  it will not until the Debug leg is cached too, which needs `/Z7`.
- Landed on that basis rather than on wall clock: it is correct, free at runtime, degrades safely, and
  it retires the one genuinely uncertain part of caching Windows. #92's ≥20 s criterion transfers to
  the Debug follow-up, where it is the whole question. The eviction arm still applies here — a fifth
  entry against the 10 GB budget, and the largest of them.

### Validation

- clang-cl plus ccache — the combination #92 called "the least-trodden" and #377 recorded as untested
  — verified locally before landing (98 of 98 cacheable calls, 100% direct hits, 35.2 s cold against
  3.6 s warm) and then on the runner image itself: **107 of 108 calls cacheable, 93.5% hits with 100
  direct** on the second attempt of the same commit.
- **The Linux byte-identical-binary gate does not transfer, and was replaced rather than skipped.**
  The clang-cl build is not reproducible on `main` today: two clean builds of the same commit differ
  in 59 of 73 objects, because each object carries a COFF `TimeDateStamp` — one translation unit
  compiled twice, two seconds apart, differs in exactly one byte at offset 4, and is byte-identical
  under `/Brepro`. The gate used instead is cold-versus-warm at the object level, where ccache cold
  and warm agreed on every project translation unit (the single difference was CMake's own
  compiler-probe artifact).
- CMake's environment-variable initialisation of the launcher confirmed locally:
  `CMAKE_CXX_COMPILER_LAUNCHER:STRING=ccache` in `CMakeCache.txt` and `LAUNCHER = ccache` in
  `build.ninja` with no `-D` passed.

---

## 2026-08-24: Catch2 builds as unity units, recovering #371's Windows build cost (#372)

### Changed

- `Catch2` carries `UNITY_BUILD ON` with `UNITY_BUILD_BATCH_SIZE 16`, so its 107 sources compile as
  seven translation units rather than 107. Nothing about how the library is consumed changes; the
  imported-target migration from #166 stands.

### Why

- #371 replaced Catch2's single amalgamated translation unit with the 107 modular ones, and #372
  (correction 4) measured the result on Windows: `build-and-test (Release)`'s Build step went from a
  185 s median to 246 s. Linux absorbed it and Windows did not.
- Measured locally with clang-cl Release, the cost is header parsing, not code: the whole library as
  one translation unit compiles in **7.1 s**, while the 107 separate ones cost **232 CPU-s** — the
  same headers parsed 107 times over. Batching returns that to **40 CPU-s**, which is ~48 s of a
  four-core runner's wall clock.
- Batch size 16 rather than 0 (a single unit): seven units of ~6 s parallelise across a runner's
  cores where one 22 s unit cannot, so the larger batch is worth 15 CPU-s to avoid a serial edge.

### Validation

- Fast-tier suite unchanged at 505 cases / 7520 assertions, Windows clang-cl Release.
- Clean builds on this machine, Release: 34.4 s baseline → 31.7 s. Debug configures and builds
  clean, so `/Zi` and `/RTC1` are unaffected.
- Catch2 slab, from `.ninja_log`: 232.3 CPU-s over 109 edges → 39.7 CPU-s over 10.

---

## 2026-08-24: ccache on the Linux CI builds (#92)

### Added

- ccache in front of the compiler on `build-and-test.yml`'s four Linux configurations
  (`build-linux` Release and Debug, `sanitize-linux`, `tsan-linux`) via
  `-DCMAKE_CXX_COMPILER_LAUNCHER=ccache`. Installed from ccache's upstream static release tarball
  (`ccache-4.13.6-linux-x86_64-musl-static`, SHA-256 pinned) rather than apt — the runner image
  does not ship ccache, and an apt install would put an Ubuntu mirror on the critical path of every
  Linux job, which the workflow's standing decision already rules out elsewhere.
- A failed download or hash mismatch degrades the job instead of failing it: the install step
  records an `available=false` output and emits a `::warning::` annotation, and the configure step drops
  the launcher flag on that path — needed because the flag configures fine against a missing binary
  and only then fails the build at the first Ninja edge.
- The install, its pinned version and hash, and the per-configuration object cache live in one
  composite action (`.github/actions/setup-ccache`) rather than being repeated in each job, so a
  version bump cannot land partially and leave configurations on different ccache builds. This is
  the first composite action in the repository, so `.gitignore`'s `.github` allowlist gained
  `!/.github/actions/*/action.yml` — without it `git add` skips the file silently.
- One `actions/cache` entry per configuration (`ccache-linux-release`, `-debug`,
  `-asan-ubsan-stdlibdebug`, `-tsan`), never shared, capped at `CCACHE_MAXSIZE=400M` each. Each job
  zeroes ccache's stats immediately before the build and prints them immediately after, so the
  per-run hit rate is readable from the log instead of being cumulative across every run that
  populated the entry.
- Windows is deliberately untouched: clang-cl plus ccache is the least-trodden combination here, and
  the Windows leg already runs in parallel with the Linux ones, so caching it would not move the
  run's wall clock.

### Validation

- No Elo match or bench pass: ccache changes how the binary is produced, not what it is. The gate is
  a byte-identical `build/StratChessEvolved` and `build/StratChessTests` cold versus warm, plus a
  throwaway-commit test of the degradation path (broken download URL, confirming every Linux job
  still goes green with the warning annotation).
- The wall-clock verdict — a ≥20 s median drop on `sanitize-linux` merge runs, read alongside a
  `gh cache list` check that ccache churn is not evicting the FetchContent dependency cache — was
  measured a week later and recorded under #385 below. Do not carry forward issue #92's original
  "~90 s" estimate; it was costed against `build-linux (Release)` as sole critical path, which #372
  showed it is not.

## 2026-08-23: Dependencies consumed as CMake imported targets (#166)

### Changed

- The three dependencies are configured as real CMake subprojects and consumed through
  `spdlog::spdlog_header_only`, `nlohmann_json::nlohmann_json` and `Catch2::Catch2WithMain`,
  replacing `SOURCE_SUBDIR do-not-configure` populate-only mode and the hand-written include
  directories. The build no longer knows any dependency's internal directory layout.
- The 34 test files switch from `<catch_amalgamated.hpp>` to the modular Catch2 headers, and
  `catch_amalgamated.cpp` is no longer compiled.
- Catch2 is the one dependency that becomes a compiled library, and it passes `std::string` and
  `std::vector` across the link boundary, so `STRAT_STDLIB_DEBUG` and `STRAT_SANITIZE` are applied
  to its targets as well. Without that, the `sanitize-linux` job links a Catch2 built at project
  defaults against test TUs built with `_GLIBCXX_DEBUG` — a binary that compiles, links and then
  misbehaves inside Catch2's own string handling.
- `SPDLOG_SYSTEM_INCLUDES`/`JSON_SystemInclude` are enabled and Catch2's interface include
  directories are marked SYSTEM by hand (it has no option for it). Imported-target includes are
  ordinary `-I` paths, and this build is `-Werror`/`/WX` everywhere.
- spdlog's compiled library is excluded from the default target set: its CMakeLists defines it
  unconditionally, and nothing links it.

### Fixed

- `SortTests.cpp` now includes `<climits>` for `INT_MIN`, which the amalgamated Catch2 header had
  been supplying transitively. GCC-only — clang-cl's headers still provide it.

### Validation

- Search output identical to `origin/main` at depth 12/`Threads=1` across 6 positions
  (`Compare-SearchEquivalence.ps1`), 90 compared lines.
- Fast-tier suite unchanged: 505/7520 on Windows clang-cl and Linux/GCC Release, and 502/7515 under
  the `sanitize-linux` configuration — matching the baseline in that configuration too.
- The instrumented build (`-DSTRAT_SANITIZE=address,undefined -DSTRAT_STDLIB_DEBUG=ON`) was run
  locally under WSL before pushing, with the Catch2 translation units confirmed to carry
  `_GLIBCXX_DEBUG`, `-fsanitize=address,undefined` and `_GLIBCXX_ASSERTIONS`.
- Clean build time is unresolvable on this machine: three interleaved runs per variant put the
  Windows baseline itself between 28.4 s and 41.4 s, a spread wider than any difference between the
  variants. Linux build time is likewise within noise (47.3 s vs 48.5 s mean). Linux fast-tier
  *runtime* is the one consistent difference — 21.7–22.1 s against a 20.7–21.3 s baseline, roughly
  5%, non-overlapping across three runs, cause not established. Windows shows no such effect. None
  of this gates the change; build throughput is explicitly not this project's bottleneck (#81).

---

## 2026-08-23: Dependency version bumps (#366, #367)

### Changed

- `spdlog` v1.16.0 → v1.17.0, `Catch2` v3.13.0 → v3.15.3 in `CMakeLists.txt`. Both still ship the
  amalgamated/populate-only layout the build depends on, so no other source change was needed.
  `nlohmann_json` stays at v3.12.0 — already current upstream.
- Updated the thirteen `actions/cache` keys that spell the versions literally
  (`build-and-test.yml` ×5, `nightly.yml` ×7, `strength.yml` ×1) so CI does not carry a stale
  dependency cache.
- Validated: search output identical to `origin/main` at depth 12/`Threads=1` across 6 positions
  (`Compare-SearchEquivalence.ps1`), nps unchanged within noise, fast-tier suite unchanged at
  505/7520, and a Linux/GCC build under WSL compiles and passes the same suite — covering the one
  real risk in this bump, spdlog's bundled `{fmt}` major version jump.
- Target-consumption migration (`spdlog::spdlog_header_only` etc., issue #166) landed as a separate
  follow-up PR — see the entry above.

## 2026-08-21: Concrete production-search boundary (#256)

### Changed

- `AIPerplex` is a standalone concrete service: `Search(const Board&, const SearchLimits&,
  IterationObserver)` takes its root and optional observer per call and returns completed telemetry
  by value. It owns evaluator, TT, search control, tuning and per-game search state; it is no longer
  an `IPlayer` or `PlayerAiBase` subclass and keeps no last-result cache.
- Game mode uses the required by-value `SearchPlayer { Board&, AIPerplex value }` adapter to preserve
  `IPlayer::GetMove`. The free, config-aware `CreatePlayer` factory maps concrete configuration and
  starts lifecycle before erasing the player type. A generic `ISearchEngine` remains intentionally
  deferred because there is only one production implementation.
- `SearchControl` composes limit resolution, timer and stop/node state for concrete and legacy search.
  Per-call iteration observers and returned `SearchResult` telemetry replace mutable capability state;
  `Game` owns the combined elapsed/node performance totals. UCI owns one concrete service directly
  across `ucinewgame` and preserves its stop/start lifecycle.

### Validation

- Boundary regressions cover returned-result lifetime, new-game TT/heuristic clearing, legacy
  aspiration seeding, UCI `eval` breakdown consistency, immediate stop, and concurrent `isready`.
- The post-review production binary (`b44fc9deadca`, implementation commit `53202cf`) is exactly
  equivalent to merge base `54d3e54` at depth 12 and Threads=1: all six positions and 90 compared
  iteration/final lines match. Marker-wait movetime, clock, and node probes completed without a
  stall/time loss; candidate UCI times were monotonic through the final line.
- Two repeated depth-12 benchmark passes each visited 21,457,322 nodes and returned the same eight
  best moves as the original five-pass evidence. Aggregate rates were 3.086M and 3.086M nps, within
  normal run noise; this refactor makes no Elo, nps, or strength-gain claim.
- Full/pre-commit/pre-PR gates, 10x36 tactical stability, bounded AIPerplex self-play, the 2,000-run
  UCI command race probe, and all six WSL ThreadSanitizer Lazy-SMP scenarios passed after the
  exception-safe launch cleanup.

---

## 2026-08-21: One reversible position record; the outcome leaves the board (#348 stage 2)

Design: `.claude/plans/gameinfo-position-record-split.md`.

### Changed

- `GameInfo` is deleted. A private `Board::PositionState` (24 bytes, `static_assert`ed padding-free)
  replaces it and absorbs the four parallel `MAX_PLY` undo arrays — `zobrist_history_`,
  `irreversiblePlyHistory_`, `gameInfoHistory_`, `capturedHistory_` — into one `state_history_`.
  Undo storage per `Board` drops from 9,472 to 6,144 bytes, and each make writes one contiguous
  record instead of four scattered stores.
- The game outcome is no longer board state. `ThreadData::root_game_state` and
  `PlayerAiBase::root_game_state_` replace `Board::SetGameState`; `SearchResult::game_state` is now
  the only channel by which a verdict leaves a player. Two carriers, not one, because
  `adjustScoreForGameState` runs on every Lazy SMP helper.
- `Board::GetGameInfo()` is gone; its 59 call sites read narrow accessors, with `fullmove_count()`
  added. Closes #355 and #356.

### Fixed

- A search that aborted before its first root node completed reported the *previous* call's verdict,
  inherited via `td_.board = m_Board`. Since stage 1 made `Game::Run` terminate on that field, a
  stale win could end a game on a move that decided nothing. The carrier is now reset per
  `GetMove` call.
- FEN halfmove/fullmove counters and the UCI `position ... moves` list are bounded at the limits of
  the game itself (11797 halfmoves / 5899 moves / 11797 plies, `GameState.h`) and rejected past
  them, rather than accepted and silently truncated into the narrowed fields.

---

## 2026-08-20: Board is the single authority for position metadata (#348 stage 1)

Design: `.claude/plans/gameinfo-board-single-authority.md`.

### Changed

- `Board` gains `ep_square()`, `castling_rights()`, `halfmove_clock()` and `last_move()`, and
  `DoMove` now writes `lastMove` — the field the board had always saved and restored but never set.
  `MoveGenerator::ComputeLegalMoves`/`ComputeCaptures`/`GeneratePawnCaptures`/`AddCastleMoves` and
  `PlayerHuman::IsAnyLegalMoves` drop their `const GameInfo&` parameter and read the board they are
  already given. Move generation and the Zobrist hash can no longer be keyed on different objects.
- `IPlayer::GetMove(GameInfo&, const SearchLimits&) -> Move` becomes
  `GetMove(const SearchLimits&) -> SearchResult`, with `SearchResult` moved to its own header and
  given a `GameStates game_state`. The returned value is the post-join aggregate, indistinguishable
  from `GetLastResult()` at any thread count.
- `Game::Run` retains the mover and its result, commits the move, then adjudicates — the returned
  state first, then the fifty-move rule on the position the board has actually reached. The draw can
  never overwrite a mate, a stalemate or `HUMAN_EXITED`. `Game::gameInfo_` collapses to a
  `GameStates`, and `IPlayer::EGameStateChanged` is retired: exactly one channel now reports the
  outcome.

### Removed

- `ThreadData::info_seq` and `PlayerAiBase::m_infoSeq`, with `get_last_info`/`GetLastBoardInfo`,
  `store_info_at_ply`/`StoreInfoAtPly`, `add_move_to_seq`/`AddMoveToSeq`,
  `add_null_move_to_seq`/`AddNullMoveToSeq` and `CheckGameOver`'s `fromBoard` branch. The per-node
  `GameInfo` copy is gone; the board's O(1) undo stack already held everything they carried.
- `Game::SetGameParams`, `Game::SetCustomGame` and `customGame_`, which round-tripped the board's own
  values back out of it. `Config` loses its `Game*` with them — its only use — which also closes a
  latent null dereference on the FEN path.

### Added

- `GameLoopTests.cpp` and a narrow `Game::TestAccess` seam: `Game::Run` had no automated coverage at
  all, and this change re-routes every outcome path through it. Covers the 99 → 100 transition and its
  precedence rule, root mate, root stalemate, `HUMAN_EXITED`, and a high-clock custom FEN.
  `Docs/TestDesign.md` → Game Loop Test Access.
- A `Threads > 1` test that `GetMove`'s return value and `GetLastResult()` agree.

### Validation

- `Compare-SearchEquivalence.ps1 -BaselineRef origin/main`: **identical** across 90 compared lines,
  6 positions, depth 12, `Threads=1` — re-run after each step that could have broken it. This is the
  behaviour-preserving claim, not a formality.
- Two temporary Debug asserts, committed and then deleted with the code they justified: one that
  `info_seq[ply]` matched the board at every node, one that the legacy agents' parent move already
  equalled `board.last_move()`. Both ran clean across the Debug suite, a 158-move game-mode self-play,
  UCI at `Threads=4`, and one complete self-play game per legacy agent.
- `Run-Bench.ps1`, clang-cl, `Threads=1`, 4 alternating runs per side: **2,981,112 → 3,071,809 nps
  (+3.0% on means)**, every candidate run above every baseline run. Node counts identical
  (21,457,322). Removing the per-node `GameInfo` copy and `UpdateBoardInfo` outweighs the 2-byte
  `lastMove` store `DoMove` gained.
- `Run-PerftCheck.ps1` clean, and `search-reviewer` dispatched on the search diff.

Closes #308 — the dangling-reference hazard in `quiescence()` disappears with the vector it pointed
into. Re-scopes #292: the per-node copy is gone, `gameInfoHistory_` remains.

---

## 2026-08-17: A same-key TT store now obeys the replacement policy (#319)

### Fixed

- `TranspositionTable::store()` short-circuited on `entry.key == key` and overwrote the slot with no
  regard for phase, depth or bound. Everything the replacement policy decides was skipped on the one
  path where both sides describe the *same position*. It now scores the incoming entry against the
  one it would replace, with `replacementScore()` — the same ranking that decides evictions, reused
  rather than restated, since a second hand-written policy is how the hole appeared in the first
  place.
- An equal score is not treated as an equivalent entry. The ranking quantises in order to compare
  *different* positions — a quiescence ply is worth half a main-search ply, the PV bonus is priced at
  two plies, and the bound is not an input at all — so an equal score covers three cases where
  overwriting discards the better claim: quiescence budget 1 losing to 0 (both round to rank 0, while
  `quiescence()` admits an entry on raw depth), a depth-10 non-PV entry losing to a depth-8 PV store
  (both 2560), and an exact score losing to a bound of the same depth. `sameKeyStoreWins()` falls
  through an equal score to phase, then raw depth, then exactness, and overwrites only when nothing
  separates the two — the same node re-searched, which is what PVS's re-search and the aspiration
  retries produce.
- A declined store is dropped whole: nothing is merged into the retained entry and its age is not
  refreshed, so winning here does not also buy the entry a longer life against the other keys in its
  bucket.
- A store that wins the slot but carries `Move::EmptyMove()` keeps the move already there. That is a
  separate case, not a consequence of the ranking: `pvs()`'s own null-move cutoff and terminal
  mate/stalemate stores write an empty move at full depth, so they outrank the entry they land on and
  erase its hash move legitimately. The move is a pure ordering hint produced for this same key and
  reaches nothing but `MoveSorter::ScoreMoves()`, where it is matched against the freshly generated
  legal moves.

### The measurement

Both failure modes were counted on `090e3f8` before the fix (#335 has the method): PV nodes lying on
the **previous** iteration's accepted PV, so each was certainly stored last iteration and a miss is a
loss rather than a first visit. `Threads=1`, `go depth 12`, four positions. The instrumentation was
reverted rather than committed; it is reproduced here on the same build and re-run after the fix.

| | before | after |
|---|---|---|
| PV nodes examined | 197 | 221 |
| usable MAIN entry with a move | 176 | **221** |
| entry present, phase QUIESCENCE | **18** | 0 |
| entry present, MAIN, `best_move` empty | **3** | 0 |
| entry absent — evicted under capacity | 0 | 0 |

Capacity replacement fired in none of the samples on either side, so the key-match short circuit was
not one contributor among several — it was the whole of the observed damage. The examined count rises
because the PV itself gets longer once the ordering holds.

### Validation

- **Not** a fixed-depth-equivalence change: it alters what the table holds under normal search, so
  `Compare-SearchEquivalence.ps1` is expected to differ and was not run as a gate.
- `Run-Bench.ps1`, depth 12, `Threads=1`, both sides clang-cl Release, the two binaries measured
  back to back: total nodes 28.41M → **21.64M (−23.8%)**, wall clock 10.140s → 7.896s. Per position
  the node count runs from −68% (closed-mid) to +39% (rook-endgm); the aggregate is the honest
  figure, and eight positions cannot resolve the sign per position. Seven of eight best moves are
  unchanged; rook-endgm returns `f2e3` at 43 cp where the baseline returns `a2a4` at 38 cp — a better
  move found with fewer nodes, not a coin flip between equals.
- nps is unresolvable here and is not claimed either way: the *same* binary measured 2.945M on one
  day and 2.674M on the next, a spread far wider than the 2.802M → 2.740M between the two builds. The
  change adds no per-node work by construction — the extra comparisons run only on a store that
  lands on its own key — and the wall clock, which cannot be distorted by relocating work, follows
  the node count down.
- `[tt]` unit tests cover both declined cases, both accepted ones, the preserved move, the counters
  and one per equal-score case. Each new test was run against the unfixed header first and fails
  there: four for the scoring, three more for the equal-score cases.
- **Strength**: `-Sprt Gain` against a build of the merge base (`090e3f8`) at 10+0.1. **H1 accepted
  at 530 games** (LLR 2.95), +46.82 +/- 23.14 Elo, LOS 100%. What that establishes is "worth at least
  10 Elo", not "+46.8" — the test stopped as soon as it could, so the point estimate carries
  optional-stopping inflation; an earlier run of the same binary to a fixed 500-game cap put it at
  +36.26 +/- 23.20 and is the less biased estimate. The reference is the merge base rather than
  `elo-reference-v2`: `Run-EloMatch.ps1` refuses `-Sprt` against the fixed anchor, which would measure
  the sum of every change since it. Both rows, and why they differ, in `Docs/EloLog.md`.

## 2026-08-17: The previous-iteration PV ordering tier was dead, and is removed (#299, #310)

### Removed

- `MoveSorter::ScoreMoves`'s 2,000,000 tier for the previous iteration's PV move, its `pv_move`
  parameter, and the dead local in `pvs()` that fed it. `pvs()` read the hint from a PV row the same
  call had already cleared on entry, so it was the empty move at every node — and an empty `Move`
  reads as `h1 → h1` under `Move`'s from/to equality, which move generation never produces. The tier
  matched nothing, ever; ordering has been hash-move-first in practice for as long as the code has
  existed.

### The measurement that decided it

This closes #299/#310's third landing, which was planned as a *revival* of the hint rather than its
removal. The revival was implemented in full and instrumented at the point of use, and the counts
reversed the plan. Per **entire** depth-12 search at `Threads=1` — each visiting millions of nodes:

| | startpos | kiwipete | open-mid | closed-mid |
|---|---|---|---|---|
| hint offered at all | 55 | 56 | 55 | 55 |
| …agrees with the hash move | 48 | 50 | 47 | 52 |
| …**differs** from the hash move | 0 | 0 | **1** | 0 |
| …TT held **no** move for the node | 7 | 6 | 7 | 3 |
| TT entry deeper/equal/shallower than the node | 0/0/48 | 0/1/49 | 0/0/47 | 0/0/52 |

The hint is gated on `is_pv_node && ply > 0` and on the path still following the snapshot, so it can
fire at most once per ply per iteration — ~55 times per search, not a fraction of the tree. Where it
fires it names the move the transposition table already names, differing **once across four complete
searches**. That is mechanical rather than lucky: the entry at a PV node is that node's own store
from the previous iteration, which is where the hint came from too. The depth row shows it — the
entry is nearly always *shallower* than the node's remaining depth, i.e. last iteration's.

So the revival's entire content was the 3–7 nodes per search where the TT had lost the entry. Scoring
the hint below the hash move, or using it only on a TT miss, are the same change as scoring it above:
the two moves differ at ~0–1 nodes per search. There was no variant to test. The TT losses are filed
as #335, where that intended benefit actually lives — better retention helps at every probe, not just
those ~55 nodes.

For the record, the revival's own fixed-depth cost: total nodes +3.8%, wall clock +4.5%, per-position
nps flat, with per-position node counts swinging from −29% to +48% and one best move changing at
depth 12. Those swings are ~5 high-leverage PV nodes getting a different first move; the sign is
per-position luck, and eight positions cannot resolve it in either direction.

### Validation

- **Fixed-depth equivalence** (`Compare-SearchEquivalence.ps1 -BaselineRef origin/main`, its first
  real use): identical across **90 compared lines, 6 positions, depth 12, `Threads=1`** — every
  per-iteration `info` line, the final line and `bestmove`. Behaviour is bit-identical, which is the
  whole correctness argument for removing a scoring tier from the search.
- `Run-Bench.ps1`, two interleaved runs per side: aggregate nps before 2.712M / 2.804M, after 2.792M /
  2.766M. The within-side spread exceeds the between-side difference, so the removed comparison is
  below the instrument's resolution. Node counts are identical by the check above, so these differ
  only in timing.
- **No Elo match**, and this is the case the equivalence check exists to replace rather than
  supplement: bit-identical output leaves no strength question to ask.

## 2026-08-17: A script for the fixed-depth equivalence check (#330)

### Added

- `Scripts\Compare-SearchEquivalence.ps1`. The check CLAUDE.md and `Docs/Workflow.md` both name as the
  gate for a behaviour-preserving change had no script, so it was hand-rolled each time and was only
  as good as that morning's probe — for #326 the first version compared the final `info` line alone,
  which would have missed a divergence at any earlier iteration. It compares every per-iteration
  `info` line, the final line and `bestmove` across six positions at `Threads=1` and fixed depth, with
  only `time` stripped. `info string treenodes` is compared too when both builds emit it, and reported
  rather than counted as a difference when only one does (a baseline predating #312 emits none).
- `-BaselineRef <ref>` builds the "before" side itself, in a throwaway detached worktree, cached per
  commit. The recipe it replaces was broken for any change that *adds* a file: restoring a file list
  over the working tree cannot restore a file the baseline never had, so the new file stays and is
  compiled into the "before" build, which `CONFIGURE_DEPENDS` globbing then picks up silently. #331
  added three files, so the documented recipe would have produced exactly that. `git stash push -u` is
  correct by construction but shares a stash stack with every other worktree of this repo.
- Refusals rather than warnings for the two ways a run reports "identical" without having checked
  anything: both sides being the same binary, and a mixed-compiler pair whose difference could be code
  generation. `-AllowSameBinary` and `-AllowMixedCompiler` open each deliberately.
- Default depth 12, matching `Run-Bench.ps1` and the equivalence results already recorded here.

### Validation

- `-SelfTest`: 18 cases over the comparator, the positions-file parser and the compiler inference,
  falsified by breaking one assertion and confirming the exit code goes to 1.
- Falsified end to end. `origin/main` against itself: identical across 90 compared lines, 6 positions,
  depth 12, in 15 s with the baseline cached. With `lmr_min_move_index` moved 3 → 4, all six positions
  reported DIFFERENT — every one of them at iteration 4 or 5, while the score, the PV and the best
  move were still identical, which is the divergence a final-line-only probe cannot see.
- `-AllowSameBinary` against one binary reports identical, so the harness contributes no noise of its
  own.

## 2026-08-17: An aborted search frame mutates nothing (#299, #310)

### Fixed

- `pvs()` and `quiescence()` check `IsAborted()` immediately after each recursive call returns and the
  board is restored, and return there. Control no longer reaches any state the aborted child would
  have justified: the transposition stores, the PV row, the killer and history updates. Previously an
  interrupted search returned `GameValues::Draw` — a legal score — and every frame on the unwinding
  stack consumed it and wrote it onwards, so entries at full nominal depth, cutoffs that never
  happened and spliced PV rows all outlived the search that produced them.
- `pvs()` clears its PV row *before* the two abort exits rather than after. Those exits return a
  fabricated `GameValues::Draw` without having searched anything — harmless to a parent frame, which
  discards it at its own guard, but the root's caller is not a frame: an abort at the entry of an
  aspiration retry carried that 0 out to `iterative_deepening()` beside a still-populated row 0 from
  the previous retry, and `assess_iteration_quality`'s CASE 4 accepts `score cp 0` in a balanced
  position. An empty row is the INCOMPLETE rejection the machinery already has, and is what
  `search_with_aspiration()` already publishes for the interrupted-before-entry case.
- `handle_empty_move_emergency()` clears row 1 before publishing the emergency move. `PVTable::update`
  copies row 1 onto row 0, and row 1 there holds whatever subtree last reached ply 1.
- That splice is #310: fastchess rejected moves in our `info … pv` lines at about 0.24 per game
  (4,780 warnings over 19,980 games). Reproduced deterministically with the node limit from #326 —
  `position startpos moves e2e4 e7e5 g1f3`, `go nodes 10000` reported
  `pv d7d5 e4d5 d5e4 d2d4 g8f6` at depth 5, a black move from a square holding a white pawn — and
  the same command now reports a line that replays. The `score cp 0` at depth that #299 traced is
  gone with it: the same position at `go nodes 20000` reported `0` after the previous depth's `-8`,
  and now reports `-8`.

### Added

- `pv_replays_legally(root, line)` (`StratEngine/PVIntegrity.h`), asserted in Debug at
  `AIPerplex::emit_iteration_info` — the point an accepted iteration's PV becomes something the engine
  reports and plays. Both halves of legality are needed and are not interchangeable:
  `ComputeLegalMoves` is pseudo-legal, and `DoMove` executes any from/to/flags triple it is handed. It
  compares `flags()` explicitly, because `Move` equality ignores them (#325) and would match a PV move
  against a different promotion piece.
- Deterministic abort regression test over four node budgets, plus a `Threads=4` node-limit smoke
  test and the `nodes = 0` / `infinite + nodes` resolution cases deferred from #326.

### Changed

- The duplicated 1024-node poll in `pvs()`/`quiescence()` is one private helper,
  `poll_search_limits()`. Both copies had to agree on the two counters they read, and this change adds
  abort state to exactly that block.
- `build.ps1`'s freshness check compares each artifact against the sources **that artifact** is built
  from, rather than one shared set. Adding a test-only file otherwise makes `StratChessEvolved.exe`
  permanently "older than" a file it does not depend on and no rebuild of it can answer, which is a
  fatal error on every verb — reproduced by this PR's own new test file. Two `-SelfTest` cases pin the
  partition.

### Notes

- The three stores that survive an abort are exempt because they derive from `InCheck()`, `ply` and
  `Eval` alone, never from a child search: `pvs()`'s terminal store, and quiescence's stand-pat cutoff
  and mate stores. Each carries the argument at the site, because the reason it is safe is not local
  to it. The two `!moveFound` stores are additionally unreachable after an abort — the guard returns
  before `moveFound` is ever set.
- **Supersedes an approved direction in #299**, which proposed a dedicated abort sentinel score so an
  abort could not be confused with a genuine `Draw`. Under the unwind invariant that confusion is
  unreachable: an aborted frame's return value is consumed only by a parent that is itself returning
  immediately. A sentinel would need a magnitude surviving negation at every frame and a check at
  every consumer, for a value nothing reads.
- The interrupted root iteration is kept rather than discarded (#299's third bullet). Its
  `best_value` is the best score over the root moves that completed — a valid lower bound — and row 0
  of the PV table holds that move's coherent line. The ±20 cp blind spot in
  `assess_iteration_quality`'s CASE 4 closes as a consequence: there is no contaminated `0` left to
  accept.

### Validation

- Fixed-depth equivalence at `Threads=1`: 4 positions at depth 7, every per-iteration `info` line
  (nodes, score, full PV) plus the final line and `bestmove`, wall-clock `time` stripped — identical
  to `origin/main`. The bench set adds 8 more at depth 12: identical node counts (28,411,501) and
  identical best moves. No clock, no abort, so this had to hold exactly.
- Bench (8 positions, depth 12, `Threads=1`, clang-cl): nps 2,893,228 / 2,902,984 before against
  2,899,429 / 2,897,063 after — mean delta **+0.005%**, an order of magnitude inside the within-side
  spread. The guard is one predictable branch per searched child.
- Debug-build tests, so the new assertion is live. Every new check was falsified against the code it
  guards: disabling the three unwind guards fails the regression test at budget 10,000 depth 5 and
  fires the Debug assertion at the same point; moving `clear_ply` back below the abort exits leaves
  row 0 populated; dropping the emergency path's `clear_ply(1)` publishes a two-move row 0; and
  removing a source root from `build.ps1`'s partition fails both `-SelfTest` cases.
- `-Sprt NonRegression [-5, 0]` against a build of the merge base, run after merge: **inconclusive at
  the 500-game cap**, -13.21 ± 23.72, LLR -0.37 (-12.4%), interval [-36.93, +10.51]. No regression
  demonstrated and none demonstrated absent; deciding it needs 2000-4000 more games, which is not
  worth spending on a fix whose fixed-depth output is bit-identical. The row's real result is the
  warning split: **385 `Illegal PV move` warnings over 500 games, every one from the pre-fix side and
  none from the fixed one** — #310 measured in the setting it was reported from. Full row, including
  the third correction of the same false-positive `FAILURES` stamp: `Docs/EloLog.md`.
- `search-reviewer`: LGTM, no blocking findings. Its two substantive ones are the `clear_ply` hoist
  and the emergency-path row 1 above, both taken; the third — that the previous-iteration PV-move
  ordering hint has always been dead — is #299's PR 2 and stays out of this diff. Design and
  decisions: `.claude/plans/abort-unwind-and-pv-integrity.md` (D1-D5, with D4 amended by this
  review), retired once discharged — read it at the commit that deleted it.

## 2026-08-17: Node limit (`go nodes`) as a deterministic abort seam (#326)

### Added

- `SearchLimits::nodes` / `fixed_nodes(N)` / UCI `go nodes N`, resolved into
  `ResolvedLimits::node_limit` and observed by `PlayerAiBase::NodeLimitReached()` inside the existing
  1024-node poll in `pvs()` and `quiescence()`. It latches the same abort flag as the clock, so the
  O(depth) stack collapse and every `IsAborted()` consumer stay reason-agnostic.
- A node budget lifts the default depth cap in `cmd_go`, which would otherwise stop a large budget at
  `UCI_DEFAULT_DEPTH` in violation of the UCI spec. An explicit `depth` still outranks both.

### Changed

- `ShouldStopSearch()` → `StopRequested()`. A time-based name was the first choice and is wrong:
  `TimeManager::should_stop_search()` returns true whenever the abort flag is *already* latched, so it
  answers for a node limit and for UCI `stop` as much as for the clock — `cmd_stop` has latched it for
  as long as it has existed, and four call sites already rely on that generality. `IsAborted()` remains
  the cheap latched read; `NodeLimitReached()` is the one genuinely specific predicate.
- Corrected two long-standing false claims in the poll comment: helper threads do **not** increment
  `nodes_since_check_` (`&&` short-circuits before the `++`), and they **do** call `chrono::now()`, via
  `search_with_aspiration`'s retry boundaries and the LMR re-search guard, neither of which is gated on
  `thread_id`.

### Why

The abort path cannot be regression-tested through the clock, and #299/#310 both need to. At
`Threads=1` node counting is deterministic, so a node limit aborts at a reproducible point; a zero
time budget latches at the 1024-node poll or the end of depth 1, always too shallow, and any non-zero
budget is wall-clock dependent. Under `Threads>1` the budget bounds thread 0's count only, so a search
lands near N times the budget — documented in `SearchLimits.h`.

It reproduces #299 on demand: `position startpos moves e2e4 e7e5 g1f3` then `go nodes 20000` returns
`score cp 0` at depth 6 straight after depth 5's `-8`, which is the contaminated abort score being
accepted. A node-limited search's transposition table and PV are therefore deliberately untrustworthy
until #299's fix lands, and must not be used to generate reference data before then.

### Validation

- Fixed-depth equivalence: 6 positions at depth 10, every per-iteration `info` line (nodes, score, full
  PV) plus the final line and `bestmove`, wall-clock `time` stripped — 72 lines byte-identical to
  `origin/main`.
- Bench (8 positions, depth 12, two runs per side): identical node counts both sides (28,411,501); nps
  2,948,781 / 2,953,686 before against 2,947,557 / 2,954,914 after, mean delta **+0.00%**, within-side
  spread exceeding the between-side difference.
- No Elo match: the limit is opt-in and unset in every match and in `game_settings.json`, so the
  equivalence result closes the strength question.
- `search-reviewer`: LGTM, no blocking findings. Design and decisions:
  `.claude/plans/abort-unwind-and-pv-integrity.md` (D8), retired once discharged — read it at the
  commit that deleted it.

## 2026-08-17: `build.ps1` reports a stale artifact instead of leaving it to be measured

### Added

- Every verb now checks, after building, whether each artifact is newer than the newest source the
  build consumes. The target that was just built is **fatal** if it is still older — that means the
  build reported success without producing a current binary. An artifact the verb deliberately did not
  rebuild is a **warning** that names both the newer source and who will read the old binary. This is
  the `run-tests` trap made visible: it builds only `StratChessTests`, so the tactical suite, UCI
  `eval` and `Run-Bench` silently read a stale `StratChessEvolved.exe` afterwards.
- The verdict is a pure function with five `-SelfTest` cases, including the falsification (a stale
  artifact must fail *and* name the file that made it stale) and the equal-timestamp boundary.
- **A tie counts as stale.** Ninja rebuilds when a source's mtime exactly equals the object it
  produces — measured by setting the two equal and watching it recompile — so treating a tie as fresh
  would let this check pass on something the build system itself considers dirty. It also errs the
  cheap way: a false "stale" costs one no-op rebuild, a false "fresh" costs a wrong measurement.
- Watched set is only what the build consumes: `StratEngine`, `StratChessTests`, `StratChessEvolved`
  sources plus `CMakeLists.txt` and `CMakePresets.json`, excluding `StratEngine/Archived` (never
  built). `Docs`, `Scripts` and `.claude` are deliberately outside it, so editing a design document
  never reports a binary as stale.

### Notes

- **Ninja's own dependency graph cannot answer this here.** `ninja -n <target>` stops at
  `Re-running CMake` and never evaluates the downstream edges, because `CONFIGURE_DEPENDS` leaves a
  pending glob re-check on every invocation. Asked about a binary that was demonstrably 340 ms older
  than its sources, it reported no work to do — so a check built on `-n` would pass exactly when it
  matters. Timestamps are used instead.
- Measurement entry points that resolve a binary through `Get-BuildArtifact.ps1` and then measure it
  (`Measure-UciLatency.ps1`, and the documented `Run-Bench.ps1 -Exe (Get-BuildArtifact.ps1)` form) are
  **not** covered yet; that guard is filed separately.

## 2026-08-14: Tactical suite: assert equivalent continuations, not just the key move (#237)

### Changed

- `best_moves` now asserts any objectively equivalent decisive continuation rather than only the
  puzzle's historical key move — widening is admitted only on **external** evidence (a real engine),
  never because our own engine also scores a move highly, which would make the suite assert our own
  evaluation function instead of chess truth. Documented in `Docs/TestDesign.md`'s tactical suite
  section.
- Checked `WAC-043`'s `h2h4` and `WAC-065`'s `h6f8` — the two depth-sensitivity cases from #237's
  original depth sweep — against Lichess cloud eval. `h2h4` scored +793cp against +3567/+3715cp for
  the accepted `a3e7`/`d5a8` pair (depth 20): not the same class, so it is not a valid alternative,
  confirming the depth-8 preference was a genuine search regression rather than a second solution.
  `h6f8` had no cached line in Lichess's database beyond the accepted `d5e7`, so it is left
  unverified rather than added on no evidence. A second route — querying the post-`h6f8` position
  (`1r1r1Qk1/p2n1p1p/bp1Pn1p1/2pNp3/2P2P1N/1P5B/P6P/3R1RK1 b - - 0 1`) and reading its cp as the
  move's score — also came back uncached, so both routes into this source are exhausted. Neither
  `best_moves` list changed.
- Corrected `Docs/TestDesign.md`'s stale "WAC tactical wins, non-mate (6)" listing, which still named
  `WAC-287` after its removal (2026-08-07, "Mobility evaluation for knight, bishop, rook and queen",
  #98/#113); the category is 5 positions.

---

## 2026-08-13: Enforced clang-tidy Gate and Nightly Deep (#284)

### Changed

- The fast `bugprone-*`/`performance-*` Gate now blocks local PrePR and required PR CI; analyzer and
  exception-escape checks moved to failing Linux and Windows Nightly jobs.
- Lint uses a normalized database that selects shipping Engine commands and deterministic bounded
  workers (Gate 4, Deep 2). Missing commands, worker failures, and findings fail closed.
- Tests inherit focused exclusions for Catch2 optional guards and performance checks. See `Docs/CI.md`
  for scopes, commands, failure semantics, and measured timings.
- The Windows build wrapper restores a missing `PROCESSOR_ARCHITECTURE` from the VS x64 target before
  fresh CMake configuration; its focused regression cases run in the local PrePR gate.

---

## 2026-08-11: Build tooling: clang-format and clang-tidy lint gate (#175)

### Added

- **`.clang-format`** — K&R-derived layout per CppCoreGuidelines NL.17, tabs at width 4, 100 columns.
  `SortIncludes: Never` is load-bearing: include order carries meaning here because `StdAfx.h` must
  precede the headers relying on it, so reordering would be a semantic change, not formatting.
- **`.clang-tidy`** — `bugprone-*`, `performance-*`, `clang-analyzer-*`, less two checks.
  `WarningsAsErrors` deliberately empty; enforcement is #284.
- **`lint-linux`** in the per-PR gate, and **`lint-tree`** (whole tree) in nightly. clang-format
  blocks, clang-tidy is advisory. Details and the reasoning: `Docs/CI.md`.
- **`Scripts/Run-Lint.ps1`** — the local counterpart, called by `Validate-PrePR.ps1`.

### Changed

- **The tree was reformatted in one pass** (90 of 93 files, +9,662/−9,419, 47.7%). The issue assumed
  the tree was internally consistent and that bulk reformatting should be avoided; measurement said
  otherwise — **43 tab-indented files against 45 space-indented, 10 mixed internally, and 29% of
  braces attached against a 71% Allman majority**. With no single existing style to codify the churn
  was unavoidable, so it landed once as isolated commits rather than leaking into every future engine
  PR. Both are in `.git-blame-ignore-revs`, and `build.ps1` now sets `blame.ignoreRevsFile` on first
  run.

### Notes

Three findings worth keeping, each of which produces a check that looks healthy while doing nothing:

- **clang-format is not idempotent in one pass.** Reflowing a long comment can emit continuation
  lines that only a second pass corrects, which is why the reformat is two commits and why
  `Run-Lint.ps1 -Fix` iterates to a fixpoint.
- **The lint compile database must be configured with clang, not GCC.** `strat_configure_target`
  emits `-fconstexpr-ops-limit=` for GCC, which the clang driver rejects outright; all 73 entries of
  a GCC database carry it, so every translation unit fails to parse and an advisory job reports green
  having analysed nothing.
- **16 findings are Windows-only** (13 `bugprone-exception-escape`, 3 `bugprone-reserved-identifier`)
  and the Linux gate cannot see them. The 13 are real on the shipping clang-cl build.

Reformat verified semantically inert: identical node counts in all 8 bench positions (34,478,850
each) and identical best moves at depth 12, `Threads=1`, before versus after.

---

## 2026-08-11: Configurable UCI transposition-table memory (#254)

### Added

- **`Hash` UCI spin option** — advertised as `default 192 min 1 max 1536` MiB. Applying it while
  idle constructs a replacement transposition table, then swaps it into the persistent AI only
  after allocation succeeds; allocation failure keeps the prior table live and reports the failure
  through `info string`.
- Successful changes report the actual rounded-down entry allocation and bucket count. Hash budgets
  cover entry bytes; the platform-dependent lock array remains additional memory.

### Notes

The advertised 192 MiB default is behaviorally unchanged: the former 256 MiB constructor request
already rounded down to 2,097,152 buckets / 192 MiB. Against `origin/main`, `Run-Bench.ps1 -Depth 12
-Threads 1` produced identical best moves and node counts on all eight positions (34,478,850 total
nodes in each build).

`ucinewgame` clears but does not replace the configured table. With a depth-8 search before every
timed clear, its median setup latency was **22.520 ms at 192 MiB** and **175.707 ms at 1536 MiB**
(five samples after one warm-up). This occurs before `go`, so it is client-visible setup latency,
not search-clock time.

---

## 2026-08-11: Tooling: reusable UCI latency probe, and a log of received commands (#269)

### Added

- **`Scripts/Measure-UciLatency.ps1`** — round-trip cost of one UCI command against a control case,
  fresh process per case. Three sessions had written a throwaway version of this (#213, #263, #266);
  the two traps that made #213's numbers wrong are now built in and documented in the script's help:
  drive past move 1, and use `-CompletionMarker bestmove` for `go`, which is asynchronous and whose
  `readyok` therefore comes back mid-search.
- **`uci --log-commands[=path]`** — one line per received command, flushed per line, written to a
  file-only logger. Off unless asked for. It answers "did the GUI actually send X?" without the
  temporary source instrumentation #263 needed.

### Notes

The command log must never use spdlog's default logger: in UCI mode nothing calls `InitDefault()`,
so the default is still spdlog's built-in **stdout** console sink, silent only because `main()` sets
the global level to `off`. Stdout is the protocol channel. The logger is also unregistered and owned
by the `UciHandler`, unlike `EnsurePerfLogger`'s registry-plus-`once_flag` shape, which would pin the
first filename for the process lifetime and hold its handle open.

Measured with the new script on the shipping build: control (`isready` round trip) **0.09 ms**
median, `ucinewgame` **0.07 ms** — indistinguishable, which is PR #274's rebuild removal showing up
where #266 had measured 36.83 ms. Instrument calibration against a known duration: `go movetime 200`
read **201.37 ms** median (min 201.12, max 201.66).

Equivalence against `origin/main` @ `2253483`, `Run-Bench.ps1 -Depth 12 -Threads 1`: identical node
counts and best moves on all eight positions (34,478,850 nodes both sides). The logging call sits in
the command loop, off the search path.

---

## 2026-08-09: Fix: the engine could play an illegal move after `bestmove` (#245)

### Fixed

- **`searching_` is now cleared BEFORE `bestmove` is sent, not after** (`UCIHandler.cpp`). The old
  order left a window in which the engine had already published `bestmove` but still reported itself
  as searching. `refuse_while_searching()` silently refuses `position` in that state — while `go` is
  not refused — so a client replying at full speed had its `position` dropped, and the next search
  ran on the **previous** position. The engine then returned a move that was legal there and illegal
  on the real board: typically its own previous move, from a square it had already vacated.

### Notes

Found by the strength lab, not by the test suite: two games out of ~19,980 in run `31281221815` were
forfeited this way (`0-1 {White makes an illegal move}`), which failed two shards and voided that
measurement. Every earlier production run had passed clean, because the window is nanoseconds wide —
about 1 command cycle in 10^6.

**Not caused by the evaluation change that surfaced it.** Evaluation selects among legal moves; it
cannot make the engine lose track of its own pieces. One of the two failures is in a pawnless
K+B+N vs K ending, where the new pawn terms return zero for both sides.

Confirmed experimentally rather than by inspection. Widening the window to 50 ms in a scratch build
turned the race from unobservable into deterministic — **39 of 40** iterations refused, 38 of them
replaying the previous move. With the corrected order and the same 50 ms probe still in place:
**0 of 40**. `Scripts/uci_race_probe.py` is the driver, and its docstring carries the recipe.

A unit test cannot capture this: on a correct build the window does not exist, so nothing can observe
it without reintroducing the defect. The probe plus the recorded before/after is the regression
artifact.

---

## 2026-08-09: Retune the passer bonus after a measured regression (#116)

### Changed

- **`PASSED_PAWN_RANK_SCALE` halved** — roughly 10/22 cp on the pawn's starting rank up to 40/90 at
  the 7th, where the first version gave 20/45 up to 80/180. Shape untouched, so the two measurements
  differ in magnitude alone.
- **Blockade discount**: a passer whose stop square is occupied by any enemy piece scores half
  (`PASSED_PAWN_BLOCKADED_SCALE`). The first version paid a 7th-rank passer its full value with the
  enemy king parked in front of it.

### Notes

The first version measured **-11.52 +/- 4.36 Elo** over 19,980 games (run `31300861562`) — decisively
negative, with the 95% interval entirely below zero. The detection was not at fault: the masks were
verified exhaustively and the unit tests pin every property. The valuation was, in the two places the
eval review had flagged in advance.

New test: the passer bonus is asserted **monotonic across every rank**, walking a lone pawn from its
starting square to the 7th. The bonus is now scaled twice and each scaling truncates, so monotonicity
has to be checked rank by rank rather than argued in general.

Bench against the merge base is **not usable as a like-for-like comparison here**, and the aggregate
figure is actively misleading: the two builds search different trees, and the candidate spends far
more of its nodes on `open-mid`, the slowest-nps position in the suite (8.6M nodes -> 13.8M), which
drags the weighted aggregate down well past any per-node cost. Per position the cost is roughly
1.5-7.6%, with one position slightly faster. Strength, which subsumes both the evaluation change and
its speed cost, is the only instrument that settles this.

---

## 2026-08-09: Passed-pawn bonus and backwards-pawn penalty (#116)

### Added

- **Passed-pawn bonus** in `eval_pawns`: no enemy pawn on the pawn's own or either adjacent file
  ahead of it, and no friendly pawn of its own directly ahead — the rear pawn of a doubled pair can
  never advance past its partner, so only the front pawn is passed. Scaled by how far the pawn has
  advanced (`PASSED_PAWN_RANK_SCALE`, 1/16ths) and tapered, giving roughly 20/45 cp on the starting
  rank up to 80/180 cp on the 7th.
- **Backwards-pawn penalty**, requiring **both** clauses: every friendly pawn on an adjacent file is
  strictly ahead, *and* the stop square is attacked by an enemy pawn and defended by none. The
  definition is written on the constant, because "backwards pawn" has several incompatible ones in
  the literature and an unstated one cannot be tuned.
- **`g_bbPassedMaskWhite` / `g_bbPassedMaskBlack`** in `defines.h` — compile-time three-file forward
  spans, built with explicit file bounds rather than a shifted file mask, which is what keeps an
  a-file pawn's span off the h-file.

### Notes

This retires the two constants issue #116 exists for: `PASSED_PAWN_BONUS` and
`BACKWARDS_PAWN_PENALTY` were defined and referenced nowhere, under a standing
`// TODO: Add bonus for passed pawn - bonus should be dependant on game stage`. The phase dependence
that TODO asked for is what `PASSED_PAWN_BONUS_EG` provides.

The masks also give the backwards term its clause (a) for free: intersecting the adjacent files with
the complement of the forward span leaves exactly the adjacent-file squares level with or behind the
pawn, so no second mask table was needed.

Values are untuned and literature-shaped, matching how mobility landed — #117 owns tuning. Rank and
phase shape are in a separate table from the magnitude so #117 can move them independently.

`eval-reviewer` verified the masks exhaustively rather than by inspection — all 64 squares of both
arrays against an independent reimplementation, plus the clause-(a) set identity and the White/Black
mirror relation — and found no defect in them. Three of its findings were fixed here: the
doubled-pair exclusion above, a stale blend comment that still claimed `eval_pawns` was phase-neutral
(it tapers now), and a backwards-pawn test that did not test what it claimed. That test moved the
black pawn to the h-file, which also took it out of the white pawn's span and handed it a passer
bonus, so the assertion passed on the passer swing and would have held with the penalty at zero. The
control now moves the pawn one rank instead, and both backwards tests were confirmed to fail with
`BACKWARDS_PAWN_PENALTY` temporarily set to 0.

Validation: `[eval]` 72 cases, full fast tier in Release **and** Debug (5,993 assertions, 292 cases),
including a new colour-symmetry FEN with passers on opposite edge files at different advancement.
Bench against the merge base shows no slowdown — 3.385M nps against 3.315M, spreads of 0.1% and 0.4%
within each build.

---

## 2026-08-08: ThreadSanitizer for the Lazy SMP helpers (#184)

### Added

- **`tsan-linux`** in `build-and-test.yml`: builds `StratChessEvolved` with `-fsanitize=thread` and
  drives six multi-threaded scenarios over UCI at `Threads=4`, `8` and `16`, including a time-managed
  `movetime` abort. Wired into `build-and-test-result`, so a race blocks the merge and a skipped tier
  still reports success.
- **`.github/scripts/tsan_smp_drive.py`** — the driver, committed rather than inlined in YAML so a CI
  failure reproduces locally. It waits for each command's completion token and treats an early exit
  as failure, which is what a race looks like under `-fno-sanitize-recover`.
- `.claude/plans/retained/tsan-lazy-smp.md` — survey, positive control, cost measurements and the CI
  contention analysis.

### Notes

**No suppression file, and that is the result.** #184 expected the shared TT to be racy-by-tolerance
and budgeted for suppressions. `TranspositionTable` is not lock-free — a `std::shared_mutex` per
bucket, atomics for the counters — so there is no torn read to tolerate. Six configurations plus the
fast tier reported zero races, with helpers demonstrably running (144,260 nodes at `Threads=1` against
421,608 at `Threads=4` on the same depth-8 search).

The zero is backed by a positive control: a deliberate unsynchronised increment injected into
`helper_loop` produced two reports with correct stacks. Two mechanics silently fake a clean run and
are handled — ASLR (TSan dies before `main` on Ubuntu 24.04 without `setarch -R`) and piping UCI
commands ahead of the searches they configure.

The job builds only the engine and skips the Catch2 tier: the tier is single-threaded, so under TSan
it adds nothing, and including it would cost a second instrumented target plus 65 s and push the job
past the current critical path.

A `stop`-mid-search scenario was written, measured and removed: a TSan-instrumented engine never
answers `stop` with a `bestmove` — at 1, 4 and 8 threads, on 4 and 24 cores — while a clean build of
the same commit answers in 0.00 s. Filed as #243; it puts the abort-on-request path out of the job's
reach, which is why `movetime` is covered instead.

Validation: `Build` tier. The driver was exercised against the instrumented build pinned to four
cores, the runner's count — 6/6 scenarios clean in 48.2 s — and separately observed failing correctly
when the binary still carried the injected race. The job's first green run took **197 s** against the
260 s critical path, so PR wall clock is unchanged.

---

## 2026-08-08: `Run-PerftCheck.ps1`, and the corpus sweep recorded (#196)

### Added

- **`Scripts/Run-PerftCheck.ps1`** wraps perftcheck: resolves `perftcheck.exe` from `EngineTesting\`
  and the engine through `Get-BuildArtifact.ps1`, runs the corpus, then **classifies the failures**.
  A clean sweep is not zero failures — the corpus holds positions the FEN parser rejects, and the
  engine answers for the start position instead. Those carry a fingerprint (an actual node count
  equal to startpos perft at that depth); the script buckets them and fails only on what is left.
  `-Limit` bounds a sanity run, `-ClassifyReport` re-reads a past report without running anything.
- `Docs/TestDesign.md` gains the sweep as a tier, a coverage-map row and a section carrying the
  2026-08-05 result. `Docs/Workflow.md` records the standing decision that it stays local.
- `Get-ChangeTier.ps1` classifies the new script as `Tooling`, with a self-test case. Its enumeration
  is deliberately explicit, so an unregistered script falls to `Engine` — which is what this one did
  on its own branch until it was registered.

### Notes

Closes #196. Steps 1, 2 and 4 of it were already discharged (the UCI `go perft` command in #197, the
exhaustive run in #198, the Apache-2.0 licence); what remained was the CI question, and the sweep's
own result answers it — zero disagreements on legally reachable input means a CI leg would be a
regression tripwire, a role `perft test` and the nightly perft legs already fill.

The result was reachable only through issue comments before this. It is now a documented statement:
on every legally reachable position in the corpus at depths 1–4, `MoveGenerator` matches the
Stockfish/TGCT oracle exactly.

Validation ran at `Engine` tier — full build, extended tests, tactical suite and self-play, all
passing — because the new script was still unregistered when the branch was validated. The classifier
was checked against the archived 73-failure report from #198 (73 rejected, 0 unexplained, reproducing
that run's reading) and against a mutated copy of it with one fingerprint broken (1 unexplained,
exit 1). A live 3,000-case run exercised the run path.

---

## 2026-08-08: `Run-EloMatch.ps1` refuses an SPRT against the fixed anchor (#159)

### Changed

- **`-Sprt` now exits 1 when the reference comes from the tag lookup.** A tag-resolved reference is a
  fixed anchor, so the hypothesis under test is about `main` plus the change versus that anchor — a
  statement about the sum, satisfiable by the margin `main` had already accumulated. The combination
  is refused rather than warned about, because no per-change reading of such a verdict exists and
  none can be recovered by differencing anchor rows.
- **`-AnchorSprt`** overrides the refusal for a cumulative reading wanted on purpose, and labels the
  `EloLog.md` row as one. The 2026-07-29 `candidate-08d4ef8` row needed that caveat written by hand
  after the fact; it is now emitted with the row.
- `Docs/EloMeasurement.md`'s command examples pair every `-Sprt` form with `-ReferenceExe`.

### Notes

Closes the last open item of #159 — the methodology decision it asked for was settled in
`EloMeasurement.md`, and `strength.yml` already defaults `reference_ref` to the merge base. The local
script was the one path that still produced a verdict about the wrong quantity by default.

Validation: `Tooling` tier, plus the four argument paths exercised directly — default anchor refused,
`-AnchorSprt` and `-ReferenceExe` admitted, and the non-SPRT default path unchanged.

---

## 2026-08-07: Mobility evaluation for knight, bishop, rook and queen (#98, #113)

### Added

- **`eval_mobility`** — counts the squares each piece can move to, weighted per piece type and
  phase-split, and adds it to the tapered sum. Closes #113 as well: the queen is scored from the
  start, which is the risk that issue existed to prevent.
- **`EvalContext::pawn_attacks`**, built in `BuildContext` with the same file-masked shifts
  `MoveGenerator::GeneratePawnCaptures` uses, so the two cannot disagree about what an edge-file
  pawn covers. #116 will want them too.
- A `mobility` row in `EvalBreakdown`, the UCI `eval` table, and the printed net sum.

### Notes

**Design, all recorded at the term**: pseudo-legal rather than legal (legality filtering would need
move generation per piece per node); safe mobility, so squares an enemy pawn covers do not count;
enemy-occupied squares *do* count, since a piece that can capture is active — one mask rather than
two, applied identically to every piece type. The king is excluded deliberately: king mobility is a
king-safety signal and belongs to #97.

**Weights are conservative and not hand-tuned.** #117 owns them. Mobility overlaps the PSTs, which
already reward central placement, so a smaller gain than the literature suggests is the expected
outcome rather than a defect.

**Measured at +38.34 ± 4.26 Elo** over 19,980 games against the merge base (run `31191858114`,
95% interval [+34.08, +42.60], score 55.50%). Decisive, not suggestive — the interval clears zero by
eight standard errors. Recorded in `Docs/EloLog.md`'s per-change table, which this is the first row
of.

**That figure is the NET of two opposing effects.** The term costs **-6.2% nps** (`Run-Bench.ps1`,
depth 12, clang-cl, two runs per binary; per-position -8.1% to +3.2%) — roughly 10 Elo of search
speed at the project's ~1.7 Elo per 1% conversion. So the evaluation improvement is worth about +48
gross, and the term repays its own cost several times over. It is also the pre-tuning figure: #117
owns the weights.

**Node counts and time-to-depth are not evidence here** and are deliberately not quoted. The best
move changes at the root on several bench positions, so the two builds search different trees; nps is
the only clean per-node measure. The same trap is on record from #111/#114/#115's node probe.

**`WAC-287` removed from the tactical suite.** It began failing at its committed depth 6, but the
cause is not this term: with the mobility weights zeroed — behaviourally `main` — it already fails at
depth 8. A depth sweep showed it oscillating PASS/FAIL/PASS/FAIL across depths 5-8 both with and
without mobility, so it never met the depth-stability criterion #235 introduced. Suite is 36/36.

The sweep also separated two things that look alike. Ten positions simply **need more depth** — they
fail shallow and pass at every greater depth, which is normal and fine. Three get **worse with more
search**: `WAC-043` is correct at depths 5, 6 and 7 and wrong at 8; `WAC-287` alternates strictly with
parity; `WAC-065` dips at 6 and recovers. A deeper search returning a worse move is a property of the
search, not of the position, and nothing in the repository currently tests for it — `tactical
stability` checks repeat runs at ONE depth. Filed as #237.

**Two tests were re-pointed from `Evaluate()` to the term they are about.** The #126 open-file tests
asserted whole-position equality to prove a claim about `eval_rooks`; moving a knight or a pawn
legitimately changes mobility, so those totals now differ while the rook term does not. Comparing
totals to prove a single term's behaviour was over-coupling that any new term would have broken.

**`UCITests`' breakdown row list was incomplete**, holding 5 of the 7 rows. Its "nets sum to the
printed total" invariant was passing only because `bishops` and `castling` were zero in the tested
positions. Now complete, and it caught a real omission immediately: the `eval` command's printed sum
had not been updated for the new row.

---

## 2026-08-07: Tactical suite is green again: QFORK-001 out, seven depth-verified positions in (#235)

### Removed

- **`QFORK-001`** from `Tests/tactical_test_cases.json`, and its `[.]`-hidden Catch2 twin from
  `StratChessTests/TacticalTests.cpp`. Its best move was depth-dependent — `d1-b3` at depth 4-5,
  `d1-g4` at 6+, and `d1e2` in the suite as it stood — so it tested nothing stable. Issue #66's
  null-move-pruning zugzwang guard, which it was written for, is code-level in
  `should_try_null_move()` and unaffected.

### Added

- **Seven WAC positions**, each verified to give the same best move at every depth in a band, not at
  a single depth: WAC-010 and WAC-011 at depth 5 (stable 4-8), and WAC-003, 006, 007, 008 and 014 at
  depth 6 (stable 6-9). All are `tactical_win`, which also thins the suite's mate-heavy skew.
- **A depth-stability requirement** in `Docs/TestDesign.md`'s "Growing the suite" procedure — the
  criterion whose absence let QFORK-001 in on a single depth-4 check.

### Notes

**The suite now reports 37/37 (100%).** It had been reporting 30/31 for over a month while printing
`PASS`, because `TacticalTestRunner` has only an aggregate pass-rate threshold and 96.8% cleared it.
A permanently-red case in a green suite trains everyone to skip the `FAIL` lines, so a *second*
regression would have looked identical to the noise. Restoring "any FAIL is news" was the point of
the change; the seven new positions are the bonus.

**Three candidates were rejected by the same check that validated the rest** — one the engine never
solves within depth 8, and two whose answers flapped across depths (`d4b5`/`b2b4`/`d4f5` and
`g2g3`/`e1c1`/`c4e6`). They are exactly the class of position this issue existed to keep out, and
they were caught before being committed rather than a month afterwards.

---

## 2026-08-06: Strength lab defaults to 18 shards, so a run stops blocking CI (#217 Experiment A)

### Changed

- **`shards` defaults to 18, not 20.** At 20 a dispatch consumed the entire 20-job concurrent
  allowance, so `build-and-test-result` — a required check — could not start for any other PR until
  the batch finished three hours later. That made a full run night-time-only. 18 leaves two slots
  free.
- `strength.yml`, `Docs/CI.md` and the plan's status table describe the new default; the runner
  topology is recorded by the `lscpu` step added the same day.

### Notes

**Measured, not assumed.** A second null test at 18 × 1110 returned **-1.51 ± 4.15** against the
20-shard **-2.17 ± 4.18**. The interval is the result: at ~10,000 pairs a spread estimate is itself
known to about ±0.03, so the 0.03 difference is one standard error and the split costs no
resolution. Wall-clock **3 h 04 min against 2 h 47 min — a 17-minute cost.** Zero time losses,
slices disjoint, point estimate containing the guaranteed zero. Recorded in the Linux ledger.

**The blocking claim was verified directly**, not inferred. An unrelated Build-tier PR opened while
the batch ran had its first job start 5 s later and completed in 10 min, against a 4.5-5 min
uncontended baseline — two of its five build legs running at a time while three queued. A delay,
not a block.

**This says nothing about per-shard concurrency.** Shard count changes how many runners are used,
not the CPU each engine gets, so the effective time control is unchanged and the row stays
comparable with everything already in the ledger. Raising concurrency would not be, which is why
#217's Experiment B is a separate question.

**`strategy.max-parallel` is the wrong lever** and was rejected: with 20 shards capped at 18, the
last two only start when the first two finish, roughly doubling wall-clock to save the same two
slots.

---

## 2026-08-06: CI split out; standing decisions written down (#209 follow-up)

### Changed

- **`Docs/CI.md` is new**, carrying what each workflow runs. It was a third of `Workflow.md` and
  three workflows deep; #209 grouped it and noted the split as available once the seams were visible.
  Moved verbatim — no CI content was rewritten.
- **`Workflow.md` gains Part 2, "Standing decisions"**: direction that was previously implicit and
  could drift back by accident. `CLAUDE.md` now points at these rather than restating them.

### Added

- **What validates what.** Linux Debug + sanitizers is the primary correctness gate; Windows CI
  covers the *shipping toolchain* and does not become redundant when TSan and MSan land, because
  clang-cl silently drops flags Linux cannot observe. `/RTC1` is the live example: clang-cl accepts
  it, warns about nothing even under `-Wunused-command-line-argument`, and emits byte-identical
  objects, where MSVC produces 53% more object. No Windows Debug configuration belongs in a gate —
  ASan and MSan subsume what `/RTC1` would find.
- **Speed and nps.** The goal is measured positive Elo; speed serves it. Below ~5%, `Run-Bench.ps1`
  is the instrument — an Elo match cannot resolve an effect that small, since 1% nps ≈ 1.7 Elo
  against the strength lab's ±4. Anything adding per-node work gets a bench pass, evaluation terms
  included, and a measured slowdown needs a stated benefit that outweighs it.
- **Threat model.** Not network-facing, no privilege boundary, no attacker. External-input work aims
  at robustness rather than security, and exploit mitigations need a reason beyond sounding prudent.

### Notes

Recorded first use: **#218 (Control Flow Guard) was declined and closed** on the threat model,
deliberately without benchmarking — a 0% cost result would still not have answered the adoption
question, because cost was never the objection. `/GS`, ASLR, high-entropy VA and DEP are all on by
default, verified present, cost nothing to keep, and stay.

---

## 2026-08-06: External input reports and exits cleanly (#178)

### Fixed

- **Malformed input no longer fail-fasts.** Every config failure printed a precise diagnostic and
  then died with `0xC0000409` (`STATUS_STACK_BUFFER_OVERRUN` — `std::terminate`), because
  `Game::Init` catches, reports and rethrows with nothing above it. `main` now catches, so the same
  message is followed by exit 1. `Init` keeps rethrowing deliberately: swallowing there would let a
  half-initialised `Game` continue into `Run()`.
- **`perft run <depth>` parsed its argument unguarded** and died with no output whatsoever — the only
  input path in the engine that failed completely silently.
- **`position` and `setoption` no longer mutate state a running search reads.** Both are refused with
  an `info string` while a search is in flight. Previously a `position` arriving mid-search could
  make the engine answer for a position the client never asked about: the documented reproduction
  returned `e2a6`, which is not legal from the start position it had actually searched. It now
  returns `g1f3`.
- Perft test-case loading rejected a non-numeric depth key by throwing, and a *negative* key would
  have indexed `expected_nodes` out of bounds.

### Added

- **`Engine::parse_int`** (`StratEngine/Utils/ArgParse.h`) — the single path for every `argv` and
  JSON-key integer. Stricter than `std::stoi`, which accepts trailing garbage (`"12abc"` → 12) and
  reports everything else by throwing. `[argparse]` and `[config]` test tags.

### Notes

`Game::Init` is called from `Game`'s constructor, so a throwing `Init` means the object is never
fully constructed and `~Game()` never runs — which is why catching in `main` needed no cleanup work
alongside it. `unsubscribePlayerEvents`'s "assumes both players exist" TODO is unreachable from this
path and was left alone.

The mid-search guard needs an explicit flag: `search_thread_.joinable()` looks equivalent but stays
true after the thread function returns, so it would have rejected the `position` of every normal
`go` → `bestmove` → `position` cycle. A test pins that reasoning.

CFG is split to its own issue — the shipped binary has ASLR, high-entropy VA, DEP and `/GS` (all
verified present, so the CMake migration lost nothing), but its CFG function table is empty, making
the guard inert. Enabling it needs a measurement, not a bugfix. Design:
`.claude/plans/harden-external-input-sites.md`.

---

## 2026-08-06: Strength lab runs sharded, pooled pentanomially (M5)

### Changed

- **`strength.yml` split into `setup` → `build` → `match` (matrix) → `aggregate`.** Both engines,
  fastchess and the book are built and staged once and shipped to every shard as one artifact, so
  the shards provably play the same two binaries against the same book rather than 20 independent
  builds being assumed to agree.
- **Shards slice the book by arithmetic, not file surgery.** With `order=sequential`, shard *i*
  playing *R* pairs starts at `i*R + 1`, so slices cannot overlap. Verified every run by comparing
  the first FEN of each shard's PGN, which also hard-fails if the PGNs carry no `[FEN]` tag — without
  that, the check would silently pass forever.

### Added

- **`.github/scripts/pool_pentanomial.py`** pools shard results at colour-swapped *pair* level.
  Pooling raw W/L/D and applying an independent-games formula understates the variance, giving an
  interval that is wrong in the direction of looking more precise. `--self-test` checks the formula
  against six real (counts, Elo, interval) triples from this project's own matches spanning 6 to
  3500 games; it reproduces fastchess's own output to both decimals on all six. That check runs in
  `setup`, before anything expensive.
- **Refusal to pool a partial batch.** A run where three shards of twenty died is not a smaller
  batch, it is a biased one — the survivors are those that avoided whatever went wrong. The
  aggregator requires exactly the expected shard count and the workflow reports the discard.

### Notes

**Calibrated at scale.** A 20,000-game null test (20 shards × 1000, run `31054348465`, 2 h 47 min)
returned **-2.17 ± 4.18** — agreeing with the single-job instrument's `-3.47 ± 18.21`, containing the
true zero the test guarantees, and hitting the forecast ±4 resolution. Shard slices verified disjoint
(20 opening positions, 20 unique), zero time losses across all 20 shards. Recorded in the Linux
ledger. Mechanics were proven first by a cheap 2-shard, 20-game dispatch whose `+70.44 ± 119.43` was
mechanism rather than measurement.

Resolution is now **±4 Elo**, against ±18 single-job and ±25-26 locally — the first interval that can
resolve one of epic #110's single-digit eval terms. Still `workflow_dispatch` only; wiring it to PRs
is M6, and a full dispatch holds the entire 20-job concurrent allowance for three hours, which
constrains how that trigger can be designed.

`.gitignore` blanket-ignores `/.github/*` behind an allowlist, so the new script was silently skipped
by `git add -A` and the first dispatch died at the aggregate step on a file that was never committed.
The allowlist now covers `.github/scripts/`. Design:
`.claude/plans/retained/public-repo-and-strength-lab.md`.

---

## 2026-08-05: Time budget is bounded by the clock (#204)

### Fixed

- **`compute_budget()` could return a budget larger than the clock it was given**, so at any
  increment below 100 ms every move cost more than it repaid and the forfeit was only a question of
  how many moves remained. Three compounding faults: `usable` was floored at 100 ms (inventing time
  that was not there), `soft` was floored at an absolute 100 ms, and a trailing
  `max(min(candidate, cap), soft)` let `soft` override the `usable/2` cap entirely. The last is what
  actually forfeited — at 200 ms remaining with a 5 s increment the cap computed 75 ms and the
  function returned 4005 ms.
- The floor is now clock-relative (`min(100 ms, usable/2)`) and the cap bounds **both** limits via
  `clamp`, so `hard <= max(remaining - overhead, 0) / 2` holds structurally rather than by case
  analysis. A clock at or below the 50 ms overhead yields a zero budget; `handle_empty_move_emergency()`
  supplies a legal move, which is the only non-forfeiting option at that point.

### Notes

Budgets are unchanged wherever `remaining > 249 ms` — verified by sweeping every millisecond at
10+0.1 — so the existing Elo baseline carries over and no new match was needed. Below that the two
formulas diverge exactly where the old one forfeited. Simulating a 2+0.02 clock while spending the
*hard* limit every move now settles at 91 ms remaining instead of draining to zero.

`TimeUtils.h`'s documented invariant said `hard >= soft >= 100 ms`, which was the defect written
down; it now reads `usable/2 >= hard >= soft >= 0`. Three `[time_mgr]` cases asserted the old floor
and were updated; the blitz, classical and zero-increment cases were left untouched deliberately, as
the evidence that normal play did not move. Design: `.claude/plans/time-budget-clock-relative-floor.md`.

---

## 2026-08-05: `Get-BuildArtifact.ps1` fails on a missing binary by default

### Changed

- **`-RequireExists` became `-AllowMissing`**, inverting the default. A missing binary is now an
  error at resolution instead of a path handed back to a caller that will fail later, or run
  something stale from another checkout.
- `Validate-PrePR.ps1` and `Run-EloMatch.ps1` pass `-AllowMissing`: both legitimately resolve the
  path *before* it exists — Validate-PrePR builds in Step 1, and `Run-EloMatch -Resume` needs no
  candidate build at all. Nothing else passed `-RequireExists`, so every other caller gains the check.

### Notes

Prompted by a session where a script pointed at the main checkout's stale binary and reported a fix
as not working, and another where a returned-but-absent path failed several steps later with an
unrelated-looking message. The script already resolved paths relative to its own location, which is
the guard against the cross-worktree case; what it lacked was refusing to hand back a path to
something that is not there.

---

## 2026-08-05: A rejected FEN no longer leaves the previous position on the board

Closes #200.

### Fixed

- **`cmd_position` reset the board to the start position when `SetupFromFEN` rejects a FEN**, and
  reports it with `info string`. It previously kept whatever position was already loaded and said
  nothing, so the engine answered for a position the caller never sent — and the answer depended on
  what had been loaded earlier in the session. The same command genuinely returned 20 moves in one
  session and 48 in another.
- **`MoveFormatter::FromUCI` validated its square characters.** It checked only that the token was at
  least four characters, so `zzzz` computed file 25 and rank −66 and indexed the mailbox at −503 — an
  out-of-bounds read reachable from any GUI sending `position startpos moves zzzz`. Found by a test
  written for the change above, which crashed the test binary with `0xC0000409`.
- **An unparseable move stops the replay and is reported**, rather than being skipped silently. Later
  moves are relative to the position the skipped one would have produced, so replaying them built a
  position nobody described.

### Notes

The previous behaviour was deliberate — it carried a comment arguing that resetting "would answer
`bestmove` for a position the GUI never sent", and a test asserting it. Both rested on premises that
do not hold: keeping the previous position answers for an unsent position too, just less visibly and
non-reproducibly, and `info string` is the error channel UCI has. The test now asserts the new
contract.

`Board::SetupFromFEN` itself is unchanged and still leaves the board untouched on failure; the reset
belongs to the UCI layer, which is what owns the session.

---

## 2026-08-05: Opening book is selectable, and book exhaustion is now visible

M3 of `.claude/plans/retained/public-repo-and-strength-lab.md`.

### Added

- **`-Book <path>`** on `Run-EloMatch.ps1`. Empty auto-resolves: `EngineTesting\openings-large.pgn`
  or `.epd` if present, else the committed 250-opening smoke book. The fastchess `format=` flag
  follows the file extension.
- **An exhaustion warning.** Every run now prints the book and its opening count, and warns when
  `-Games` exceeds the 2N distinct games N openings can produce. 500 games consumes the committed
  book exactly; 501 warns.

### Notes

Large books are deliberately **not committed**: third-party data of varying provenance in a public
repository. They live in `EngineTesting\` with fastchess and the reference binaries, which is where
every other external test asset already lives. `Docs/EloLog.md` records how to add one and why rows
measured on different books are not directly comparable.

---

## 2026-08-04: UCI `go perft` command

### Added

- **`perft <depth>` and `go perft <depth>` in `UciHandler`**, delegating to `Testing::Perft::divide()`
  on the current position. Output is the conventional divide format (`a2a4: 420`), which matches the
  regex external validators parse. Depth is bounded by the same limit the `perft` CLI subcommand
  uses, and malformed input is ignored per UCI convention.

  `stop_and_join()` first: `Perft::divide` walks the tree with `DoMove`/`UndoMove` on `board_`, which
  a running search is reading.

  Unblocks #196 — perftcheck and similar harnesses drive engines over UCI, and perft was previously
  reachable only through the CLI subcommands.

### Notes

`go perft` is dispatched before the bare `go` branch, or it would be parsed as a search whose unknown
tokens are silently skipped. Two `[uci][perft]` tests drive `run()` over redirected stdin to cover
that ordering specifically — the other tests call `cmd_perft` directly and would not catch it.

---

## 2026-08-04: Perft suite enters the PR gate; CPW positions 4, 5 and 6 added

### Added

- **`perft test` runs on `build-linux`, Release leg only** — the 131-position, 655-check suite behind
  `Tests/perft_test_cases.json`, which previously ran in no automated gate. The Catch2 `[perft]` tests
  cover seven hardcoded cases (startpos d1-4, Kiwipete d1-3); this is the rest. Release-only because
  perft is compute-bound: 30 s optimised against 4 of 131 positions in six minutes under Debug.
- **CPW positions 4, 5 and 6** added to that suite at depths 1-5 (position 3 was already present).
  They are the standard promotion, pin and castling torture positions. All 15 published node counts
  were reproduced by the engine before being committed — they lock in correct behaviour rather than
  reporting a fault.

### Changed

- **`build-linux` builds `all`**, matching the Windows job. `StratChessEvolved.cpp` — `main()` and the
  perft, tactical and eval runners — belongs to no other target, so GCC never compiled it on a PR. It
  also exercises the GCC LTO link, which is not MSVC-specific.

### Notes

Runners perft at **~22.5 Mnps**, 2.2× slower than a local build (startpos depth 7 in 140 s, Kiwipete
depth 6 in 364 s). Deeper perft was costed from that and declined: startpos(8) ~62 min, Kiwipete(7)
~4.7 h against a 6-hour job cap, and neither adds coverage — startpos(7) already exceeds 2^31 and
perft allocates nothing per node. Reasoning recorded in `Docs/Workflow.md`.

---

## 2026-08-04: Nightly correctness workflow

M2 of `.claude/plans/retained/public-repo-and-strength-lab.md`. `nightly.yml` runs at 03:00 UTC and on
`workflow_dispatch`; it gates nothing.

### Added

- `deep-perft` — `perft(7)` from the start position and `perft(6)` from Kiwipete, compared against
  their known node counts. The fast tier stops at depth 4. Measured at ~50 Mnps locally these are ~1
  and ~3 minutes, so neither is sharded.
- `extended-tests` — the `[slow]` tier in Release and Debug.
- `sanitize-extended` — that tier under ASan+UBSan plus `_GLIBCXX_DEBUG`.
- `tactical-stability` — `tactical stability 100`.
- **`STRAT_STDLIB_DEBUG`** (CMake BOOL, `OFF`) — libstdc++ debug mode: checked iterators and
  container preconditions, which `_GLIBCXX_ASSERTIONS` does not cover. A configure error on MSVC and
  clang-cl, whose Debug builds get the equivalent from `_ITERATOR_DEBUG_LEVEL`. Enabled on the per-PR
  `sanitize-linux` job as well, after a local GCC 13.3.0 run (the runner's compiler) came back clean
  over the whole suite in 25 s.

### Notes

The `[slow]` tier is three test cases — 253 against the fast tier's 250. `extended-tests` and
`sanitize-extended` cost nothing but are weak evidence; "extended tier" oversells what exists.
Growing it belongs to #156.

---

## 2026-08-04: Repository made public; CI un-gated and promoted to a merge gate

Milestone M1 of `.claude/plans/retained/public-repo-and-strength-lab.md`. Public standard runners are free and
required status checks are available, so the rationing the private repository needed is reversed.

### Changed

- **`windows-ci` label gate removed** — all three build jobs now carry an identical tier condition.
- **`build-and-test-result` is a required check on `main`**; a red run blocks the merge. A SKIPPED
  leg reports success, so Docs and Tooling PRs are not blocked by jobs that correctly never ran.
- **Windows legs build `all`, not `tests`** — `INTERPROCEDURAL_OPTIMIZATION_RELEASE` is set on the
  `StratChessEvolved` target alone, so a tests-only build never performed the ThinLTO link that ships.
- **`concurrency:` group added**, cancelling superseded PR runs; the 20-job ceiling is account-wide.
- Dropped `labeled` from the `pull_request` trigger types.

### Fixed

- The claim that `Validate-PrePR.ps1` is *a strict superset* of the Windows job, in both
  `build-and-test.yml` and `Docs/Workflow.md`. It never passes `-Config`, so it builds Release only
  and never compiles Debug.

### Notes

Public runners are 4-core against the private tier's 2-core: Linux jobs got 20-40% faster with no
configuration change (`sanitize-linux` 5m34 → 3m17).

Preceded by M0 — four superseded documents deleted and a root `README.md` added (PR #191); history
rewritten to drop a stale cppcheck dump and collapse three author identities, with the 44 SHAs quoted
in prose remapped (PR #192). All 505 SHAs changed; the HEAD tree and both Elo anchor trees are
byte-identical, so `Docs/EloLog.md` remains valid as measured.

---

## 2026-08-04: Tier-gate the push trigger; narrow the `windows-ci` rule (issues #185, #187)

### Fixed
- **`classify` can now read a push.** It diffed `origin/main...HEAD`, which on a push to `main` is
  empty — so every merge classified as Docs regardless of content, and each job carried
  `github.event_name == 'push' ||` to compensate, running full Linux validation on docs-only merges.
  Pushes now diff against `github.event.before`. Chosen over `HEAD^` because it stays correct when a
  push carries several commits; identical for this repo's one-merge-commit-per-push shape.
  An unreachable ref still fails closed to Engine tier.
- `build-linux` and `sanitize-linux` are tier-gated on both events. The Windows job's condition reads
  `github.event.pull_request.labels`, already null on a push, and is unchanged.

### Changed
- **The `windows-ci` rule narrowed** from "any PR touching `StratEngine/**`, the CMake files or the
  workflow" to diffs that can change *what the Windows build produces* — `CMakePresets.json`,
  `build.ps1`, `Compat.h`, the clang-cl branch of `strat_configure_target`, or any `_MSC_VER`/`_WIN32`
  conditional. The old rule covered essentially all engine work; `Validate-PrePR.ps1` is a documented
  strict superset of the job, `build-linux` supplies the clean checkout, and `sanitize-linux` (#186)
  narrowed the remainder again. The narrowing assumes the local script ran — a PR pushed around
  `New-PullRequest.ps1` should still be labelled.

### Notes
- Residual unique Windows coverage is **Windows-specific Debug**: `Validate-PrePR.ps1` never passes
  `-Config`, so it builds Release only, while the Windows job runs Release+Debug. Closing that
  locally instead remains open in #187.
- The `windows-ci` label did not exist in the repository until 2026-08-04. Nothing was missed — the
  only merge between #182 and then would not have qualified — but a label gate whose label is absent
  fails open silently, so it is recorded here.

---

## 2026-08-04: ASan/UBSan in CI (issue #179)

### Added
- **`sanitize-linux` CI job** — builds `StratChessTests` with `-fsanitize=address,undefined` in Debug
  and runs the fast tier, on the same trigger as `build-linux`. Debug rather than Release so
  `assert()` and the `#ifndef NDEBUG` tripwires stay live alongside the instrumentation; they catch a
  different class of fault than the sanitizers do.
- **`STRAT_SANITIZE`** (CMake STRING, empty by default) — passed through to `-fsanitize=`. Applied to
  both the compile and the link line, since `-fsanitize=` also selects the runtime libraries. Adds
  `-D_GLIBCXX_ASSERTIONS`, because ASan sees a container's heap block but not the elements inside it,
  so an out-of-range `std::vector::operator[]` is otherwise never reported.
- **`STRAT_SANITIZE_RECOVER`** (CMake BOOL, `OFF`) — `OFF` adds `-fno-sanitize-recover=all`, which is
  what makes a finding fail the job: sanitizers report and continue by default, exiting 0 with the
  findings only in the log. `ON` is survey mode, for a first pass over an uninstrumented
  configuration where aborting on the first report means one rebuild per finding.
- **Configure error on MSVC and clang-cl.** The GNU `-fsanitize=` spelling does not survive the MSVC
  driver, and clang-cl is the compiler that accepts flags and drops them before the frontend (#84), so
  requesting sanitizers on Windows fails loudly rather than producing an uninstrumented binary that
  looks instrumented.

### Notes
- **The engine was clean on first contact** — 250 test cases / 3520 assertions, zero ASan findings,
  zero UBSan findings, zero leaks. The "expect a first-run backlog" caution in #179 did not apply to
  the fast tier, so the job landed already enforcing rather than advisory.
- Scope limit: the fast tier only. Code paths reached solely by the `[slow]` tactical suite or a
  deeper search are not covered.
- No new test was needed for move generation: `PerftTests.cpp` already runs the start position to
  depth 4 and Kiwipete to depth 3 in the fast tier.
- TSan was deliberately left out and filed as #184 — the shared TT is racy by design, so the work
  there is deciding which reports are signal, not adding a flag. The push-trigger waste noticed while
  reviewing the job's condition is #185.

---

## 2026-07-30: Reject illegal FENs: waiting side in check (issue #45)

### Added
- **`Board::WaitingSideInCheck()`** — the mirror of `InCheck()`: true when the king of the side *not*
  to move is attacked. Unlike `InCheck()` that is not a legal state, since the waiting side would
  have had to leave its king en prise. Kings on adjacent squares are covered by the same test,
  because `GetAttackBoard` includes king attacks.
- **`SetupFromFEN` rejects such a position**, reporting through the `bool` channel added for #155, so
  `position fen <illegal>` is declined and the board keeps what it held.

  The symptom #45 reported — `bestmove e1e8`, capturing the king — no longer reproduced by the time
  this was fixed, and what was happening instead is worse. Measured on the pre-change engine with
  `4k3/8/8/8/8/5b2/8/4RK2 w - - 0 1`:

  - **Release**: it plays ordinary moves (`e1e7`/`e1e6`/`f1f2` at depths 1/2/6) and reports a routine
    material verdict for an impossible position. The king capture *is* generated — nothing in
    `MoveGenerator` filters it — but `DoMove` discards it by accident, not by design: `MoveHelper::IsValid`
    has a "cannot take a King" rule that `DoMove` only consults inside an `assert()`, so in Release the
    capture proceeds, the king is removed, and `InCheck()` then calls `GetFirstPiece()` on the now-empty
    king bitboard. That violates the function's own documented `mask != 0` precondition:
    `countr_zero(0)` is 64, so `g_bbKingMoves[64]` reads one entry past a 64-entry table. The garbage
    that comes back makes `DoMove` conclude the mover left its own king in check, so it rolls back and
    returns false.
  - **Debug**: the same position aborts the process on `assert(MoveHelper::IsValid(...))`.

  So the real pre-change exposure was an out-of-bounds read (Release) or an abort (Debug) reachable from
  any hand-written FEN. Rejecting the position at load closes the only externally reachable route to it;
  hardening the paths themselves — the assert-only invariants and `GetFirstPiece`'s precondition — is
  tracked as #163, since a guard in `DoMove` or `GetAttackBoard` costs nps and needs measuring.

### Fixed
Two pre-existing illegal positions, found by sweeping all 292 FENs in the repository (source literals
plus the `Tests/*.json` suites) through the loader:

- **`FEN_ROOK_ON_7TH` (`EvalTests.cpp`)** — White's rook on e7 gave check to the black king on e8
  while it was White to move. The black king moves to g8; the rook stays on e7 and the e-file stays
  pawnless, so the open-file and 7th-rank assertions are unchanged. It is the only one of that file's
  FEN constants without a hand-verification note in its comment.
- **`M2-001` (`Tests/tactical_test_cases.json`)** — the second white rook stood on h1, checking the
  black king down the open h-file with White to move. It moves to g1, which leaves `Rb8#` (the mate
  the case actually tests, and now its only listed answer) intact; verified against the engine, which
  finds it at depth 2. The unreachable `h1h7` alternative is dropped.

### Notes
- The check runs on a scratch `Board` before the real one is touched, preserving #155's guarantee
  that a rejected FEN mutates nothing. `setup_board()` therefore runs twice on a successful load —
  deliberate, and trivial next to a search.
- Legality cannot live in `FENParser` (no board, so no attack generation). `FenBatch::ClassifyLine`
  consequently validates *syntax* only, and the batch eval runner's `!SetupFromFEN` branch — dead
  when written in #162 — is now what keeps an illegal position out of a tuning corpus.
- The issue's alternative (load it, answer `bestmove 0000`) was not taken: declining makes the
  illegal position unrepresentable instead of something every board consumer must special-case.
- No Elo impact: no legal position's evaluation or search changes.
- Plan: `.claude/plans/fen-legality-validation.md`.

---

## 2026-07-30: `SetupFromFEN` error channel (issues #155, #46)

### Changed
- **`Board::SetupFromFEN` returns `[[nodiscard]] bool`** instead of `void`. On failure it logs the
  parse error and leaves the board exactly as it was. `[[nodiscard]]` under `/WX` is what enforces
  this: a discarded return is `warning C4834` → `error C2220`, so no call site can keep the old
  silent behaviour. All 8 engine/app call sites and 31 test call sites handle it.
- **`UciHandler::cmd_position` declines a malformed FEN**: the board keeps the position it held and
  the function returns before the `moves` list is parsed, so a move list is never replayed onto a
  position the requested FEN did not load. Logged at debug level — UCI has no error channel, and
  silently ignoring the command is conventional. Deliberately *not* a reset to the starting
  position, which would answer `bestmove` for a position the GUI never sent.
- **`Config::ReadFEN` falls back to the standard opening position** when the FEN in
  `game_settings.json` does not parse, matching what the empty-FEN path above it already did.
  `SetCustomGame()` is skipped on that path, since a default board is not a custom game.
- **`Board(const std::string& fen)` asserts** on a malformed FEN. A constructor has no way to
  report failure and every caller passes a literal, so Debug is where that should surface; Release
  behaviour is unchanged (empty board, error logged).
- `Perft::run_test_suite` now fails the suite on an unparseable suite FEN rather than running the
  position against an empty board.

### Fixed
- **#46** — a FEN missing its side-to-move field no longer leads to output for a position that was
  never loaded. The parse half was already fixed by #143's four-field floor (a bare piece-placement
  string is rejected, so the side-to-move default is unreachable); what remained was `cmd_position`
  ignoring the failure. Covered by `[uci]` regression tests.

### Notes
- Error handling only — no behaviour change on any well-formed FEN, and no Elo impact.
- Out of scope: FEN *legality* validation (a position whose non-mover is in check, #45). This change
  builds the channel; #45 adds a rule that reports through it. `FenBatch::ClassifyLine`'s double
  parse is likewise left for the follow-on #155 mentions.
- Plan: `.claude/plans/setupfromfen-error-channel.md`.

---

## 2026-07-29: Bishop pair, connected rooks, castling (issues #111, #114, #115)

### Added
- **Bishop pair** (`eval_bishops`) — requires bishops on **opposite square colours**, not a count of
  two. The term exists because the pair covers both colours; two same-coloured bishops (reachable by
  underpromotion) do not, and a `popcount >= 2` shortcut would pay for them anyway. `ScorePair{30, 45}`,
  rising to the endgame as the board opens.
- **Connected rooks** (inside `eval_rooks`) — same rank or file with nothing between, scored per
  connected **pair**. Reuses `RookAttacks` so blockers come from the existing PEXT tables (#108); each
  pair is counted once by testing only against not-yet-visited rooks. `ScorePair{15, 8}`, falling to the
  endgame where the 7th-rank bonus already pays.
- **Castling** (`eval_castling`) — graded by king file on the home rank once both castling rights are
  gone: a/b/c and g/h sheltered, f neutral, d/e central. Middlegame-only (`{25, 0}` / `{-20, 0}`).
- `EvalBreakdown` gains `bishops` and `castling` rows, so the UCI `eval` table still sums to the score.

### Notes
- **Castling is derived from the position, never from history.** Whether a side actually castled is not
  recoverable from a FEN, so a `hasCastled` flag would have made `Evaluate()` a function of *how* a
  position was reached: two paths to one position would disagree while sharing a transposition-table
  entry, and #117's FEN corpus would score every position as never-castled. The term reads castling
  *rights* — a FEN field — plus king placement, which is the issue's own "irrevocably lost the right"
  formulation and is position-pure. See `.claude/plans/eval-bishop-pair-connected-rooks-castling.md` D2.
- Constants are untuned starting points; #117 owns fitting them.

### Measured
**SPRT `Custom [-5, 15]` vs `main` @ 56b3f45: H1 accepted** at 378 games (LLR 2.97, LOS 99.49%),
+38.76 ± 29.86, 30m52s. Read as "the three terms are worth having" — the 95% interval [+8.90, +68.62]
excludes zero, but the point estimate should not be quoted as a figure. Attribution among the three was
traded away deliberately for budget: one SPRT instead of three.

A companion run against the fixed `elo-reference-v1` anchor accepted H1 in 23 minutes, but measures
cumulative standing rather than this change — an SPRT against a fixed anchor tests the *sum*. Both rows
are in `Docs/EloLog.md`, labelled; the conflict between the anchor convention and per-change SPRT
verdicts is tracked in #159.

The gain is evaluation quality, not search efficiency. A first 3-position probe appeared to show a
21.75% node reduction to depth 11, but that was a sampling artifact — across 5 term-isolating
positions the spread is -44% to +229% with a -1.6% aggregate. Node count at fixed depth is chaotic
under small eval perturbations (a 20-30 cp shift can flip the PV and change the entire tree), and
move ordering never consults static eval anyway: `Sort.cpp` uses TT move, MVV-LVA, killers and
history. Static eval reaches only the leaf return, the qsearch stand-pat cutoff and alpha raise, and
delta pruning. The terms therefore pay a real 2.03% nps cost, buy no node reduction, and still won —
which is what an evaluation improvement is supposed to look like.

---

## 2026-07-29: FEN halfmove/fullmove fields made genuinely optional (issue #143)

### Fixed
- `FENParser::ParseFEN`'s regex ended in `\d+\s+\d+\s*$`, mandating all six FEN fields, while the
  parser body below it treated fields 5 and 6 as optional and was commented as such. The
  optionality had been silently disabled since it was written; the regex now accepts 4-6 fields.
  Strictly more permissive — no previously-valid input changes behaviour.
- The field-count check (`parts.size() < 4`, "too few fields in FEN") was unreachable dead code,
  because the regex ran first and rejected such input with the generic "overall format invalid".
  Tokenizing now happens before the regex, so the specific message actually reaches callers.
- `FenBatch::ClassifyLine`'s own field-count pre-filter is removed. It reported *"malformed FEN
  (N field(s), need at least 4)"* when 4 fields were in fact rejected — advice that would not have
  helped anyone cleaning a corpus. One tier now does what two did, without the wrong message.

### Notes
- Halfmove defaults to 0 and fullmove to 1 when omitted, now documented at the point of use.
  The halfmove default is not inert: `Board::SetupFromFEN` feeds it to `gameInfo_.fiftyCount`,
  which drives 50-move draw detection. Bookkeeping only — unlike a missing side-to-move field
  (issue #46), it cannot change whose move it is.
- **EPD is deliberately still rejected.** Trailing operations (`c9 "1-0";`) after the four core
  fields are out of scope for the FEN grammar; that belongs to issue #117's corpus loader.
  Accepting 4-6 fields is a prerequisite for EPD ingestion, not a delivery of it.
- Expected Elo impact: none. Input-format leniency only; no score changes.

---

## 2026-07-29: Tapered Evaluation (issue #99, carries #118 item 4)

### Changed
- Evaluation is now interpolated between a midgame and an endgame score instead of hard-switching
  on a material threshold. Game phase is an integer in `[0, 24]` computed from non-king, non-pawn
  piece counts (N=1, B=1, R=2, Q=4 over both sides), clamped against promotion overshoot. Terms
  return a `ScorePair{mg, eg}`; `BlendPhase` interpolates.
- **The king PST is the first tapered term.** `g_Eval_Bitboards[5]` and `[6]` were always an
  (mg, eg) pair — they were just selected discontinuously. Blending them removes a cliff of up to
  100 cp that a single capture could cross mid-search, which scored positions by *when* a trade
  happened rather than whether it was good.
- Rook-on-7th became endgame-weighted (0 at mg, full bonus at eg) rather than hard-gated. Whether
  that bonus should be endgame-only at all is dubious chess, but re-weighting it is #117's job.
- `PlayState` (and the never-assigned `FINALGAME`) deleted. `EvalContext::stage` is replaced by
  `phase`; `EvalBreakdown` reports `phase`, and the UCI `eval` command prints `phase: N/24` in
  place of `stage: <name>`.

### Fixed
- **#118 item 4** — the winning king's PST is now suppressed while mop-up is active. The endgame
  king table charged that king 10 cp per step of centralization given up to approach the cornered
  loser, against the 4 cp per step mop-up paid for closing in, so approaching scored **negative**:
  mop-up only ever softened a disincentive it was written to remove. This is the most likely
  reason #70 measured ≈0 Elo. It also decouples `MOPUP_CMD_WEIGHT` from the endgame king PST
  slope — two numbers expressing one concept, which #118 flags as a prerequisite for #117.

### Design notes
- The old `min(material) <= 11500` threshold was wrong in three ways, all removed: it was a
  discontinuity, it keyed on a king-inclusive material sum (the entire reason for the otherwise
  inexplicable `11500 = 10000 + 1500`), and it took `min()` over both sides — so a player still
  holding a queen switched to endgame king scoring as soon as its *opponent* was stripped down.
- Phase is piece-count based, not material-sum based: a material sum conflates "few pieces left"
  with "one side is winning", which is the same confusion in another form.
- `Evaluate()` blends **per term** rather than once over the accumulated pair — a deliberate
  departure from the plan's D2. Integer truncation makes `BlendPhase(a) + BlendPhase(b)` and
  `BlendPhase(a + b)` differ by up to 1 cp per term, which would break #129's asserted
  rows-sum-to-total invariant by ~3 cp. Bounded, deterministic accuracy was traded for a
  breakdown that still reconciles with the score it reports.
- Mop-up stays a discrete gate (now keyed on phase), not a blended term: it is a special case for
  pawnless decisive endings, not a smoothly-scaling idea. The gate moved into `BuildContext` so
  `eval_pst` and `eval_mopup` read one definition of "mopping up" rather than two copies.
- Scope was held to terms that already had phase-dependent behaviour. Inventing `(mg, eg)` pairs
  for every PST is a tuning exercise (#117), and doing it here would have made this unmeasurable.

### Validation
- Step-1 identity: with every term at `mg == eg`, a 1731-position corpus scored byte-identical
  (SHA256 `F6D51B9B…`) via #129's batch mode — isolating the plumbing from the behaviour change.
  After tapering, 344 of those 1731 positions move.
- Full fast tier passes in Release **and** Debug (2842 assertions, 216 cases), including new
  endpoint, monotonicity, no-cliff and #118-item-4 cases. The #118 regression test was written
  first and confirmed failing.

See `.claude/plans/tapered-evaluation.md` for the full reasoning, including the drift review done
before implementation.

---

## 2026-07-27: Static-Eval Per-Term Breakdown (issue #129 phase 2)

### Added
- `EvalBreakdown` (`StratEngine/Eval.h`) and `EvalComplex::Breakdown()` (`StratEngine/Eval.cpp`):
  the public, production path to what each evaluation term contributes for a position, per color,
  plus the game stage and the total. Rows come from the same `BuildContext` and the same four
  private term functions `Evaluate()` calls — never a parallel computation.
- The UCI `eval` command now prints a `white | black | net` table above phase 1's two total lines,
  followed by the game stage. The per-color split, not just the net, is the point: a net of -30
  does not say whether a term is penalising White or rewarding Black, which is usually what is
  being debugged. Completes issue #129; unblocked by the #127 restructure (PR #141).

### Changed
- `UciHandler::cmd_eval()` downcasts `eval_` to `EvalComplex` to reach the breakdown, mirroring
  the `dynamic_cast` `init_ai()` already performs. The two total lines print unconditionally, so
  an evaluator with no terms to report degrades to exactly phase 1's output.

### Design notes
- Visibility widened by exactly one method: `BuildContext` and the four `eval_*` functions stay
  private, and `EvalManager`'s abstract interface was deliberately left alone rather than given a
  `virtual Breakdown()` that `EvalSimple` — and every future evaluator — would inherit and never
  implement.
- `EvalBreakdown::total` is `Evaluate()`'s own return value rather than a restatement of its
  side-to-move sign flip, so the flip lives in one place and `eval` cannot print a total the
  search would disagree with. `Evaluate()` itself is byte-for-byte unchanged — rewriting it as
  `return Breakdown(board).total;` would make non-drift structural but puts a struct fill on the
  path `AIPerplex::quiescence` calls millions of times a second.
- `material` is printed verbatim from `EvalContext`, so king-inclusive (10000 cp per side) — a
  king-stripped display figure would be a number no part of the evaluator computes. That it
  cancels in `net` is documented at `EvalContext::material` and at the print site rather than
  emitted on every call — it is a fixed property of the evaluator, not information about the
  position being examined.

### Validation
- `[uci]` and `[eval]` tags plus the full fast tier, Release and Debug. The honesty invariant is
  asserted on the *printed* table (`UCITests.cpp`): every row's net equals its own white-minus-
  black, the net column sums to the printed total, and that total equals a white-relative
  `Evaluate()` computed independently — across five positions covering middlegame, endgame,
  Black-to-move and an active mop-up term.
- No ELO match: no evaluation value changes, and search never calls the new path.

See `.claude/plans/uci-eval-command-term-breakdown.md` (D7–D10) for the full reasoning.

---

## 2026-07-27: EvalContext Restructure (issue #127)

### Changed
- `EvalComplex::Evaluate()` (`StratEngine/Eval.cpp`) reshaped from one ~130-line function built
  around a 12-way `switch` into an `EvalContext` struct (`StratEngine/Eval.h`) holding the shared
  per-call intermediates (bitboards, pawn masks, king squares, material, game stage) plus four
  private per-term functions — `eval_pawns`, `eval_rooks`, `eval_pst`, `eval_mopup` — each
  `(const EvalContext&, eColor) -> int`. `Evaluate()` itself is now ~25 lines: build the context,
  sum the four terms per color, apply the side-to-move-relative material difference. Pure
  restructure — no new term, no changed weight, no changed behaviour.
- `eval_pst` uses per-piece-type bitboard loops (one per non-king piece type, plus a dedicated
  king branch) instead of a single mailbox-lookup pass over every occupied square, dropping a
  `Board::GetPiece(square)` call per piece. Landed as its own step after the other three terms
  were already extracted, since it was judged the change most likely to disturb score identity.
- Two structural quirks are preserved exactly, now with comments explaining why: the king is
  excluded from the generic PST add and instead uses a stage-selected table
  (`g_Eval_Bitboards[5]`/`[6]`) from its own branch in `eval_pst`; `Board::GetMaterialScore`
  still includes the king at 10000 cp and that inclusion still cancels in the final
  white-minus-black difference. Phase detection (`iMinScore <= 11500`, the king-inclusive
  material, and the `min()` over both sides) is untouched — it is wrong in known ways that belong
  to #99, not this restructure — and `EvalContext::stage`'s doc comment now carries the
  explanation for the `11500` constant so it doesn't need re-deriving.
- Issue #126's rook open-file fix (PR #137: pawns-only classification, not
  `all_black`/`all_white`) and the deliberately-asymmetric own-pawn-forward-only /
  enemy-pawn-whole-file scope (open question tracked on #116) both carry over unchanged into
  `eval_rooks`.
- `EvalManager` gained no data members; `Evaluate()` is still `const`; `EvalContext` is always a
  per-call stack local, never a member — the Lazy SMP sharing contract documented in `Eval.h`'s
  class comment still holds verbatim.
- **Kingless-board guard (post-review fix, real behavioural guarantee):** the initial restructure
  called `Board::GetFirstPiece` on both king bitboards unconditionally while building `EvalContext`,
  and `eval_pst` applied a king PST unconditionally. `GetFirstPiece`'s `assert(mask != 0)`
  precondition is compiled out in Release, so a kingless `Board` — reachable in production via
  `UciHandler::board_`, which is never seeded with the start position, so a UCI `eval` issued before
  any `position` command hits it — silently indexed `g_Eval_Bitboards` out of bounds instead of
  trapping; Debug caught it as an assertion failure in `[uci]`. Fixed by giving `EvalContext::king_sq`
  a `NO_SQUARE` sentinel for a colorless king and gating both `eval_pst`'s king branch and
  `eval_mopup` on it, restoring the pre-#127 behaviour exactly: a kingless board evaluates to `0`,
  as it always did when the king PST lived inside a loop over `ALL_PIECES` that never iterates on an
  empty board.
- Context construction moved into `EvalComplex::BuildContext()`, the single site both `Evaluate()`
  and the term-level test fixture call — closes the drift hazard where the fixture previously
  re-implemented the `11500` phase threshold by hand. The three `TODO` breadcrumbs the old `switch`
  carried (passed pawns, connected rooks, castling-done) are re-attached to the term functions that
  now own that responsibility.

### Added
- `StratChessTests/EvalTests.cpp`: term-level `[eval]` cases, the restructure's main secondary
  benefit — terms are individually callable now, so they can be asserted on directly instead of
  only inferred from whole-position deltas. `EvalComplexTestFixture` (a `STRAT_ENABLE_TEST_ACCESS`
  friend of `EvalComplex`, same mechanism as the AIPerplex/UciHandler fixtures) builds an
  `EvalContext` from a `Board` and forwards to each term. New cases cover exact pawn-penalty and
  rook-bonus values, the king's exactly-once stage-selected PST contribution (verified against an
  independently-computed expected value), mop-up's winner-only contribution, and a structural
  check that the four terms plus raw material reproduce `Evaluate()`'s result exactly. All
  existing `[eval]` cases, including the #125 colour-symmetry and #126 rook cases, pass unchanged.

### Validation
- **Score identity (primary evidence)**: an 8574-position corpus — FENs harvested from
  `Tests/perft_test_cases.json`, `Tests/tactical_test_cases.json`, `StratChessTests/*.cpp`
  literals, `Tests/openings/openings-250.pgn`, and self-play PGNs — scored with the pre-restructure
  binary and the post-restructure binary via the batch `eval` mode (#129). The two outputs are
  byte-identical (matching SHA-256 hash), checked after every incremental step of the restructure,
  not just at the end. The one-off harvester that built this corpus was later preserved as
  `StratChessEvolved/Scripts/build_corpus.py` (issue #140) — see its module docstring and
  `Docs/TestDesign.md`'s `[uci]` section for reuse by future behaviour-preservation refactors.
- **Node-count identity (secondary evidence)**: five positions spanning game stages, `go depth 6`
  via UCI with `threads=1` (Lazy SMP is nondeterministic and would mask the signal), searched with
  the pre- and post-restructure binaries. Node counts and best moves match exactly at every
  position.
- **No ELO match**: score and node-count identity are strictly stronger evidence than an ELO batch
  for a pure refactor — there is nothing an ELO match could show that identity at every node
  doesn't already prove, and a fixed-size batch can't resolve a true zero-Elo delta anyway.

Plan: `.claude/plans/eval-context-restructure.md`.

## 2026-07-27: UCI `eval` Command + Batch FEN Scoring, Phase 1 (issue #129)

### Added
- UCI `eval` command (`UciHandler::cmd_eval()`, `StratEngine/UCIHandler.cpp/h`): prints the
  static evaluation of the current position (whatever `position` last set up, or the default
  empty board if none has run yet) as two lines — the raw side-to-move-relative score, and the
  same score restated from White's point of view — so the sign convention doesn't have to be
  read out of source. Not a search response: emits neither `info` nor `bestmove`, so a GUI
  cannot mistake it for one. `UciHandler` now owns its own `EvalManager` instance
  (`EvalTypes::COMPLEX`, matching what `init_ai()` configures for search), constructed once in
  the constructor rather than re-created by `init_ai()`/`ucinewgame()` — the evaluator holds no
  per-game state to reset.
- CLI batch mode: `StratChessEvolved.exe eval <path-to-fen-file>` (`evalrunner()`,
  `StratChessEvolved/StratChessEvolved.cpp`) scores one FEN per line and prints
  `<fen>\t<score>` to stdout — nothing else on stdout, so the output is directly consumable by
  a corpus-scale tool. **The printed score is the raw, side-to-move-relative value
  `EvalManager::Evaluate()` returns, with no sign transformation** — this is deliberate: it's a
  single source of truth with what the search calls, and it's exactly what #127's planned
  before/after byte-identity check needs to diff. A consumer that wants a White-relative score
  already has the side-to-move field parsed out of the FEN and can flip the sign itself. Blank
  lines and `#`-comment lines are skipped silently; a line with fewer than 4 space-separated
  FEN fields (placement/side-to-move/castling/en-passant — halfmove/fullmove are optional) is
  rejected with a line-numbered warning to stderr and the run continues (issue #46: a missing
  side-to-move field otherwise silently defaults to Black-to-move — for a large tuning corpus
  that's garbage fitted silently). Lines that clear that floor but are still rejected by
  `FENParser::ParseFEN` are likewise warned and skipped rather than silently scoring a
  still-default (empty) `Board`.
- `StratChessTests/UCITests.cpp` `[uci]` cases: `eval` works before any `position` command;
  the printed score is asserted equal to a direct `EvalManager::Evaluate()` call on the same
  FEN (the "honesty invariant" that makes the tool trustworthy for #117/#127 — proves `eval`
  never computes a parallel score); output contains neither `bestmove` nor `info`; the
  White-POV line matches the stated sign convention on two whole-rook-imbalance positions (one
  White-to-move, one Black-to-move) so a sign bug can't hide behind a near-zero score.

### Notes
- **Scope**: `StratEngine/Eval.cpp`/`Eval.h` are untouched — deliberately. Per-term score
  breakdown is phase 2 of #129, gated on #127 (`EvalContext` restructure) landing first;
  reimplementing per-term extraction ahead of that would duplicate `Evaluate()`'s internals and
  risk drifting out of sync with the real evaluator. See
  `.claude/plans/uci-eval-command-term-breakdown.md` (D3).
- No ELO match: this changes no score, only adds introspection.

Plan: `.claude/plans/uci-eval-command-term-breakdown.md`.

## 2026-07-27: Rook Open-File Definition Fix (issue #126)

### Fixed
- `EvalComplex::Evaluate` (`StratEngine/Eval.cpp`) tested the rook's open-file bonus against
  `all_black`/`all_white` — any enemy piece on the file, including a knight, bishop, queen, or
  the enemy king — instead of enemy pawns only. The standard definition of "open file" is no
  pawns of either color; an enemy piece sharing the file is usually a target for the rook, not a
  reason to demote the bonus. Narrowed both rook cases to `black_pawns`/`white_pawns`.
- Removed the now-dead `all_white`/`all_black` locals (only consumers were the two sites above)
  and the two commented-out `else if` branches referencing a `pBitBoards` variable that no longer
  exists (D6 in `.claude/plans/passed-and-backwards-pawn-terms.md`).

**Net behavioural delta**: a rook whose file contains an enemy non-pawn piece (including the
enemy king) but no pawns of either color now scores `OPEN_FILE - HALF_OPEN_FILE` (5 cp) higher
for that rook's side than before. Positions where the file already contained an enemy pawn, or
was genuinely clear of everything, are unchanged. The existing own-pawn-behind-the-rook behaviour
(D5) is deliberately kept as-is and now documented in a comment at the call site.

**Measurement**: validated with `Run-EloMatch.ps1 -Sprt NonRegression`, per CLAUDE.md's rule that
anything expected to be worth less than ~25 Elo needs an SPRT to be decidable at all — a
fixed-length 500-game batch resolves only ±25 Elo here, so its interval would contain zero either
way. The `NonRegression` preset (`elo0 = -5, elo1 = 0`) asks "did this hurt?", which is the right
question for a correctness fix.

Result: **inconclusive** — 500 games, `+23.66 +/- 25.70` Elo, LLR 0.76 of ±2.94, 204W/170L/126D
(53.40%), LOS 96.51%. The SPRT hit its game cap without crossing a bound. Read this as **no
regression detected**, not as a +23.66 Elo gain: the 95% interval is [-2.04, +49.36] and still
contains zero. A 5 cp static-eval shift was never expected to be resolvable at this sample size,
and deciding it either way would need a far larger budget than a correctness fix justifies. See
`Docs/EloLog.md` for the full row. The `[eval]` regression tests and a clean extended-test run
(including the full tactical tiers) remain the primary evidence.

### Added
- `StratChessTests/EvalTests.cpp`: an enemy knight sharing the rook's file no longer demotes an
  open file (fails on pre-fix HEAD by exactly 5 cp); an enemy pawn on the file still demotes it
  to half-open (guard); an own pawn behind the rook still leaves the file half-open/open (pins
  D5). The knight-on-file and pawn-on-file positions were also added to the #125 color-symmetry
  case list.

## 2026-07-26: Eval Color Symmetry Fix (issue #125)

### Fixed
- `EvalManager::getEvalBoard` (`StratEngine/Eval.h`) mapped a Black piece's square with
  `63 - square`, a 180-degree rotation that mirrors files as well as ranks, instead of the
  intended vertical flip (`square ^ 56`). Invisible for file-symmetric PSTs, but wrong for
  file-asymmetric ones — a prerequisite for future terms like king-side castling/pawn-storm
  bonuses (epic #110) and for #117 (Texel tuning), which needs a symmetric evaluator to fit
  against.
- Queen PST (`StratEngine/defines.h`) had one asymmetric pair (c6 = 4, f6 = 3) that made the
  above defect observable; f6 corrected to 4.

**Net behavioural delta**: because all seven PSTs are file-symmetric once the queen typo is
fixed, a 180-degree rotation and a vertical flip produce identical values for every square —
so the `getEvalBoard` change on its own is exactly score-identical to the previous behaviour.
The entire scoring change is the one corrected table cell, enumerated exhaustively: a **White
queen on f6** and a **Black queen on c3** each gain 1 cp. Every other position is byte-identical.
No ELO match was run: 1 cp on a single PST cell is orders of magnitude below the instrument's
±25 Elo resolution and is directionally unbiased (it applies equally to both colors), so a
500-game batch would cost an hour to return a number indistinguishable from zero. The
color-symmetry tests plus a clean extended-test run are the stronger evidence here (see
`.claude/plans/eval-color-symmetry-and-queen-pst-fix.md`).

### Added
- `StratChessTests/EvalTests.cpp`: direct `getEvalBoard` mirroring cases via a test-local
  `EvalProbe` subclass, plus whole-position color-symmetry cases (`Evaluate(fen) ==
  Evaluate(MirrorFen(fen))`, both evaluators) using a new file-local FEN color-mirror helper.

## 2026-07-26: Validation Scoped to the Diff (issue #124)

### Added
- `Scripts\Get-ChangeTier.ps1` — classifies a diff into `Docs` / `Tooling` / `Build` / `Engine`,
  strictest-wins on mixed diffs. Single source of truth, shared by `Validate-PrePR.ps1` and
  `.github/workflows/build-and-test.yml`. Ships with `-SelfTest` (18 assertions).
- CI `classify` job gating `build-and-test`, plus a `build-and-test-result` summary job so branch
  protection can require one always-present check that passes on a legitimate skip and fails on a
  real failure.

### Changed
- `Scripts\Validate-PrePR.ps1` now scopes itself: `Docs` exits immediately, `Tooling` runs a
  PowerShell syntax parse, `Build`/`Engine` run the existing four gates unchanged. `-Force` runs
  everything; `-BaseRef` overrides the diff base. The detected tier and deciding file are printed.
- `CLAUDE.md` pre-PR checklist step 2 replaced with the tier table — the judgement call is gone,
  the answer is now "just run the script".

### Why
Two real cases: PR #123 (one-line `CLAUDE.md` edit) burned a full ~6 min CI cycle, and PR #133
(SPRT support, a measurement-script change) ran a full build + extended `[slow]` tests + a 10-run
tactical stability suite + self-play. None of those gates can observe a script that is never
compiled and never invoked by the engine.

### Notes
- **Fails closed**: the default rule is `Engine`. There is no "else → cheap" branch — an
  unrecognised path costs time rather than skipping validation. Asserted in `-SelfTest`, including
  a case for a newly-added script under `Scripts/` (classifies `Engine` until deliberately listed).
- **No self-exemption**: `Validate-*.ps1`, `Get-ChangeTier.ps1` and `build.ps1` are `Build` tier.
  If a change to them could take its own shortcut, a classifier bug would be self-concealing —
  disabling validation and then declining to validate the change that disabled it.
- **Pushes to `main` always run the full CI job**, deliberately: that run also warms the
  per-branch `actions/cache` deps cache, so skipping it on docs-only pushes would make the next
  code PR pay a cold-cache build.
- Classification lives in its own CI job because it needs `fetch-depth: 0` to diff; `build-and-test`
  keeps its cheap shallow checkout.

### Files
- `StratChessEvolved/Scripts/Get-ChangeTier.ps1` (new), `Scripts/Validate-PrePR.ps1`,
  `.github/workflows/build-and-test.yml`, `CLAUDE.md`
- Plan: `.claude/plans/retained/validation-change-tiers.md`

---

## 2026-07-26: SPRT Support in Run-EloMatch.ps1 (issue #130)

### Added
- `Scripts\Run-EloMatch.ps1` gains `-Sprt` (`NonRegression` / `Gain` / `Custom`), plus `-Elo0`,
  `-Elo1`, `-Alpha`, `-Beta` and `-SprtModel`. A sequential test stops as soon as the result is
  decisive instead of always playing `-Games` games; `-Games` becomes an upper bound.
- The SPRT verdict (`H0 accepted` / `H1 accepted` / `inconclusive @ N games`) is recorded in the
  `Docs/EloLog.md` row alongside the Elo point estimate, and a new
  "Choosing SPRT vs a fixed batch" section documents when to use which.

### Why
The instrument could not resolve most of what epic #110 asks it to validate. `Docs/EloLog.md`
measures 500 games ≈ **±25 Elo** for this engine, while the remaining eval terms (bishop pair,
connected rooks, castling-done, outposts, queen activity) are each worth roughly 5-20 Elo — inside
the noise floor. The mop-up measurement (`+15.94 ± 27.62`) is the existing demonstration: a result
equally consistent with "+16 Elo", "no change", and "−10 Elo". Prerequisite for #110 Tiers 3-4;
replaces the completed #119 at the head of that epic.

### Notes
- `model=logistic` is pinned so `-Elo0`/`-Elo1` mean literal Elo, the same scale `Docs/EloLog.md`
  reports everywhere. fastchess's own default is `normalized` (nElo) — a different scale on which
  `elo1=10` would silently mean something else.
- The verdict/LLR parse patterns were derived from the actual output of the pinned fastchess 1.8.0
  build, not from documentation: a pattern matching nothing would degrade every run to
  "inconclusive", a failure mode that looks like a result.
- An inconclusive run is recorded as a first-class outcome and flagged in the console — it means
  "smaller than elo1, or out of budget", never "measured zero".
- Validated by exercising all parameter-rejection paths, a real SPRT match that terminated early on
  an H0 acceptance, and a non-SPRT regression run confirming the default path is unchanged.

### Files
- `StratChessEvolved/Scripts/Run-EloMatch.ps1`, `Docs/EloLog.md`, `CLAUDE.md`
- Plan: `.claude/plans/elomatch-sprt-support.md`

---

## 2026-07-26: ELO Match Concurrency Default Raised to 6

### Changed
- `Scripts\Run-EloMatch.ps1`'s `-Concurrency` default raised from 4 to 6 for the current dev
  machine (12 physical cores / 24 logical threads) — sized off physical cores ÷ 2 single-threaded
  engine processes per game, not logical/SMT thread count, to avoid oversubscribing physical
  execution resources (which can introduce timing noise into fixed real-time-control measurements)
  while still meaningfully cutting wall-clock time per match. Documented in `Docs/EloLog.md`'s
  pinned measurement setup table alongside the Machine row it depends on.

## 2026-07-26: ELO Match Resume Support (issue #119)

### Added
- `-ResumeDir`/`-AutosaveInterval` parameters on `Scripts\Run-EloMatch.ps1`, letting an
  interrupted match resume from fastchess's own autosaved checkpoint (`config.json`) instead of
  restarting the full batch — discovered as a prerequisite during #70's validation, where a
  500-game match was killed by a background-task duration cap at 491/500 games after ~60 minutes
- Fixed `Docs/EloLog.md`'s recorded game count to come from fastchess's own final `Games: N`
  summary rather than the (in resume mode, meaningless) `-Games` parameter
- Validated: a real kill-and-resume test (interrupted after 2/20 games, resumed via `-ResumeDir`)
  correctly continued from game 3 with no replay/duplication, finishing at exactly 20/20

## 2026-07-26: Mop-Up Evaluation for Won Pawnless Endgames (issue #70)

### Added
- Mop-up evaluation term in `EvalComplex::Evaluate` giving the engine a gradient toward
  converting decisively-won pawnless endgames (e.g. KQ vs KR), driving the losing king
  toward a corner once material lead clears `MOPUP_MATERIAL_THRESHOLD`; `Tactical -
  QFORK-001` (issue #66 regression test) hidden via Catch2 `[.]` tag pending a broader
  WAC-style tactical suite — see issue #118
- Validated: build clean (Level4/`/WX`, 0 warnings); full extended suite 174/174 passing
  (`Tactical - QFORK-001` intentionally hidden, see above; exe tactical suite now 30/31,
  see `Docs/TestDesign.md`); 1 self-play game to checkmate (move 217), no crash; ELO
  +15.94 ± 27.62 over 491/500 games (partial batch, see `Docs/EloLog.md`)

## 2026-07-23: Lazy SMP Parallel Search (PR #109)

### Added
- Multi-threaded search for `AIPerplex`: `GetMove()` at `threads_ > 1` spawns
  `threads_ - 1` helper `std::jthread`s (`AIPerplex::helper_loop`) that run a plain
  iterative-deepening loop from depth 1, sharing the transposition table with the main
  search thread; main thread's result stays authoritative (helpers never report moves,
  no depth-skip patterns, no voting) — best move propagates through TT timing alone
- `PlayerAiBase::SetThreads(unsigned)` (virtual no-op on legacy AIs); `AIPerplex::threads_`
  clamped to `[1, 32]`; UCI `setoption name Threads value N` (advertised via
  `option name Threads type spin default 1 min 1 max 32`); `game_settings.json` per-player
  `"threads"` key (default 1, unchanged by this PR — flipping it to the measured-best
  value for actual play is a post-merge, user-decided follow-up)
- `nodes_since_check_` moved from `PlayerAiBase` into `ThreadData`, gated to
  `thread_id == 0` for clock checks; helpers rely solely on the existing `IsAborted()`
  relaxed-atomic check (no clock calls off the main thread)
- `tactical stability N [file] [threads]` CLI form (`StratChessEvolved.exe`) — forwards a
  threads arg through `TacticalTestRunner::run_stability_suite` → `run_test_suite` →
  `run_position`; the pre-merge nondeterminism detector for once threads race on a shared
  TT (byte-identical node-count equivalence stops being available past `threads=1`)
- `Scripts\Run-EloMatch.ps1`: `-CandidateOptions`/`-ReferenceOptions` (arbitrary fastchess
  per-engine UCI option tokens, e.g. `option.Threads=4`) and `-ReferenceExe` (point the
  reference side at an explicit exe instead of always rebuilding from a pinned git tag) —
  needed to measure the same binary against itself under different `Threads` settings

### Fixed
- UCI `Threads` option no longer resets on `ucinewgame`: `UciHandler::cmd_ucinewgame()`
  rebuilds `ai_` from scratch via `init_ai()`, which previously left a fresh `AIPerplex`
  defaulted to `threads_ == 1` — silently discarding any prior `setoption name Threads
  value N` under standard UCI usage (`setoption` once at session start, `ucinewgame` before
  every game), making `Threads` effectively non-functional. Cost real time during this PR's
  own NPS measurement (below) before a probe comparing total nodes at threads=1 vs threads=4
  under a fixed `movetime` caught it. Fixed via `UciHandler::configured_threads_`, set by
  `cmd_setoption()` and reapplied by `init_ai()` on every call (initial `run()` startup and
  every `ucinewgame`); regression-tested in `UCITests.cpp` (`[uci][smp]`).

### Three-gate validation
- **Gate 1 (inert at threads=1)**: byte-identical node/move/score/depth sequence vs the
  pre-SMP baseline — the single-threaded path never touches any thread machinery
- **Gate 2 (stable at threads=4)**: `tactical stability 20 tactical_test_cases.json 4` —
  20/20 runs, 31/31 positions each run, 0 failing runs, 0 flipped positions;
  `Validate-PrePR.ps1` full pass (extended Catch2 tiers, deep perft 640/640, AIAgent
  self-play unaffected — legacy AIs stay single-threaded)
- **Gate 3 (measured gain)**: `Run-EloMatch.ps1`, same binary, `option.Threads=4` vs
  `option.Threads=1`, 500 games @ 10+0.1: **Elo +128.55 ± 28.36, LOS 100.00%**
  (286W/109L/105D, 67.70%) — comfortably clears the positive-score/LOS>95% merge bar.
  Recorded in `Docs/EloLog.md`'s history table.

### NPS scaling (31-position tactical suite, fixed depth 8, driven directly over UCI)

| Threads | Total nodes | Total time (ms) | Aggregate NPS | Scaling vs 1T |
|---|---|---|---|---|
| 1 | 1,534,954 | 1,281 | 1,198,247 | 1.00x |
| 2 | 2,702,646 | 1,122 | 2,408,775 | 2.01x |
| 4 | 5,224,431 | 1,186 | 4,405,085 | 3.68x |
| 8 | 8,901,291 | 1,283 | 6,937,873 | 5.79x |

Depth 8 finishes fast per position (25–105 ms at threads=1), and `go depth N` is
depth-limited rather than time-limited, so total wall time stays roughly flat across
thread counts while combined node throughput scales — more threads do more work in the
same wall time rather than finishing sooner. That is a real but secondary signal; Gate 3's
ELO match is what actually measures the production benefit (better move quality per unit
of *game clock* time). Sub-linear scaling past 2 threads matches Lazy SMP expectations
(shared-TT search overlap between helpers, diminishing marginal value per added thread,
plus physical core count capping it).

Plan: `.claude/plans/lazy-smp.md`. `Docs/TestDesign.md` documents the `tactical stability`
threads arg.

### Follow-ups (deferred; not filed as GitHub issues yet — pending triage)
- **Lockless TT (Hyatt XOR)**: replace the TT's per-bucket `shared_mutex` with
  self-validating atomic entries; own PR, gated on measured NPS scaling + a
  non-regression ELO match. v1 deliberately keeps per-bucket locks — already thread-safe,
  and the pre-SMP single-threaded search already paid the lock cost, so it's a
  zero-regression starting point
- **Persistent thread pool**: current design is spawn-per-search (`GetMove()` spawns
  `threads_ - 1` helper `std::jthread`s and joins them before returning); only worth
  revisiting if profiling ever shows thread-spawn cost mattering against seconds-per-move
  search budgets
- **`game_settings.json` `"threads"` flip**: post-merge, user-decided — flip both
  players' `"threads"` from 1 to the measured-best value (4, per this measurement) to
  actually play with Lazy SMP enabled

## 2026-07-04: Roadmap → GitHub Issues migration (PR #105)

### Changed
- Active backlog (all open Roadmap items) migrated to GitHub Issues under a new label
  taxonomy: `category:*` (search/eval/test/elo/infra/refactor/build-tooling),
  `priority:*` (critical/high/medium/longterm), `status:incoming` (new idea, awaiting a
  triage sweep), `type:epic`, `low-hanging-fruit`
- Native GitHub sub-issues used for the Build System Modernization epic (#81 → #82-84,
  #92); native "Blocked by" links used for real dependencies (#83, #84, #92 blocked by
  #82)
- `Docs/Roadmap.md` gutted to principles + this changelog; nothing lost — the two items
  that lived in now-deleted sections (Near-Term Sequence outcome, GetMove SearchLimits
  refactor) were promoted to changelog entries first

## 2026-07-04: GetMove SearchLimits Refactor (PR #80)

### Changed
- Every `GetMove()` call now takes an explicit `const SearchLimits&`
  (`StratEngine/SearchLimits.h`: clock/movetime/depth/infinite), resolved via a pure
  `Engine::resolve_limits()` function; `PlayerAiBase::ApplyLimits()` replaces
  `StartTimer()` + the `clock_info_set_` flag dance
- `SetClockInfo()` deleted entirely; `UCIHandler::cmd_go` and `Game::SetPlayerParams`
  both build a `SearchLimits` and pass it per call instead of pre-configuring AI state —
  removes the pre-call setter-ordering contract a Lazy SMP helper thread could otherwise
  violate
- `game_settings.json` migrated to a `"search_limits"` block; legacy
  `max_depth`/`time_limit` keys still work via a fallback with a one-time deprecation
  warning
- Delta from the original roadmap sketch (a `GameInfo`-field `TimeControl` struct):
  rejected because `GameInfo` is copied into `info_seq` at every search ply

### Fixed
- `search-reviewer` caught a real gap in the legacy-config fallback (a `max_depth`-only
  config would have silently gotten an unbounded 1-hour search instead of the old 15s
  cap) — fixed before merge

Validated: byte-identical fixed-depth self-play node counts vs. pre-refactor baseline,
AIAgent self-play regression (base classes changed), full `Validate-PrePR.ps1` gate, UCI
smoke tests across all `go` modes. Plan: `.claude/plans/getmove-searchlimits-refactor.md`.
**Unblocks**: Lazy SMP — no remaining refactoring blockers.

## 2026-07-03: ELO Baseline Measurement (PR #75)

### Added
- `Scripts\Run-EloMatch.ps1`: one-command differential strength measurement — candidate
  build vs. pinned reference (`elo-reference-v1` tag), fastchess v1.8.0, 250 committed
  openings (color-swapped pairs), 10+0.1 TC, adjudication, per-engine working dirs;
  auto-rebuilds the cached reference exe from its tag via a temp worktree on cache miss;
  appends every result to `Docs/EloLog.md`

### Fixed
- Games longer than `MAX_PLY` (256) plies overflowed the ply-indexed history arrays
  during UCI `position` replay (Release access violation) — found on first contact with
  a real match runner. `cmd_position` reset the undo cursor only after the whole replay
  loop; fixed by per-move `ResetSearchDepth()` (matching `Game.cpp`); issue #53
  follow-up; 300-ply regression test via new `UciHandlerTestFixture` (`[uci]`)

Sanity baseline: identical builds (SHA256-verified) pooled −1.4 ELO over 2×500 games — no
instrument bias; measured per-batch noise ±25 ELO at this draw ratio. Plan:
`.claude/plans/retained/elo-baseline-measurement.md`; full setup/interpretation: `Docs/EloLog.md`.

## 2026-07-03: Extract ThreadData Structure (PR #74)

### Changed
- All per-search mutable state used by `AIPerplex` now lives in a single `ThreadData`
  struct (`StratEngine/ThreadData.h`): thread-local `Board` copy, node counter,
  `PVTable`, `GameInfo` sequence, killers, history, null-move flags — plus the
  maintenance methods that operate on them
- `ThreadData&` passed explicitly as the **first** parameter through the whole search
  call chain (`iterative_deepening` → `search_with_aspiration` → `pvs` → `quiescence`
  and helpers); `TranspositionTable` stays a separate explicit parameter (shared across
  threads under Lazy SMP)
- The search runs entirely on `td.board`; the only remaining side effect on the real
  board — root game state — is propagated back explicitly after the search returns
- `PlayerAiBase::StopTimerAndAdjustVars(size_t node_count)` takes the node count
  explicitly; legacy AIs (`AIBasic`/`AIAgent`/`ABIterative`) pass `m_SearchCount`

Validated: byte-identical move/score/depth/nodes sequence across a full 137-move
fixed-depth self-play game vs. pre-refactor baseline; deep perft 640/640; all Catch2
tiers + exe tactical suite 31/31. Plan: `.claude/plans/extract-threaddata-structure.md`.
**Unblocks**: Lazy SMP, and the "with ThreadData extraction" C++23 slice (`std::mdspan`).

## 2026-07-02: Near-Term Sequence before Lazy SMP (PR #71, #72)

### Changed
- Ordering agreed after the issue #66 post-mortem (PR #71): (1) tactical suite
  expansion; (2) Extract ThreadData Structure; (3) ELO baseline + deferred-suite scope
  revisit before Lazy SMP
- Step 1 implemented same day (PR #72): WAC mate-in-2/3/4 + non-mate tactical wins,
  8 → 31 gated positions, 100%-mate-category pass policy
- **Stability mode** (`tactical stability N`) adopted as the pre-SMP correctness
  artifact — runs the gated suite N consecutive times, fails on any per-run gate failure
  or any position flipping pass/fail between runs; gated at N=10 in
  `Validate-PrePR.ps1` Step 3. Chosen because once Lazy SMP threads race on a shared TT,
  byte-identical node-count equivalence stops being available, so a flakiness detector
  was needed before that point
- BT2630/ECM-GCP tactical suite additions deferred until deeper search (SEE/futility
  pruning); endgame tablebase positions scheduled alongside future eval progress work

## 2026-07-02: NMP Single-Piece Zugzwang Guard (PR #69, issue #66)

### Fixed
- QFORK-001 (`8/8/8/3r4/4k3/8/8/3QK3 w`, KQ vs KR) regressed to 7/8 on the exe tactical
  suite when null-move pruning landed: the zugzwang guard only refused NMP for a side
  with *zero* non-pawn material, so a lone-rook side could "pass," hiding the
  domination/zugzwang rook win. `should_try_null_move()` now requires ≥ 2 non-pawn
  pieces for the side to move
- Verification gap closed: the exe tactical suite (never run by any automated gate — how
  the 7/8 went unnoticed) now runs in `Validate-PrePR.ps1` Step 3; QFORK-001 mirrored as
  a Catch2 `[tactical]` case

Plan: `.claude/plans/nmp-single-piece-zugzwang-guard.md`.

## 2026-07-02: De-Singleton Board (PR #67)

### Changed
- `Board::Instance()` singleton accessor removed entirely; `Board` is now an ordinary
  constructible, copyable value type
- `MoveGenerator` and `EvalManager::Evaluate` take an explicit `const Board&` parameter
  instead of reaching for the singleton
- `PlayerBase::Create()` and every player constructor take `Board&` by injection
- `Game` and `UciHandler` each own their own `Board board_` member; `Config`'s FEN/board-
  setup methods take an explicit `Board&`
- All Catch2 test files construct their own local `Board` — no more shared global board
  state between `TEST_CASE`s; three dead legacy test headers retired
- `zobrist::initialize()` changed to a thread-safe run-once magic static, so two boards
  built from the same FEN are guaranteed to hash identically
- `GetBitBoards()` changed to a `const` accessor returning `std::span<const BITBOARD>`

Validated: perft 640/640 with identical node counts at every phase; self-play byte-
identical vs. pre-refactor baseline through both `PlayerAI`/`PlayerBase` hierarchies.
Plan: `.claude/plans/de-singleton-board.md` (7 phases). **Unblocks**: Extract ThreadData
Structure, and the "with De-Singleton Board" C++23 item (`std::expected`).

## 2026-06-20: Decouple `Board::currentPly_` from Game Length (PR #57, issue #53)

### Fixed
- `currentPly_` indexes four fixed `MAX_PLY=256` ply-history arrays but was never reset
  after a permanently-committed move, so it grew with total game length while search
  recursion added depth on top — overflowed the arrays after ~250 real moves (self-play
  access violation around move 247-249)
- `Board::ResetSearchDepth()` added, called after every permanent move commit, so
  `currentPly_` only ever spans in-flight search recursion depth, never game length
- `assert(currentPly_ < MAX_PLY)` guard added in `DoMove`/`UndoMove` as defense in depth

## 2026-06-20: Null-Move Pruning (PR #55)

### Added
- `tuning_.null_move_enabled` defaults to `true`; guard helper `should_try_null_move()`
  centralises every condition: zugzwang (no non-pawn material), mate-score
  contamination, consecutive-null, PV/in-check, min-depth

### Fixed
- `Board::DoNullMove()` wasn't forfeiting en-passant rights (zobrist/EP desync)
- `PlayerAiBase::m_infoSeq` wasn't sized for null-move plies (out-of-bounds crash the
  first time NMP recursed in a real self-play game, not caught by unit tests alone)

Plan: `.claude/plans/null-move-pruning.md`.

## 2026-03-14: UCI Protocol (PR #42)

### Added
- `UCIHandler` class: synchronous command loop with search on `std::thread`. Commands:
  `uci`, `isready`, `ucinewgame`, `position` (startpos/fen/moves), `go`, `stop`, `quit`.
  Time control: `movetime`, `wtime`/`btime`/`winc`/`binc`/`movestogo`, `depth`,
  `infinite`. `AIPerplex::GetLastResult()` exposes `SearchResult` for the post-search
  `info` line. `UCIHandler` moved to `StratEngine/` per `CLAUDE.md` structure.
- 8 `parse_go` `[uci]` test cases (324 total assertions, all pass)

### Fixed
- `movetime 5000` was completing in 11s+ instead of ~5.3s — three root causes: hard
  limit was 3× soft (reduced to 1.5×, so opening moves no longer consume the full hard
  budget); no fast-exit path on timeout (`IsAborted()` latch + check added to `pvs()`
  and `quiescence()`, collapsing the stack in O(depth) instead of O(tree_size)); the
  "move changed" soft-limit extension had no cap (new `extra_depth_used` flag limits it
  to exactly one extra depth per search)
- `std::cout` fallback removed from `StopTimerAndAdjustVars()`; `SetVerboseLogging(true)`
  removed from the `AIPerplex` constructor (verbose logging is now opt-in per call site)

Validated: pipe-based functional smoke test; `go movetime 5000` completes in ~5.3s;
tested in CuteChess GUI (human vs. engine and engine vs. engine).

## 2026-03-12: Time Management: Clock-Aware Soft/Hard Limits (PR #41)

### Added
- `Engine::compute_budget(remaining, increment, moves_to_go)` free function in
  `TimeUtils.h/cpp` — pure math, independently testable; formula:
  `soft = usable/horizon + inc*80%`, `hard = min(soft*3, usable/2)`
- `TimeManager` gains a two-arg `start(soft, hard)` overload +
  `should_stop_iteration()` (soft-limit gate); one-arg `start(allocated)` delegates
  unchanged for backward compatibility
- `PlayerAiBase::SetClockInfo()`: computes the budget and arms the timer;
  `clock_info_set_` flag prevents `StartTimer()` from overwriting clock-aware budgets
  (this method and flag were later superseded and deleted by the GetMove SearchLimits
  refactor, 2026-07-04)
- Node-based time polling in `pvs()` every 1,024 nodes (amortises `chrono::now()`
  overhead on deep searches)
- `[time_mgr]` test tag: 10 assertions (6 formula, 4 timing)

Plan: `.claude/plans/time-management-clock-aware.md`.

## 2026-03-10: Late Move Reductions + Move Sorting Extraction (PR #38)

### Added
- **Late Move Reductions**: sqrt formula
  `R = min(max(1, sqrt(depth-1) * sqrt(si-1)), depth-1)`, applied to quiet/non-killer/
  non-evasion/non-PV-node moves (si≥3, depth≥3); 2-step re-search. Kill-switch
  `tuning_.lmr_enabled`. Observed depth 13-15 vs 8-9 (without LMR) in the same
  15-second budget; ~31M vs ~36M nodes/move. 10 `[search]` test cases via
  `AIPerlexTestFixture`. Plan: `.claude/plans/lmr-and-search-tests.md`.

### Changed
- **Move Sorting**: inline move scoring loop extracted from `pvs()` into
  `MoveSorter::ScoreMoves()` static method; precondition asserts + `isKiller1`
  short-circuit for fast killer detection. 5 `[sort]` test cases, 14 assertions.
  Plan: `.claude/plans/move-scoring-extraction-and-sort-tests.md`.

## 2026-03-08: spdlog Level Gate + outLegalMoves Removal (PR #34)

### Changed
- 3-line per-call logging boilerplate in `AIPerplex` replaced with a spdlog level gate
  (`s_logger->set_level(...)`)
- Global `outLegalMoves` stream removed; board/root-move diagnostics now flow through
  the default spdlog logger at `debug` level
- `Board::test_bitboards` signature simplified

Plan: `.claude/plans/logging-spdlog-gate-and-outlegalmoves-removal.md`.

## 2026-03-07: Aspiration Windows, C++20 Adoption, PCH Expansion, SearchTuning exposure (PR #29, #30, #31, #32)

### Added
- **Aspiration Windows in Iterative Deepening** (PR #30): narrow alpha/beta window
  around the previous depth's score, gradual widening (25cp → 75cp → full) on
  fail-high/fail-low. Kill-switch `tuning_.aspiration_enabled`;
  `search_with_aspiration()` extracted into its own method.
- **Expose SearchTuning via game_settings.json** (PR #31): all 8
  `AIPerplex::SearchTuning` parameters (including the `barelySearched`/
  `probablyIncomplete`/`pvTooShort` thresholds) exposed as a `search_tuning` JSON
  block, parsed into `Config::SearchTuningConfig`; absent block leaves AIPerplex
  defaults untouched. Also consolidated `m_MaxDepth`/`max_depth_` into a single
  canonical depth field across all AI types, and added a `time_limit` JSON key.

### Changed
- **C++20 Adoption — `<bit>` and `<format>`** (PR #32): `std::countr_zero` replaces
  `_tzcnt_u64` `#ifdef` in `Board::GetFirstPiece`; `std::format` replaces
  `std::stringstream` in `Move::Output()`. C++23 upgrade path documented in
  `.claude/plans/not-started/cpp23-upgrade.md`.
- **Expand PCH Coverage in StdAfx.h** (PR #29): 9 STL headers added; redundant per-TU
  includes removed from 7 source files. Zero warnings enforced (`/WX`).

## 2026-03-04: Introduce MoveFormatter (PR #26)

### Added
- Stateless class centralizing move presentation in
  `StratEngine/MoveFormatter.h/cpp`: `ToShort` (pseudo-LAN + `+` check annotation),
  `ToVerbose` (verbose English), `ToUCI` (wire format), `FromUCI` (parse from board
  pre-`DoMove` state)
- Fixed gaps: verbose line restored; `+` now in `gamelist.txt`; fragile `\n`-surgery in
  `PrintBoardAndMove` removed; promotion-captures get a suffix in perft divide output
- 65 assertions, 6 test cases (`[formatter]`)

`Move::Output()`/`Move::Output(ePiece)` kept as-is (callers migrated separately — see
the "Migrate Move::Output() callers" issue). `ToSAN` omitted, deferred until PGN export
is needed. Plan: `.claude/plans/move-formatter.md`.

## 2026-03-03: Move class → 16-bit layout, Phases 3-4 (PR #24)

### Changed
- **Phase 3**: Removed `MovPiece` field — `Board::GetEffectiveMovPiece()` added;
  `MoveFactory` drops the movPiece param; `MoveHelper`/`GameState`/`Sort` thread it
  explicitly instead; a Zobrist hash corruption bug in `UndoMove` fixed along the way
- **Phase 4**: Removed `Content` (captured-piece) field — `sizeof(Move) == 2` enforced
  via `static_assert`; 4 `PROMOTION_*_CAPTURE` MoveType variants added (capture bit 2 +
  promotion bit 3); `Board::GetCapturedPiece()` public API added; `MoveFactory` drops
  the captured param; `Move::Value`/`MoveHelper::IsValid`/`IsPieceCapturedAt` gain an
  explicit `content` param; `IsCapture`/`IsPromote` simplified to pure flag-bit tests

`BoardTests.cpp` added (6 `[board]` test cases); all 47 tests pass.

## 2026-03-01: Phase 0 Test Coverage (PR #18)

### Added
- `[tt]` — TranspositionTable unit tests (store/probe, mate normalization, replacement,
  counters)
- `[eval]` — Evaluation position tests (symmetry, material advantage, doubled pawns,
  rook bonus)
- `[tactical]` — Fast search regression tests (mate-in-1, hanging piece capture via
  AIPerplex depth 4)
- `STRAT_ENABLE_TEST_ACCESS` friend stub added to `AIPerplex.h` for future Phase 1
  search tests

## 2026-03-01: Restrict Board Piece-Setup API to Private (PR #21, commit 8bef567)

### Changed
- `ClearBoard`, `SetInitialColor`, and `AddPieceToBoard` moved to `private:` — no longer
  called from test code after PR #20; `SetupFromFEN` is the sole public board-setup API

## 2026-02-28: Move class Phases 1-2 + Catch2 v3 migration (PR #12, #16)

### Changed
- **Move class → 16-bit layout, Phases 1-2** (PR #12): removed `Move::IsCheck` field
  (Phase 1); removed `[from|to]IsNoSquare` fields (Phase 2)
- **Migrate to Catch2 v3** (PR #16): 2-file amalgamated drop-in, no pre-build step
  required; test project `StratChessTests/StratChessTests.vcxproj` rebuilt from empty
  placeholder; tests migrated: `RepetitionTests.cpp` (TC1-TC7, TC9), `MoveFieldTests.cpp`,
  `PerftTests.cpp`; retired `TestFramework.h`, `Unittests.h`, `Perft_unittests.h`; tags
  `[repetition]`, `[moves]`, `[perft]`

## 2026-02-27: Delta Pruning in Quiescence (PR #11)

### Added
- `tuning_.delta_pruning_margin = 200` added to `SearchTuning`; guard skips captures
  where `stand_pat + piece_value + margin < alpha` (not in check, not promotion)

Consistently deeper search — mate at depth 14 observed where it wasn't reached before.

## 2026-02-25: Archive Broken Algorithms (PR #9)

### Removed
- `ABIterTrans.cpp/h` and `AITrans.cpp/h` moved to `StratEngine/Archived/`,
  `Archived/README.md` explains historical context, both removed from the build

## 2026-02-22: Threefold / Twofold Repetition Correctness

### Fixed
- `push_position()` now called after `ChangePlayer()` in both `DoMove()` branches
- `is_repetition()` loop start corrected (parity fix)
- Twofold-in-search branch was unreachable; fixed dead condition
- Castling rights and en-passant square changes now included in Zobrist hash;
  `zobrist_hash_` widened from `unsigned int` to `uint64_t`

## 2026-02-20: Killer Moves + History Heuristic (PR #6)

### Added
- Fully implemented in `AIPerplex`: `killers_[MAX_PLY][MAX_KILLERS]`,
  `history_[2][64][64]`; methods `clear_killers`, `store_killer`, `clear_history`,
  `age_history`, `update_history`
- Killers cleared at search start; history aged each iteration (halved to prevent
  overflow); scoring integrated inline in `pvs()` (relocation to `MoveSorter` handled
  separately, see 2026-03-10)

## 2026-02-19: Perft Testing Framework (commit 0798a951)

### Added
- `StratEngine/Tests/Perft.h/cpp` + `PerftRunner.cpp`; `Tests/perft_test_cases.json`
  (128 positions, depth 1-6); integrated into main binary
  (`StratChessEvolved.exe perft test`)
- Surfaced design issues around `GameInfo` state (en-passant, etc.) that had been
  stored in `Game` rather than `Board`; one `MoveGenerator` defect found and fixed
- All 128 test cases passing at every depth where sensible; ~21M NPS in Release

Direct commit, predates PR-based workflow (before PR #1) — not part of any pull request.

## 2026-02-11: Search Algorithm Fixes + iterative_deepening Refactor

### Fixed
- Iterative deepening timeout move selection bug
- Score=0 acceptance on interrupted searches
- PV table/move mismatch issue
- Mate emergency infinite loop
- Mate-found not stopping iteration
- False-positive score-swing rejections (Case 5b)

### Changed
- Extracted helper methods: `assess_iteration_quality`, `should_stop_early`,
  `handle_empty_move_emergency`
- Introduced `SearchResult` struct for a clean interface
- Added `SearchTuning` struct for runtime parameters
- Improved log levels (debug/info/critical)

## Undated

These entries have no PR reference in the original Roadmap.md text and couldn't be
matched to a specific PR with confidence via title/content search. Believed to fall
roughly within the Feb–March 2026 window based on their original position in the
document, but treat the ordering here as unverified.

### Changed
- **TranspositionTable Thread-Safety**: per-bucket `shared_mutex` locks (probes
  `shared_lock`, stores `unique_lock`); global `shared_mutex` for resize/clear; TT only
  cleared on new game.
- **GameInfo History in Board**: history arrays moved from Player into `Board`;
  prerequisite for De-Singleton Board.
- **Move sorting: stack-allocated sort buffer**: `pvs()` uses a stack `std::array`
  instead of heap allocation per call.

### Removed
- **Remove Dead Code**: commented-out old `Search()` method body removed from
  `AIPerplex.cpp`.

### Fixed
- **Fix `zobrist::initialize()` Never Called**: now called in the `Board` constructor;
  all castling/en-passant/side-to-move Zobrist keys initialised before any `Board`
  method runs.
