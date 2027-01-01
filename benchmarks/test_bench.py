"""Exercise recording and offline comparisons without cgroups or a server."""

import bz2
from contextlib import redirect_stdout
import csv
from importlib.util import find_spec
import io
import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
from types import SimpleNamespace
import unittest
from unittest.mock import patch
from xml.etree import ElementTree as ET

from sharpssat_bench import record


class BenchmarkTests(unittest.TestCase):
    def test_sets(self):
        smoke, perf, full = (record.inputs(s) for s in ("smoke", "perf", "full"))
        self.assertLess(smoke.keys(), perf.keys())
        self.assertLess(perf.keys(), full.keys())
        self.assertEqual({Path(p).parent for p in perf}, {Path(p).parent for p in full})
        corpus = (record.HERE / "SharpSSAT-dual").rglob("*.sdimacs")
        self.assertEqual(set(full.values()), {record.sha256(path) for path in corpus})

    @unittest.skipUnless(find_spec("benchexec"), "optional BenchExec installation")
    def test_tool_info(self):
        from benchexec.util import ProcessExitCode
        from sharpssat_bench.tool import Tool

        tool = Tool()
        stats = "decisions \t 32\nconflicts \t 7\ncache (stores / hits) \t 13/4\n"
        for answer in ["0", "1/3", "0.25", "1e-08", "-1", "2", "1/0", "nan", ""]:
            output = tool.RunOutput((stats + f"# satisfying probability = {answer}\n").splitlines(True))
            run = tool.Run([], ProcessExitCode.create(value=0), output, None)
            if answer in ("0", "1/3", "0.25", "1e-08"):
                self.assertEqual(tool.determine_result(run), "done")
                self.assertEqual(tool.get_value_from_output(output, "probability"), answer)
            else:
                self.assertEqual(tool.determine_result(run), "INVALID OUTPUT")
        for key, value in dict(decisions="32", conflicts="7", hits="4", stores="13").items():
            self.assertEqual(tool.get_value_from_output(output, key), value)
        self.assertEqual(tool.determine_result(tool.Run(
            [], ProcessExitCode.create(value=1), output, None)), "ERROR")

    def test_record(self):
        def execute(command, **kwargs):
            self.assertEqual(command[0], "benchexec")
            self.assertIn("--results-per-rundefinition", command)
            self.assertEqual(command[command.index("--rundefinition") + 1], "exact")
            self.assertEqual(command[command.index("--tasks") + 1], "smoke")
            self.assertIn("--no-hyperthreading", command)
            self.assertEqual(command[command.index("--allowedCores") + 1], "24")
            self.assertEqual(kwargs["cwd"], record.HERE)
            self.assertNotIn("--no-container", command)
            folder = Path(command[command.index("--outputpath") + 1])
            root = ET.fromstring("""
                <result tool="SharpSSAT" starttime="2026-01-01" options="-s -u -mp"
                        timelimit="60s" cpuCores="1" memlimit="4000000000B">
                  <systeminfo hostname="lab"><cpu model="test"/><os name="Linux"/></systeminfo>
                </result>""")
            for name in record.inputs("smoke"):
                run = ET.SubElement(root, "run", name=str(record.HERE / name))
                for key, value in dict(status="done", probability="1/3", cputime="1.1s",
                                       walltime="1.5s", memory="2048B", hits="0").items():
                    ET.SubElement(run, "column", title=key, value=value)
            (folder / "test.results.exact.xml.bz2").write_bytes(bz2.compress(ET.tostring(root)))

        with TemporaryDirectory() as tmp:
            args = SimpleNamespace(binary=Path(__file__), output=Path(tmp) / "saved",
                                   suite="smoke", config="exact", repeat=2, jobs=1,
                                   cores="24", seconds=None)
            with patch.object(record.subprocess, "run", execute), redirect_stdout(io.StringIO()):
                record.record(args)
                with self.assertRaises(FileExistsError):
                    record.record(args)
            data = json.loads((args.output / "results.json").read_text())
            self.assertEqual(len(data["rounds"]), 2)
            self.assertEqual(data["options"], ["-s", "-u", "-mp"])
            row = next(iter(data["rounds"][0].values()))
            self.assertEqual(row, dict(status="done", probability="1/3", cputime=1.1,
                                       walltime=1.5, memory=2048, hits=0))


class ComparisonTests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.base = self.root / "base.json"
        self.new = self.root / "new.json"
        self.reference = self.root / "reference.json"

    def save(self, path, *answers, exact=True, digest="abc", host="lab", times=None):
        rounds = []
        for i, answer in enumerate(answers):
            if answer.startswith("!"):
                row = {"status": answer[1:]}
            else:
                row = dict(status="done", probability=answer, memory=2000, walltime=4,
                           cputime=times[i] if times else 1)
            rounds.append({"family/task": row})
        data = dict(format=1, build={"sha256": "123"}, system={"host": host},
                    config="exact" if exact else "double", options=["-mp"] if exact else [],
                    inputs={"family/task": digest}, repetitions=len(rounds), rounds=rounds)
        path.write_text(json.dumps(data))

    def compare(self, status, *options):
        result = subprocess.run([sys.executable, record.HERE / "bench.py", "compare",
                                 self.base, self.new, *options], text=True, capture_output=True)
        self.assertEqual(result.returncode, status, result.stdout + result.stderr)
        return result.stdout + result.stderr

    def test_numeric_modes(self):
        self.save(self.base, "1/3")
        self.save(self.new, "2/6", "1/3")
        self.assertIn("matched", self.compare(0))
        self.save(self.new, "3333333/10000000")
        self.assertIn("mismatch", self.compare(1))
        self.save(self.new, "0.3333333", exact=False)
        self.assertIn("matched", self.compare(0))
        self.save(self.base, "0")
        self.save(self.new, "1e-12", exact=False)
        self.assertIn("mismatch", self.compare(1))

    def test_failures(self):
        self.save(self.base, "1/3")
        for status in ("TIMEOUT", "OUT OF MEMORY", "INVALID OUTPUT", "ERROR", "ABORTED"):
            self.save(self.new, "1/3", "!" + status)
            report = self.compare(1)
            self.assertIn(status, report)
            self.assertIn("no comparable measurements", report)
        self.save(self.new, "1/3", "1/4")
        self.assertIn("inconsistent", self.compare(1))

    def test_unverified_and_reference(self):
        self.save(self.base, "!TIMEOUT")
        self.save(self.new, "1/3")
        self.assertIn("unverified", self.compare(0))
        self.save(self.reference, "1/3", host="other")
        self.assertIn("gained (checked)", self.compare(0, "--reference", self.reference))
        self.save(self.reference, "1/4")
        self.assertIn("reference mismatch", self.compare(1, "--reference", self.reference))

    def test_incompatible_results(self):
        self.save(self.base, "1/3")
        self.save(self.new, "1/3", host="other")
        self.assertIn("Different settings", self.compare(2))
        self.assertIn("matched", self.compare(0, "--answers-only"))
        self.save(self.new, "1/3", digest="def")
        self.assertIn("changed input", self.compare(2, "--answers-only"))
        data = json.loads(self.new.read_text())
        data["rounds"][0].clear()
        self.new.write_text(json.dumps(data))
        self.assertIn("Incomplete", self.compare(2))

    def test_larger_reference(self):
        self.save(self.base, "1/3")
        self.save(self.new, "1/3")
        data = json.loads(self.base.read_text())
        data["inputs"]["other/task"] = "def"
        data["rounds"][0]["other/task"] = {"status": "TIMEOUT"}
        self.base.write_text(json.dumps(data))
        self.assertIn("Different task sets", self.compare(2))
        report = self.compare(0, "--answers-only")
        self.assertIn("matched", report)
        self.assertNotIn("TIMEOUT", report)

    def test_performance(self):
        self.save(self.base, "1", "1", "1", times=[10, 80, 9])
        self.save(self.new, "1", "1", "1", times=[90, 12, 11])
        report = self.compare(1, "--max-slowdown", "5", "--csv", self.root / "report.csv")
        self.assertIn("CPU slowdown", report)
        with (self.root / "report.csv").open() as stream:
            row = next(csv.DictReader(stream))
            self.assertEqual(float(row["cputime_ratio"]), 1.2)
        self.compare(0, "--max-slowdown", "25")


if __name__ == "__main__":
    unittest.main()
