# Correction history: non-pawn keyed tables — Design

**Issue:** #1026

## Goal

Correction history learns the static eval's error online, keyed only by pawn structure. Since PR #1023 it reads at **+58.55 ±2.73**. A pawn key can learn only the error that correlates with pawn structure. Error that comes from piece placement (king exposure, rook activity, a misplaced minor) averages out inside a pawn slot. Our eval has little positional range, and that is exactly the error a placement-keyed table could supply. Other engines found per-side non-pawn keys the most useful next key after pawns.

## Review focus

- **D3, how the tables combine.** The non-pawn entries add to the pawn entry, clamped to the pawn-only cap. When the non-pawn slots are warm the correction reacts faster, which is the confound left in the arm.
- **A2, does the non-pawn part learn real error?** The probe is the residual at admitted update frames, plus the non-pawn part's signed mean against its mean |·|. A rising share of non-zero reads proves nothing.
- **D2, recomputing the key per read.** Is the cost low enough that incremental maintenance in `Board` isn't needed?

## Scope

**This change will:**

- Add two non-pawn tables to `CorrectionHistory`, one keyed on white's non-pawn pieces and one on black's (king included), each indexed by side to move.
- Add the runtime option `CorrectionHistoryNonPawnWeight` (spin, default 0 = off).
- Pass the board's bitboard array to `CorrectionHistory` instead of the two pawn bitboards.
- Add two profile-build `CorrectionStats` readings for A2: the residual at admitted update frames, and the non-pawn part's signed and absolute read means.

**This change will not:**

- Add the material-signature key (#1026 item 2). That is a separate arm after this one resolves.
- Change the update gate (`correction_update_allowed()`), the update site, the bonus rule, the grain, or which consumers read the corrected eval.
- Add incremental key maintenance to `Board` (D2).
- Change the TT's raw-eval contract.

## Decisions

### D1: One class, with the table extracted

The storage and gravity update move into a private `CorrectionTable` (an int16 array `[NUM_COLORS][kSlots]` indexed by side to move and the top 14 bits of a 64-bit key). `CorrectionHistory` holds three of them: `pawn_`, `non_pawn_[WHITE]` and `non_pawn_[BLACK]`. `correction()`, `entry()` and `update()` take `(eColor side, const Board::TBitboards&, int grain, int non_pawn_weight)`, so a caller cannot read one key and update another.

Rejected: three `CorrectionHistory` instances in `ThreadData`. That would spread the "one residual, every table" rule across `pvs()`'s update site and both read sites.

Memory: 64 KiB per table, 192 KiB per thread, still cleared at the same points (new game, `SetTuning()`).

### D2: Recompute the key from bitboards at each read and update

`non_pawn_hash(bb, color)` uses multiply-xor like `pawn_structure_hash()`, one odd constant per piece type: `(N·c1 ^ B·c2 ^ R·c3 ^ Q·c4 ^ K·c5) · c6`. It is computed at the cached `pruning_eval()`, at the update, and at quiescence's stand-pat, and only when the weight is non-zero. That is five multiplies and an xor chain per key, two keys per read.

Rejected: an incremental Zobrist-style key in `Board`. It would add work to every DoMove/UndoMove, including the many nodes that never read a correction, and grow the undo record. If the bench (Validation) charges the recompute more than ~1% nps, the incremental key becomes a follow-up. It would not change this design's semantics.

### D3: Additive, clamped to the pawn-only cap, shared residual

`correction = clamp((128·pawn + w·(np_white + np_black)) / (128·grain), ±kLimit/grain)`, with `w = CorrectionHistoryNonPawnWeight` in [0, 128]. At w = 128 a non-pawn table counts as much as the pawn table. Every table gets the same bonus from the same residual, `best_value − corrected_eval`. A bias the pawn slot already carries therefore leaves no residual for the others to learn.

- An empty non-pawn slot adds nothing, so the pawn correction stays whole wherever the placement keys are cold.
- The clamp keeps the pawn-only cap, kLimit / grain (128 cp at grain 8).
- Where all three slots are warm, one bonus moves the correction 1 + 2w/128 times as far as the pawn slot alone: twice at w = 64. This is the one confound left in the arm.

Rejected:
- **A normalised weighted mean, `(64·pawn + w·(np_w + np_b)) / ((64 + 2w)·grain)`.** This was the reviewed design. The diff review found that a non-pawn key changes with most piece moves, so most of its reads hit an empty slot, and the mean cut the correction to about a third. Bench node counts at w = 64 matched w = 0 at grain 24, and qsearch correction rms fell from 21.9 to 13.5 cp. The arm would have tested a smaller correction, not the keys.
- **An unclamped sum** (design domain review, finding 1). It raises the cap to 384 cp at w = 64, above every futility margin the correction shifts.
- **A weight per non-pawn table.** White's and black's pieces are symmetric under colour flip.
- **Updating each table with its own error** (residual + its own entry). Each table would then learn the whole bias.

### D4: Weight 0 is node-identical to main

At w = 0, no non-pawn key is computed and no non-pawn table is read or written. Search equivalence at defaults is therefore the gate for the refactor in D1. The lab measures w > 0 through `candidate_uci_options`, so the binary that plays is the one that merges.

## Assumptions I cannot verify from the code

- **A1: the gain other engines saw transfers here.** Not verified. The lab run is the verification.
- **A2: the non-pawn tables learn real error, not a common offset.** Slot density comes from siblings, not from the two-ply window. The table is indexed by side to move, so black's key read at a white-to-move node and at a black-to-move node falls in different entries. But every non-capturing reply from black keeps white's key, so the children of one node share `np[WHITE][stm]`, and pawn moves keep both keys. Not verified. The profile build settles it on one lab game's positions with a warm table: the mean |best_value − corrected_eval| at admitted update frames, w = 64 against w = 0 (it must fall), and the non-pawn part's read-weighted signed mean against its mean |·| (a signed mean near the mean |·| means an offset, not structure). Both need two new `CorrectionStats` fields (Scope). A pawn-only residual recorded on the same frames compares the two on one tree.
- **A3: recomputing the keys is cheap enough to keep D2.** The cost is mostly two random loads per read into tables outside L1 (192 KiB per thread), and with stand-pat correction that is at every quiescence node not in check. Bench cannot settle 1%: the option reshapes the tree, and bench spread is ~2%. The lab Elo already includes the cost, so A3 does not gate the arm. A per-node nps drop past ~2% on `Run-Bench.ps1` (one binary, with and without `-UciOption CorrectionHistoryNonPawnWeight=64`) only opens the incremental-key follow-up.

## Invariants

- At w = 0, node counts and best moves are identical to `origin/main`.
- The update stays below the per-move abort guard, so an aborted frame teaches no table (EngineContracts aborted-frame rule).
- `pruning_eval()` stays cached per frame, so frontier futility's skip test and its fail-low floor read the same value even when descendants write the same non-pawn slot.
- A dead-draw eval takes no correction from any table.
- The tables are per thread and cleared together.

## Validation

Engine-search tier.

- **Unit tests:** the non-pawn key ignores pawns and the other side's pieces; moving one of a side's pieces changes its key. At w = 0, `correction()` equals the pawn-only value. One `update()` moves all three entries by the same bonus. `clear()` zeroes all three. The existing CorrectionHistory tests pass unchanged apart from the new signature.
- **`Compare-SearchEquivalence.ps1` at defaults:** identical nodes and best moves (D4).
- **Bench:** A3 as above, 12 rounds each. Informational; it does not gate the arm.
- **A2:** the profile-build readings above, from one lab game's positions without clearing between them. If the residual does not fall, report it before dispatching the lab arm.
- **Lab:** a Full run with `sprt=true` and `candidate_uci_options="CorrectionHistoryNonPawnWeight=64"` against the merge base. Ship rule as it stands: *H1 stops the run and the change passes; H0 stops it and the change does not pass; a run with no decision after wave 4 passes only if Elo − err > 0 on all 26,568 games.* On a pass, the default becomes 64 in the same PR. On a fail, a second arm at w = 32 is the owner's call before the option is deleted. The arm runs against current main. #1024's attribution screen is parked as an idle-lab run; if it later moves the grain or drops stand-pat correction, re-check D3's weight against the new defaults.

## Cost

- **Size:** 50–200 lines in `CorrectionHistory.h`, `AIPerplex.cpp`, `SearchTuning.def` and the tests.
- **Blast radius:** search tier. One new UCI option documented in `Docs/EngineGuide.md`.
- **Review:** one code review, plus a `search-reviewer` pass on the diff.
- **Measurement:** one lab SPRT, about 1–4 h on 18 of 20 slots.
- **Optional, the A2 telemetry:** ~30 lines, profile build only. It is what separates real learning from an offset. Dropping it leaves only the lab's verdict.

## Harvest

| Decision / rationale | Lands in |
|---|---|
| D3, additive with the clamp, and why not a mean | `CorrectionHistory::correction()` and `update()` comments |
| D3 changed after the diff review: the normalised mean diluted the correction | PR body |
| A2 probe results | PR body |
| D2, recompute rather than incremental, and the bench figure | `non_pawn_hash()` comment; figure in the PR body |
| D4, weight 0 = node-identical | `SearchTuning.def` entry comment |
| Lab result | `Measurements/ci-per-change.md`, with a headline in `Docs/Changelog.md` |
