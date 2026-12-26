"""Run with python3 tests/cache/test_solver.py > runs.csv after building SharpSSAT.

Uses GNU time and timeout on Linux. Test diagnostics go to stderr.
"""

import csv
import re
import subprocess
import sys
import tempfile
import time
import unittest
from fractions import Fraction
from itertools import product
from pathlib import Path
from xml.etree import ElementTree


ROOT = Path(__file__).resolve().parents[2]
BENCHMARKS = Path("benchmarks/SharpSSAT-dual")

# Each consecutive triple must contain a true variable. Enumerate all 256
# assignments independently of the solver for both counting and fair coins.
TRIPLES = "".join(f"{i} {i + 1} {i + 2} 0\n" for i in range(1, 7))
MODELS = sum(
    all(any(bits[i : i + 3]) for i in range(6))
    for bits in product((False, True), repeat=8)
)


class CacheTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.metrics = csv.writer(sys.stdout, lineterminator="\n")
        cls.metrics.writerow(["input", "flags", "wall_ms", "peak_rss_kib", "cache_hits"])

    def solve(self, name, *flags, formula=None, expect_hits=True):
        # The solver appends model counts to data.out in its working directory.
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            if formula is None:
                instance = ROOT / name
                self.assertTrue(instance.is_file(), f"Missing benchmark: {instance}")
            else:
                instance = work / name
                instance.write_text(formula)
            options = ("-cs", "256", *flags)
            # The solver's gettimeofday clock can step backwards during a run.
            start = time.monotonic_ns()
            # Bound the entire process group, including the solver under time.
            run = subprocess.run(
                ["timeout", "-k", "1s", "15s", "/usr/bin/time", "-f", "%M", "-o", "rss",
                 ROOT / "SharpSSAT", *options, instance],
                cwd=work, capture_output=True, text=True,
            )
            wall_ms = (time.monotonic_ns() - start) / 1_000_000
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            stats = re.search(r"cache \(stores / hits\)\s+\d+/(\d+)", run.stdout)
            self.assertIsNotNone(stats, run.stdout)
            hits = int(stats[1])
            peak_rss = int((work / "rss").read_text())
            self.assertGreater(wall_ms, 0)
            self.assertGreater(peak_rss, 0)
            self.metrics.writerow([name, " ".join(options), f"{wall_ms:.3f}", peak_rss, hits])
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
                count = self.solve("triples.cnf", *flags, formula="p cnf 8 6\n" + TRIPLES)
                self.assertEqual(count, MODELS)

    def test_identical_residuals_from_different_clauses(self):
        # Both assignments to x1 leave (x2 or x3). Packed IDs can differ.
        formula = "p cnf 3 2\n1 2 3 0\n-1 2 3 0\n"
        for flags in ((), ("-noCC",)):
            with self.subTest(flags=flags):
                count = self.solve("residuals.cnf", *flags, formula=formula, expect_hits=False)
                self.assertEqual(count, 6)

    def check_probability(self, name, expected, *mode, formula=None, expect_hits=True):
        for cache in ((), ("-noCC",)):
            for numeric in ((), ("-mp",)):
                flags = ("-s",) + mode + cache + numeric
                with self.subTest(instance=str(name), flags=flags):
                    actual = self.solve(name, *flags, formula=formula, expect_hits=expect_hits)
                    if numeric:
                        self.assertEqual(actual, expected)
                    else:
                        # SharpSSAT prints seven significant digits.
                        self.assertAlmostEqual(actual, expected, delta=Fraction("5e-8"))

    def test_probability(self):
        coins = "p cnf 8 6\nr 0.5 1 2 3 4 5 6 7 8 0\n" + TRIPLES
        self.check_probability("triples.sdimacs", Fraction(MODELS, 256), formula=coins)

    def test_benchmarks(self):
        clau = BENCHMARKS / "ClauSSat-mod"
        # In the tree, the existential variables can satisfy all earlier pairs.
        # Universal 18 and 20 require 15 != 17 and 17 != 19, giving p(1-p).
        p = Fraction("0.634")
        self.check_probability(clau / "Tree/tree-exa10-10.sdimacs", p * (1 - p), "-u")

        # Regression values from the pre-refactor solver with -s -u -mp -noCC.
        # Counter returns zero probability with no hits in the packed cache.
        self.check_probability(clau / "Counter/cnt02e.sdimacs", 0, "-u", expect_hits=False)
        self.check_probability(
            clau / "sand-castle/SC-10.sdimacs", Fraction(247466715168631, 256000000000000), "-u"
        )
        self.check_probability(clau / "stracomp/x10.4.sdimacs", Fraction(831, 1024), "-u")
        self.check_probability(
            BENCHMARKS / "game/breakthrough-rand/breakthrough-rand_2x5_h2.sdimacs",
            Fraction("0.3333333333333334"), "-u",
        )


if __name__ == "__main__":
    unittest.main()
