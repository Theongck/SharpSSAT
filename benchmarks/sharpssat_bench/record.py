"""Run one named BenchExec configuration and save a portable set of measurements."""

import bz2
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory
from xml.etree import ElementTree as ET


HERE = Path(__file__).resolve().parents[1]
DEFINITION = HERE / "ssat.xml"


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def inputs(suite):
    # These sets deliberately list files explicitly. A missed glob or a new
    # instance should never silently change the population of a comparison.
    tasks = ET.parse(DEFINITION).find(f"tasks[@name='{suite}']")
    manifest = HERE / tasks.findtext("includesfile")
    hashes = {}
    for line in manifest.read_text().splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        path = (manifest.parent / line).resolve()
        name = str(path.relative_to(HERE))
        if name in hashes:
            raise ValueError(f"Duplicate input {name}")
        hashes[name] = sha256(path)
    if not hashes or len(set(hashes.values())) != len(hashes):
        raise ValueError(f"Empty suite or duplicate file contents in {manifest}")
    return hashes


def prepare_solver(args, build):
    exe = build / "SharpSSAT"
    if args.binary:
        shutil.copy2(args.binary, exe)
        info = {"binary": str(args.binary.resolve())}
    else:
        def git(*options):
            return subprocess.check_output(["git", *options], cwd=HERE.parent)

        revision = git("rev-parse", "--verify", "--end-of-options",
                       args.revision + "^{commit}").decode().strip()
        archive = git("archive", revision, "makefile", "src")
        subprocess.run(["tar", "-xf", "-"], input=archive, check=True, cwd=build)
        subprocess.run(["make", "-j4", "all"], cwd=build, check=True)
        compiler = subprocess.check_output(["g++", "--version"], text=True).splitlines()[0]
        info = {"revision": revision, "compiler": compiler}
    info["sha256"] = sha256(exe)
    info["bytes"] = exe.stat().st_size
    return info


def parse_result(path, expected):
    """Read BenchExec's native result, preserving the solver's probability string."""
    with bz2.open(path, "rb") as stream:
        root = ET.parse(stream).getroot()
    if root.get("error") or root.get("tool") != "SharpSSAT":
        raise ValueError(f"Unusable result {path} ({root.get('error', 'unexpected tool')})")
    system = root.find("systeminfo")
    settings = {
        "host": system.get("hostname"),
        "cpu": system.find("cpu").attrib,
        "os": system.find("os").get("name"),
        "limits": {key: root.attrib[key] for key in ("cpuCores", "timelimit", "memlimit")},
        "benchexec": root.get("generator"),
    }
    measurements = {}
    for run in root.findall("run"):
        name = str((path.parent / run.attrib["name"]).resolve().relative_to(HERE))
        if name in measurements or name not in expected:
            raise ValueError(f"Unexpected or repeated task {name}")
        fields = {c.attrib["title"]: c.get("value") for c in run.findall("column")}
        row = {"status": fields["status"]}
        for key, unit in (("cputime", "s"), ("walltime", "s"), ("memory", "B")):
            value = fields.get(key)
            if value is None and row["status"] != "done":
                continue
            if not value or not value.endswith(unit):
                raise ValueError(f"Missing or invalid {key} for {name}")
            row[key] = float(value[:-1]) if unit == "s" else int(value[:-1])
        if row["status"] == "done":
            row["probability"] = fields["probability"]
            for key in ("decisions", "conflicts", "hits", "stores"):
                if fields.get(key) is not None:
                    row[key] = int(fields[key])
        measurements[name] = row
    if measurements.keys() != expected.keys():
        raise ValueError(f"Missing tasks in {path}")
    return settings, root.attrib["options"].split(), root.attrib["starttime"], measurements


def record(args):
    destination = args.output.resolve()
    hashes = inputs(args.suite)
    destination.mkdir(parents=True, exist_ok=False)
    repetitions = args.repeat or (5 if args.suite == "perf" else 1)
    snapshot = {"format": 1, "suite": args.suite, "config": args.config,
                "inputs": hashes, "repetitions": repetitions, "rounds": []}
    env = os.environ.copy()
    env["PYTHONPATH"] = os.pathsep.join(filter(None, (str(HERE), env.get("PYTHONPATH"))))
    with TemporaryDirectory(dir=destination) as tmp:
        snapshot["build"] = prepare_solver(args, Path(tmp))
        for index in range(1, repetitions + 1):
            folder = destination / f"round-{index}"
            folder.mkdir()
            command = [
                "benchexec", str(DEFINITION), "--tool-directory", tmp,
                "--outputpath", str(folder), "--results-per-rundefinition",
                # A job's CPU allocation may include only one thread of a physical core.
                "--no-hyperthreading",
                "--rundefinition", args.config, "--tasks", args.suite,
                "--numOfThreads", str(args.jobs), "--name", f"{destination.name}-{index}",
            ]
            if args.cores:
                command.extend(["--allowedCores", args.cores])
            if args.seconds:
                command.extend(["--timelimit", str(args.seconds)])
            subprocess.run(command, cwd=HERE, env=env, check=True)
            files = list(folder.glob("*.results.*.xml.bz2"))
            if len(files) != 1:
                raise ValueError(f"Expected one BenchExec result in {folder}")
            system, options, started, rows = parse_result(files[0], hashes)
            system.update(jobs=args.jobs, cores=args.cores)
            if index == 1:
                snapshot.update(system=system, options=options, started=started)
            elif system != snapshot["system"] or options != snapshot["options"]:
                raise ValueError("Benchmark settings changed between rounds")
            snapshot["rounds"].append(rows)
    if inputs(args.suite) != hashes:
        raise ValueError("Input files changed during benchmarking")
    target = destination / "results.json"
    target.write_text(json.dumps(snapshot, indent=2, allow_nan=False) + "\n")
    statuses = Counter(r["status"] for rows in snapshot["rounds"] for r in rows.values())
    print(f"Saved {len(hashes)} instances × {repetitions} rounds in {target}")
    print(f"Outcomes before numerical comparison  {dict(statuses)}")
