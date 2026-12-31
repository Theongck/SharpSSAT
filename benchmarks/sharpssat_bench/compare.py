"""Offline comparisons. This module needs neither BenchExec nor a solver binary."""

from collections import Counter, defaultdict
import csv
from fractions import Fraction
import json
import math
from pathlib import Path
from statistics import geometric_mean, median


METRICS = ("cputime", "walltime", "memory")


def load(path):
    if path.is_dir():
        path = path / "results.json"
    data = json.loads(path.read_text())
    if data["format"] != 1:
        raise ValueError(f"Unsupported results format in {path}")
    if not data["inputs"] or not data["rounds"] or len(data["rounds"]) != data["repetitions"]:
        raise ValueError(f"Empty or incomplete results in {path}")
    for rows in data["rounds"]:
        if rows.keys() != data["inputs"].keys():
            raise ValueError(f"Incomplete task list in {path}")
        for name, row in rows.items():
            if row["status"] == "done":
                try:
                    valid = 0 <= Fraction(row["probability"]) <= 1
                except (ValueError, ZeroDivisionError, TypeError):
                    valid = False
                if not valid:
                    raise ValueError(f"Invalid probability for {name} in {path}")
                for key in METRICS:
                    if not math.isfinite(row[key]) or row[key] < 0:
                        raise ValueError(f"Invalid {key} for {name} in {path}")
    return data


def check_inputs(source, candidate):
    for name, digest in candidate["inputs"].items():
        if source["inputs"].get(name) != digest:
            raise ValueError(f"Missing or changed input {name}")


def agree(a, b, exact):
    # Double mode prints seven significant digits. Use a relative tolerance
    # so a small nonzero probability is never treated as zero.
    if exact:
        return a == b
    return abs(a - b) <= min(Fraction("5e-8"), max(a, b) * Fraction("5e-7"))


def outcome(data, name):
    rows = [r[name] for r in data["rounds"]]
    statuses = Counter(r["status"] for r in rows)
    answers = {Fraction(r["probability"]): r["probability"] for r in rows if r["status"] == "done"}
    complete = statuses["done"] == len(rows)
    return {
        "status": ", ".join(f"{s} x{n}" for s, n in sorted(statuses.items())),
        "failed": any(s != "done" and not s.startswith(("TIMEOUT", "OUT OF MEMORY"))
                      for s in statuses),
        "complete": complete,
        "answers": answers,
        "exact": "-mp" in data["options"],
        "medians": {key: median(r[key] for r in rows) for key in METRICS} if complete else {},
    }


def classify(baseline, candidate, reference):
    issues = []
    for label, result in (("base", baseline), ("candidate", candidate), ("reference", reference)):
        if result is None:
            continue
        if result["failed"]:
            issues.append(f"{label} error")
        if len(result["answers"]) > 1:
            issues.append(f"{label} inconsistent")
    if (baseline["complete"] and not candidate["complete"]) or (
            baseline["answers"] and not candidate["answers"]):
        issues.append("lost")

    def mismatch(a, b):
        if len(a["answers"]) != 1 or len(b["answers"]) != 1:
            return False
        return not agree(next(iter(a["answers"])), next(iter(b["answers"])),
                         a["exact"] and b["exact"])

    if mismatch(baseline, candidate):
        issues.append("mismatch")
    if reference:
        if mismatch(baseline, reference):
            issues.append("base vs reference mismatch")
        if mismatch(candidate, reference):
            issues.append("candidate vs reference mismatch")
    if issues:
        return ", ".join(issues), True
    if baseline["complete"] and candidate["complete"]:
        return "matched", False
    if candidate["complete"]:
        checked = baseline["answers"] or (reference and reference["answers"])
        return "gained (checked)" if checked else "gained (unverified)", False
    if baseline["answers"] or candidate["answers"]:
        return "partial", False
    return "unsolved", False


def compare_task(name, baseline, candidate, reference, timing):
    old = outcome(baseline, name)
    new = outcome(candidate, name)
    ref = outcome(reference, name) if reference else None
    verdict, failed = classify(old, new, ref)
    row = {"input": name, "verdict": verdict}
    for label, result in (("base", old), ("candidate", new), ("reference", ref)):
        if result:
            row[label + "_status"] = result["status"]
            row[label + "_probability"] = ", ".join(result["answers"].values())
    if timing:
        for metric in METRICS:
            a = old["medians"].get(metric)
            b = new["medians"].get(metric)
            row["base_" + metric] = a
            row["candidate_" + metric] = b
            row[metric + "_ratio"] = b / a if verdict == "matched" and a and b else None
    return row, failed


def timing_summary(rows):
    print("Candidate / baseline, geometric mean of per-input median ratios")
    ratios = {}
    for key in METRICS:
        values = [r[key + "_ratio"] for r in rows if r[key + "_ratio"]]
        if values:
            ratio = geometric_mean(values)
            ratios[key] = ratio
            print(f"  {key:10} {ratio:.4f}x  ({ratio-1:+.2%}, n={len(values)})")
        else:
            print(f"  {key:10} no comparable measurements")
    families = defaultdict(list)
    for row in rows:
        if row["cputime_ratio"]:
            families[Path(row["input"]).parent.name].append(row["cputime_ratio"])
    for family, values in sorted(families.items()):
        print(f"  {family:24} CPU {geometric_mean(values):.4f}x  (n={len(values)})")
    return ratios.get("cputime")


def compare(args):
    base, new = load(args.baseline), load(args.candidate)
    ref = load(args.reference) if args.reference else None
    check_inputs(base, new)
    if ref:
        check_inputs(ref, new)
    if not args.answers_only:
        if base["inputs"] != new["inputs"]:
            raise ValueError("Different task sets. Use --answers-only for a subset.")
        keys = base["system"].keys() | new["system"].keys()
        changed = sorted(k for k in keys if base["system"].get(k) != new["system"].get(k))
        if changed:
            raise ValueError(f"Different settings ({', '.join(changed)}). Use --answers-only.")
    for label, data in (("Base", base), ("Candidate", new), ("Reference", ref)):
        if data:
            build = data["build"]
            version = build.get("revision", build["sha256"])[:12]
            statuses = Counter(r[name]["status"] for r in data["rounds"] for name in new["inputs"])
            print(f"{label}  {version}  {data['config']}  {data['repetitions']} round(s)  {dict(statuses)}")

    rows = []
    failures = 0
    for name in sorted(new["inputs"]):
        row, failed = compare_task(name, base, new, ref, not args.answers_only)
        rows.append(row)
        if failed:
            failures += 1
            print(f"FAIL {row['verdict']}  {name}")
            for key in ("base", "candidate", "reference"):
                if key + "_status" in row:
                    print(f"  {key}  {row[key + '_status']}  {row[key + '_probability']}")
    print(f"Instances  {dict(Counter(row['verdict'] for row in rows))}")
    if not args.answers_only:
        cpu = timing_summary(rows)
        if args.max_slowdown is not None:
            if cpu is None:
                print("FAIL no comparable CPU measurements")
                failures += 1
            elif cpu > 1 + args.max_slowdown / 100:
                print(f"FAIL CPU slowdown above {args.max_slowdown:g}%")
                failures += 1
    if args.csv:
        with args.csv.open("x", newline="") as stream:
            writer = csv.DictWriter(stream, fieldnames=rows[0].keys())
            writer.writeheader()
            writer.writerows(rows)
    return int(bool(failures))
