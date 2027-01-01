# SharpSSAT regression benchmarks

Record one revision and configuration per directory. A completed run's `results.json` is a reusable baseline for both probabilities and performance. Comparing two saved runs requires only Python and the scripts in this directory. All commands below start at the repository root.

## Local checks

Run `make -s test` before benchmarking. It exercises the cache, model counting, SSAT probabilities and the semantics of small strategies, DNNFs and certificates. It also tests the benchmark infrastructure without launching BenchExec. Only the tool-info test is skipped when the BenchExec Python package is unavailable.

## Lab server

Use a Linux host with [BenchExec and delegated cgroups](https://github.com/sosy-lab/benchexec/blob/main/doc/INSTALL.md#setting-up-cgroups). The workflow was tested with BenchExec 3.38 and Python 3.10. For Git builds, install Git, tar, Make, a C++20-capable g++ and the GMP development libraries. Keep the machine idle and use the same CPU allocation and compiler for comparisons. Choose CPU IDs from `lscpu -e=CPU,CORE,SOCKET` on the server. Avoid sharing a physical core between tasks.

The runner passes `--no-hyperthreading` to BenchExec so you can select a single logical CPU even when its sibling is outside the job's allocation. For example, if CPUs 0 and 24 share a physical core and only CPU 24 is available, use `--cores 24`. Choose one allowed CPU per physical core for parallel runs and keep `--jobs` within that count. Other users can still run on sibling CPUs, so reserve whole physical cores for timing comparisons when possible.

Start with a short end-to-end check. Use a fresh directory for each run, on storage visible to BenchExec containers. The example uses ignored directories inside the checkout.

```bash
out=benchmarks/results
python3 benchmarks/bench.py run "$out/smoke" --suite smoke
```

The default build uses the committed `HEAD`. The runner exports the selected revision's `makefile` and `src/` to a temporary directory and runs `make -j4 all`. The suite and tool integration always come from the current checkout, so the solver revision may predate this infrastructure. Use `--binary ./SharpSSAT` to measure a prebuilt executable, including an uncommitted change.

### Record a baseline once

Pick a trusted commit. The commands below use `313ede6` as an example. Replace CPU 2 with an available lab CPU and reuse that choice for future runs.

```bash
out=benchmarks/results
base=313ede6
python3 benchmarks/bench.py run "$out/$base-perf" --revision "$base" --suite perf --cores 2
python3 benchmarks/bench.py run "$out/$base-full" --revision "$base" --suite full --cores 2
```

The two suites are independent. Record only those you intend to compare. Each baseline already contains the solver's printed probabilities. For an additional correctness check, save an exact run once. It can cover both suites.

```bash
python3 benchmarks/bench.py run "$out/$base-answers" --revision "$base" --suite full --config exact --cores 2
```

Use `exact-no-cache` to obtain references independent of the component cache when feasible. A baseline records the behavior of a particular solver revision. Agreement cannot establish mathematical correctness. Review mismatches before replacing the baseline.

### Evaluate changes

Only run the candidate. Values of `out` and `base` are as above.

```bash
candidate=$(git rev-parse --short HEAD)
python3 benchmarks/bench.py run "$out/$candidate-perf" --suite perf --cores 2
python3 benchmarks/bench.py compare "$out/$base-perf" "$out/$candidate-perf" --csv "$out/$candidate-perf/comparison.csv"
```

For a full evaluation use `--suite full` and the saved full baseline. The same commands work for two configurations of one revision. For example, reuse the candidate's default run to measure a smaller cache, and check both against the optional exact reference.

```bash
python3 benchmarks/bench.py run "$out/$candidate-small" --suite perf --config small-cache --cores 2
python3 benchmarks/bench.py compare "$out/$candidate-perf" "$out/$candidate-small" --reference "$out/$base-answers"
```

For correctness alone, the baseline can be from another machine or a larger suite. Copy just the two JSON files to compare them offline.

```bash
python3 benchmarks/bench.py compare "$out/$base-answers/results.json" "$out/$candidate-perf/results.json" --answers-only
```

## Workloads and resource limits

[ssat.xml](ssat.xml) defines configurations, task sets and output columns. The runner selects one overlapping task set and one configuration per run.

| Suite | Unique inputs | Default rounds | Selection |
|---|---:|---:|---|
| [smoke](sets/smoke.set) | 5 | 1 | Tracked instances from the local solver tests |
| [perf](sets/perf.set) | 54 | 5 | Smoke cases and two size samples per family |
| [full](sets/full.set) | 692 | 1 | All distinct SSAT inputs across 25 families |

The full set keeps the first path in lexicographic order for each SHA-256 digest. Four duplicate copies in MaxCount remain in the original collection. The initial performance set uses the first and third file-size quartiles of each family, with one overlap with smoke. Refine it after the first lab run using measured times, cache hits and memory use. Record a new performance baseline when membership changes. Use explicit paths relative to each `.set` file, one per line. The runner checks membership and input hashes.

All configurations use `-s -u`. The default `double` uses `-cs 256`. The `exact` configuration adds `-mp`. Their `double-no-cache` and `exact-no-cache` variants add `-noCC`. The `small-cache` configuration uses `-cs 14` and `pure` adds `-p` to the default. Cache budgets are in decimal MB.

BenchExec limits each task to one core, 60 CPU seconds and 4 GB of total memory. Use `--seconds 300` for a longer budget, `--repeat 3` to change the number of rounds, or `--jobs 4 --cores 2,4,6,8` to run four tasks concurrently. At the default limit a single full round can take up to 11.5 CPU hours plus overhead. Use the same limits, parallelism and CPU IDs for both measurements.

## Interpreting results

- `run` leaves one native BenchExec result and compressed logs per round. It writes `results.json` after all rounds complete. It refuses to overwrite an existing directory. The snapshot records input hashes, binary identity, build revision and compiler for Git builds, flags, host, limits and per-run values. The XML disables collection of solver-created files. No large circuits or certificates are stored. Keep native XML private if the runner environment contains sensitive values. The JSON omits environment variables.
- BenchExec's `done` means that the solver exited successfully and printed a valid probability. Its property score is unused. The `compare` command checks numerical agreement. Two exact answers are compared as fractions. If either result uses seven-digit floating-point output, the difference must be within both 5e-8 absolute and 5e-7 relative tolerance. Zero must match zero.
- The optional `--reference` checks each side's available answers in addition to the baseline comparison. It must cover every candidate input. A timeout or memory limit supplies no answer. Newly solved inputs without a reference are unverified. Partial, unsolved, lost and gained cases are reported separately.
- Performance comparisons require identical input paths and contents, machine settings, BenchExec version, limits and parallelism. A ratio below 1 favors the candidate. Ratios use the median of each input's rounds, then a geometric mean across inputs. Only consistent matching answers completed in every round contribute. Zero measurements are excluded from that metric. CSV times are seconds and peak memory is in bytes. The CSV path must be new.
- `compare` exits with 1 for inconsistent answers, mismatches, solver errors or lost solves, and 2 for invalid input or incompatible runs. Timeouts and memory limits shared by both sides do not fail the comparison. By default timing is informational. After measuring normal variation, add e.g. `--max-slowdown 5` to fail above a 5% overall CPU slowdown or if no CPU ratios are available.

For an interactive view of individual rounds, use BenchExec's table generator. The table shows the raw printed answers. Use `compare` for numerical grading.

```bash
PYTHONPATH=benchmarks table-generator -x benchmarks/table.xml --no-diff -o "$out/$candidate-perf/table" "$out/$base-perf"/round-*/*.xml.bz2 "$out/$candidate-perf"/round-*/*.xml.bz2
```
