#!/usr/bin/env python3
"""Random programs that once found a bug, and a few more. For others:
fuzz/fuzz.py and fuzz/locals.py."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "fuzz"))
import fuzz
import locals as debugger


class RandomProgramTests(unittest.TestCase):
    def results(self, seeds, wide=False):
        with tempfile.TemporaryDirectory() as work:
            for seed in seeds:
                with self.subTest(seed=seed):
                    _, outcome, message = fuzz.one(
                        seed, ["0", "1", "s"], Path(work), wide)
                    self.assertEqual((outcome, message), ("ok", ""))

    def test_results(self):
        self.results([5111, 20305])

    def test_more_results(self):
        self.results([30048, 30128, 880331])

    def test_64_bits(self):
        self.results([5007, 5011], wide=True)

    def test_variables_in_the_debugger(self):
        with tempfile.TemporaryDirectory() as work:
            dbgvars = debugger.build(Path(work))
            for seed in (54, 77):
                with self.subTest(seed=seed):
                    self.assertIsNone(
                        debugger.check(seed, Path(work), dbgvars)[1])


if __name__ == "__main__":
    unittest.main()
