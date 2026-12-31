"""Record SharpSSAT measurements with BenchExec, or compare two saved runs."""

import argparse
import math
from pathlib import Path
import subprocess
from xml.etree import ElementTree as ET

from sharpssat_bench.compare import compare
from sharpssat_bench.record import DEFINITION, record


def positive(value):
    n = int(value)
    if n < 1:
        raise argparse.ArgumentTypeError("expected a positive integer")
    return n


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    run = commands.add_parser("run", help="record a new run in a fresh directory")
    run.add_argument("output", type=Path)
    source = run.add_mutually_exclusive_group()
    source.add_argument("--revision", default="HEAD", help="Git revision to build (default HEAD)")
    source.add_argument("--binary", type=Path, help="use this prebuilt executable")
    definition = ET.parse(DEFINITION)
    run.add_argument("--suite", choices=[t.get("name") for t in definition.findall("tasks")],
                     default="smoke")
    run.add_argument("--config", choices=[r.get("name") for r in definition.findall("rundefinition")],
                     default="double")
    run.add_argument("--repeat", type=positive, help="rounds (default 5 for perf, otherwise 1)")
    run.add_argument("--jobs", type=positive, default=1, help="concurrent tasks (default 1)")
    run.add_argument("--cores", help="allowed CPU IDs, e.g. 2,4,6")
    run.add_argument("--seconds", type=positive, help="override per-task CPU time limit")

    diff = commands.add_parser("compare", help="compare saved result directories or JSON files")
    diff.add_argument("baseline", type=Path)
    diff.add_argument("candidate", type=Path)
    diff.add_argument("--reference", type=Path, help="also check against this saved answer set")
    mode = diff.add_mutually_exclusive_group()
    mode.add_argument("--answers-only", action="store_true",
                      help="skip timing and allow a larger baseline or different host")
    mode.add_argument("--max-slowdown", type=float, metavar="PERCENT",
                      help="fail above this geometric mean CPU slowdown")
    diff.add_argument("--csv", type=Path, help="write per-instance comparisons")

    args = parser.parse_args()
    try:
        if args.command == "run":
            return record(args)
        if args.max_slowdown is not None and (
                not math.isfinite(args.max_slowdown) or args.max_slowdown < 0):
            parser.error("--max-slowdown must be a nonnegative percentage")
        return compare(args)
    except (OSError, KeyError, ValueError, ET.ParseError, subprocess.CalledProcessError) as exc:
        parser.error(str(exc))


if __name__ == "__main__":
    raise SystemExit(main())
