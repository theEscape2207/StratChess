# Retain the newest main compiler archives — Design

**Issue** #1190

## Goal

Free shared Actions cache space occupied by superseded main archives. PR closure
can precede a merge build's saves and misses Nightly entirely.

## Review focus

- D1 — Can a PR or fork reach a write token or supply executable input?
- D2–D3 — Can a partial build, page boundary or racing reader lose a useful archive?

## Scope

Add one independent workflow. Correct the five-key count in the closed-PR
workflow and explain both cleanup policies in `Docs/CI.md`. Leave PR cleanup,
writers, restore keys, caps (#1191), lab scheduling and required checks unchanged.

## Decisions

### D1 — Sweep after each writer

Use `workflow_run` completed on main in `theEscape2207/StratChess`. Require the upstream head repository to
match this repository and the head branch to be main. Accept only Build and test
pushes or Nightly schedule and workflow_dispatch events. A success filter would
miss saves from successful jobs in failed runs. Only the five-minute cleanup job
gets `actions: write`. Run inline Python using the standard library, without
checkout, artifacts or interpolation of upstream data into code.

### D2 — Require evidence of a replacement

Collect all main pages in creation order with `gh api --paginate --slurp` before
any delete. Defer the sweep on repeated IDs because pages may have shifted.
Recheck the exact ref and full-match the six families in #1190 with an ASCII
decimal run suffix. Group by family and nonempty cache version. Keep the maximum
UTC creation time then numeric ID, regardless of the run that triggered cleanup.
Ignore unclassifiable rows. Skip groups with invalid ordering data and exclude
malformed deletion candidates. A run ID alone cannot prove a job published.

### D3 — Limit races

Take one UTC cutoff five minutes before sweep start. Defer older generations
unless both creation and last access precede the cutoff. A restore starting
after listing can still race deletion. Delete by positive integer ID only,
using the REST status to count 404 as already gone and fail on other errors.
Log ref, keys, IDs and totals, crediting bytes only for successful deletes.

## Assumptions I cannot verify from the code

A read-only main listing with five entries per page returned 22 entries across
five pages and showed fractional UTC timestamps. Actual token permissions and
restore behaviour need the first post-merge runs. Grace reduces exposure but
offers no guarantee of uninterrupted reads or a fixed storage ceiling.

## Invariants

No mutation outside the six main families. Every observed family/version keeps
its newest archive even without a new save. Repeating a sweep on unchanged
survivors within grace succeeds without further deletes.

## Validation

Replay the live listing without writes. Exercise the workflow with mocked pages
and deletes covering split groups, mixed refs and versions, invalid keys and
metadata, timestamp ties, lone seeds, recent reads and writes, empty and repeat
sweeps, 404 and other errors. Check the event matrix including forks and PRs.
Run both workflow guards, Build-tier validation and required CI. No Elo run
applies because engine inputs stay unchanged.

After merge compare logged IDs with listings after main and Nightly, subsequent
restores and closed-PR scope. Track bytes, restored keys, available hits/misses
and Build durations over seven nights and repeated PR pushes to isolate cold
restores from slow compiles and identify residual pressure.

## Cost

50–200 lines across three workflow/doc files. One full Build-tier review
(#624 pilot estimate 170–270k tokens, 3–5 minutes). No optional checks or dependencies.

## Harvest

| Decision | Destination |
|---|---|
| D1 triggers and permissions | Workflow job guard and CI guide |
| D2–D3 retention and race limits | Workflow comments and CI guide |
| Replay results and follow-up checks | PR test plan |
