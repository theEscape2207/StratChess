---
name: measure-strength
description: Measure engine strength (Elo), search speed (nps) or where the time goes — choosing between Run-Bench, a
  local Run-EloMatch batch, a local SPRT and the CI strength lab, plus the rules that silently
  invalidate a result. Use when asked to measure, benchmark, run a match or the strength lab, check
  for a regression, or decide whether a change is worth its cost.
---

`Run-Bench.ps1` measures **nps**; `Run-EloMatch.ps1` and the CI strength lab measure **strength**.
The goal is measured positive Elo — speed serves that, it is not the objective.

## Pick the instrument first

**Showing a change cost nothing** — the common case, and the cheap one:

| Question | Instrument | Cost | Gives you |
|---|---|---|---|
| Did behaviour change at all? | `Compare-SearchEquivalence.ps1` | minutes | exact node/bestmove equality |
| Slower or faster? | `Compare-Bench.ps1` (paired `Run-Bench` nps) | ~5 min | a speed verdict, not Elo |
| Does the speed change differ on the lab's GCC? | `Compare-BenchLinux.ps1` (WSL) | ~20 min | a trend, read beside a lab row |

**Regression check** for a change meant to leave search alone — equivalence plus a paired bench
series against the merge base, and the baseline build that silently skews it:
[`reference/regression-check.md`](reference/regression-check.md).

**Showing a change gained something** — the CI strength lab (`strength.yml`):

| Batch | When | Cost | Gives you |
|---|---|---|---|
| `batch=full`, the default | Any change meant to gain Elo | ~1–4 h, 18 of 20 CI slots | **SPRT [0, 3] decision**, or ±3.0 Elo at the cap |
| `batch=max` | The owner says CI is free for ~5 h | ~5 h, **all 20** CI slots | ±2.6 Elo; ships at Elo − err > 0 |

Choosing between them, multi-arm screens and the fixed `normal` batch:
[`reference/strength-lab.md`](reference/strength-lab.md#batch-sizes).

**A local match is for what the lab cannot answer**: a question about the shipping clang-cl binary
(a compiler flag, PGO), since the lab builds with GCC, or a lab that is blocked (a red Nightly
sanitizer, a CI outage). One box plays ~12 games/min, so an overnight match resolves ±10 Elo at best against
the lab's ±3, and most changes are worth 3–25. A local point estimate is not a measurement: "+8 ±26"
recorded as +8 is how false confidence accumulates.

Once a candidate is correct and its comparison valid, its lab run comes first; cost attribution
(profile, wall clock) runs alongside or after, never as a prerequisite. A run deferred for budget or
capacity is recorded as unmeasured. A probe asked for "first" is there to inform the next decision:
when it cannot change that decision, say so and run it conditionally or alongside. A follow-up whose
whole work is one small lab run (a tuning arm, a 0–3 Elo probe) is filed with "(idle-lab candidate)"
in its title and a Priority line to run it when CI is otherwise unoccupied, preferably as Max.
**Before dispatch, state the keep/delete rule** in the issue, design doc or PR body: the lab's
ship rule ([`reference/strength-lab.md`](reference/strength-lab.md#the-ship-rule)), quoted as it stands. A "ship unless harmful"
rule takes a fixed-length run, never `batch=full`: [the harm gate](reference/strength-lab.md#the-harm-gate).

**Explaining a result** (how a search change reshaped the tree, which helps read its wall-clock or
Elo result): `Compare-SearchProfile.ps1 -Before -After` on two
`-DSTRAT_SEARCH_PROFILE=1` builds. It prints ordering, LMR, node types, pruning, quiescence,
iterations and stability, pooled and by endgame group. It measures no time: a speed change with an
unchanged tree is `Run-Bench.ps1`'s question, and where the time goes is
`Measure-CpuProfile.ps1 -Before -After`'s; one UCI command's round trip is
`Measure-UciLatency.ps1 -Command <cmd>`'s. It gives direction, never a
verdict: gate on wall clock and Elo as above. Screen with
`-Seeds 8 -Depth 12 -Positions Tests/profile-screen.fen` (~24 min; catches a 5% late-cut change 97% of the time, a 3% one about 3 times in 5) and
read the Screen block's ±2 SE. One run per side carries tree noise larger than a typical ordering
effect (`Measurements/profile-screen.md`). Field meanings and emission conditions:
[EngineGuide](../../../Docs/EngineGuide.md#interpret-search-output). Fixed-depth wall clock is
`Compare-WallClock.ps1 -Baseline <merge-base exe> -Candidate <exe>` (~6-9 min at its defaults).
Neither screen predicts Elo: #545 and #634 parked on wall clock and later passed the lab.

## Before a local measurement: quiet window

For `Run-Bench.ps1`, `Compare-Bench.ps1`, `Compare-BenchLinux.ps1`, `Compare-WallClock.ps1`,
`Run-EloMatch.ps1`, `Run-UciEloCalibration.ps1`, `Measure-UciLatency.ps1` and
`Measure-CpuProfile.ps1`, do this before each launch:

1. **Estimate before launch** from script help, guidance or comparable past runs, adjusted for
   settings. Include benchmark warm-up and all arms/rounds; for matches use the effective game
   budget, or restored remaining work on resume. For SPRT estimate through the game cap and say
   it may stop earlier. Give an honest rough range for unusual settings; no calibration run is needed.
2. **Estimate over 10 minutes: state it, end the turn, and launch only on the owner's explicit go.**
   The owner runs other sessions in parallel, and a run launched into their load has to be redone.
   Shorter routine runs proceed without a new permission step. If existing diagnostics show a short
   run was noisy or unstable and a retry needs deliberate quiet, explain that and wait for go before
   the retry.
3. **Immediately before launching, give one short chat heads-up** with the quiet duration and
   approximate end time in the owner's timezone: `Starting the benchmark: quiet for ~5 min,
   until ~14:30.` Relay it even when console output is hidden. After a long-run go, repeat the
   heads-up with the end time calculated from the actual launch time.

In a multi-step plan, identify the quiet steps: `Build (no quiet needed), collect CPU profile
(quiet), analyse (no quiet needed).` At a useful transition back, say `Collection finished;
analysis doesn't need quiet.` A standalone run needs only its launch heads-up; estimates stay
pre-launch, without live ETA updates or extra banners.

## Running one

The lab is `workflow_dispatch` only — it gates nothing and nothing triggers it automatically:

```
pwsh -File <abs>\Scripts\Start-StrengthLab.ps1 -Ref <branch> [-ReferenceRef <merge-base|tag|sha>] [-Batch full]
```

It prints the run URL and its end in Copenhagen time, or that it queued behind a running lab;
relay that line as printed. Other inputs pass through as `-Field name=value`.

That is the ship gate, and the default batch. `batch=max` holds all 20 CI slots, so it is dispatched
only on the owner's go in this session; an issue naming Max sets the batch, never the time.
`reference_ref` defaults to `merge-base`, which attributes the result to **this change alone**; a
tag like `elo-reference-v2` measures cumulative strength instead. A feature that ships default-off is
measured with `-Field candidate_uci_options=Name=Value` rather than a probe branch, so the binary that
plays is the one that will merge. The run fails fast on an option the engine does not advertise, or
a value its parser would reject (a spin takes unsigned decimal digits, a check `true` or `false`),
since the engine would otherwise ignore it and report a null result. Shard count, pooling, the ship
rule and the failed-shard rule: [`reference/strength-lab.md`](reference/strength-lab.md).

Locally, build the candidate and the merge base first (`.\build.ps1 main`): `Run-EloMatch.ps1`
builds neither, and only `-ReferenceExe <merge-base build>` attributes a delta to one change.
`Run-EloMatch.ps1 -?` lists the fixed, `-Smoke` and `-Sprt` forms; sizing them:
[`reference/sizing-a-batch.md`](reference/sizing-a-batch.md).

- **CI measurement budget is the user's call.** Report what deciding would cost and let them
  choose before dispatching the lab. Local-run permission follows the quiet-window rule above.
- **Hand off any run expected to pass an hour**, local or lab. Start it, then end the session with a
  ready-to-paste restart prompt: what is running, its output directory or run URL, the expected end,
  how to resume it if it was killed, and the next step. The prompt cache expires after 60 minutes, so
  waiting or waking in this session re-reads the whole context at full price.
- State a lab run's slots held and end time when proposing it and at dispatch, as its cost, not as
  a reason to fall back on an instrument that will not answer.

## Where the result came from

The pooled Elo says *whether* a change helped and nothing about *where*. Every lab run also uploads
a fully annotated PGN of every game it played, and `Docs/MoveQuality.md` is the method for reading
them — Tier 1 scores the engine's own annotations, Tier 2 re-judges the same rows with an outside
engine and sees mistakes the engine does not know it made. The scan is diagnosis, not a gate;
running one is skill `analyze-games`.

## The rule that silently invalidates everything

**Never compare binaries from different compilers.** Both run, both look healthy; the compiler gap
alone is worth tens of Elo and gets credited to whatever change is under test. The MSVC-built
`elo-reference-v1` is the one Windows exception: its delta includes the compiler change, and
`Run-EloMatch.ps1` warns. Never read a GCC-built CI-lab row against a local clang-cl row.

## Tablebases

The engine loads tables from a `syzygy` folder beside its exe unasked. The scripts here send
`SyzygyPath none`; a new driver, or an engine driven by hand, must send it too. An empty value turns
them back on. To measure with tables, pass `option.SyzygyPath=<dirs>` to `Run-EloMatch.ps1`.

## Speed

Compare **nps**, never node counts at fixed depth. Node count is a property of the search, not the
machine code — which is exactly what makes it the right *equivalence* check
(`Compare-SearchEquivalence.ps1`), not a speed check. For a TT or memory-latency change the bench figure is a floor: its table stays
mostly cold. Effect sizing, repeat runs, why an eval change needs the per-position column, and that
floor: `Docs/Workflow.md` → Speed and nps.

## SPRT

- An SPRT that hits the `-Games` cap without crossing a bound is **inconclusive**, not a measured
  zero. Record it as such — `reference/sizing-a-batch.md` estimates what it would have needed.
- **An inconclusive row is still worth reading.** An interval that excludes zero, plus an LLR that
  *drifts monotonically* rather than plateauing, is real evidence even without a crossed bound. A
  plateaued LLR is the opposite signal: more games will most likely buy another inconclusive row.
- **Two runs of the same comparison do not simply pool.** Both are conditioned on having failed to
  cross a bound, which biases a pooled estimate toward the indifference region. Say "both intervals
  sit in the same place", not the average.

## Recording

**`Measurements/README.md` is the recording convention** — the verdict vocabulary, the discard rules
and what belongs in a row's detail section. Read it before writing a row; a row is easy to write in
a way that cannot later be un-misread.

The ledgers are `Measurements/{ci-calibration,ci-per-change,ci-anchor,local}.md`, one per
instrument-and-reference kind, and **a row is only ever read against others in its own file**.
Move-quality profiles have two ledgers of their own, `Measurements/move-quality-{tier1,tier2}.md`,
carrying a table per run instead of a verdict row — `Measurements/README.md` states that carve-out.
`Run-EloMatch.ps1` appends to `local.md` automatically; CI-lab rows are written by hand. A batch
reporting a time loss, illegal move or disconnect is discarded, never reported — a time loss most
likely means the box was oversubscribed, which invalidates the batch rather than the one game.

**Two more references, beyond those linked above:**

- [`reference/reading-a-result.md`](reference/reading-a-result.md) — what each outcome licenses you
  to claim, and whether more games would help.
- [`reference/why-measurement-is-hard.md`](reference/why-measurement-is-hard.md) — resolution at a
  given N, why the anchor cannot measure your change, bundling terms.
