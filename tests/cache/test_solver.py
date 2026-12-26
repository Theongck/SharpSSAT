"""Run with python3 tests/cache/test_solver.py after building SharpSSAT."""

import re
import subprocess
import tempfile
import unittest
from fractions import Fraction
from itertools import product
from pathlib import Path
from xml.etree import ElementTree


ROOT = Path(__file__).resolve().parents[2]
TREE = ROOT / "benchmarks/SharpSSAT-dual/ClauSSat-mod/Tree/tree-exa10-10.sdimacs"

# Each consecutive triple must contain a true variable. Enumerate all 256
# assignments independently of the solver for both counting and fair coins.
TRIPLES = "".join(f"{i} {i + 1} {i + 2} 0\n" for i in range(1, 7))
MODELS = sum(
    all(any(bits[i : i + 3]) for i in range(6))
    for bits in product((False, True), repeat=8)
)


class CacheTests(unittest.TestCase):
    def solve(self, formula, *flags, expect_hits=True):
        # The solver appends model counts to data.out in its working directory.
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            instance = work / ("case.sdimacs" if "-s" in flags else "case.cnf")
            instance.write_text(formula)
            run = subprocess.run(
                [ROOT / "SharpSSAT", "-cs", "256", *flags, instance],
                cwd=work, capture_output=True, text=True, timeout=15,
            )
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            stats = re.search(r"cache \(stores / hits\)\s+\d+/(\d+)", run.stdout)
            self.assertIsNotNone(stats, run.stdout)
            hits = int(stats[1])
            if "-noCC" in flags:
                self.assertEqual(hits, 0)
            elif expect_hits:
                self.assertGreater(hits, 0, "fixture did not exercise cache reuse")

            if "-s" in flags:
                result = re.search(r"# satisfying probability = (\S+)", run.stdout)
                self.assertIsNotNone(result, run.stdout)
                return Fraction(result[1])
            row = ElementTree.parse(work / "data.out").getroot()
            return int(row[-1].text)

    def test_count(self):
        for flags in ((), ("-noCC",)):
            with self.subTest(flags=flags):
                self.assertEqual(self.solve("p cnf 8 6\n" + TRIPLES, *flags), MODELS)

    def test_identical_residuals_from_different_clauses(self):
        # Both assignments to x1 leave (x2 or x3). Packed IDs can differ.
        formula = "p cnf 3 2\n1 2 3 0\n-1 2 3 0\n"
        for flags in ((), ("-noCC",)):
            with self.subTest(flags=flags):
                self.assertEqual(self.solve(formula, *flags, expect_hits=False), 6)

    def test_probability(self):
        coins = "p cnf 8 6\nr 0.5 1 2 3 4 5 6 7 8 0\n" + TRIPLES
        # In the tree, the existential variables can satisfy all earlier pairs.
        # Universal 18 and 20 require 15 != 17 and 17 != 19, giving p(1-p).
        p = Fraction("0.634")
        cases = [
            (("-s",), coins, Fraction(MODELS, 256)),
            (("-s", "-u"), TREE.read_text(), p * (1 - p)),
        ]
        for mode, formula, expected in cases:
            for cache in ((), ("-noCC",)):
                for numeric in ((), ("-mp",)):
                    flags = mode + cache + numeric
                    with self.subTest(flags=flags):
                        actual = self.solve(formula, *flags)
                        if numeric:
                            self.assertEqual(actual, expected)
                        else:
                            # SharpSSAT prints seven significant digits.
                            self.assertAlmostEqual(actual, expected, delta=Fraction("5e-8"))


if __name__ == "__main__":
    unittest.main()
