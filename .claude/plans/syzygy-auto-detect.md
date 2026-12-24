# Syzygy auto-detect — Design

**Issue:** #1178

## Goal

Tablebases gain about 15–19 Elo in games started just before five men (#1177, #1179), but only users who
find the files and set `SyzygyPath` get it. Tables in a `syzygy` folder next to the engine should load
without any setting, in every common GUI, and a measurement must never pick them up unnoticed.

## Review focus

- **D1**: an empty `SyzygyPath` changes meaning from "off" to "automatic". It decides whether the feature works
  at all in some GUIs, and it is what a user who clears the field will notice.
- **D6**: how measurements stay table-free. A missed script gives a wrong number, not an error.
- **D5**: replacing a Windows call inside vendored Fathom from the build, without editing its files.

## What the GUIs send

StratChessUI and the open-source clients were read at their current source on 2026-12-24.

| Client | `SyzygyPath` at startup, never set by the user |
|---|---|
| StratChessUI | Nothing. It sends only the options in the engine's profile |
| fastchess, lichess-bot | Nothing. They send only configured options |
| PyChess, Lucas Chess, En Croissant, Nibbler | Nothing. They send options that were changed or stored |
| **Cute Chess GUI** | **`value <empty>`**, once the engine's options are saved: it stores and resends every option |
| **Scid vs PC** | **`value <empty>`**, once its options dialog is saved: the same |
| **Arena** (closed) | Resends defaults, by its users' reports and debug logs; one author saw a bare `value` with nothing after it |
| **ChessGUI** (closed) | Every option, in a debug log posted by a user |
| ChessBase/Fritz, BanksiaGUI (closed) | Unknown |

When a field is cleared, Lucas Chess sends the name without `value` and En Croissant sends an empty value.

So an empty value cannot be told apart from "the user never touched this".

## Scope

**This change will:**

- load tables from `syzygy` beside the executable in UCI mode, with no option set;
- give `SyzygyPath` the value `none` for off;
- open table paths that hold characters outside the Windows code page;
- make the measuring scripts turn tables off;
- document the folder, the download and `none` in `Docs/EngineGuide.md` and the release notes.

**This change will not:**

- download tables, use 6- or 7-man tables, or probe while `UCI_LimitStrength` is on;
- change the probes, or the advertised default `<empty>`;
- affect game mode, `tactical`, `perft` or `eval`, which never set a path;
- change StratChessUI, which needs nothing.

## Decisions

### D1: empty means automatic, `none` means off

| Value | Result |
|---|---|
| never sent, empty, `<empty>`, or no `value` | the `syzygy` folder if it has tables, else off |
| `none` (exactly) | off |
| anything else | that path only, even if it holds no tables |

A directory really called `none` is reachable as `./none`. Builds since #1174 read `none` as a missing
directory, which also ends with tables off, and older ones ignore the option. So a script can send it to any build.

Rejected:

- **Empty stays off.** Cute Chess, Scid vs PC and probably Arena users would lose the feature without a word.
- **A new check option**, such as `SyzygyAutoDetect`. It shows up as a tick box, but it is a second option that
  interacts with the path, and older builds don't have it, so scripts would need two ways to turn tables off.

### D2: load after the first `uciok`

The first `uci` command loads the folder after `uciok`, where `info string benchcontract` already goes: the
spec allows no `info` line inside the option block. It is skipped if `SyzygyPath` was already set or a search is
running (`Syzygy::SetPath` is idle-only). A client that never sends `uci` gets no automatic tables.

Rejected: loading at process start (output before `uci`), and at the first `go` (disk work on the clock).

`UciHandler` takes the folder as a constructor argument that defaults to none, and `main()` passes the real one.
Tests therefore stay table-free whatever lies beside the test binary. The executable's own path comes from
`GetModuleFileNameW` on Windows and `/proc/self/exe` on Linux, never from `argv[0]` or the working directory.
If it cannot be determined, there is no automatic folder.

Output:

- no folder: nothing, as today;
- tables found: `info string SyzygyPath: using <folder>`, then the existing lines;
- a folder without usable tables: the existing "no WDL tables" line. The issue asks for silence here; one line is
  better, because whoever made the folder wants to know why it does nothing.

### D3: look one level down

Search `syzygy` itself and its direct subfolders, in name order. The Lichess download is split into `3-4-5-wdl`
and `3-4-5-dtz`, so requiring a flat folder would fail for users who simply copy what they downloaded. Only
folders holding a usable table file are passed on, so an unrelated subfolder gives no message.

Rejected: full recursion. It has no known use, and a stray link could make it walk a disk.

An explicit path keeps today's rule, no subfolders. A folder whose path contains the list separator (`;` on
Windows, `:` elsewhere) cannot be passed to Fathom, so it is reported and skipped.

### D4: load WDL without DTZ, with the current warning

Measured on 600 won positions, 50 in each of 12 endings, at depth 10 against the defence that holds out longest:

| Tables | Wins converted |
|---|---|
| none | 443 |
| WDL only | 445 (21 gained, 19 lost against none) |
| WDL and DTZ | 600 |

WDL alone doesn't help convert, but shows no harm either. It is also all the probe inside the search reads, so
the better trades into five men are kept. Refusing to load would throw that away. The warning stays, because DTZ
is what makes the wins certain.

### D5: UTF-8 paths into Fathom

On Windows, Fathom opens files with `CreateFileA`, which only knows the system code page. Tried with the current
build on code page 1252: `café` fails when sent as UTF-8, and `棋♟` cannot be sent at all. An automatic folder
would fail the same way in such an install path.

A small header, force-included when `tbprobe.c` is compiled, defines `CreateFile` as a wrapper that converts UTF-8
and calls `CreateFileW`. The vendored files stay byte-identical. `Syzygy.cpp` then handles paths as UTF-8. An
explicit value that isn't valid UTF-8 is still read in the system code page, so paths that work today keep working.

A throwaway build with the wrapper loaded tables from all four test folders: plain, with a space, `café` and `棋♟`.

Rejected: a UTF-8 code-page manifest. It is shorter, but changes every narrow call in the process, and a GUI that
sends paths in the system code page would break. Also rejected: editing Fathom, which must stay a plain copy.

### D6: scripts send `none`

| Script | Change |
|---|---|
| `UciDriver.ps1` (bench, equivalence, search profile, wall clock) | send `SyzygyPath none` before every search |
| `Run-EloMatch.ps1`, `Run-UciEloCalibration.ps1` | add `option.SyzygyPath=none` to each StratChess side that sets no path itself |
| `Measure-CpuProfile.ps1`, `Measure-UciLatency.ps1`, `bisect_uci_option.py`, `measure_tt_capacity.py`, `compare_lab_depth.py` | send `SyzygyPath none` |

fastchess leaves out an option the engine doesn't advertise, with a warning that no script treats as fatal, so
older references still work.

The strength lab needs no change: it has no tables, no folder beside its binaries, and still sees `<empty>` as the
default.

Rejected: automatic loading only when the engine starts without the `uci` argument. Most scripts pass it and most
GUIs don't, so no script would change. But the two are documented as the same mode, and a GUI that passes `uci`
would silently get no tables.

## Assumptions I cannot verify from the code

- **Arena and ChessGUI resend empty defaults.** Forum posts only ([Arena](https://talkchess.com/viewtopic.php?p=970807),
  [bare `value`](https://talkchess.com/viewtopic.php?p=797991), [ChessGUI log](https://talkchess.com/viewtopic.php?p=979134)).
  Not run here. D1 works either way.
- **ChessBase/Fritz and BanksiaGUI.** Nothing found. If one sends its own tablebase path, that path wins, as an
  explicit one should. A debug log from either would settle it.
- **Loading is fast enough not to delay `readyok` noticeably.** Not measured: it needs a quiet window. See Validation.

## Invariants

1. With no `syzygy` folder, UCI output and search are identical to today, except after `SyzygyPath none`.
2. An explicit path is never combined with the automatic folder.
3. After `none`, no table is probed until `SyzygyPath` is set again.
4. Tables are never loaded or replaced while a search runs.
5. The advertised line stays `option name SyzygyPath type string default <empty>`.
6. No measuring script in D6 runs with tables unless its caller asked for them.
7. The files in `third_party/fathom` stay unmodified.

## Validation

Engine tier. No Elo match: the probes don't change, and their gain is already measured (#1177, #1179).

| Closes | Evidence |
|---|---|
| 1 | `Compare-SearchEquivalence.ps1` IDENTICAL against `origin/main`, no folder present |
| 2, 3, D1 | `[syzygy][uci]` tests with an injected folder: each row of the D1 table, then `none`, then empty again |
| 4 | test: a first `uci` during a search loads nothing |
| 5 | the existing listing test and `validate_uci_options.py --self-test` |
| 6 | `Test-UciDriver.ps1` expects the command; self-tests for the option added in the two match scripts; then one bench with a `syzygy` folder beside the binary, showing no `tbhits` |
| 7 | `git diff` shows no change there |
| D3, D4 | tests: flat, split, WDL only, no tables, unrelated subfolder, separator in the path |
| D5 | tests: a folder with a space, `é` and `棋`, on Windows and Linux; an explicit path in the system code page |
| Executable lookup | the built binary, copied into such a folder and started from another working directory, on Windows and Linux |
| Startup time | `uci` to `readyok` with the full 3-4-5 set against no folder, in a quiet window agreed with the owner. Over 200 ms on the SSD goes back to the owner before merge |

## Cost

- **Size:** over 200 lines, about half of them tests; around 15 files.
- **Blast radius:** Engine tier; the scripts in D6; `EngineGuide.md`, `EngineContracts.md`, `Dependencies.md` and
  the release notes.
- **Review:** one code review. No search or evaluation review, since neither changes.
- **Optional, D5:** about 40 lines. Without it, installs in a path outside the code page get a "cannot read directory"
  line and no tables, and the issue's non-ASCII criterion is not met.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| Empty means automatic because GUIs resend defaults; `none` is off (D1) | comment at the `SyzygyPath` branch in `UCIHandler.cpp`; `Docs/EngineGuide.md` |
| Loaded once, after `uciok`, never during a search (D2) | `Docs/EngineContracts.md`, tablebase section |
| One level down; WDL alone is loaded, with the measured numbers (D3, D4) | comment on the folder search in `Syzygy.cpp` |
| Why `CreateFile` is replaced, and to re-check it on a Fathom bump (D5) | the header's comment; `Docs/Dependencies.md` → Fathom |
| Measuring scripts send `none` (D6) | comment in `UciDriver.ps1`; skill `measure-strength` |
| The feature itself | `Docs/Changelog.md` |
