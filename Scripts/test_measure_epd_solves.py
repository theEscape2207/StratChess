import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path

import measure_epd_solves as solves


EPD = '8/7p/5k2/5p2/p1p2P2/Pr1pPK2/1P1R3P/8 b - - bm Rxb2; id "WAC.002";\n'

# Acknowledges only Razoring, and finds the key move in its second iteration.
STUB = '''
import sys
for line in sys.stdin:
    line = line.strip()
    if line == 'uci':
        print('id name Stub\\nuciok', flush=True)
    elif line == 'isready':
        print('readyok', flush=True)
    elif line.startswith('setoption name Razoring '):
        print('info string Razoring set', flush=True)
    elif line.startswith('go'):
        print('info depth 1 score cp 0 nodes 500 pv b3b7')
        print('info depth 2 score cp 9 nodes 1500 pv b3b2')
        print('bestmove b3b2', flush=True)
    elif line == 'quit':
        break
'''


def row(solved, nodes=0):
    return {'best': 'e2e4', 'nodes': nodes, 'solved': [solved]}


class MeasureEpdSolvesTests(unittest.TestCase):
    def load(self, text):
        with tempfile.TemporaryDirectory() as temp_dir:
            path = Path(temp_dir) / 'set.epd'
            path.write_text(text, encoding='utf-8')
            return solves.load_epd(path)

    def test_epd_keys_become_uci_moves_with_their_kind(self):
        positions = self.load(
            '8/7p/5k2/5p2/p1p2P2/Pr1pPK2/1P1R3P/8 b - - bm Rxb2; id "WAC.002";\n'
            '\n'
            '2b3k1/4rrpp/p2p4/2pP2RQ/1pP1Pp1N/1P3P1P/1q6/6RK w - - bm Qxh7+; id "WAC.049";\n')
        self.assertEqual([(p['id'], p['bm'], p['kind']) for p in positions],
                         [('WAC.002', ['b3b2'], 'capture'), ('WAC.049', ['h5h7'], 'check')])

    def test_a_line_without_a_key_is_refused(self):
        with self.assertRaisesRegex(ValueError, 'set.epd:1'):
            self.load('8/7p/5k2/5p2/p1p2P2/Pr1pPK2/1P1R3P/8 b - - id "X";\n')

    def test_an_illegal_key_names_its_line(self):
        with self.assertRaisesRegex(ValueError, 'set.epd:2'):
            self.load(EPD + EPD.replace('Rxb2', 'Rxh8'))

    def test_an_empty_set_is_refused(self):
        with self.assertRaisesRegex(ValueError, 'no positions'):
            self.load('\n')

    def test_a_missing_engine_is_refused_before_any_search(self):
        with self.assertRaises(SystemExit) as raised, contextlib.redirect_stderr(io.StringIO()):
            solves.main(['set.epd', '--engine', 'no-such-engine'])
        self.assertEqual(raised.exception.code, 2)

    def test_the_engine_is_driven_and_read_per_budget(self):
        with tempfile.TemporaryDirectory() as temp_dir:
            stub = Path(temp_dir) / 'stub.py'
            stub.write_text(STUB, encoding='utf-8')
            command = [sys.executable, str(stub)]
            rows = solves.run_chunk(command, 64, {'Razoring': 'false'}, self.load(EPD), [1000, 2000])
            self.assertEqual(rows, [{'best': 'b3b2', 'nodes': 1500, 'solved': [False, True]}])
            self.assertEqual(solves.check_arms(command, [{'Razoring': 'false'}]), 'Stub')
            with self.assertRaisesRegex(solves.EngineError, 'NoSuchOption'):
                solves.check_arms(command, [{'NoSuchOption': '1'}])

    def test_only_completed_iterations_count(self):
        self.assertEqual(solves.parse_iteration('info depth 5 score cp 10 nodes 900 pv e2e4 e7e5'), (900, 'e2e4'))
        self.assertIsNone(solves.parse_iteration('info depth 5 score cp 10 lowerbound nodes 900 pv e2e4'))
        self.assertIsNone(solves.parse_iteration('info string treenodes main 1 qs 2'))

    def test_a_budget_reads_the_last_iteration_inside_it(self):
        iterations = [(100, 'a2a3'), (900, 'e2e4'), (1100, 'd2d4')]
        self.assertEqual(solves.move_at(iterations, 1000), 'e2e4')
        self.assertIsNone(solves.move_at(iterations, 50))

    def test_a_change_is_reliable_only_when_both_sides_agree(self):
        self.assertEqual(solves.reliable_change([False] * 6 + [True], [True] * 6 + [False]), 'gained')
        self.assertEqual(solves.reliable_change([True] * 7, [False] * 7), 'lost')
        self.assertIsNone(solves.reliable_change([False] * 5 + [True] * 2, [True] * 7))

    def test_a_repeated_run_counts_once_and_is_reported(self):
        positions = [{'set': 'wac', 'id': 'WAC.001', 'kind': 'quiet'}]
        out = io.StringIO()
        solves.report(positions, {'default': [[row(False, 1)], [row(False, 2)]],
                                  'Razoring=false': [[row(True, 3)], [row(False, 4)], [row(False, 4)]]}, [1000], out)
        text = out.getvalue()
        self.assertIn('Razoring=false reliably gained 1: WAC.001', text)
        self.assertIn('WARN: Razoring=false: only 2 of 3 runs differ', text)
        self.assertNotIn('WARN: default', text)


if __name__ == '__main__':
    unittest.main()
