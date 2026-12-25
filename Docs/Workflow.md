# Workflow Reference

Detail that `CLAUDE.md` points at rather than carries. `CLAUDE.md` holds the rules that change
what you do; this file holds the background you consult when something is unexpected.

## Find what you came for

| I want to… | Read |
|---|---|
| know what validation my change needs | [Validation tiers](#validation-tiers) |
| decide whether to dispatch `search-reviewer` | [When `search-reviewer` may be skipped](#when-search-reviewer-may-be-skipped) |
| decide what to send the cross-agent reviewer | [Cross-agent review](#cross-agent-review); running a round: skill `cross-agent-review` |
| know what happens to a design doc after review | [Design document lifecycle](#design-document-lifecycle) |
| start a task, or clean one up afterwards | [Two ways to run a task](#two-ways-to-run-a-task) |
| run an AI-vs-AI game by hand | [Self-play validation](#self-play-validation) |
| know whether I may spend 1% of nps | [Speed and nps](#speed-and-nps) |
| find where the CPU time goes | [Profiling: where the time goes](#profiling-where-the-time-goes) |
| prove a refactor changed nothing | [What validates what](#what-validates-what) |
| judge whether a hardening or mitigation is worth it | [Threat model](#threat-model) |
| know why Linux and Windows validate different things | [What validates what](#what-validates-what) |
| create, triage or close a GitHub issue | [`agents/issue-tracker.md`](agents/issue-tracker.md), [`agents/triage-labels.md`](agents/triage-labels.md) |
| know what CI runs, and when | [`CI.md`](CI.md) |
| set up Visual Studio | [Working in Visual Studio](#working-in-visual-studio) |
| know which compiler builds, or bump it | [Pinned LLVM toolchain](#pinned-llvm-toolchain) |
| find a local cache or test asset, or move one | [Support folders](#support-folders) |
| understand a first-build or network failure | [Dependency cache](#dependency-cache) |
| bump spdlog, nlohmann/json, Catch2 or Fathom | [`Dependencies.md`](Dependencies.md) |
| know why a build reconfigured itself, or make builds faster | [Compiler cache](#compiler-cache) |
| drive CMake directly | [Raw CMake invocation](#raw-cmake-invocation-fallback) |
| clean up a worktree that will not go away | [Worktree removal gotchas](#worktree-removal-gotchas) |
| reproduce an ASan/UBSan finding | [Reproducing a sanitizer finding](#reproducing-a-sanitizer-finding) |
| find out where a log file came from | [Runtime output files](#runtime-output-files) |

Four things are non-negotiable and are the reason most of this file exists:

- **Every task forks fresh from `origin/main`.** Never from `master`, never from the previous task.
- **A batch reporting a time loss, illegal move or disconnect is discarded, never reported.**
- **Never compare binaries from different compilers** (the MSVC-built `elo-reference-v1`, a GCC lab
  row). The compiler gap alone is worth tens of Elo.
- **The goal is measured positive Elo.** Speed serves that; it is not the objective in itself.

---

# Part 1 — Doing the work

## Validation tiers

`Scripts\Validate-PrePR.ps1` scopes itself to what changed, so there is no judgement call to make.
`Scripts\Get-ChangeTier.ps1` is the single source of truth and is shared with CI
(`.github/workflows/build-and-test.yml`), so the two cannot drift.

| Tier | Covers | What runs |
|---|---|---|
| `Docs` | prose, and skill and agent definitions | Nothing — the pre-commit hook's fast tests already cover it |
| `Tooling` | helper scripts in `Scripts\` | Syntax parse and the changed scripts' `-SelfTest` |
| `Build` | the build and validation machinery | Full, preceded by the clang-format check |
| `Engine` | engine sources and data, **and anything unrecognised** | Full: build + extended `[slow]` tests + tactical suite + self-play |

The exact rules are in the script. A mixed diff takes the **strictest** tier present, and `-Force`
runs every gate regardless.

**Adding a file** needs a classifier edit in two cases:

- **A script that a workflow, a hook or a validator runs** goes on the Build list. Every other script
  directly in `Scripts\` is Tooling by default, and a gate script left there would take the Tooling
  shortcut past its own check.
- **A new kind of file** anywhere else is Engine until classified. That default is deliberate: an
  unfamiliar path must cost time, never skip a gate.

**`git blame` skips the reformat commits only if configured.** `build.ps1` sets
`blame.ignoreRevsFile` on first run, alongside the `core.hooksPath` line, so any clone or worktree
gets it. GitHub's blame view honours `.git-blame-ignore-revs` automatically; local `git blame` does
not. To set it without running a build:

```powershell
git config blame.ignoreRevsFile .git-blame-ignore-revs
```

**Every `.clang-format` change means a new entry.** Changing the configuration re-runs the formatter
over the whole tree, so it lands as a commit that rewrites most files without altering a line of
code. `Validate-PrePR.ps1` fails when a commit on the branch touches 20 or more sources and is not
listed (`Run-Lint.ps1 -Check BlameIgnore`); `-AllowUnlistedReformat` acknowledges a large commit that
genuinely changes code.

Two limits are worth knowing rather than discovering. The rule is a **file count**, not a proof that
a commit is formatting-only — proving that needs the `.clang-format` as it stood at that commit,
which stops being available the moment the config changes again, which is the case the check exists
for. And a reformat touching fewer than 20 files slips through: `c705971` in PR #175 touched four.

Ignoring a commit is also **wholesale, not per file**. The reformat commits also carry the
`.clang-format` change that caused them, so blame on `.clang-format` itself skips past them. That is
the right trade, since the sources are what anyone actually blames.

Finally, `--ignore-revs-file` does not suppress attribution completely: a line git cannot map to a
predecessor stays on the ignored commit. Measured on this tree, that is ~3.4% of lines and **all of
them are brace- or punctuation-only**, so nothing meaningful is misattributed.

---

## When `search-reviewer` may be skipped

**Always dispatch, with one exception:** a logging-only diff for which **every** condition below
holds. Failing any one means dispatch.

Do not judge by "it's only logging". The question is whether the edit changes what the search
computes *or how fast it computes it* — a log call added inside a per-node path can cut NPS, and
under time control that means a shallower completed depth and a genuinely different move, which
neither fixed-depth tests nor a self-play PASS would catch.

1. Every changed line lies inside a `log_*` function, or is an argument expression to an existing
   `s_logger->…` / `log.…` / `spdlog::…` call.
2. **No log call is added or removed** — only the arguments of existing calls change. Adding a call
   site is the risky act, not editing one.
3. Every new argument expression is a pure read of already-computed values: no `td.`/`board.`
   mutation, no counter increment, no lazy initialisation, and no board query whose result depends
   on `DoMove`/`UndoMove` state. (`MoveFormatter::ToShort(move, board)` reads `GetPiece()`/
   `InCheck()` — never call it after a failed or unpaired `DoMove`; use the board-free `ToCoord` in
   search diagnostics.)
4. No changed line lies inside `pvs`, `quiescence`, `search_with_aspiration`, `iterative_deepening`,
   `assess_iteration_quality`, `adjust_score_for_game_state`, `should_stop_early`, or
   `should_try_null_move`.
5. No numeric literal, comparison operator, or control-flow keyword changed anywhere in the file.
6. `SearchTuning.def` is untouched. A one-character constant change there is the
   highest-Elo-density edit in the repo and the least alarming-looking diff in it — it never
   self-certifies.

When skipping, say so in the PR body: *"search-reviewer skipped: logging-only, criteria 1-6."*
That makes the skip an auditable claim rather than a silent omission.

`New-PullRequest.ps1` reminds on **any** touch to the reviewed files rather than detecting the above
automatically. The asymmetry is the point: a false positive costs one subagent dispatch, a false
negative merges an unreviewed search change that surfaces weeks later in an Elo match, if at all.
Never teach the script to suppress the reminder — escalating it is fine.

---

## Skill gate hook

`Scripts/Invoke-SkillGate.ps1` denies the first edit per session to a `.ps1`, a skill or
`CLAUDE.md`/`AGENTS.md`, and in Claude Code the first run of a measuring script, naming the skill to
load. Skill descriptions match the task, not the file or script, so these skills were often skipped. In Claude Code, loading the skill first disarms the gate, so a
compliant session is never interrupted; Codex raises no load event and always gets the one denial.
Codex runs it only once the project's `.codex/` layer and the hook definition are both trusted.

---

## Cross-agent review

Separate from the specialised reviewers: a second agent reviews selected artifacts before work
starts. The user decides what is sent; the hand-off goes through Herdr (skill `herdr`).

**What to send.** Issues and specs before work starts, design docs, measurement and validation
plans, and documents making provenance claims — these are where a bad premise is expensive and
invisible to CI. **Skip** mechanical changes where CI is the real gate, and artifacts that have already
converged. **PRs are not sent by default**; the owner routes one when they choose. The author's `code-review`, which also checks the diff against the
design doc and lists removed behaviour, plus the specialised reviewers and CI are the PR's review. A
PR round found only wording on tooling and docs PRs (#624), and nothing on an engine PR that had
already been through those reviews and a strength lab (#667).

**Division of labour.** Each review has a primary responsibility. It reuses established evidence,
and still challenges a consequential assumption, contradiction or gap wherever it occurs.

| Question | Primary |
|---|---|
| Does the valuation or search mechanism make chess sense; what interactions could defeat it? | `eval-reviewer` / `search-reviewer`, on the design doc first and the diff second |
| Does the whole proposal fit the problem, preserve contracts and justify its cost; does its evidence support the decision? | cross-agent reviewer, using the specialist's `.domain-review.md` as evidence |
| Does the implementation follow the approved design and the coding standards? | `code-review` |

A wrong valuation or mechanism is cheapest to catch before it is coded, which is why the specialist
reviews the design doc. The cross-agent reviewer re-opens domain analysis only with a concrete
reason: an unsupported premise, conflicting evidence, or consequences that warrant it. The PR body states which approved decisions changed during
implementation, and the Harvest table is the natural place to notice them.

**How to run a round** — the `*.review.md` channel, ranks, dispositions, lifecycle — is skill
`cross-agent-review`, so a fresh reviewer session loads it by trigger rather than by finding this
section. The reasons behind its rules: ranking, because unranked findings force the author to
re-triage before acting; one round, because signal density falls off sharply after the first pass;
recorded dispositions, because the reviewer is strong on provenance and logical form but weak at
judging what is worth changing, so the author must be free to reject a finding with reasons.

---

## Design document lifecycle

When to write one at all is in CLAUDE.md → Design Documents; how, in skill `write-design-doc` and
`.claude/plans/TEMPLATE.md`. This is what happens to the file afterwards.

**Land the doc in one logical commit before first publishing it for review.** After that the branch
is reviewed history: **never force-push it just for tidiness** — add a normal follow-up commit and
squash at merge if compact history is wanted. Keep the document through design review, then delete
it in the same PR once Harvest is complete. Git history preserves it, so a link from an old comment
stays resolvable. `Validate-PrePR.ps1` warns while a top-level plan remains.

**Harvest** names where each durable decision ends up. Prefer a source comment, CLAUDE.md's Key
Source Facts, or `Docs/Changelog.md` for anything that matters — a PR body is fine for working
detail but is editable and lives outside Git. A measured result goes to its `Measurements/` ledger,
with a headline line in the Changelog (what an entry holds: the `Docs/Changelog.md` header).
Anything durable living only in the plan has not been harvested yet.

**Delete only when all three hold**: no inbound references, no deliberate spec/ADR role, and every
durable item has a discoverable destination. Anything that fails one of those tests belongs in a
named state instead.

### Plan states

A plan lives in exactly one of these, and the directory is the verdict — so a prune pass reads the
path instead of re-deriving why each file survived.

| State | Where | Meaning |
|---|---|---|
| New | `.claude/plans/` | Written for work about to start, or in design review. Transient — `TEMPLATE.md` is the only permanent resident. |
| Not started | `.claude/plans/not-started/` | Designed, issue open, no matching code yet. It is a spec. |
| In progress | `.claude/plans/in-progress/` | Implementation has started but has not fully landed. |
| Retained | `.claude/plans/retained/` | Harvested or finished, but something still cites it. |
| Deleted | — | Harvest complete and nothing cites it. Git history and the `DesignRecords\` copy keep it resolvable. |

**Not started** — move a plan here once it is confirmed genuinely unstarted; that does not have to
wait for a prune pass, and a plan written well ahead of its work can move the moment it is written.
Verify before moving, not on a guess. Once the work starts, the file may move to `in-progress/` or
simply stay put and go through the normal Harvest-then-delete flow from there.

**In progress** — a plan is moved here (or written directly here) when work on it begins. It leaves
by being deleted after Harvest, or by moving to `retained/` if something still cites it.

**Retained** — the residue: a document whose rationale is too substantial to inline anywhere else,
so a doc or a workflow comment points at the file itself.
`.claude/plans/retained/tsan-lazy-smp.md` is the type case, cited from `Docs/CI.md` for its survey
and cost analysis with no other home.

A retained plan is not permanent. When its last inbound reference goes away — the citing doc is
rewritten, or the rationale is inlined where it is read — it becomes deletable under the three
conditions above. **Moving a file into `retained/` means fixing every path that names it**;
`Docs/Changelog.md`, `Docs/CI.md` and `.github/workflows/*.yml` all cite plan paths. Most cited
plans are already deleted and those links are git-history pointers that stay as they are, so audit
the references before editing rather than bulk-rewriting them.

---

## Two ways to run a task

Both fork every task fresh from `origin/main`. They differ only in whether the task gets its own
directory.

| | Per-task worktree | Task branch in place |
|---|---|---|
| Start | `New-Worktree.ps1 -Name x` | `New-TaskBranch.ps1 -Name x` |
| Finish | `Remove-Worktree.ps1 -Name x -SyncMaster` | `Remove-MergedBranches.ps1 -SyncMaster` |
| Parallel tasks | Yes — park one, switch to another | No, sequential only |
| Build directory | Cold per worktree; first build needs network, and the compiler cache cannot help it yet (#1140) | Stays warm across tasks |
| Cleanup failure mode | Orphaned directories, unregistered worktrees | `git branch -D` |

Use a worktree when work must be parked half-finished or run alongside another task. Use in-place for
a run of small sequential PRs, where directory churn buys nothing and the warm build directory is
worth real minutes.

**The worktree model enforces two invariants structurally; in-place mode needs scripts to enforce
them.** This is the whole reason those two scripts exist:

| Invariant | Worktree | In-place |
|---|---|---|
| Every task forks from `origin/main` | `New-Worktree.ps1` never reads the current branch | `New-TaskBranch.ps1` does the same — a hand-typed `git checkout -b` would fork off the previous task and drag its commits into the next PR |
| Uncommitted work cannot cross tasks | Separate working trees | `New-TaskBranch.ps1` refuses on tracked modifications — `git checkout` otherwise carries a dirty tree onto the new branch |

`New-TaskBranch.ps1` ignores untracked files: they survive a checkout unchanged and cannot enter a
commit on their own. `New-PullRequest.ps1` is deliberately narrower: it warns and continues for
untracked non-build files (such as tool caches), but refuses untracked `*.cpp` or `*.h` files and
anything under `StratEngine/`, `StratChessEvolved/`, `StratChessTests/` or `third_party/`. Those files could be an
omitted build input or an unfinished change; add them if intentional, or remove/move them before
running the script.

`Remove-MergedBranches.ps1` deletes only what `git merge-base --is-ancestor <branch> origin/main`
proves is contained in `origin/main` — **names are never evidence**. `git branch -d` is not a
substitute: it asks whether a branch merged into the *current* branch, a different question. It skips
`master`, `main`, the branch you are on, and anything checked out in another worktree; if the branch
you are on is itself merged it lists it under Kept rather than moving your HEAD.

**`Sync-Master.ps1` runs from anywhere.** `master` can be checked out in only one worktree, so the
script finds that worktree and syncs there rather than requiring you to be standing in it. When that
is not the tree you invoked from, it refuses on uncommitted tracked changes instead of stashing — the
stash stack is shared across worktrees, so another session could pop entries it pushed. This matters
most in in-place mode, where nothing ever removes a worktree and so nothing would otherwise trigger a
sync: `master` drifts silently until someone notices it is ten commits behind.

---

## Self-play validation

- AI vs AI is fully headless: `Game::Run()` terminates on checkmate/stalemate; no stdin needed.
- **The `game` argument is required.** No argument (or `uci`) routes into `UciHandler::run()`, which
  blocks on stdin and never runs `Game::Run()`.
- Subprocess pattern: `Start-Process ..\build\windows-clang-cl\StratChessEvolved.exe -ArgumentList "game"
  -PassThru -NoNewWindow -RedirectStandardOutput out.txt`, then `$proc.Kill()` after N seconds for a
  timed test, or `$proc.WaitForExit(msTimeout)` for a game expected to finish naturally.
- Verbose logging is on by default in game mode; each move logs `GetMove complete: move=…, depth=…,
  time=…ms, nodes=…, stable=…` to stdout.
- Use `"type": 1` (Search) for both sides to exercise AIPerplex.
- `game_settings.json` holds C-style `/* */` comments. Both nlohmann and PowerShell 7's
  `ConvertFrom-Json` read them.

---

# Part 2 — Standing decisions

Direction rather than mechanics. These exist because each was decided once, deliberately, and would
otherwise drift back by accident — a platform added "for completeness", a percent of speed spent
without anyone noticing, a mitigation adopted because it sounded prudent. Mechanics for CI are in
[`CI.md`](CI.md).

## What validates what

**Per PR, the Debug legs and TSan gate correctness; ASan, UBSan and `_GLIBCXX_DEBUG` run in
Nightly** (#1038). Both Debug legs keep `assert()` and the `#ifndef NDEBUG` tripwires live and
bounds-check standard containers — GCC 15 defines `_GLIBCXX_ASSERTIONS` at `-O0`, and Windows Debug
gets `_ITERATOR_DEBUG_LEVEL=2`, which also checks iterators — while `tsan-linux` covers the Lazy SMP
races. Nightly's `sanitize-extended` adds what only instrumentation sees: overruns of raw C arrays
and raw heap or stack memory, use-after-free reads, UBSan's classes and leaks. MSan (#189) joins it
when it lands.

Nightly is enough because every memory defect found so far came from a Debug assert, a crashing
test, a match crash or static analysis — the per-PR sanitizer job caught nothing in ~1,200 runs. The
cost of a day's delay lands on the strength lab, where a sanitizer-class fault is silent, so the lab
refuses to measure commits a red Nightly sanitizer verdict flags
([`CI.md` → Strength lab](CI.md#strength-lab-strengthyml)). Runner minutes are free; what the
per-PR job cost was PR latency, as the slowest required job.

**The Windows Debug leg earns its place through the MSVC STL's debug checks** on the shipping
compiler. `/RTC1` contributes nothing — clang-cl ignores it (below).

**Windows CI is not redundant, and does not become redundant when MSan lands.** It covers a
different axis — *toolchain*, not bug class — and Linux cannot cover it by construction:

- clang-cl silently mistranslates or drops flags. Two of three spellings failed silently in #84, and
  `/RTC1` is a live example today: clang-cl accepts it, emits no diagnostic even under
  `-Wunused-command-line-argument`, and produces byte-identical object files.
- The MSVC standard library, the `_MSC_VER`/`_WIN32` sites, and the lld-link ThinLTO link of the
  binary that actually ships exist nowhere else.

So: Linux answers "is the code correct?", Windows answers "does the shipping toolchain build it?" —
with its Debug leg's checked iterators as a second correctness check.

**Two properties of the shipping image are asserted rather than assumed**, both because the failure
is a green build (#513):

- **Hot-code alignment.** `Test-CodeAlignment.ps1` reads the linker map `CMakeLists.txt` emits on
  every link and requires `pvs` and `quiescence` at `%64 == 0`. It runs in `Validate-PrePR.ps1` on
  Build and Engine tiers and on the Windows Release CI leg. `-falign-functions=64` survives only while clang-cl
  keeps translating the spelling *and* link-time codegen keeps honouring `align 64`; without it the
  two land at `%64 = 16` and `48`, and the aligned share falls from 92.7% to 22.9%.
- **Release reproducibility.** `Test-ReleaseReproducibility.ps1` builds repeatedly into one build
  directory and byte-compares this project's objects and both executables — `-Mode Determinism` (two
  uncached builds) or `-Mode Cache` (an uncached reference, a cold build that populates a private
  cache, then one served from it, which is the property the local compiler cache rests on). **Cache mode's
  reference is uncached deliberately:** cold-cached against warm-cached compares a cache entry with
  the copy it was made from and passes whatever the cache returns. Two full builds, three in Cache
  mode, so neither runs automatically: run them after a build-configuration or toolchain change.
  `-Mode CrossPath` (two worktrees at different path lengths, the gate for a cross-worktree cache)
  runs in CI: [`CI.md` → Cross-path gate](CI.md#the-per-pr-gate-build-and-testyml).
  Release rests on a different basis from #381's Debug one — under ThinLTO the compile-side `/Brepro`
  is inert and identity comes from frontend determinism, while the linker-side half settles the PE —
  and **the compile flag must stay** for the non-LTO compile edges that do emit COFF.

**TSan runs per-PR and has no suppression file — the empty suppression list is the finding.**
Every `TranspositionTable` entry access is a relaxed atomic, and `clear()` runs only while no search
stores. The survey that set this rule predates the lock-free table: at `Threads=1/4/8` across six
configurations plus the fast tier it reported **zero races**, verified against a deliberately
injected race that TSan did report. The lock-free table's own evidence is the job itself. So the job
gates on any finding at all. If a suppression is ever added it must name why that race is
tolerated — a permanently suppressed sanitizer looks like coverage and is worse than none.

**A change that claims to preserve behaviour is gated by fixed-depth equivalence, and the gate is
`Scripts\Compare-SearchEquivalence.ps1`.** It compares every per-iteration `info` line and `bestmove`
between two binaries at `Threads=1`, with only `time` stripped. Comparing the final line alone is a
weaker check that has already been written by hand and shipped: two builds can agree on the answer
and disagree on how they reached it, which for a refactor is exactly what is under test. Measured on
a deliberate one-constant LMR change, all six positions diverged four to five iterations before the
score, the PV or the best move did.

The trap is the *baseline*, not the comparison. Restoring a file list over the working tree cannot
restore a file the baseline never had, so a new file stays in the tree and is compiled into the
"before" build — and `CMakeLists.txt` globs with `CONFIGURE_DEPENDS`, so a stray new `.cpp` is picked
up silently. Use `-BaselineRef origin/main`, which builds a whole tree at that ref in a throwaway
worktree and caches it per commit; the first run costs a build, later ones are seconds. Where node
counts change by design — an evaluation or ordering change — this answers nothing, and `Run-Bench`
plus an SPRT is the route.

The measurement builds, `-DSTRAT_TT_STATS=1` and `-DSTRAT_SEARCH_PROFILE=1`, must be node-identical to
the default build of the same commit. Check one with `-Before <default exe> -After <measurement exe>`:
the script compares the search profile's lines only when both builds print them.
`Scripts\Compare-SearchProfile.ps1 -Before <profile exe> -After <profile exe>` reads those lines: it
shows where two profile builds' trees differ, pooled, by endgame group and per position, and refuses
a default build on either side.

**The perftcheck corpus stays a local instrument and is not a CI leg.** The sweep of all 142,953
positions found **zero disagreements on legally reachable input** (and flagged 73 illegal), so as a
gate it would be a regression tripwire rather than a discovery tool. That role is already filled by
`perft test` in the Build tier and the depth-7/depth-6 perft legs in `nightly.yml`. Against that it
costs ~25 minutes and an 84 MB binary to fetch or cache per run. Run it from
`Scripts\Run-PerftCheck.ps1` after `MoveGenerator`, make/unmake or FEN-parser work, and when a
periodic exhaustive statement is wanted. What would change this: a defect that the committed suite
misses and the corpus catches, which would make the breadth worth paying for continuously.

## Speed and nps

**The goal is measured positive Elo, not nps.** Speed is a means; it is not the objective, and
trading a little of it for more strength is a good deal when the trade is measured.

**`Run-Bench.ps1`'s aggregate nps is meaningless between builds whose evaluation differs.** The
aggregate is weighted by where the nodes were spent, and two evaluations search different trees — so
it measures the change in tree shape, not the change in per-node cost. Measured on #116: the
aggregate read **12% slower** while per-position nps ranged from −1.5% to −7.6% with one position
*faster*, because the candidate spent 8.6M → 13.8M of its nodes on `open-mid`, the slowest-nps
position in the suite. Two hypotheses were chased and discarded on the strength of that bogus number
before the per-position table explained it.

So: for an evaluation change, read the **per-position** nps column, treat it as an estimate rather
than a measurement, and let strength settle it — Elo already includes whatever the speed cost was.
The aggregate compares like with like only where the existing equivalence check applies: two builds
of identical source, which by construction visit identical nodes. Even there it carries a second
term.

**Code placement moves nps, and the build pins only its 64-byte alignment.** Two node-identical
builds run at different speeds when unrelated code ahead of the hot path changes size, because the
hot functions land on different cache lines, pages and branch-predictor slots. Measured on #556: a
144-byte shift of every hot function read **−3.90%** median over 9 pairs, and **+0.60%** once both
builds were relinked with a shared `/ORDER` to identical hot addresses. The swing goes both ways, so
it can invent a regression or hide a real one. A uniformly negative delta on a change that added no
per-node work is therefore not by itself a slowdown — relink both builds with a shared `/ORDER`
(`New-OrderedBuildPair.ps1`) and re-measure before concluding. `-falign-functions=64` in the
clang-cl build removes the part of this that lives *within* a cache line — it bounded the residual swing at ~0.2% where an unaligned build
read ~0.5-1% (#578) — but a size change still moves hot code across cache sets and pages, which is
the larger half and why the `/ORDER` step stands. Whether to pin placement itself is open (#555).

**Check which tree the nodes moved to before believing an nps change.** `Run-Bench.ps1` reports the
main tree and the quiescence tree separately (`main nodes` / `qs nodes`) alongside the total. If the
two columns move in opposite directions the change relocated work rather than adding or removing it,
and nps says more about the split than about speed — read the **wall clock**, which no relocation can
distort. Measured on #306: nps read −37% while the wall clock rose 28% and the main tree *shrank*
19%, because the quiescence tree grew 34-43%.

This is worth stating because the counters used to hide it. Until #312 `nodes_searched` counted
`pvs()` move edges only, so every move searched inside quiescence — 12.1% of the true total on the
bench suite at depth 12 — reached the nps denominator's time but never its numerator's count, which
alone understated nps by 13.8%. Any node count or nps recorded before 2026-08-16 is main-tree only
and is not comparable with one taken after; wall clock is unaffected and comparable throughout.
Contract 2 (2026-09-13, #402) likewise drops moves `DoMove()` rejects and moves frontier futility
skips from `main nodes` — 16–43% per bench position at depth 12, 27% overall; `qs nodes` and wall
clock are unchanged, so compare node counts and nps only within one contract.
Never *derive* a time-to-depth as `nodes / nps` across two runs: that error put two wrong figures
into `Measurements/local.md`'s #237 rows, one of them sign-inverted.

Read the `main nodes` column as *the main tree including its frontier*: a quiescence root is a
`pvs()` call at depth 0, so the edge into it is a main-tree edge and only the capture chain below it
lands in `qs nodes`. The two columns sum with nothing counted twice — but they are not a complete
census of nodes visited, and the gaps are unmeasured; see `MEASUREMENT_CONTRACT` in
`StratEngine/UCIHandler.cpp` for what neither column sees.

**Use the right instrument for the size of the effect.** From this project's own data — the clang-cl
migration measured +23.32% nps → +40.28 Elo at 10+0.1 — roughly **1% nps ≈ 1.7 Elo**. That is
*below* the ±3.5 Elo the 20,088-game strength lab resolves, so:

| Effect size | Instrument |
|---|---|
| Under ~5% nps, node-identical | `Compare-Bench.ps1`; `-Control` for a speedup claim. An Elo match cannot resolve it at any affordable game count |
| A strength change | `Run-EloMatch.ps1` locally, or the CI strength lab |

Trying to Elo-measure a 1% speed change is not diligence; it is a match that cannot answer the
question asked of it.

**Anything that adds per-node work gets a `Run-Bench.ps1` pass** — evaluation terms as much as
compiler flags. Eval terms are where nps actually goes; scrutinising a 1% flag while adding terms
unmeasured is the wrong emphasis. Take repeat runs: a single pass has already produced a 12% outlier
on this hardware, and per-config spread is normally 0.27-1.11%.

**Pricing one term, and what a cache has to beat.** To ask what a single term costs per node, make
the build compute it **twice** per call and read the delta — the tree is unchanged, so node counts
stay identical and the aggregate stays valid. Route an argument through a `volatile` first, or the
optimizer proves the second call redundant and prices half of it (measured on #131: 2.35% before
defeating CSE, 3.81% after). The figure brackets rather than pins the cost — the second call runs
with warm caches, which understates, and with an opaque argument the compiler cannot constant-fold,
which overstates.

What that method established, and what it is worth carrying: **a cache here must remove more than
~4% of total work to break even.** #131 cached `eval_king_pawn_cover` on an exact pawn + king-square
tag, hit 67-78%, and measured **-0.7% to -0.3%** — two probes per evaluation into a table larger
than L1 cost about what the scan they replaced cost (~2-3% of runtime). Our terms are single
bitboard loops of a few dozen cycles, so the payload has to be much larger than one term before a
probe amortises. Price the term first; propose the cache second.

#837 then cleared that bar: both pawn terms priced at 7.37% together, cached under one probe of a
pawn-only tag with each colour's cover keyed on its king square inside the same 64-byte entry, for
**+4.60% nps** [+4.29%, +4.90%] at 1,024 entries per thread (4,096: +4.64%; 16,384: +3.97%).

**Building the "before" binary.** A bench comparison needs two binaries, and two builds of the same
worktree cannot coexist — the second overwrites the first in `build/<preset>/`. `Run-EloMatch.ps1`
solves this internally for tag-resolved references; by hand, for `origin/main` or any other ref:

```powershell
git worktree add --detach <main-repo>\.claude\worktrees\bench-ref origin/main
pwsh -ExecutionPolicy Bypass -File <...>\bench-ref\build.ps1 main
Copy-Item <...>\bench-ref\build\windows-clang-cl\StratChessEvolved.exe <repos>\StratChessSupport\EngineTesting\bench-main-<sha>.exe
git worktree remove --force <...>\bench-ref
```

**Copy the exe out before removing the worktree** — that is the step that makes it survive. Then run
`Run-Bench.ps1 -Exe` once per binary. Both sides come from clang-cl, the only Windows
toolchain.

**A measured slowdown needs a stated benefit that outweighs it**, in correctness, robustness,
maintainability or clarity — written down in the PR, not assumed. A slowdown with no such statement
is a regression regardless of how small.

One caveat worth carrying: the +40.28 Elo result implies ~133 Elo per doubling against a textbook
~60, and the recorded explanation is the time control — speed is amplified at 10+0.1, where the
engine is often one iteration short. The 1.7 Elo/1% figure is therefore an upper bound tied to how
strength is measured here, not a universal constant.

**Bench understates a change to TT memory latency.** A bench search barely fills the table, so most
probes hit cache; over a game the table fills and probes go to DRAM. #776's bucket prefetch read
**+3.2%** on `Compare-Bench` (clang-cl) and +3.2% on GCC, but the lab games searched **+0.13 plies**
deeper at equal time against +0.02 for an eval change's null run. At an effective branching factor of
1.8-2.1 that is **+7-10%** effective speed, and the gain grew as games went on. At the 1.7 Elo/1%
rate above, that predicts +12-17 Elo; the lab measured +16.6 +/- 3.1. So for a TT or memory-latency
change, read the bench figure as a lower bound and let the lab size it.
`Scripts/compare_lab_depth.py <run dir>` reads a lab run's effective speed from its PGNs.

### Profiling: where the time goes

`Run-Bench` says *that* time changed. A sampling profiler says *where* it goes, and that sets the
ceiling: no speedup of an area can buy more than that area's share of runtime. Write down the shares
you expect before you look, or the profile cannot surprise you (#719). Both platforms drive the
`Run-Bench` positions over UCI at `Threads=1` and fixed depth. The driver must read stdout until
`bestmove`, because a piped `go` returns immediately.

**Windows (clang-cl, what ships). No elevation needed.** `Scripts\Measure-CpuProfile.ps1 -Before
<ref> -After <ref>` does it: two worktree paths or commits in, a markdown table of per-area shares
out, with the baseline's run-to-run spread as the noise floor. `-Callers <regex>` splits one symbol's
samples by caller. Its `-?` help carries the traps it encodes: Release writes no PDB and LTO hides
`pvs`, `quiescence` and the TT functions behind unrelated public symbols, so it builds a `/Z7`
variant; collection costs about 30% nps, so shares are approximate.

**Linux (WSL Ubuntu-26.04, GCC 15, the strength lab's build).** The same script with `-Linux`;
its `-?` help carries the WSL traps. No `-Callers`: it records no call graphs. For a stack view by
hand, add `--call-graph dwarf` to `perf record` and `-g caller` to `perf report`.

**Reading the two side by side.** The platforms differ in more than codegen: clang-cl inlines the
TT probe into `pvs`/`quiescence`, so its cache miss shows up as search time. Windows is authoritative for
anything that ships; the Linux profile is the strength lab's.

## Threat model

**This engine is not network-facing and crosses no privilege boundary.** Input arrives from a chess
GUI the user launched, from `fastchess`, or from files in this repository. There is no attacker.

The goal for external input is therefore **robustness, not security**: malformed input produces a
clear diagnostic and a clean exit rather than a crash, a fail-fast, or a silently wrong answer.
Exploit mitigation is a cheap secondary at best.

Consequences, so this is not re-litigated each time:

- Hardening work is judged on whether it turns undefined behaviour into a diagnosable error. #178 is
  the worked example.
- **Exploit mitigations need a reason beyond "it sounds prudent."** `/GS`, ASLR and DEP are on by
  linker and compiler default, cost nothing to keep, and stay. Control Flow Guard was declined
  (#218): it defends against an attacker this project does not have, and would cost nps that buys
  Elo. A mitigation that is free is still not automatically worth adopting.
- Anything that *would* change this model — accepting input over a network, running untrusted
  engines in-process — reopens the question rather than being covered by it.

---

# Part 3 — The environment

## Working in Visual Studio

Open the repo as a **folder**, not a solution — VS reads `CMakePresets.json` and offers the presets
in its configuration dropdown. **Run `build.ps1` once for a preset before configuring it in VS.** The
presets name no compiler ([Pinned LLVM toolchain](#pinned-llvm-toolchain)): on a tree `build.ps1`
configured, VS keeps the pinned clang-cl the cache records, and on a fresh one CMake picks `cl.exe`,
which `CMakeLists.txt` refuses.

Debugger arguments and working directory live in `.vs/launch.vs.json` (gitignored). Set
`"args": ["game"]` for game mode, and **`"currentDir": "${workspaceRoot}\\StratChessEvolved"`** —
`game_settings.json`, `logs/` and the `Tests/` lookup all resolve against the working directory, and
`TacticalTestRunner` takes its *parent*, so only that directory satisfies all three. VS defaults to
the executable's own folder, which satisfies none of them.

---

## Support folders

Local material that stays out of git sits in `StratChessSupport\` beside the main checkout, shared
by every worktree. Losing a folder costs a re-run or a re-download, not correctness. Nothing there
is backed up.

| Folder | What | Used by |
|---|---|---|
| `DepSources\` | Shared checkouts of spdlog, nlohmann/json and Catch2, one per tag: [Dependency cache](#dependency-cache) | `build.ps1`, `Measure-CpuProfile.ps1` |
| `Deps\` | The pre-#860 FetchContent cache, sources plus build trees | builds of commits older than #860 (`-BaselineRef`, `-Before`) |
| `Sccache\` | Compiler cache for clang-cl builds: [Compiler cache](#compiler-cache) | `build.ps1` |
| `Toolchains\` | The pinned LLVM, one `llvm-<Version>\` per pin, and the `zstd-<Version>\` that unpacks it: [Pinned LLVM toolchain](#pinned-llvm-toolchain); the pinned `sccache-<Version>\` | `build.ps1`, `Measure-CpuProfile.ps1` |
| `Equivalence\` | Cached baseline builds | `Compare-SearchEquivalence.ps1 -BaselineRef` |
| `EngineTesting\` | fastchess, Stockfish, perftcheck, opening books, cached reference builds | `Run-EloMatch.ps1`, `Run-PerftCheck.ps1`, `analyze_external_quality.py` |
| `DesignRecords\` | Design docs, their cross-agent reviews and `.progress.md` ledgers, kept after the plan is deleted | Design records, below |
| `StrengthLabPgn\` | Annotated PGNs of strength-lab runs, one folder per run | `Sync-LabPgn.ps1` |
| `EvalDatasets\` | Position datasets from `measure_eval_error.py` and their analyses | kept by hand |
| `CpuProfiles\` | CPU-profile traces worth keeping, each with its matching binaries, one `<date>-<issue>\` folder per study | kept by hand from `Measure-CpuProfile.ps1` output |

The scripts name these paths themselves, so moving a folder means changing each script that names
it. **`DepSources\` can be moved or deleted freely**: it holds sources only, and a missing tag is
re-cloned. An existing build tree records the path in its `CMakeCache.txt`, so after a move delete
the build trees or reconfigure them with `-D STRAT_DEPS_SOURCE_CACHE=<new path>`. **Moving `Deps\`
moves only the `*-src` folders**, then deletes the old trees that use it: they record absolute
`*-build` paths, and moved whole they broke once the old path was gone (#768).

### Design records

`DesignRecords\` keeps every design doc after its plan leaves the tree. The records are for mining
past decisions and for retros, so a missed copy is tolerable and nothing is back-filled.

| Artifact | Name |
|---|---|
| Design doc | `<issue> - <name>.md` |
| Its `.progress.md` ledger | `<issue> - <name>.progress.md` |
| Its cross-agent review | `<issue> - <name>.review.md` |
| Its specialist domain review | `<issue> - <name>.domain-review.md` |
| A PR review | `<issue> - <name> - PR <n>.review.md` |

- `<name>` is the plan's kebab file name in `.claude/plans/`, e.g.
  `798 - singular-negative-extension.review.md`. A PR review with no plan uses a short kebab slug of
  the PR title. Without an issue, drop `<issue> - `.
- Records written under the earlier issue-title rule keep their names.
- **Written** when a doc is reviewed (the review, plus a copy of the doc as reviewed; skill
  `cross-agent-review`), and when a plan is closed (the final doc and its ledger, overwriting the
  earlier copy; skill `exec-plan`).
- **A redesign** (a decision reversed after a review or a measurement, as in #776's variant C
  becoming B) freezes the record before the rewrite: rename the doc and its review to `... v1.md`
  and `... v1.review.md`, and the rewrite records as `v2`. Answering review findings is not a
  redesign. The plan in `.claude/plans/` keeps its one path. v2 opens with one line on what v1
  decided or measured and why it was superseded.

---

## Dependency cache

Dependency **sources** are shared; what is built from them is not. Every build tree compiles Catch2
into its own `<tree>/_deps` (`CMakeLists.txt` forces `FETCHCONTENT_BASE_DIR` there), so presets and
worktrees never share a `Catch2.lib` (#860).

`STRAT_DEPS_SOURCE_CACHE` names the shared directory. `cmake/DependencySources.cmake` keeps one
checkout per dependency and tag in `<cache>/_deps/<name>-<tag>`, clones a missing one on first
configure, and points FetchContent at it. A pin bump therefore clones a new directory and leaves the
old one untouched; delete old tags by hand. Unset, each tree fetches into its own `_deps`, which
needs network on every fresh tree.

| Where | Value | Handed over by |
|---|---|---|
| `build.ps1`, `Measure-CpuProfile.ps1` | `<repos>/StratChessSupport/DepSources` | the environment variable, unless already set |
| `WslBuild.ps1` | `$HOME/strat-wsl-dep-sources` | `-D`, since the environment does not cross `wsl --exec` |
| CI | `build/dep-sources`, cached by `actions/cache` | workflow-level `env:` |

The environment is what lets an existing tree adopt the cache: Ninja's own re-run of CMake inherits
it. A non-empty value is cached in `CMakeCache.txt` and wins afterwards; moving it:
[Support folders](#support-folders). A bare `cmake --preset` from a shell without the variable fetches
privately, and that tree adopts the cache once a configure sees the variable.

Scripts that build an arbitrary older commit (`Measure-CpuProfile.ps1 -Before`, `WslBuild.ps1`) also
pass the old `FETCHCONTENT_BASE_DIR`, so a pre-#860 commit still finds its cache in `Deps\`; a
current commit ignores it.

---

## Compiler cache

`build.ps1` puts a pinned sccache in front of clang-cl for every local build:
`Scripts/SccacheToolchain.psd1` names the release, installed on first use into
`<repos>/StratChessSupport/Toolchains/sccache-<Version>/` like the LLVM pin, and its cache is
`<repos>/StratChessSupport/Sccache`, shared by every worktree. No manual install, no PATH entry.
Within one tree, deleting `build/`, reconfiguring, switching branches and bisecting all come back
warm: an all-hits rebuild of a wiped Release tree took 19 s including configure, against ~60 s cold.
A new worktree's first build hits what other worktrees stored (`SCCACHE_BASEDIRS_GIT_ROOT` below). CI never
uses it; the workflows keep their own ccache (`Docs/CI.md`), and `build.ps1` leaves a runner's
launcher alone.

**A miss costs more than no cache, and that is accepted** (#1157, `Measurements/build-cache.md`):
a full build with no hits takes ~10 s longer, Release 45 → 55 s and Debug 38 → 48 s. sccache
preprocesses every missed TU once more to hash it (~0.35 s alone, ~0.45 s added per TU in
total); direct mode's manifests are ~1 s of the ten, and turning them off is ruled out above. No
setting skips that pass, so a one-file edit pays ~0.5 s and a widely included header pays it
once per TU.

**Settings, all exported by `build.ps1` (`Scripts/CompilerCache.ps1`):**

- **Its own server port, 4227**, not sccache's default 4226. A server reads `SCCACHE_DIR` and the
  size cap once, at start, and a client uses whatever server holds its port, so another sccache on
  the default port (say for Rust) would otherwise serve these compiles from its own cache.
- **`SCCACHE_CACHE_SIZE=512M`.** Direct-mode manifests are a second LRU with the same cap, so the
  directory holds about 1 GB.
- **`SCCACHE_IGNORE_SERVER_IO_ERROR=1`.** A server that dies mid-build falls back to local compiles
  instead of failing edges.
- **`SCCACHE_BASEDIRS_GIT_ROOT=true`** strips each compile's own worktree root from the hash, so
  worktrees share entries. sccache reads it per compile: it lives in `build.ps1`'s process, never
  user-wide. Cross-worktree hits come from preprocessor mode, so a new tree still preprocesses every
  TU once; direct-mode entries stay per tree. A hit is only right if the object doesn't depend on
  the tree's path: an absolute path in a string literal is stripped from the hash and served to the
  next tree. The cross-path gate (`Docs/CI.md`) checks that property, per PR only on a build-configuration
  change and nightly on `main`. Measured saving:
  [`Measurements/build-cache.md`](../Measurements/build-cache.md).
- **A mismatched server is stopped before the build.** When something listens on the port,
  `build.ps1` reads its stats and stops it if its version, cache directory or cap is not this
  build's; the next compile starts the right one. Without that, a new pin keeps talking to the old
  server with no warning. A refused connection costs nothing, so the check is free when no server
  runs.
- **`SCCACHE_DIR` and `SCCACHE_SERVER_PORT` count only as a pair.** Set both and `build.ps1` keeps
  them, which is how `Test-ReleaseReproducibility.ps1 -Mode Cache` gets a private cache. Either one
  alone is taken for your own sccache setup (say for Rust) and replaced, so this build neither
  takes over your server nor misses its own.
- **`STRAT_NO_COMPILER_CACHE=1` builds uncached:** `build.ps1` removes the launcher from the tree.
  The reproducibility gates set it.

**A hit would cost the object's dependency record, so the build does not use CMake's depfiles here.**
CMake passes clang-cl `-clang:-MD -clang:-MF<path>`, and a direct-mode sccache hit writes no
depfile (`mozilla/sccache#3155`; ccache, before it, did not decode `-clang:` at all). Ninja then
records **no** dependencies for the object, silently, and a later header change does not rebuild it
(#519). `CMakeLists.txt` puts the build on `/showIncludes` and `deps = msvc` whenever ccache or
sccache sits in front of clang-cl: include notes travel on the stdout a hit does replay. A check
wired into the build graph (`cmake/CheckNinjaDepsRules.cmake`) fails the build if a CMake upgrade
quietly restores the GCC-style path. It runs for bare `ninja` and `cmake --build` too, which
bypass `build.ps1`'s `Assert-ArtifactFresh`. When to remove the override:
`.claude/plans/retained/ccache-showincludes-dependency-records.md`, with `#3155` as the trigger now.

**One cache must never see both depfile modes.** sccache does not hash `/showIncludes`
(`mozilla/sccache#3156`), so an entry stored by a GCC-depfile compile would serve a `/showIncludes`
one with no include lines. Keying the override on the launcher keeps every sccache compile in the
`/showIncludes` mode, and `Sccache\` is a directory no GCC-depfile build ever wrote to. Don't point
another build at it.

The rest is non-obvious in these ways:

- **The launcher is recorded at configure time**, and `build.ps1` configures only when
  `CMakeCache.txt` is missing. So it compares the tree against the pin on every build and
  reconfigures in place when they disagree, printing why: a tree configured without a launcher, a
  ccache tree from before #1140, a tree naming an older pin. Ninja then rebuilds once, since the
  launcher is part of every compile command line.
- **It is recorded as the full path of `sccache.exe`** in its versioned directory, so a bare `ninja`
  needs nothing on PATH, and a pin bump reads as a stale launcher rather than a path that is gone.
- **Only launchers `build.ps1` set are ever touched**: `ccache` and a pinned
  `Toolchains/sccache-*/sccache.exe`. A tree configured for a wrapper of your own, your own sccache
  included, is reported and left exactly as it is.
- **No clang-cl version check.** sccache keys on the compiler's content, memoised per server by
  path and mtime, and every LLVM pin lives in its own versioned directory, so a new compiler is a
  new path. Only an in-place swap at one path and mtime would hit stale.
- **A comment-only edit can return an object with stale CodeView checksums** in Debug (#1142). ccache
  had the same hazard; Release has no CodeView in its objects.
- **ccache was dropped from local builds** (#1140): `base_dir` shares nothing across worktrees here
  (0 of 142 hits in the 2026-12-21 probe), and Windows was stuck on ccache 4.14, since 4.14.1+
  refuses every clang-cl compile. `StratChessSupport\Ccache\` is no longer read and can be deleted.

---

## Pinned LLVM toolchain

Every Windows build compiles, links and resource-compiles with one LLVM release, pinned in
`Scripts/LlvmToolchain.psd1` with its archive digest and the member subset it extracts, each member
with its reason. Visual Studio still supplies vcvars, the Windows SDK, the MSVC STL, CMake, Ninja and
the major-22 lint tools; it no longer supplies the compiler (#1143).

- **Installed on first use, shared.** When `Toolchains\llvm-<Version>\` is missing or its stamp does
  not match the manifest, `build.ps1` installs it: download, digest check, selective extraction
  (`zstd` into Windows `tar.exe`), stamp, rename into place. ~270 MB and ~25 s, once per pin per
  machine; a concurrent install from another worktree is adopted. Old pins stay for builds of the
  commits that name them, and deleting one is always safe: it is reinstalled on demand.
- **No fallback.** A failed download, digest, extraction or `clang-cl --version` check fails the build
  and names the step. Two compilers that can each produce the shipping exe, with nothing saying which,
  is the failure the pin exists to prevent. Trying another version means editing the manifest on a
  branch ([`Dependencies.md` → The Windows toolchain](Dependencies.md#the-windows-toolchain)).
- **The compiler is named at configure, not found on PATH.** `build.ps1` passes `CMAKE_CXX_COMPILER`
  and `CMAKE_RC_COMPILER` from the pin, and `CMakePresets.json` names neither. It also drops every
  other LLVM directory from its own PATH (VS's, which vcvars appends, or a standalone install), so the
  optional tools CMake looks up (`clang-scan-deps`, `llvm-ranlib`) stay NOTFOUND instead of coming
  from another LLVM.
- **An existing tree reconciles itself.** A tree whose cached compiler is not the pinned `clang-cl` (an
  older pin, VS's, the bare `clang-cl` the presets once named) loses `CMakeCache.txt` and
  `CMakeFiles\` and configures afresh, saying so: CMake cannot switch compilers in place, so Ninja
  rebuilds that tree once.
- **A guard runs before and after every build.** A cache entry naming a `clang*`, `lld*` or `llvm-*` executable
  outside the pinned `bin` fails the build and names the entry; deleting the tree clears it.

`Scripts/LlvmToolchain.ps1` holds all of it, shared by `build.ps1`, `Measure-CpuProfile.ps1` and
`Install-LlvmToolchain.ps1`, the CI entry point.

---

## Two CMake settings that are load-bearing

- **`CMAKE_RC_COMPILER` is the pin's `llvm-rc`** — the Windows SDK `rc.exe` is the only tool in this
  chain that is not long-path aware, and fails with `RC1109` under a deep build path.
- **`/clang:` prefixes** on the warning and constexpr flags. clang-cl silently mistranslates the
  plain GNU spellings (`-Wall` is read as `/Wall` → `-Weverything`; `-fconstexpr-steps=` is dropped
  before reaching the frontend). A clean compile does not prove a flag arrived — check
  `cmake --build --verbose`.

---

## Raw CMake invocation (fallback)

`build.ps1` is the documented path: it imports the VS developer environment via `vswhere`, installs
the pin and then drives the presets. Use these only when driving CMake directly, from a **VS
Developer PowerShell** so `ninja` and `cmake` are on `PATH`, after one `build.ps1` run has installed
the pin. The configure names the compiler, since the presets do not:

```
$llvm = '<repos>/StratChessSupport/Toolchains/llvm-<Version>/bin'
cmake --preset windows-clang-cl -D CMAKE_CXX_COMPILER=$llvm/clang-cl.exe -D CMAKE_RC_COMPILER=$llvm/llvm-rc.exe
cmake --build --preset windows-clang-cl    # build every target
cmake --build --preset windows-clang-cl --target StratChessTests
```

Presets: `windows-clang-cl`, `windows-clang-cl-debug`, `windows-clang-cl-coverage` and
`windows-clang-cl-publish` (Release with `STRAT_RELEASE=ON`, for `release.yml`). clang-cl from the
pin is the only Windows toolchain; `CMakeLists.txt` refuses `cl.exe`, and `build.ps1`'s guard refuses
any other LLVM in a tree it builds. Every Windows configuration links the C++
runtime statically (`/MT`, `/MTd`), set in `CMakeLists.txt` rather than a preset (#924). Release
takes the UCRT from Windows (`ucrt.lib`): the static UCRT cost nps, and Debug keeps it.

Configuring is only needed when the build tree does not exist — Ninja re-runs CMake by itself when
`CMakeLists.txt` or `CMakePresets.json` change. Add `--verbose` to `cmake --build` to see the real
compiler command lines, which is the only reliable way to confirm a flag actually reached the
compiler rather than being silently dropped.

---

# Part 4 — When something breaks

## Worktree removal gotchas

All three are handled by `Remove-Worktree.ps1`; they still apply when doing it by hand.

- **Never remove a worktree from inside it.** git deregisters it but cannot rmdir its own cwd, so
  the leaf survives with no `.git`, and the shell's cwd gets stuck pointing at it while git commands
  silently resolve against the *outer* repo. If you hit this, use absolute paths / `git -C <path>`
  and don't trust `pwd`.
- **A locked directory is not a failure.** On Windows git often deletes every file but cannot rmdir
  the folder while a process holds it open. Deregister and carry on to the branch deletion —
  stopping there is how orphaned branches accumulate.
- **Detached worktrees keep a sibling branch.** Claude Code auto-mode worktrees are detached with a
  `claude/<dir-name>` branch parked at the same commit; removing the directory alone leaves that
  branch behind. For a worktree created via `EnterWorktree`, `ExitWorktree(action:"remove")` is
  cleanest.

`Remove-Worktree.ps1` verifies the branch is an ancestor of `origin/main` before deleting anything,
so a **squash-merged** PR is reported rather than deleted — its commits are not ancestors even
though the content landed. Confirm the merged PR's `headRefOid` equals the branch tip and re-run with
`-AcceptUnmerged`. Dirty files still block removal; only `-DiscardChanges` deletes them.

`Get-Worktrees.ps1` also reports directories under `.claude\worktrees` that are absent from
`git worktree list` — the residue of a half-succeeded removal, which no other cleanup path can see.
For such a directory, `Remove-Worktree.ps1 -Name <directory> -Branch <branch>` deletes the branch
after verifying the merge. Git cannot remove an unregistered directory, so the script reports it;
check its contents, then delete it. If both the registration and directory are
already gone, `Remove-Worktree.ps1` refuses the name, even with `-Branch`; use
`Remove-MergedBranches.ps1` for the remaining branch. This keeps worktree cleanup tied to a
worktree target.

For a Codex-managed worktree, use the registered checkout path printed by `Get-Worktrees.ps1`:

```powershell
pwsh -ExecutionPolicy Bypass -File <main-checkout>\Scripts\Remove-Worktree.ps1 -Path <registered-worktree-path> -SyncMaster
```

`-Name` also accepts the parent directory name above the repository checkout when it is unique.
Codex may assign that directory an ID unrelated to the task or branch name. The parent can retain
Codex metadata after Git removes the checkout; leave that parent to Codex. A Codex task attachment
can still point at a checkout after external removal, so check Git's registry before trying to
reuse the attachment.

---

## Reproducing a sanitizer finding

There is no preset and no `build.ps1` verb: `-fsanitize=` is refused on clang-cl, so this
only ever runs on Linux. On WSL, the export-and-extract route, with Nightly's `sanitize-extended`
configuration:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DSTRAT_SANITIZE=address,undefined -DSTRAT_STDLIB_DEBUG=ON
cmake --build build --target StratChessTests --parallel
./build/StratChessTests            # the whole suite, as Nightly runs it; '~[slow]' for the fast tier
```

Run it before merging a change to the sanitizer or Catch2 wiring in `CMakeLists.txt`: no PR job
builds this configuration any more.

`STRAT_SANITIZE_RECOVER=ON` is the one deliberate exception to that invocation. It drops
`-fno-sanitize-recover=all`, so the run reports everything it finds instead of aborting on the first
hit — useful when surveying, and useless as a gate, because a recovering build exits 0 with the
findings only in the log. Pair it with `ASAN_OPTIONS=halt_on_error=0`. CI leaves it off.

Extract onto native ext4. Building over `/mnt/c` works since WSL 3.0.4, but a Release
`StratChessTests` build there took 152 s against 71 s on ext4, and 243–277 s with `virtiofs=true`
(#773). Before 3.0.4 it failed in
`FetchContent` with `configure_file: Operation not permitted`.

---

## Runtime output files

The [Engine guide](EngineGuide.md#logging-and-runtime-files) owns runtime log locations,
creation conditions and logging examples. For telemetry field meanings, see its
[output reference](EngineGuide.md#interpret-search-output); measurement procedures remain here
and in [measure-strength](../.claude/skills/measure-strength/SKILL.md).
