#!/usr/bin/env python3
"""Fit one full-strength rating on Stockfish's UCI_Elo scale from a gauntlet.

    python fit_full_strength.py <attempt dir> [--baseline <earlier attempt dir>]

The attempt is what Run-UciEloCalibration.ps1 -FullStrength writes: StratChess unlimited against
several opponents named SF-<UCI_Elo> in one games.pgn, and a run.json on a clean finish only. A
baseline needs only games.pgn, because the 2026-11-20 scouting run predates run.json.

The rating is the Elo maximising the likelihood over all games (mle(), Stockfish's UCI_Elo taken as
exact). Intervals are 95% percentile bootstraps over openings within each opponent: every game from
one opening is resampled together, since repeats of an opening are correlated.

With --baseline, the shift is new minus old at each shared opponent and pooled over them. Both runs
must have played the same openings the same number of times there, or the input is refused; one
resample of openings is applied to both, so the shift's interval carries the pairing.

Exit codes: 0 report printed, 2 input refused.
"""

from __future__ import annotations

import argparse
import json
import random
import re
import statistics
import sys
from collections import Counter, defaultdict
from dataclasses import dataclass
from pathlib import Path

from fit_uci_elo_calibration import (
    RESAMPLES,
    SEED,
    EngineMoves,
    InputError,
    interval,
    mle,
    nearest_rank,
    read_pgn,
    side_moves,
    tally,
)

OPPONENT = re.compile(r"SF-(\d+)")
BOOK_MOVE = re.compile(r"(\S+)\s+\{book\}")
SCORES = {"1-0": 1.0, "0-1": 0.0, "1/2-1/2": 0.5}
Opening = tuple[str, ...]


@dataclass
class Game:
    sf_elo: int
    opening: Opening
    strat_white: bool
    score: float  # StratChess's
    moves: EngineMoves


def read_games(path: Path) -> list[Game]:
    games = []
    for headers, body in read_pgn(path / "games.pgn"):
        white, black = headers.get("White", ""), headers.get("Black", "")
        strat_white = white == "StratChess"
        opponent = OPPONENT.fullmatch(black if strat_white else white)
        if not opponent or "StratChess" not in (white, black):
            raise InputError(f"{path}: {white} vs {black} is not StratChess against SF-<UCI_Elo>")
        result = headers.get("Result", "*")
        if result not in SCORES:
            raise InputError(f"{path}: unfinished game (Result {result})")
        score = SCORES[result] if strat_white else 1.0 - SCORES[result]
        opening = (headers.get("FEN", ""), *BOOK_MOVE.findall(body))
        own = side_moves(headers, body)["w" if strat_white else "b"]
        games.append(Game(int(opponent.group(1)), opening, strat_white, score, tally(own)))
    if not games:
        raise InputError(f"{path}: games.pgn holds no games")
    colours: dict[tuple[int, Opening], int] = defaultdict(int)
    for g in games:
        colours[(g.sf_elo, g.opening)] += 1 if g.strat_white else -1
    unpaired = [sf for (sf, _), balance in colours.items() if balance]
    if unpaired:
        raise InputError(f"{path}: an opening against SF-{unpaired[0]} is not colour-balanced")
    return games


def read_attempt(path: Path) -> tuple[dict, list[Game]]:
    run_json = path / "run.json"
    if not run_json.is_file():
        raise InputError(f"{path}: no run.json (a failed or unfinished attempt is never read)")
    run = json.loads(run_json.read_text(encoding="utf-8-sig"))
    if run.get("complete") is not True or run.get("fullStrength") is not True or run.get("smoke"):
        raise InputError(f"{path}: not a complete, non-smoke -FullStrength attempt")
    games = read_games(path)
    if len(games) != int(run["games"]):
        raise InputError(f"{path}: games.pgn holds {len(games)} games, run.json says {run['games']}")
    return run, games


def by_level(games: list[Game]) -> dict[int, dict[Opening, list[float]]]:
    """Opponent -> opening -> [points, games]."""
    out: dict[int, dict[Opening, list[float]]] = defaultdict(lambda: defaultdict(lambda: [0.0, 0]))
    for g in games:
        cell = out[g.sf_elo][g.opening]
        cell[0] += g.score
        cell[1] += 1
    return {sf: dict(out[sf]) for sf in sorted(out)}


def rating(cells: dict[int, dict[Opening, list[float]]], draws: dict[int, Counter] | None = None) -> float:
    groups = {}
    for sf, openings in cells.items():
        times = draws[sf] if draws else Counter(openings.keys())
        groups[sf] = [sum(openings[o][k] * t for o, t in times.items()) for k in (0, 1)]
    return mle(groups)


def bootstrap(cells: dict[int, dict[Opening, list[float]]], statistic, resamples: int, seed: int) -> tuple[float, float]:
    """95% interval of statistic(draws), draws resampling each opponent's openings."""
    rng = random.Random(seed)
    pools = {sf: sorted(openings) for sf, openings in cells.items()}
    return interval([statistic({sf: Counter(rng.choices(p, k=len(p))) for sf, p in pools.items()}) for _ in range(resamples)])


def rating_cells(cells, resamples: int, seed: int) -> str:
    lo, hi = bootstrap(cells, lambda d: rating(cells, d), resamples, seed)
    return f"**{rating(cells):.0f}** | [{lo:.0f}, {hi:.0f}]"


def shift_cells(new, old, resamples: int, seed: int) -> str:
    lo, hi = bootstrap(new, lambda d: rating(new, d) - rating(old, d), resamples, seed)
    return f"{rating(new) - rating(old):+.0f} | [{lo:+.0f}, {hi:+.0f}]"


def check_same_openings(new, old) -> list[int]:
    shared = sorted(new.keys() & old.keys())
    if not shared:
        raise InputError("the baseline shares no opponent with this attempt")
    for sf in shared:
        if {o: c[1] for o, c in new[sf].items()} != {o: c[1] for o, c in old[sf].items()}:
            raise InputError(f"SF-{sf}: the two runs played different openings, so the shift is not paired")
    return shared


def report(games: list[Game], resamples: int, seed: int) -> None:
    cells = by_level(games)
    print("| SF `UCI_Elo` | Games | Openings | W-D-L | Score | Elo | 95% CI | Depth median (p10-p90) | Missing comments |")
    print("|---|---|---|---|---|---|---|---|---|")
    for label, group, part in [(str(sf), {sf: c}, [g for g in games if g.sf_elo == sf]) for sf, c in cells.items()] + [("all", cells, games)]:
        wins, draws = (sum(g.score == s for g in part) for s in (1.0, 0.5))
        depths = [d for g in part for d in g.moves.depths]
        missing = sum(g.moves.missing + g.moves.unparsable for g in part)
        depth = f"{statistics.median(depths):g} ({nearest_rank(depths, 0.10)}-{nearest_rank(depths, 0.90)})" if depths else "-"
        print(
            f"| {label} | {len(part)} | {sum(len(c) for c in group.values())} | {wins}-{draws}-{len(part) - wins - draws} "
            f"| {sum(g.score for g in part) / len(part):.1%} | {rating_cells(group, resamples, seed)} | {depth} | {missing} |"
        )


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("attempt", type=Path)
    ap.add_argument("--baseline", type=Path, help="earlier attempt dir; only its games.pgn is read")
    ap.add_argument("--resamples", type=int, default=RESAMPLES)
    ap.add_argument("--seed", type=int, default=SEED)
    args = ap.parse_args(argv)
    try:
        run, games = read_attempt(args.attempt)
        old_games = read_games(args.baseline) if args.baseline else []
        new, old = by_level(games), by_level(old_games)
        shared = check_same_openings(new, old) if args.baseline else []
    except InputError as e:
        print(f"REFUSED: {e}", file=sys.stderr)
        return 2
    print(f"candidate {run['candidate']['commit']} sha256 {run['candidate']['sha256'][:12]}, TC {run['tc']}, concurrency {run['concurrency']}, machine {run['machine']}")
    print(f"{args.resamples} resamples over openings, seed {args.seed}\n")
    report(games, args.resamples, args.seed)
    if args.baseline:
        print(f"\nBaseline {args.baseline.name}, same method:\n")
        report(old_games, args.resamples, args.seed)
        print("\n| Shift vs baseline | Elo | 95% CI |")
        print("|---|---|---|")
        for label, sfs in [(f"SF {sf}", [sf]) for sf in shared] + [("shared, pooled", shared)]:
            print(f"| {label} | {shift_cells({s: new[s] for s in sfs}, {s: old[s] for s in sfs}, args.resamples, args.seed)} |")
    return 0


if __name__ == "__main__":
    sys.exit(main())
