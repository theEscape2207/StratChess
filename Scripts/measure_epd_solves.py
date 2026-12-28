#!/usr/bin/env python3
"""Count how many EPD test positions the engine solves, and which ones an option reliably changes.

A diagnostic for search ideas, not a gate: Elo-positive pruning lowers these counts (#1139).

    python Scripts/measure_epd_solves.py wacnew.epd ecmgcp.epd --engine <exe> \
        --arm Razoring=false --arm SingularExtensions=false --out results.jsonl

The EPD sets are not committed. The baselines in #1161 use tests/wacnew.epd and tests/ecmgcp.epd from
the jdart1/arasan-chess repository. Each line needs a `bm` and an `id`.

One run per option cannot name a cause: a 1 cp change to the reverse-futility margin alone recovered 11 of
the 35 WAC-300 misses when its default was 100. So the default and every --arm run once as they are and once under each near-neutral
change in CONTROLS, and the report gives the range of the totals. A position counts as reliably
changed only when at most one run of one side solves it and at most one run of the other misses it.

The largest budget is read from `bestmove`, a smaller one from the last iteration completed inside it.

Cost: about 1.2 s of one core per position and run at 2M nodes, so 483 positions take about 70 core
minutes per arm, the default included. Node-limited at Threads=1, so results do not depend on machine load.
"""
import argparse
import json
import os
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import chess

from bisect_uci_option import Engine, EngineError

# Small enough to be neutral, large enough to reshuffle the tree. An arm that sets the same option
# overrides the control, so that run repeats another: the report counts it once and warns.
CONTROLS = (
    {},
    {'ReverseFutilityMargin': '74'}, {'ReverseFutilityMargin': '76'},
    {'FrontierFutilityMargin': '198'}, {'FrontierFutilityMargin': '202'},
    {'LmrLogDivisor': '149'}, {'LmrLogDivisor': '151'},
)
KEY_KINDS = ('quiet', 'check', 'capture')


def load_epd(path):
    """Positions of one EPD file. A key move that checks is a check, whether or not it captures."""
    positions = []
    for number, line in enumerate(Path(path).read_text(encoding='utf-8').splitlines(), 1):
        if not line.strip():
            continue
        board = chess.Board()
        try:
            ops = board.set_epd(line.strip())
        except ValueError as exc:
            raise ValueError(f'{path}:{number}: {exc}') from exc
        best = ops.get('bm')
        if 'id' not in ops or not best:
            raise ValueError(f'{path}:{number}: needs an id and a bm')
        kind = 'check' if board.gives_check(best[0]) else 'capture' if board.is_capture(best[0]) else 'quiet'
        positions.append({'set': Path(path).stem, 'id': ops['id'], 'fen': board.fen(), 'kind': kind,
                          'bm': [move.uci() for move in best]})
    if not positions:
        raise ValueError(f'{path}: no positions')
    return positions


def parse_iteration(line):
    """(nodes, first PV move) of a completed iteration's info line, else None."""
    parts = line.split()
    if parts[:2] != ['info', 'depth'] or 'pv' not in parts or 'nodes' not in parts:
        return None
    if 'lowerbound' in parts or 'upperbound' in parts:
        return None
    return int(parts[parts.index('nodes') + 1]), parts[parts.index('pv') + 1]


def move_at(iterations, budget):
    """The move of the last iteration completed within `budget` nodes, or None."""
    moves = [move for nodes, move in iterations if nodes <= budget]
    return moves[-1] if moves else None


def distinct_runs(runs):
    """`runs` without repeats. Node counts are part of a row, so only identical searches match."""
    return list({json.dumps(run): run for run in runs}.values())


def reliable_change(base, arm):
    """'gained', 'lost' or None, from one position's solved flags over the base and the arm runs."""
    if sum(base) <= 1 and arm.count(False) <= 1:
        return 'gained'
    if sum(arm) <= 1 and base.count(False) <= 1:
        return 'lost'
    return None


def search(engine, position, budgets):
    engine.send('ucinewgame')
    engine.send('isready')
    engine.wait_for('readyok')
    iterations = []

    def sink(line):
        iteration = parse_iteration(line)
        if iteration:
            iterations.append(iteration)

    engine.send(f"position fen {position['fen']}")
    engine.send(f'go nodes {budgets[-1]}')
    best = engine.wait_for('bestmove', sink).split()[1]
    moves = [move_at(iterations, budget) for budget in budgets[:-1]] + [best]
    return {'best': best, 'nodes': iterations[-1][0] if iterations else 0,
            'solved': [move in position['bm'] for move in moves]}


def run_chunk(command, hash_mb, options, positions, budgets):
    engine = Engine(command)
    try:
        engine.send(f'setoption name Hash value {hash_mb}')
        for name, value in options.items():
            engine.set_option(name, value)
        return [search(engine, position, budgets) for position in positions]
    except (EngineError, OSError) as exc:
        span = f"{positions[0]['id']}..{positions[-1]['id']}"
        raise EngineError(f"{options or 'default'}, positions {span}: {exc}") from exc
    finally:
        engine.close()


def check_arms(command, arms):
    """Set every arm's options once, so a bad one fails before the searches. Returns the engine's name."""
    engine = Engine(command)
    try:
        for options in arms:
            for name, value in options.items():
                engine.set_option(name, value)
        names = []
        engine.send('uci')
        engine.wait_for('uciok', lambda line: names.append(line[8:]) if line.startswith('id name ') else None)
        return names[0] if names else 'unnamed engine'
    finally:
        engine.close()


def parse_arm(text):
    options = dict(part.split('=', 1) for part in text.split(',') if '=' in part)
    if len(options) != len(text.split(',')):
        raise argparse.ArgumentTypeError(f'{text}: expected Option=value[,Option=value]')
    return options


def report(positions, results, budgets, out=sys.stdout):
    """`results` maps an arm's name to its runs, one list of search() rows per control."""
    for arm, runs in results.items():
        distinct = distinct_runs(runs)
        if len(distinct) < len(runs):
            print(f'WARN: {arm}: only {len(distinct)} of {len(runs)} runs differ; each counts once', file=out)
    results = {arm: distinct_runs(runs) for arm, runs in results.items()}
    for name in dict.fromkeys(position['set'] for position in positions):
        rows = [i for i, position in enumerate(positions) if position['set'] == name]
        print(f'\n{name}: {len(rows)} positions', file=out)
        for arm, runs in results.items():
            cells = []
            for b, budget in enumerate(budgets):
                totals = [sum(run[i]['solved'][b] for i in rows) for run in runs]
                cells.append(f'{budget}: {totals[0]} [{min(totals)}-{max(totals)}]')
            print(f"  {arm:<34} {'  '.join(cells)}", file=out)
        missed = [positions[i]['kind'] for i in rows if not results['default'][0][i]['solved'][-1]]
        kinds = ', '.join(f'{kind} {missed.count(kind)}' for kind in KEY_KINDS)
        print(f'  missed by default at {budgets[-1]}: {len(missed)} ({kinds})', file=out)
        for arm, runs in results.items():
            if arm == 'default':
                continue
            changes = {'gained': [], 'lost': []}
            for i in rows:
                change = reliable_change([run[i]['solved'][-1] for run in results['default']],
                                         [run[i]['solved'][-1] for run in runs])
                if change:
                    changes[change].append(positions[i]['id'])
            for change, ids in changes.items():
                print(f"  {arm} reliably {change} {len(ids)}: {' '.join(ids)}", file=out)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('epd', nargs='+')
    parser.add_argument('--engine', required=True)
    parser.add_argument('--arm', action='append', default=[], type=parse_arm, metavar='Option=value[,...]')
    parser.add_argument('--nodes', type=int, nargs='+', default=[1000000, 2000000],
                        help='budgets, read from one search')
    parser.add_argument('--hash', type=int, default=64)
    parser.add_argument('--workers', type=int, default=max(1, (os.cpu_count() or 2) - 4))
    parser.add_argument('--out', help='write one JSON object per position and run')
    args = parser.parse_args(argv)

    budgets = sorted(args.nodes)
    if len({Path(path).stem for path in args.epd}) < len(args.epd):
        parser.error('the EPD files need different names')
    # Resolved, because Windows does not start a relative path with forward slashes.
    exe = Path(args.engine).resolve()
    if not exe.is_file():
        parser.error(f'no engine at {exe}')
    command = [str(exe), 'uci']
    try:
        positions = [position for path in args.epd for position in load_epd(path)]
        name = check_arms(command, args.arm)
        handle = open(args.out, 'w', encoding='utf-8', newline='\n') if args.out else None
    except (EngineError, OSError, ValueError) as exc:
        parser.error(str(exc))
    arms = {'default': {}, **{','.join(f'{k}={v}' for k, v in arm.items()): arm for arm in args.arm}}
    # Chunked, so one engine process serves many positions and a slow set still spreads over the workers.
    chunk_count = min(8, len(positions))
    chunks = [range(start, len(positions), chunk_count) for start in range(chunk_count)]
    results = {arm: [[None] * len(positions) for _ in CONTROLS] for arm in arms}
    jobs = [(arm, control, chunk) for arm in arms for control in range(len(CONTROLS)) for chunk in chunks]

    def task(job):
        arm, control, chunk = job
        options = {**CONTROLS[control], **arms[arm]}
        rows = run_chunk(command, args.hash, options, [positions[i] for i in chunk], budgets)
        for i, row in zip(chunk, rows):
            results[arm][control][i] = row

    try:
        with ThreadPoolExecutor(max_workers=args.workers) as pool:
            for done, _ in enumerate(pool.map(task, jobs), 1):
                print(f'\r{done}/{len(jobs)} chunks', end='', file=sys.stderr)
    except EngineError as exc:
        print(f'\nFAIL: {exc}', file=sys.stderr)
        return 1
    print(file=sys.stderr)
    print(f'{name}, Hash={args.hash}, Threads=1, {len(CONTROLS)} runs per arm')
    if handle:
        with handle:
            for arm, runs in results.items():
                for control, run in enumerate(runs):
                    for position, row in zip(positions, run):
                        handle.write(json.dumps({**position, 'engine': name, 'arm': arm, 'control': CONTROLS[control],
                                                 **row, 'solved': dict(zip(budgets, row['solved']))}) + '\n')
    report(positions, results, budgets)
    return 0


if __name__ == '__main__':
    sys.exit(main())
