# Tapered tempo term — Design

**Issue:** #1025

## Goal

`Evaluate()` gives nothing for being on move. Measured against Stockfish, the static evaluation undersells
the mover by about +25 cp in the opening, +18 in the middlegame and +1 in the endgame (interval −10 to +12),
and the correction tables have learnt a side-to-move offset of about +25 cp to make up for it (#1025 triage
comment). This adds the missing term explicitly, tapered, behind an option that defaults to 0, so the lab can
say whether an exact offset beats the learnt one.

## Review focus

- **D2, the interaction with correction history.** The tables already supply most of the offset and give back
  about three quarters of any added term. A flat 20 cp moved the quiescence stand-pat by about 6 cp. The tapered
  term averages about 10 cp over the eval-error positions (18 opening, 10 middlegame, 3 endgame), so its net
  shift is nearer 3 cp (extrapolated, not measured). This decides whether the change pays.
- **D1, shape and size.** 20 cp to 0, on piece-count phase.

## Scope

**This change will:**

- Add a side-to-move term to `Evaluate()`, worth `TempoBonus` centipawns at full phase and 0 at phase 0.
- Add the `TempoBonus` tuning field (UCI and JSON), default 0, range 0 to 100.
- Give the term its own row in `Breakdown()`, and make the UCI `eval` command use the configured value.
- Teach `Scripts/measure_eval_error.py` the new row. Its parser checks that the rows sum to the total.

**This change will not:**

- Change the score at the default of 0.
- Retune correction history, or any pruning margin, around the new term.
- Ship a non-zero default. That is a follow-up decided by the lab result.

## Decisions

### D1: Tapered, 20 cp to 0 (owner decision)

`BlendPhase({T, 0}, phase)`. Rejected: a flat 20 cp, which lies outside the measured endgame interval and
would reward the move in zugzwang-prone endings. Rejected: a 10 cp arm, whose net shift of about 2 cp the lab
cannot resolve.

### D2: Correction history stays as it is

The tables learn `search value − corrected eval`, so they adapt to the term without a change. Rejected:
exempting or retuning them, which would put two changes in one measurement.

### D3: Added to the white-POV sum before the endgame scale

The sum gains `+t` with White to move and `−t` with Black to move. A scaled ending then shrinks the term with
everything else. Positions at scale 0 return the dead-draw score earlier and stay exact. Rejected: adding it
after the sign flip, which pays the unscaled bonus in an ending the scale calls nearly drawn. The choice is worth
about 3 cp at most at a bonus of 20, since every scaled class is at phase 5 or less.

### D4: The evaluator takes the value at construction

`explicit Evaluator(int tempo_bonus = 0)`. `AIPerplex` builds its evaluator from the tuning in its constructor
(after validation) and again in `SetTuning()`, which is idle-only, so no search thread can see the value change. Rejected: a
setter, which any caller could reach mid-search. Rejected: passing the value to every `Evaluate()` call, which
touches six call sites for a value that is fixed during a search.

### D5: `eval` reports the configured term

`cmd_eval` builds its evaluator from `ai_->Tuning()`, replacing the handler's own unconfigured one. Otherwise
`eval` would print a score the search does not use. It still shows no contempt, since that depends on the
root colour of a search.

## Assumptions I cannot verify from the code

- **The Stockfish offsets apply to our centipawn scale.** They come from a different scale and predate
  correction history. They support the sign and the phase pattern, not the size. Settled only by the lab.
- **The tables absorb about three quarters of the term in play.** Measured at depth 11 on 12 games, not at
  lab time controls. Not verified further: the lab measures the net effect directly.

## Invariants

- At `TempoBonus=0` the search is node-identical to `main`.
- A position and its colour mirror score equally at any value.
- A dead draw (scale 0) returns the dead-draw score at any value.
- The term is 0 at phase 0.
- The `Breakdown()` rows sum to `Evaluate()` at any value.
- A changed value clears the TT, which stores raw evaluations. `SetTuning()` already does this.

**Pruning margins.** A capture or quiet hands the move over, so the child's score, seen from the parent, loses
`2t` against a parent evaluation that includes `+t`. Delta and frontier futility therefore get up to 40 cp of
extra slack, the safe direction. Reverse futility compares the mover's evaluation with beta and prunes up to
20 cp sooner where the tables have learnt nothing, against a margin of 100 cp per ply. A null move hands the bonus
to the opponent, so it cuts less often, which is safe but costs nodes. The side to move at the leaves alternates
between iterations, so a net shift can widen the odd/even score swing by up to twice its size, against an initial
aspiration window of 25 cp.

## Validation

Engine tier.

- **Unit tests:** mirror equality, dead draws, the phase endpoints, the scaled case and the row sum, each at a
  non-zero value; the option reaches both the search's evaluator and `eval`.
- **`Compare-SearchEquivalence.ps1`** against the merge base: identical node counts and best moves at 0.
- **Tree at 20:** fixed-depth node totals and aspiration fail-lows at 20 against 0, before the lab. Diagnostic only.
- **Bench:** paired nps against the merge base at 0, since the arithmetic runs at every value.
- **Lab:** one arm, `TempoBonus=20` against the same commit at 0, `Threads=1`, 10+0.1. The issue approved
  SPRT [0, 3]; the owner has since chosen a fixed Max batch (±2.6 Elo).
- **Keep or delete:** Elo − err > 0 makes 20 the permanent value, as a constant without the option. Anything
  else deletes the term and its option. Deleting means "not shown to pay", not "worth nothing": a true +2 Elo
  passes only about one time in three.

## Cost

- **Size:** over 200 lines with tests and docs; about 30 lines of engine code.
- **Blast radius:** Engine tier. No gate or skill changes.
- **Review:** one domain review of this document, one of the diff, one full code review.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| Why the term is tapered, and applied before the scale | comment on the term in `Eval.cpp` |
| Configured at construction, never mid-search | sharing contract in `Eval.h`; `Docs/EngineContracts.md` |
| Option meaning and range | `SearchTuning.def` |
| Lab result and the keep/delete outcome | `Measurements/ci-per-change.md`, `Docs/Changelog.md` |
