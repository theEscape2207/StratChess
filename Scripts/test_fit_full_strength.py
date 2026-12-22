"""Fixture tests for fit_full_strength.py: synthetic gauntlets with known scores."""

from __future__ import annotations

import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import fit_full_strength as fit  # noqa: E402

RESULT = {1.0: "1-0", 0.0: "0-1", 0.5: "1/2-1/2"}


def game(sf: int, opening: str, strat_white: bool, score: float) -> str:
    white, black = ("StratChess", f"SF-{sf}") if strat_white else (f"SF-{sf}", "StratChess")
    result = RESULT[score if strat_white else 1.0 - score]
    return (
        f'[Event "fixture"]\n[White "{white}"]\n[Black "{black}"]\n[Result "{result}"]\n\n'
        f"1. {opening} {{book}} e5 {{book}} 2. Nf3 {{+0.30/9 0.1s}} Nc6 {{-0.20/14 0.5s}} {result}\n\n"
    )


class FullStrengthTest(unittest.TestCase):
    def setUp(self) -> None:
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)

    def tearDown(self) -> None:
        self.tmp.cleanup()

    def attempt(self, name: str, levels: dict[int, list[tuple[str, float, float]]], **run) -> Path:
        """levels: opponent -> (opening, score with White, score with Black)."""
        path = self.root / name
        path.mkdir()
        text = "".join(game(sf, o, True, w) + game(sf, o, False, b) for sf, rows in levels.items() for o, w, b in rows)
        (path / "games.pgn").write_text(text, encoding="utf-8")
        record = {
            "complete": True, "smoke": False, "fullStrength": True, "games": text.count("[Event"),
            "tc": "60+0.6", "concurrency": 8, "machine": "fixture",
            "candidate": {"commit": "c0ffee", "sha256": "aaa"},
        }
        (path / "run.json").write_text(json.dumps(record | run), encoding="utf-8")
        return path

    def run_main(self, *args) -> tuple[int, str]:
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            code = fit.main([str(a) for a in args] + ["--resamples", "200"])
        return code, out.getvalue()

    def test_symmetric_scores_put_the_rating_between_the_opponents(self) -> None:
        path = self.attempt("a", {2400: [("e4", 1.0, 0.5), ("d4", 1.0, 0.5)], 2800: [("c4", 0.0, 0.5), ("f4", 0.0, 0.5)]})
        self.assertAlmostEqual(fit.rating(fit.by_level(fit.read_games(path))), 2600, places=3)

    def test_shift_is_new_minus_old_and_paired(self) -> None:
        new = self.attempt("new", {2400: [("e4", 1.0, 0.5), ("d4", 1.0, 0.5)]})
        old = self.attempt("old", {2400: [("e4", 0.5, 0.5), ("d4", 0.5, 0.5)]})
        (old / "run.json").unlink()  # the scouting run has none
        code, out = self.run_main(new, "--baseline", old)
        self.assertEqual(code, 0, out)
        self.assertIn("| SF 2400 | +191 | [+191, +191] |", out)

    def test_equal_gains_at_every_opponent_give_that_gain_as_the_mean(self) -> None:
        # 2400: 50% -> 75%; 2800: 25% -> 50%. Each is +191; two pooled ratings differ by another figure.
        new = self.attempt("new", {2400: [("e4", 1.0, 0.5)], 2800: [("d4", 0.5, 0.5)]})
        old = self.attempt("old", {2400: [("e4", 0.5, 0.5)], 2800: [("d4", 0.0, 0.5)]})
        code, out = self.run_main(new, "--baseline", old)
        self.assertEqual(code, 0, out)
        self.assertIn("| mean | +191 |", out)

    def test_opponents_with_the_same_openings_share_the_draw(self) -> None:
        rows = [("e4", 1.0, 0.0), ("d4", 1.0, 0.0), ("c4", 1.0, 0.0)]
        cells = fit.by_level(fit.read_games(self.attempt("a", {2400: rows, 2800: rows})))
        mismatches = lambda draws: float(draws[2400] != draws[2800])  # noqa: E731
        self.assertEqual(fit.bootstrap(cells, mismatches, 200, 1), (0.0, 0.0))

    def test_different_openings_refused(self) -> None:
        new = self.attempt("new", {2400: [("e4", 1.0, 0.0)]})
        old = self.attempt("old", {2400: [("d4", 1.0, 0.0)]})
        code, out = self.run_main(new, "--baseline", old)
        self.assertEqual(code, 2)
        self.assertIn("different openings", out)

    def test_no_shared_opponent_refused(self) -> None:
        new = self.attempt("new", {2400: [("e4", 1.0, 0.0)]})
        old = self.attempt("old", {2800: [("e4", 1.0, 0.0)]})
        self.assertEqual(self.run_main(new, "--baseline", old)[0], 2)

    def test_smoke_calibration_and_short_attempts_refused(self) -> None:
        rows = {2400: [("e4", 1.0, 0.0)]}
        for name, change in [("smoke", {"smoke": True}), ("calibration", {"fullStrength": False}), ("short", {"games": 4})]:
            with self.subTest(name):
                self.assertEqual(self.run_main(self.attempt(name, rows, **change))[0], 2)

    def test_unpaired_colours_refused(self) -> None:
        path = self.attempt("a", {2400: [("e4", 1.0, 0.0)]}, games=3)
        with (path / "games.pgn").open("a", encoding="utf-8") as pgn:
            pgn.write(game(2400, "d4", True, 1.0))
        self.assertEqual(self.run_main(path)[0], 2)


if __name__ == "__main__":
    unittest.main()
