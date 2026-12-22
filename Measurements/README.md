# Measurements

Every strength measurement this project has taken, plus a few diagnostic ledgers (no `Verdict`). These are **data files, not documentation** —
append-only records, mostly written by a script. How to *choose and run* an instrument is the
`measure-strength` skill; how to *record what came back* is this file.

| Ledger | Instrument | What one row says |
|---|---|---|
| [`ci-calibration.md`](ci-calibration.md) | `strength.yml`, GCC 15 on `ubuntu-26.04` | how the harness behaves — nothing about the engine |
| [`ci-per-change.md`](ci-per-change.md) | same | what one change was worth against the commit it forked from |
| [`ci-anchor.md`](ci-anchor.md) | same | cumulative strength against a fixed tag |
| [`local.md`](local.md) | `Run-EloMatch.ps1`, clang-cl on Windows | mixed — each row names its own reference |
| [`move-quality-tier1.md`](move-quality-tier1.md) | `analyze_move_quality.py` over lab PGNs | where one run's own judgement moved — by phase, piece, clock and material class |
| [`move-quality-tier2.md`](move-quality-tier2.md) | `analyze_external_quality.py`, Stockfish oracle | the same rows re-judged from outside, which is the only view of what the engine cannot see |
| [`lab-depth.md`](lab-depth.md) | `compare_lab_depth.py` over lab PGNs | how deep each side of one lab run searched, and the paired candidate - reference depth delta |
| [`uci-elo-calibration.md`](uci-elo-calibration.md) | `Run-UciEloCalibration.ps1` + `fit_uci_elo_calibration.py`, clang-cl vs Stockfish 19 | what each `UCI_LimitStrength` level scores against weakened SF19; the anchors of `StrengthLimit.cpp`'s table, no `Verdict` |
| [`absolute-strength.md`](absolute-strength.md) | `Run-UciEloCalibration.ps1 -FullStrength` + `fit_full_strength.py`, clang-cl vs Stockfish 19 | where the unlimited engine sits on SF19's `UCI_Elo` scale; no `Verdict` |
| [`build-cache.md`](build-cache.md) | `build.ps1` through the pinned sccache, clang-cl on Windows | what the compiler cache saves one build scenario; no `Verdict` |
| [`profile-screen.md`](profile-screen.md) | `Compare-SearchProfile.ps1` under neutral tie-break seeds | the noise band a profile-screen delta must clear; a table per calibration, no `Verdict` |

**A row is only ever read against other rows in its own ledger.** Different instruments and
different references are not on a common scale, which is why these are separate files rather than
separate sections of one.

## Recording a row

Each ledger is a narrow table plus a `Row detail` section beneath it, in the same order. The table
carries the mechanical facts; the prose section carries what a reader could not reconstruct from
them.

For new experiments, use existing issue/design notes to record the question, role (diagnostic,
screen or confirmation), stopping rule and agreed budget **before dispatch**. The row's issue number
leads to that declaration. Retain every tried arm, including weak or inconclusive ones, with its
options and run reference. Mark invalid/cancelled attempts as discarded with a reason. A fresh
confirmation names the screen that selected it and its opening range. Use the existing ledger
appropriate to the instrument/reference; no separate decision-record template is needed.

**A CI lab row takes this form.** The issue and the commit stay in the row and the detail's title, as
the keys that find the run, PR and design again.

```
| <date> | <sha>, <change in one clause> (#<issue>; run `<id>`[, shard N replayed]) | <reference> | <games> | <TC> | **<Elo> +/- <err>** | <verdict>; <what happens to the default> |

### <date> -- <sha>, <change> (#<issue>) (<games> games)

Ptnml [a, b, c, d, e]. [bench +0.58%, when the change adds per-node work.]
<At most 3 sentences, only for what applies below.>
```

Those sentences are for something specific the run did not test or separate, an arm tried, dropped or
superseded, a non-default setting (threads, concurrency, offset), a null result where nothing proves
the option applied, or anything unusual with its evidence.

**Never write what a pooled figure already implies:** no time loss, illegal move or disconnect; PV
warnings; shard agreement; score; default settings; the comparison link; "Threads=1 at 10+0.1 only";
the rule the verdict already gives. Before adding a recurring phrase here, ask whether a reader would
act differently without it. Older rows stay as they are.

**The two move-quality ledgers are the exception to the shape and to the vocabulary.** A strength
row is one number with an interval; a move-quality run is a wide profile — blunder rates by phase
and by piece, observed score by reported band — so those two files carry a table per run rather
than a row per run, and they carry **no `Verdict`**: a profile is a diagnosis, not a decision about
shipping. Everything else here still binds, the `Row detail` obligation most of all, and so does the
rule above it — a Tier 1 profile is never read against a Tier 2 profile *of a different run*, whose
corpus and judge both differ. The one licensed cross-tier comparison is the `self` columns inside a
Tier 2 table, which score exactly the rows the oracle judged. Their instrument is
[`../Docs/MoveQuality.md`](../Docs/MoveQuality.md).

**Verdict is a closed vocabulary.** Anything else means the row has not been classified:

| Verdict | Means |
|---|---|
| `gain` | an interval excluding zero on the positive side, or an accepted H1 on a `Gain`/`Custom` SPRT; the lab's SPRT writes it `gain (SPRT H1 [0, 3])` |
| `no gain (SPRT H0 [0, 3])` | an accepted H0 on the lab's SPRT; the sign stays unresolved |
| `non-regression` | an accepted H1 on a `NonRegression` SPRT, or an interval tight enough to bound any regression |
| `regression` | an interval excluding zero on the negative side |
| `inconclusive @ N` | the run hit its N-game cap without crossing a bound |
| `calibration` | an intentional harness check (null or known-sign control), not a candidate-strength claim; same source with different options can instead be a strength comparison |
| `smoke` | too few games to resolve anything; run to prove the plumbing works |
| `discarded` | see the discard rules below |

**A cap-stopped SPRT is not a measurement.** It is `inconclusive @ N`, whatever the point estimate
looks like. An SPRT that *did* cross a bound gives a decision, not a size: quote it as "worth more
than `elo1`", never as its point estimate, which carries optional-stopping inflation. Only a fixed
batch gives a size.

**A lab `sprt` run is recorded by what it played:**

- **Games** is the games played at the stop: 6660, 13284 or 19944 after waves 1–3.
- **Elo** is the pooled figure at the stop, marked `(at stop)`: `**+9.52 +/- 4.27** (at stop)`. It
  is the only figure the run has, and it reads high near the bounds: the simulation put a true +3
  stopped early at about +6.
- **Verdict** is `gain (SPRT H1 [0, 3])` or `no gain (SPRT H0 [0, 3])`, never "more than +3" or "less
  than +3": at these error rates an H1 can happen at a true +3 or below.
- **A crossing at wave 4** played every planned game, so it takes the SPRT verdict without `(at stop)`.
- **No crossing by the cap** gives the interval verdicts from the full batch, as a fixed run does.
  This is not the local rule, where a cap-stopped SPRT is `inconclusive @ N`: the owner set
  `Elo − err > 0` as the lab's fallback.

A magnitude that matters, such as an anchor step or a choice between two candidates, needs a
fixed-size run.

**Discard the batch, not the game**, on any time loss, illegal move played, disconnect or stall. On
a shared runner a time loss most likely means the box was oversubscribed, which invalidates
everything the batch measured. An illegal *PV* warning (#310) is a reporting defect fastchess plays
through and is not grounds to discard.

**Label the reference from what actually played.** `Run-EloMatch.ps1` names the reference side from
`-ReferenceTag` regardless of `-ReferenceExe` (#309), which silently inverts the distinction these
ledgers depend on — an anchor row measures cumulative standing, a merge-base row measures one
change. Pass `-ReferenceTag` naming the commit whose binary is really on the other side. For a lab
row, copy both revisions from the pool's `Revisions:` line, which `pool_pentanomial.py` reads from
the match logs' `candidate-<sha>` / `reference-<sha>`, never from the branch: a branch that moved
after dispatch gives the wrong one (#809's screen).

**Never compare across ledgers.** A Linux-lab row and a local clang-cl row differ in compiler,
machine and book at once. Same trap as the MSVC rule, different axis.

**When shard agreement matters, count it by score, not by buckets.** A lab shard favours the candidate
when its points -- `n1 + 2*n2 + 3*n3 + 4*n4` out of `4 x pairs` -- exceed the neutral half. Comparing
losing pairs against winning ones (`n0 + n1` against `n3 + n4`) weights a 2-0 pair the same as a
1.5-0.5 one, so the bucket count reads high. The lab summary prints this count.

**The detail section is for what the table cannot hold** — why a figure
supersedes an earlier one, what a run does *not* settle, a hand-correction and its evidence. It is
not for restating the verdict. If a sentence would still be true with the numbers deleted, it is
padding: `INCONCLUSIVE` already says the run settled nothing, and `10.43 +/- 18.33` already says the
point estimate is not a measured gain.

**Node counts and nps quoted in rows before 2026-08-16 are main-tree only.** Until #312 the engine
counted `pvs()` nodes and never `quiescence()` nodes, so any earlier figure excludes every move
searched inside quiescence — 12.1% of the true total on the bench suite at the time of the fix,
understating nps by 13.8%. An nps figure is therefore not comparable across that boundary, and a
change moving work between the two trees could show an nps collapse with no real slowdown, or the
reverse. **Wall clock was never affected** and is the figure to trust in an older row. Where a row
quotes a "derived" time-to-depth, it was computed as `nodes / nps` from two different runs and is
unreliable.

## The setup

### Pinned components

Changing any of these starts a new setup record.

| Component | Value |
|---|---|
| Match runner | fastchess **v1.8.2-alpha** (`fastchess alpha 1.8.2`, windows-x86-64), from https://github.com/Disservin/fastchess/releases/tag/v1.8.2-alpha |
| Runner location | `<repos>\StratChessSupport\EngineTesting\fastchess.exe`, beside the main checkout |
| Opening book | Resolved by `Run-EloMatch.ps1`: `-Book <path>` if given, else `StratChessSupport\EngineTesting\openings-large.pgn\|.epd` if present, else the committed `Tests/openings/openings-250.pgn` — first 250 games of `8moves_v3.pgn` (official-stockfish/books), sequential order, each pair color-swapped (`-repeat`). **250 openings = 500 distinct games**, so a 500-game batch exhausts that book exactly |
| Reference build | git tag **`elo-reference-v2`** (`df9245f`, 2026-08-03). Cached as `StratChessSupport\EngineTesting\StratChess-elo-reference-v2.exe`; rebuilt from the tag automatically on cache miss |
| Time control | 10 s + 0.1 s increment |
| Adjudication | draw: movenumber=40 movecount=8 score=10; resign: movecount=4 score=800 |
| Machine | Windows 11 Pro x64 (theEscape2207 dev machine) — results are machine-relative; re-establish the sanity row when measuring on different hardware |
| Concurrency | 6 concurrent games (`-Concurrency`) — sized off physical cores (12) ÷ 2 single-threaded engine processes per game, not the 24 logical/SMT threads; re-tune alongside the Machine row |

**The local instrument has been calibrated.** Identical builds (candidate byte-identical to the
reference, SHA256-verified) over 2×500 games pooled to **−1.4 Elo** (378W/382L/240D, 49.80%): zero
measurable bias. The two batches individually hit opposite ±2σ edges, which is what calibrates the
per-batch noise. That run used `elo-reference-v1`, but it measures the *instrument* rather than the
anchor, so it carries over to v2 unchanged. The Linux instrument's own calibration is
[`ci-calibration.md`](ci-calibration.md).

**The Linux instrument changed toolchain with #476:** a run uses the `strength.yml` of the branch
it was dispatched on, so a branch forked before that change merged still builds with GCC 13 on
`ubuntu-24.04`, and one forked after with GCC 15 on `ubuntu-26.04`. The run summary's
`Toolchain` line names which. Both sides of a row are always built by one toolchain, so each row
stays sound on its own. A compiler shifts the two sides' speed by different amounts, though, so a
`ci-anchor.md` row is not read against one built by the other toolchain without saying so.

**Moving the match runner forward** is gated on the new binary's output rather than on its
changelog, because every automated use of fastchess is text-scraping that output. The procedure and
its traps: [`../Docs/MatchRunnerUpgrade.md`](../Docs/MatchRunnerUpgrade.md).

### The two anchors

There are two pinned references, and picking the wrong one produces a number that looks real and is
not.

| Tag | Commit | Compiler | Use for |
|---|---|---|---|
| `elo-reference-v2` | `df9245f`, 2026-08-03 | clang-cl + ThinLTO (ships) | **Default.** Day-to-day search/eval changes |
| `elo-reference-v1` | `fd8b665`, 2026-07-03 | MSVC + LTCG | The long-run epic comparison only |

**Why v2 exists.** The shipping compiler changed to clang-cl when #177 merged, and that change alone
is worth roughly +40 Elo at 10+0.1 (#84). Measuring a clang-built candidate against the MSVC-built
v1 credits that +40 to whatever change is under test — a phantom gain large enough to make an eval
regression look like an improvement.

**Why v1 is kept.** It is the long-run anchor for the eval (#110) and build-modernization (#81)
epics: a single before/after across both, where the compiler gain is *part of* what is being
measured rather than a confound. Do not delete `StratChessSupport\EngineTesting\StratChess-elo-reference-v1.exe` or
the tag. Tracked in #180.

```
... Run-EloMatch.ps1 -ReferenceTag elo-reference-v1
```

**v2 spans the toolchain boundary (#1143).** Its cached exe is a VS clang 22.1.3 build; from
2026-12-21 every local candidate builds with the pinned LLVM 23.1.7. The two search the identical tree
at nps parity ([`local.md`](local.md), 2026-12-21 row), so v2 stays the reference: a v3 cut at the
adoption commit would be search-identical to it. A toolchain change that is not search-identical
reopens the question. Rebuilding v2 from its tag on a cache miss uses that tag's `build.ps1` and so
VS's compiler, which reproduces the original only while VS ships 22.1.3.

v1 predates the CMake migration, so rebuilding it from its tag uses that tag's own MSBuild
`build.ps1` and needs the sibling spdlog/nlohmann checkouts to still exist. `Run-EloMatch.ps1` warns
when it rebuilds a pre-migration reference — but only on a cache *miss*. A cached v1 binary is used
silently.

### Resuming an interrupted match

Symptom: `logs\elo\<stamp>.log` has a trailing `Started game N` with no matching `Finished game N`,
or simply stops advancing.

```
... Run-EloMatch.ps1 -ResumeDir StratChessEvolved\logs\elo
```

fastchess autosaves tournament state every `-AutosaveInterval` games (default 20) to
`logs\elo\config.json`, and `-ResumeDir` reloads it to restore the original engine and tournament
configuration. At most one autosave interval of games is replayed, not the whole batch.
`-CandidateExe`, `-ReferenceTag`, `-ReferenceExe`, `-Games`, `-Tc`, `-Concurrency` and the SPRT
bounds are all ignored when resuming — they come from the saved state.

Two constraints follow from that file being a single flat file shared by every invocation:

- **Resume promptly.** Starting any other (non-resume) match first overwrites it.
- **A completed capped run cannot be extended.** Resume restores the original `-Games`, so "run 500,
  then add more" is not available. Restart at the higher number.

A resumed row is assembled from two processes' output, and resume mode labels it from the resuming
invocation rather than the restored `config.json` (#388) — check the reference and the wall time by
hand before trusting the appended row.
