# Razoring: search delta-pruned checking captures before cutting — Design

**Issue:** #1212

> **A small bugfix, not an Elo change.** Owner decision, 2026-12-29: the target is "do no harm". A zero lab result is acceptable.

## Goal

Razoring cuts a frame when quiescence agrees it is hopeless. Quiescence delta-prunes a capture whose material gain
cannot reach alpha, even when that capture gives check or mate. `RazoringChecks` (#1187) searches quiet checks only, so
neither sees it. In WAC-004 this hides `hxg6#` after `Qxh7+ Kxh7`: with 4 threads at depth 5, about 0.3% of searches
miss a mate in 2, and Nightly went red on it. This change searches those captures too before the cut.

## Evidence

Throwaway probe on `89f9b586`; its diff, scripts and solve output are in `DesignRecords\1212 - razoring-checking-captures.probe\`.

WAC-004 alone, WSL GCC, 4 threads, 5000 runs per cell:

| | depth 5 | depth 6 |
|---|---:|---:|
| without | 14 misses | 3 misses |
| **with** | **0** | **0** |

Clang-cl, `Threads=1`, the 200 positions of `Tests/profile-screen.fen` at depth 12, seven runs per arm (default and six
near-neutral option changes). "Confirmed" means the reopened frame's own search also beat alpha: it shows no false alarms, but at
depth 1 that search nearly repeats the check search, so it is not independent proof that the cut was wrong.

| Captures that give check, searched after the quiet checks fail | Cuts reopened | Confirmed | Mates seen | Direct extra nodes |
|---|---:|---:|---:|---:|
| **delta-pruned, `see_ge(move, 0)`** | 7,633 of 5.96M (0.13%) | 7,632 | 1,140 | **0.17%** |
| every one with `see_ge(move, 0)` | 7,630 | 7,629 | 1,132 | 0.21% |
| delta- or SEE-pruned, any SEE | 8,528 | 8,526 | 1,156 | 0.58% |

- **Solve counts do not move.** `measure_epd_solves.py` at 2M nodes, median and range of seven runs: WAC-300
  280 [275–282] to 281 [277–285], ECM-183 100 [94–106] to 101 [93–106]. One position reliably gained, none lost.
- **Speed cost: small, not resolved from zero.** Finding the captures and discarding them, same tree, two copies of each arm, 18 rounds:
  +0.23% ± 0.54 time. Without the delta filter +0.73% ± 0.58, so the filter saves 0.50% ± 0.50.

## Review focus

- **D1:** the filter is right only at equal stand-pat, and the design accepts the residue.
- **D3:** the ship rule accepts an unseen loss of about 2 Elo for a fix that shows in one known position.

## Scope

**This change will:**

- search delta-pruned, SEE-safe checking captures at a frame razoring is about to cut, under the existing `RazoringChecks`;
- put WAC-004 back at depth 5.

**This change will not:**

- change `quiescence()`'s result anywhere, razoring's margin or its depth band;
- search SEE-losing checking captures: 12% more reopened cuts for 3.5 times the direct nodes;
- add a UCI option or a move generator.

## Decisions

### D1: After the quiet checks fail, search each capture that this frame would delta-prune, that SEE calls safe and that gives check

`safe_quiet_check_beats_alpha()` becomes `safe_check_beats_alpha()` and takes the frame's stand-pat. After its quiet loop it walks
`ComputeCaptures()` and applies, cheapest first: not a promotion, delta bound below alpha, `see_ge(move, 0)`, `DoMove()`,
`InCheck()`. `enough_men_for_see_pruning()` is tested once, before the captures are generated: below that count quiescence
delta-prunes nothing. A survivor's child is searched exactly as a quiet check's is, and the first score
above alpha reopens the frame.

- The delta bound becomes one helper that `quiescence()` and this loop share, so the two cannot drift apart.
- The stand-pat is the one the verification used, corrected only when `CorrectionHistoryQsearch` is on. It too comes from one helper
  shared with `quiescence()`.
- When the verification cut on a stored UPPER, the filter still finds what was skipped. That entry claims at least
  `delta_bound + 1` for each move it pruned and is at most alpha, so this frame prunes those moves too. This
  holds at equal stand-pat only.
- **Accepted residue.** Quiescence correction is per thread and path-keyed. A visit with a lower stand-pat can prune the mate and store
  its UPPER, and a later frame with a higher one can cut on that entry while its own bound reaches alpha. The loop then takes the
  capture as searched, and it stays hidden. WAC-004 is far from this: a bound of −429 against alphas of 79 to 161. If a miss is ever
  traced to it, drop the filter.

**Rejected:**

- **Exempting checking captures from delta pruning in `quiescence()`.** It needs a gives-check test at every quiescence node, not
  only at razored frames.
- **Searching every SEE-safe checking capture.** It has no such residue and also fixes WAC-004 (0 misses in 5000 at depths 5 and 6), but
  reopens no more cuts on the screen and costs about 0.5% more time. "Do no harm" decides for the filter.
- **A generator for checking captures.** The delta filter leaves few captures, and `DoMove()` plus `InCheck()` is right by construction.

### D2: No new option

`RazoringChecks` already means "look at the checks before cutting", and off stays node-identical to `main` with it off.

### D3: Ship unless the lab shows harm

One fixed 26,568-game lab run of the PR branch against its merge base (`-Batch custom -Field 'games=26568'`), with no candidate options.
It ships **unless Elo + err < 0**, and the ledger row says strength is unresolved, not neutral. That blocks a true −2 Elo 25% of the time, −4
74% and −6 97% (simulated, skill `measure-strength` → The harm gate).

Before the lab, WAC-004 at depth 5 and at depth 6 must each show 0 misses in 5000 runs with 4 threads (WSL GCC). If either gate fails, the
branch is not merged, WAC-004 stays at depth 7 and #1212 closes.

**Rejected:** a Full run, whose SPRT stops at H0 just where harm is plausible. And #1187's solve-count gate: the probe shows this fix does not move those counts, so the gate would reject it for the wrong reason.

## Assumptions I cannot verify from the code

- **The speed cost carries over to the real code.** Measured on the probe only, on one compiler. The lab result includes it.
- **The 200 screen positions stand for game positions.** Not verified.

## Invariants

- **`RazoringChecks=false` searches the same tree as `main` with it false.** This also proves the shared delta helper changes nothing.
- **An aborted check search keeps nothing**, and the board is restored first.
- **A frame that is still cut stores nothing at its own key** except what its verification stores.
- **`UCI_LimitStrength` play is unchanged:** razoring is off there.

## Validation

Engine tier, full PrePR.

1. **Node tests** on WAC-004 after `Kxh7`, one thread, at an alpha that delta-prunes `hxg6#`, depths 1 to 3: on returns above alpha, off returns
   alpha. The same after a first visit has left its UPPER in the table. An abort inside the capture's child keeps nothing. Three more
   positions, each with one checking capture and the same `qnodes()` with the option on and off:
   - delta-pruned but SEE-losing;
   - not delta-pruned, failing low in the verification;
   - `CorrectionHistoryQsearch` off and a correction large enough to flip the delta test, so a corrected stand-pat would search it.

   Falsify by removing the loop, the SEE test, the delta filter and the stand-pat choice, one at a time.
2. **`Compare-SearchEquivalence.ps1`** on two local builds, merge base and branch, each with the `RazoringChecks` default flipped to false in its
   working tree, because the script sets no engine options: identical.
3. **WAC-004 at 4 threads:** D3's gate, then the exe tactical suite, 100 runs at 1 and at 4 threads.
4. **Speed:** `Compare-Bench.ps1 -Control` on that same pair shows whether the shared helper slowed `quiescence()`. A slowdown that
   survives a relink is fixed, or put to the owner, before the lab. It cannot see the new loop, whose own cost only the lab includes.
5. **Lab:** D3's run, **owner-approved**.

## Cost

About 30 lines of engine code plus tests. Engine tier, one code review and one search review of the diff. Lab: 18 of 20 CI slots for about 4 h.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D1, why delta-pruned captures are searched here | source comment at the razor |
| What `RazoringChecks` covers | `SearchTuning.def` comment, `Docs/EngineGuide.md`, `Docs/EngineContracts.md` |
| The accepted residue | `Docs/EngineContracts.md`, the razored-frame entry |
| Lab verdict | `Measurements/ci-per-change.md`, headline in `Docs/Changelog.md` |
