#!/usr/bin/env python3
"""Check the engine's Syzygy root probe against python-chess on the full 5-man tables.

    python check_syzygy_root.py --self-test
    python check_syzygy_root.py --engine <StratChessEvolved.exe> --tables <wdl dir> <dtz dir>

Run it after a change to Syzygy.cpp, the root exclusion, or third_party/fathom. The Catch2 tests cover
the same rules on a few small tables; this covers the endings the engine meets. Three parts:

  results   random positions in eight endings, random clocks, at depth 8 and at one node (which still
            finishes a few depths, as the limit is polled every 1024 nodes), with 1 and 4 threads. The move played must keep the table result under the fifty-move rule, and tbhits
            and a won, drawn or lost score must match, so a failed probe cannot pass on a lucky move.
            The same positions without tables must lose some results, or the check proves nothing.
  playouts  KBN v K starts, and starts one ply inside the fifty-move limit, against the defender that
            holds out longest. All must end in checkmate.
  rule      no engine: whichever kept move is played and whatever the reply, a win stays certain, and
            once a position has repeated the distance to zeroing falls.

A root whose DTZ plus clock is exactly 100 has no certain result (the table can be one ply off). It is
recognised from the oracle's ranks before looking at the move played, and counted, not judged.
"""

import argparse
import random
import re
import subprocess
import sys
from collections import Counter
from pathlib import Path

import chess
import chess.syzygy

ENDINGS = ("KRPvKR", "KPPvKP", "KRvKPP", "KQPvKQ", "KRBvKR", "KRPvKB", "KBPvKB", "KQvKRP")
MODES = ("depth 8", "nodes 1")
THREADS = (1, 4)
PROVEN = 20000
BORDER = 900
MAX_PLIES = 600

# The five starts of #596, clock at zero.
KBNK_STARTS = (
    "5k2/8/5KB1/8/8/1N6/8/8 b - - 0 1",
    "2n5/8/8/8/8/5kb1/8/6K1 w - - 0 1",
    "6k1/8/5KB1/8/8/8/8/2N5 b - - 0 1",
    "7k/8/5K2/8/2B5/5N2/8/8 w - - 0 1",
    "k7/8/2K5/8/5B2/1N6/8/8 w - - 0 1",
)


def dtz_rank(dtz, clock, repeated=False):
    """Fathom's rank for a move whose DTZ, counted from the root, is dtz."""
    if dtz > 0:
        return 1000 if dtz + clock <= 99 and not repeated else 1000 - (dtz + clock)
    if dtz < 0:
        return -1000 if -2 * dtz + clock < 100 else -1000 - dtz + clock
    return 0


def result_class(rank):
    """win / draw / loss under the fifty-move rule, or edge where DTZ plus the clock is exactly 100."""
    if abs(rank) == BORDER:
        return "edge"
    return "win" if rank > BORDER else "loss" if rank < -BORDER else "draw"


class Oracle:
    def __init__(self, directories):
        self.tables = chess.syzygy.open_tablebase(directories[0])
        for directory in directories[1:]:
            self.tables.add_directory(directory)

    def move_dtz(self, board, move):
        """DTZ after move, counted from board; mate is 1, a zeroing move -101/-1/0/1/101."""
        board.push(move)
        try:
            if board.is_checkmate():
                return 1
            if board.halfmove_clock == 0:
                return {-2: 1, -1: 101, 0: 0, 1: -101, 2: -1}[self.tables.probe_wdl(board)]
            dtz = -self.tables.probe_dtz(board)
            return dtz + (dtz > 0) - (dtz < 0)
        finally:
            board.pop()

    def dtzs(self, board):
        return {move: self.move_dtz(board, move) for move in board.legal_moves}

    def ranks(self, board):
        return {move: dtz_rank(dtz, board.halfmove_clock) for move, dtz in self.dtzs(board).items()}


class Engine:
    def __init__(self, path, tables=None, threads=1):
        self.process = subprocess.Popen([path, "uci"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        text=True, encoding="utf-8", bufsize=1)
        self.send("uci")
        self.until("uciok")
        self.send(f"setoption name Threads value {threads}")
        # Tables beside the engine load by themselves after uciok, and report a load of their own. This
        # fence keeps that report out of the answer checked below.
        self.send("isready")
        self.until("readyok")
        separator = ";" if sys.platform == "win32" else ":"
        self.send(f"setoption name SyzygyPath value {separator.join(tables) if tables else 'none'}")
        self.send("isready")
        answer = self.until("readyok")
        if tables and not tables_loaded(answer):
            self.close()
            raise RuntimeError(f"the engine did not load the tables: {answer[:-1]}")

    def send(self, line):
        self.process.stdin.write(line + "\n")
        self.process.stdin.flush()

    def until(self, prefix):
        lines = []
        for line in self.process.stdout:
            lines.append(line.strip())
            if lines[-1].startswith(prefix):
                return lines
        raise RuntimeError(f"the engine exited while {prefix!r} was awaited")

    def play(self, fen, moves, limit):
        """(move, score, tbhits) of one search."""
        self.send(f"position fen {fen}" + (" moves " + " ".join(moves) if moves else ""))
        self.send(f"go {limit}")
        lines = self.until("bestmove")
        final = [line for line in lines if line.startswith("info depth")][-1]
        return (chess.Move.from_uci(lines[-1].split()[1]), *parse_info(final))

    def close(self):
        self.send("quit")
        self.process.wait(timeout=30)


def tables_loaded(answer):
    """Whether the engine's answer to setoption SyzygyPath reports tables found and in use."""
    return any("SyzygyPath: found" in line for line in answer) \
        and not any("tablebases are off" in line for line in answer)


def parse_info(line):
    score = re.search(r" score (cp|mate) (-?\d+)", line)
    hits = re.search(r" tbhits (\d+)", line)
    return (score.group(1), int(score.group(2))), int(hits.group(1)) if hits else 0


def score_matches(score, result):
    kind, value = score
    if result == "draw":
        return score == ("cp", 0)
    sign = 1 if result == "win" else -1
    return value * sign > 0 if kind == "mate" else value == sign * PROVEN


def random_position(ending, rng, clocks=range(100)):
    """A legal, unfinished position of ending with either colour as the stronger side."""
    strong, weak = ending.split("v")
    colour = rng.choice((chess.WHITE, chess.BLACK))
    pieces = [chess.Piece(chess.Piece.from_symbol(c).piece_type, colour) for c in strong]
    pieces += [chess.Piece(chess.Piece.from_symbol(c).piece_type, not colour) for c in weak]
    while True:
        board = chess.Board(None)
        for square, piece in zip(rng.sample(range(64), len(pieces)), pieces):
            board.set_piece_at(square, piece)
        board.turn = rng.choice((chess.WHITE, chess.BLACK))
        board.halfmove_clock = rng.choice(clocks)
        if board.is_valid() and any(board.legal_moves):
            add_en_passant(board)
            return board


def add_en_passant(board):
    """Turns a pawn that a double push could have brought beside an enemy pawn into one just pushed."""
    rank = 5 if board.turn == chess.WHITE else 2
    for square in chess.SquareSet(chess.BB_RANKS[rank]):
        candidate = board.copy()
        candidate.ep_square = square
        if candidate.is_valid() and candidate.has_legal_en_passant():
            board.ep_square = square
            board.halfmove_clock = 0
            return


def check_results(oracle, args, rng):
    positions = [(ending, random_position(ending, rng)) for ending in ENDINGS for _ in range(args.positions)]
    ranked = [(ending, board, oracle.ranks(board)) for ending, board in positions]
    failures = 0
    without_tables = 0
    for tables in (args.tables, None):
        for threads in THREADS:
            engine = Engine(args.engine, tables, threads)
            for limit in MODES:
                lost, wrong_report, edges = Counter(), 0, 0
                for ending, board, ranks in ranked:
                    move, score, hits = engine.play(board.fen(), [], limit)
                    result = result_class(max(ranks.values()))
                    if tables and hits != len(ranks):
                        wrong_report += 1
                        print(f"  tbhits {hits}, expected {len(ranks)}: {board.fen()}")
                    if not tables and hits:
                        failures += 1
                        print(f"  tbhits {hits} in the run without tables: {board.fen()}")
                    if result == "edge":
                        edges += 1
                        continue
                    if result_class(ranks[move]) != result:
                        lost[ending] += 1
                        if tables:
                            print(f"  lost a {result}: {board.fen()} {move}")
                    if tables and not score_matches(score, result):
                        wrong_report += 1
                        print(f"  score {score} for a {result}: {board.fen()}")
                name = "tables" if tables else "no tables"
                print(f"results: {name}, threads {threads}, {limit}: {len(ranked)} positions, {edges} on the edge, "
                      f"{sum(lost.values())} results lost {dict(lost) or ''}, {wrong_report} wrong reports")
                if tables:
                    failures += sum(lost.values()) + wrong_report
                else:
                    without_tables += sum(lost.values())
            engine.close()
    if not without_tables:
        print("FAIL: nothing was lost without tables, so the positions test nothing")
        failures += 1
    return failures


def play_out(oracle, engine, start, limit):
    """Plies to checkmate, or None if the win is not converted. The engine plays the winning side."""
    board = start.copy()
    winning = result_class(max(oracle.ranks(board).values())) == "win"
    attacker = board.turn if winning else not board.turn
    moves = []
    while len(moves) < MAX_PLIES:
        if board.is_checkmate():
            return len(moves) if board.turn != attacker else None
        if board.is_stalemate() or board.is_insufficient_material() or board.halfmove_clock >= 100 \
                or board.is_repetition(3):
            return None
        if board.turn == attacker:
            move = engine.play(start.fen(), moves, limit)[0]
        else:
            # Lost, so every DTZ is negative; the most negative holds out longest. Mating the attacker
            # or drawing is better still.
            dtzs = oracle.dtzs(board)
            drawing = [m for m, dtz in dtzs.items() if dtz >= 0]
            move = drawing[0] if drawing else min(dtzs, key=dtzs.get)
        board.push(move)
        moves.append(move.uci())
    return None


def edge_starts(oracle, ending, count, rng):
    """Won positions whose DTZ plus clock is 99, side to move the winner."""
    starts = []
    while len(starts) < count:
        board = random_position(ending, rng, (0,))
        best = min((dtz for dtz in oracle.dtzs(board).values() if dtz > 0), default=0)
        if 2 <= best <= 99:
            board.halfmove_clock = 99 - best
            starts.append(board)
    return starts


def check_playouts(oracle, args, rng):
    starts = [("KBNvK #596", chess.Board(fen)) for fen in KBNK_STARTS]
    while len(starts) < 20:
        board = random_position("KBNvK", rng, (0,))
        if max(oracle.ranks(board).values()) == 1000:
            starts.append(("KBNvK", board))
    for ending in ("KRPvKR", "KQPvKQ", "KBNvK"):
        starts += [(f"{ending} at the limit", board) for board in edge_starts(oracle, ending, args.edges, rng)]
    failures = 0
    for limit in ("depth 6", "nodes 1"):
        engine = Engine(args.engine, args.tables)
        mated, longest = Counter(), 0
        for name, board in starts:
            engine.send("ucinewgame")
            plies = play_out(oracle, engine, board, limit)
            if plies is None:
                failures += 1
                print(f"  not converted at {limit}: {name} {board.fen()}")
            else:
                mated[name] += 1
                longest = max(longest, plies)
        engine.close()
        print(f"playouts: {limit}: {sum(mated.values())} of {len(starts)} mated {dict(mated)}, longest {longest} plies")
    return failures


def check_rule(oracle, args, rng):
    """Every kept move and every reply, for sampled certain wins; no engine."""
    failures = checked = roots = 0
    while roots < args.roots:
        board = random_position(rng.choice(ENDINGS + ("KBNvK",)), rng)
        dtzs = oracle.dtzs(board)
        clock = board.halfmove_clock
        best = min((dtz for dtz in dtzs.values() if dtz > 0), default=1000)
        if best + clock > 99:
            continue
        roots += 1
        for move, dtz in dtzs.items():
            if dtz <= 0 or dtz + clock > 99:
                continue
            board.push(move)
            zeroed = board.halfmove_clock == 0
            for reply in list(board.legal_moves):
                board.push(reply)
                after = min((d for d in oracle.dtzs(board).values() if d > 0), default=1000)
                checked += 1
                # A capture or pawn move by either side starts a new phase, a root of its own.
                if after + board.halfmove_clock > 99:
                    failures += 1
                    print(f"  win no longer certain: {board.fen()} after {move} {reply}")
                elif dtz == best and not zeroed and board.halfmove_clock and after >= best:
                    failures += 1
                    print(f"  distance did not fall ({best} to {after}): {board.fen()} after {move} {reply}")
                board.pop()
            board.pop()
    print(f"rule: {roots} won roots, {checked} move and reply pairs, {failures} broken")
    return failures


def self_test():
    cases = [
        ("slack keeps every win equal", (dtz_rank(1, 0), dtz_rank(99, 0)), (1000, 1000)),
        ("a win at 100 is on the border", dtz_rank(60, 40), 900),
        ("a cursed win is a draw", result_class(dtz_rank(61, 40)), "draw"),
        ("after a repetition a win still ranks as one", result_class(dtz_rank(60, 4, True)), "win"),
        ("after a repetition the lowest DTZ ranks best", dtz_rank(10, 4, True) > dtz_rank(12, 4, True), True),
        ("a long loss holds out longest", dtz_rank(-60, 0) > dtz_rank(-52, 0) > dtz_rank(-3, 0), True),
        ("a loss at 100 is on the border", result_class(dtz_rank(-60, 40)), "edge"),
        ("a blessed loss is a draw", result_class(dtz_rank(-61, 40)), "draw"),
        ("an info line's score and tbhits",
         parse_info("info depth 3 seldepth 5 score cp -20000 nodes 9 nps 9 hashfull 0 time 1 tbhits 14 pv a1a2"),
         (("cp", -20000), 14)),
        ("a load that worked", tables_loaded(["info string SyzygyPath: found 6 WDL and 6 DTZ files, 5 men or fewer"]), True),
        ("a missing directory is no load",
         tables_loaded(["info string SyzygyPath: cannot read directory: x",
                        "info string SyzygyPath: no WDL tables of 5 men or fewer found, tablebases are off"]), False),
        ("files that could not be loaded are no load",
         tables_loaded(["info string SyzygyPath: found 1 WDL and 0 DTZ files, 5 men or fewer",
                        "info string SyzygyPath: none of the files could be loaded, tablebases are off"]), False),
        ("no tbhits field", parse_info("info depth 3 score mate 4 nodes 9 pv a1a2"), (("mate", 4), 0)),
        ("a win reports itself or a mate",
         (score_matches(("cp", 20000), "win"), score_matches(("mate", 4), "win"), score_matches(("cp", 310), "win"),
          score_matches(("mate", -4), "win")), (True, True, False, False)),
        ("a draw reports zero", (score_matches(("cp", 0), "draw"), score_matches(("cp", 90), "draw")), (True, False)),
        ("the #596 starts are KBN v K, clock at zero",
         all(len(chess.Board(fen).piece_map()) == 4 and chess.Board(fen).halfmove_clock == 0 for fen in KBNK_STARTS), True),
    ]
    failures = 0
    for name, actual, expected in cases:
        if actual != expected:
            failures += 1
        print(f"{'ok' if actual == expected else 'FAIL'}: {name}" + ("" if actual == expected else f" ({actual!r})"))
    print(f"\n{len(cases)} checks, {failures} failed")
    return failures


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--engine", help="engine executable")
    parser.add_argument("--tables", nargs="+", metavar="DIR", help="directories holding the 3-4-5 WDL and DTZ files")
    parser.add_argument("--positions", type=int, default=200, help="positions per ending (default 200)")
    parser.add_argument("--edges", type=int, default=15, help="play-outs per ending from the fifty-move limit (default 15)")
    parser.add_argument("--roots", type=int, default=300, help="won roots for the rule check (default 300)")
    parser.add_argument("--seed", type=int, default=101)
    parser.add_argument("--self-test", action="store_true", help="run the pure checks and exit")
    args = parser.parse_args()
    if args.self_test:
        return 1 if self_test() else 0
    if not args.engine or not args.tables:
        parser.error("--engine and --tables are required unless --self-test is given")
    args.engine = str(Path(args.engine).resolve(strict=True))
    oracle = Oracle(args.tables)
    failures = 0
    for check in (check_rule, check_playouts, check_results):
        failures += check(oracle, args, random.Random(args.seed))
        sys.stdout.flush()
    print("PASS" if not failures else f"FAIL: {failures}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
