# Modularizing SharpSSAT's component cache

## Decision

Keep one cache implementation and select a concrete key policy at build time. Start with the current difference-packed sharpSAT key. The first alternative should be **D4 i**. It exercises the missing residual-clause interface, can reuse results across different original clause IDs, and requires neither probabilistic matches nor variable renaming.

The [C++20 baseline](#c20-build-measurements) isolates the language switch from the cache work. Keep the existing executable, command line, search, decomposition and output behavior by default. Zero overhead means that selecting the packed policy adds no dispatch, allocations, entry fields, formula scans or key copies to the existing path. Other schemes pay for their own representation and matching work. Verify this claim before optimizing the underlying cache.

## Review and test every commit

Each commit should answer one review question. A mechanical rename updates the declaration, definition and all callers together. A file move includes only the include and build changes required to keep it compiling. Put any reindentation in a separate commit and check that `git diff -w HEAD^ HEAD` is empty for that commit. Skip cosmetic churn when possible. Keep behavior changes separate from all three.

Build and run the suite before committing, then verify the exact committed tree before starting the next change. This applies to tests, moves, renames, whitespace and documentation too. A new behavior and its regression test belong in the same commit if the test would fail on the parent. Never leave a broken revision for a later commit to repair.

### Reproduce the check

Run from the repository root on Linux with Bash, Git, Make, GCC, GMP, Python 3, GNU `time` at `/usr/bin/time` and GNU `timeout`. A fresh archive excludes local binaries, stale objects and the ignored `test/` directory. The CSV goes outside the checkout.

```bash
(
  set -eo pipefail
  rev=$(git rev-parse HEAD)
  run=$(mktemp -d)
  git archive "$rev" | tar -x -C "$run"
  cd "$run"
  make -j4 all
  make -s test > "$rev.csv"
  printf 'Results in %s/%s.csv\n' "$run" "$rev"
)
```

The [regression suite](../tests/cache/test_solver.py) makes 44 solver runs. Twenty use tracked files directly from [benchmarks/SharpSSAT-dual](../benchmarks/SharpSSAT-dual). Each benchmark runs with `-s -u` in all four combinations of cache enabled or `-noCC` and `double` or `-mp`. Run just these cases with `python3 tests/cache/test_solver.py CacheTests.test_benchmarks > benchmarks.csv`.

| Benchmark | What it exercises |
| --- | --- |
| `Tree/tree-exa10-10.sdimacs` | Quantified probability with an independently derived answer |
| `Counter/cnt02e.sdimacs` | Zero probability and a search with no packed cache hits |
| `sand-castle/SC-10.sdimacs` | Frequent reuse with nonuniform probabilities |
| `stracomp/x10.4.sdimacs` | A larger population of stored components |
| `game/breakthrough-rand/breakthrough-rand_2x5_h2.sdimacs` | A stochastic game with alternating quantifiers |

The last four expected probabilities come from the pre-refactor solver with `-s -u -mp -noCC`. Eight runs use small generated formulas with known counts or probabilities, including the identical-residual example. Sixteen more runs evaluate generated BLIF strategies (`-k` and `-k -u`), dec-DNNF (`-d`) and both certificate circuits (`-l`) on small formulas in both numeric modes with and without caching. Reuse cases must hit with caching enabled. All disabled runs must report zero hits.

Each CSV row identifies the input and flags and records elapsed wall time in milliseconds, the process peak resident set in KiB and cache hits. The runner uses a monotonic clock around the command, so `wall_ms` includes process startup, shutdown and measurement overhead. Peak RSS includes the whole solver. The `-cs 256` option sets a cache budget. A missing measurement, timeout, crash or wrong answer fails the suite. Keep the raw rows with the revision and compiler settings. These short runs catch correctness failures and provide measurements. Use repeated runs on larger inputs for performance decisions.

As each cache unit test or preset lands, extend the same check in that commit. Always test the default packed build. Also build each supported preset in its own directory and run its applicable cases, including expected rejection of unsupported modes.

## C++20 build measurements

The C++20 build (`e818702`) changed only the compiler standard from the C++11 baseline (`9ce49b3`). Both passed all 28 regression runs. Reported probabilities, decisions, cache stores and hits matched across all 20 benchmark configurations. The executable grew from 569,624 to 577,440 bytes (+1.37%).

**Overall wall time was similar, but cached floating-point runs slowed down.** The table shows medians over ten paired rounds. Each mode covers five benchmarks. For each round, sum wall times and take the largest individual peak RSS. Compute the all-modes row independently over all 20 runs.

| Mode | C++11 ms | C++20 ms | Time change | C++11 peak KiB | C++20 peak KiB |
| --- | ---: | ---: | ---: | ---: | ---: |
| Cached, double | 394.92 | 403.76 | +2.24% | 27,708 | 27,670 |
| Cached, rational | 555.86 | 560.28 | +0.80% | 33,880 | 33,938 |
| Uncached, double | 464.36 | 466.96 | +0.56% | 12,974 | 12,934 |
| Uncached, rational | 850.45 | 844.80 | −0.66% | 13,168 | 13,176 |
| All modes | 2,278.83 | 2,273.91 | −0.22% | 33,880 | 33,938 |

C++20 was faster overall in five of ten pairs. The middle 50% of round times spanned 2,244–2,306 ms for C++11 and 2,264–2,300 ms for C++20. In a separate 20-pair check of cached double alone, C++20 was slower in 17 pairs. The median rose from 401.17 to 413.66 ms (+3.11%). The largest absolute increase was on `x10.4`, from 257.31 to 266.37 ms.

To repeat the comparison, build both revisions from clean archives with GCC 11.4.0, `-O3` and the same GMP libraries. Run `taskset -c 3 python3 tests/cache/test_solver.py CacheTests.test_benchmarks` in each tree, with one unmeasured warm-up per build. Alternate which build runs first in successive rounds. For the separate check, repeat only the five `-cs 256 -s -u` commands with the same timing wrappers. These measurements cover one Linux host and the five tracked inputs above.

## Boundaries in this checkout

| Current code | Proposed responsibility |
| --- | --- |
| [solver.cpp](../src/solver.cpp), [solver.h](../src/solver.h) | Keep decisions, branch semantics, result publication on backtrack and trace ownership here. Replace both calls through `component_analyzer_.cache()` with analyzer memory queries. |
| [component_management.cpp](../src/component_management.cpp), [component_management.h](../src/component_management.h) | Keep component discovery, sorting, stack lifetime, isolated-variable factors, hit consumption and the choice of which components to invalidate here. Remove direct entry and tree access. |
| `ComponentCache` in those files and [component_management-inl.h](../src/component_management-inl.h) | Move into `src/cache/component_cache.{h,tpp}`. Own buckets, slots, parent links, pins, time, eviction, invalidation, accounting and cache statistics. |
| [component_types.h](../src/component_types.h), [component_types.cpp](../src/component_types.cpp) | Keep the unpacked `Component` and opaque ID. Split the packed inheritance chain into `cache/entry.h` and `cache/keys/packed_ids.h`. Move bit packing and width setup with the key. Keep `CacheBucket` private to the cache. |

Use `ComponentCache<TProb, Policy>` with a single `ActivePolicy` alias in a build configuration header. Store `ComponentCache<TProb, ActivePolicy>` directly in `ComponentAnalyzer<TProb>`. This keeps the policy out of `Solver`, `StackLevel`, `Instance` and the public analyzer template parameters. Keep both explicit probability instantiations (`double`, `mpq_class`). Include hot definitions where the analyzer is instantiated. Move any remaining explicit cache instantiations with the implementation and remove obsolete friend declarations.

Use one make variable such as `CACHE_SCHEME=packed` to select a named preset. Give each preset separate object, dependency and binary paths so switching schemes cannot reuse an incompatible analyzer layout. Keep plain `make` producing `SharpSSAT`. Compile only the selected policy and its dependencies. Keep `-noCC` as the existing runtime switch. No virtual base, type-erased callback, per-probe switch or union of every key type is needed.

## Cache protocol

Expose operations along these lines. Names are illustrative. Output references preserve the existing GMP assignment path.

```cpp
void init(const FormulaView& formula);
CacheEntryID createRoot(const Component& root);
bool probeCount(const ComponentView& c, CacheEntryID parent,
                CacheEntryID& pending, mpz_class& count);
bool probeProb(const ComponentView& c, CacheEntryID parent,
               CacheEntryID& pending, TProb& prob, Node*& node);
void publishCount(CacheEntryID id, const mpz_class& count);
void publishProb(CacheEntryID id, const TProb& prob, Node* node);
void release(CacheEntryID id);
void invalidateSubtree(CacheEntryID id);
unsigned long recomputeBytes();
```

1. Initialize after the analyzer builds its clause tables and knows both ID bounds. Preserve slot 0 as invalid and slot 1 as the pinned root. Treat root construction separately from probing. Preserve the existing root setup under `-noCC` during extraction.
2. In `recordRemainingCompsFor`, probe once after `closeClauseData()`. Both overloads use one internal search. Initially keep create-before-lookup, including clock increments, budget checks and the current rule that only occupied buckets count as lookups. On a hit copy the result, discard the temporary entry, return pending ID 0 and let the analyzer include the result, attach any required node and pop the component. Never release the matching stored entry on a hit.
3. On a miss return a pinned, unpublished ID linked to its parent. Store the ID on the component. Sorting moves components, so a stack offset is unsuitable as identity. The current stack ID acts as a pin. Preserve that property. Only published entries appear in buckets. Zero counts and probabilities are valid results.
4. Keep publication at the existing points in `Solver::backtrack`, including root completion. Store the count or probability and borrowed trace pointer, update size and age, then index once. Keep trace allocation and destruction outside the cache.
5. On an unsatisfiable branch invalidate the same range starting at `remaining_components_ofs()` before normal stack cleanup. Unlink and erase entire subtrees, including unpublished entries. Clear invalidated component IDs immediately so later cleanup cannot release a recycled slot. Normal pops release pins without discarding reusable results. Disabled caching skips child probes, publication and invalidation. Release of ID 0 is a no-op.
6. Preserve median-age eviction of unpinned entries. Reparent surviving descendants on eviction. Invalidation instead removes descendants. Test these operations separately. Address the existing empty `scores` case in `deleteEntries()` in a dedicated change. If nothing can be freed, allow pinned work to exceed the soft limit temporarily, report it and retry after release. Do not leave the current unconditional below-limit assertion in that path.

## Policy contract and input data

An entry owns a concrete key, result storage and lifecycle metadata by composition. Keep the existing result types initially. Move variable count into common metadata only if the key cannot supply it without extra storage. Count owned key buffers once in memory reporting. Keep packing widths in per-formula policy state, outside entries. Build keys in place and prevent accidental shallow copies of owning bit buffers.

A C++20 concept checks that a policy provides a key type, initialization, construction from a borrowed component view, a bucket hash, equality and owned byte size. Key semantics still need tests. Implement named presets by composing a **description** with a **match rule** where useful. Allow the packed path to fuse encoding and hashing as it does today. Exact matching checks full length and contents after hash filtering. A digest-only policy retains only its digest and required metadata. Keep representation tags distinct if a single scheme uses a fallback.

The analyzer supplies a read-only view valid for one probe. Use `std::span<const unsigned>` for the sorted variable and active long-clause ID ranges, excluding their sentinels. These are the only ranges the packed path needs. Supply other data through concrete inline accessors or templated visitors. Keep optional indexes and scratch storage in policies that use them. Never retain assignment-dependent views across backtracking.

- Define “original” relative to the fixed formula used by `ComponentAnalyzer::initialize` after preprocessing. Scope the cache to that formula. Exclude learned search clauses. Resolve active long IDs through `cls_id_to_Ofs_` and `literal_pool_`. Emit surviving signed literals of component variables, filtering falsified literals and skipping satisfied clauses. Compare residual length with the original length to identify shortened clauses. Check agreement with analyzer membership under pure elimination.
- Original binaries live in polarity-specific links outside `Component::clsBegin()`. For all-clause descriptions enumerate internal active binary pairs once, preserving signs. Build stable binary IDs only for policies needing them, in a namespace disjoint from long IDs. A long clause shortened to two literals retains its long origin.
- For explicit CNF normalize literal order, clause order and duplicates, with unambiguous clause boundaries. ID descriptions retain distinct original IDs even for identical residuals. Keep isolated-variable factors in the analyzer. For schemes inferring variables from literals, assert that the represented support covers every counted component variable.

## Scheme roadmap

Based on the local reference `caching-schemes.pdf`, slides 3–18. The tests can run without the PDF. V denotes the sorted residual variable set.

| Preset | Description and match rule |
| --- | --- |
| sharpSAT / D4 p | V and active original long IDs, difference-packed with full equality. Share the description and verify equivalence before adding a second encoding. |
| Cachet / D4 b | Entire normalized residual CNF, including original binaries. Full equality. |
| D4 h′ / 2 | h′ uses V and all active original IDs. 2 uses V and residual literals from original long clauses only. |
| D4 i / i′ | V plus only shortened clauses. i uses residual literals and i′ uses original IDs. |
| Ganak | Hash a framed encoding of V and long IDs. Offer full verification first, then explicitly opt-in digest-only PCC. |
| Cara | Compute per-polarity clause-length moments, optionally flip by occurrence counts, break ties deterministically and compare the full locally renamed CNF. Keep subsumed clauses. Missed isomorphisms are expected. |
| SymGANAK | Canonically label the colored clause/literal graph with complement edges. Compare full canonical encodings first. Add optional digest-only PSCC separately. Use tagged packed fallback outside the configured size range. Link a labeling library only for this build. |

### Soundness gates

- Preserve the packed default for all current modes. Qualify new exact, original-ID-preserving schemes first on #SAT, then on SSAT with the same variable identities, prefix, probabilities and residual semantics. Validate trace reuse independently for `-k`, `-d`, `-l` and supported `-u` combinations. Reject unsupported combinations at startup before search.
- Initially restrict renaming to unweighted scalar #SAT. SSAT reuse would require a bijection preserving quantifier types, prefix dependencies and literal weights, including complementary probabilities on flips. A cached `Node*` uses original IDs. Renamed outputs require storing the old map and composing it with the inverse new map to transform the trace, with separate semantic tests.
- Keep digest-only builds explicit, labeled probabilistic and initially scalar #SAT only. Record family, width and seed. Never infer the CLHash guarantee on slide 7 for another hash family or claim a solver error bound from width alone. Keep exact GMP arithmetic distinct from key certainty.

## Proposed commit sequence

The first two commits establish the regression suite (`d4d498c`) and per-run measurements (`a6ca2a1`). The plan is a separate documentation commit. Each row below is one subsequent commit. The check in the last column supplements the clean build and full suite above.

### Establish the implementation baseline

| Commit | Scope | Additional check |
| --- | --- | --- |
| 1. Build with C++20 (done) | Changed only the standard flag in `makefile`. | See [build measurements](#c20-build-measurements). |
| 2. Fix zero-width gaps | Use `std::bit_width` for variable and clause gaps. Include a consecutive-ID regression. | Run the fixture with `-fsanitize=float-cast-overflow -fno-sanitize-recover=all`. The old expression converts negative infinity to unsigned for zero gaps. |
| 3. Characterize packed keys | Add tests of the current exact key, including empty clause ranges, bit boundaries and collisions. | Distinct keys in the same bucket stay distinct. |
| 4. Characterize cache lifetime | Test root creation, pending entries, publishing zero, releasing pins, invalidating nested siblings and recycling IDs. | Check tree, buckets and free list after each operation. |
| 5. Characterize trace reuse | Add a small fixture that actually hits while generating output. | Evaluate generated functions or circuits against the formula for supported flag combinations. |

### Isolate the existing cache

| Commit | Scope | Additional check |
| --- | --- | --- |
| 6. Move the cache | Extract `ComponentCache` declarations and definitions into `src/cache/`. Preserve names, indentation, algorithms and instantiation sites. | Compare moved bodies ignoring paths. |
| 7. Move packed storage | Relocate the existing packed types, entry and bucket with their dependencies. Preserve inheritance. | Check sizes and packed bytes. |
| 8. Rename publication methods | Mechanically rename `storeValueOf` and `storeProbOf` to `publishCount` and `publishProb` throughout. | Review the word diff and search for old names. |
| 9. Hide memory queries | Forward memory queries through the analyzer and remove its public `cache()` accessor. | Verify online and final statistics. |
| 10. Encapsulate the root | Create and pin the root inside the cache. | Verify ID 1 with caching enabled and disabled. |
| 11. Encapsulate release | Move stack pin removal behind `release(id)`. | Pop sorted components, including ID 0. |
| 12. Encapsulate invalidation | Give the cache responsibility for subtree removal and clear invalidated handles in the analyzer. | Cleanup after recycling a slot leaves the new occupant intact. |
| 13. Extract count probes | Combine temporary entry creation, lookup and miss linking for #SAT. | Compare decisions and hit traces. |
| 14. Extract probability probes | Apply the same protocol to SSAT, preserving borrowed `Node*` values. | Test both numeric types and trace reuse. |
| 15. Share probe logic | Factor out common lookup and linking, then hide the internal entry operations. | Confirm no analyzer access to buckets, links or entry objects. |

If indentation needs normalization after moves 6 or 7, insert a whitespace-only commit immediately after the relevant move. Leave it out otherwise. Treat any additional bulk rename the same way.

### Introduce the policy boundary

| Commit | Scope | Additional check |
| --- | --- | --- |
| 16. Separate the packed key | Replace packed inheritance with an owned key member. Keep lifecycle and results in the entry. | Check size, allocation count, ownership and moved buffers. |
| 17. Scope widths to a formula | Replace the static packing configuration with per-cache state. | Interleave two live caches with different ID bounds. |
| 18. Expose borrowed ID ranges | Add read-only views and adapt the packed encoder. | Verify sentinels stay out and empty ranges work. |
| 19. Parameterize the cache | Introduce the policy contract with the packed policy as the only instantiation per probability type. | Inspect optimized probes and compare with the baseline. |
| 20. Select presets at build time | Isolate artifacts by `CACHE_SCHEME` and retain the packed default. | Check plain `make`, explicit packed builds and rejection of unknown presets. |
| 21. Expose shortened clauses | Add a lazy long-clause visitor for D4 i. | Check shortened, untouched and satisfied clauses, including long clauses reduced to binaries. |
| 22. Add D4 i for #SAT | Encode V and normalized shortened clauses. Reject unsupported modes. | Run the slide fixtures below and switch packed → i → packed without cleaning. |
| 23. Enable scalar SSAT for D4 i | Qualify identity-preserving reuse with quantifiers and weights. | Compare both numeric modes to uncached evaluation, including pure elimination. |

**Follow-up commits.** Give each trace mode its own qualification commit. Add binary enumeration before schemes that require it, then stable binary IDs only for schemes using those IDs. Add each remaining exact preset separately. Separate canonical graph construction, canonical labeling and digest-only matching. Each probabilistic preset needs its own opt-in and collision tests.

**Separate correctness fixes.** Handle the no-evictable-entry case and the post-eviction live count in two independent commits with their own regressions. The latter currently counts slots, including freed ones. Keep these fixes out of the extraction diff and remeasure the baseline if eviction behavior changes.

## Verification beyond the smoke suite

- **Exact key examples.** On slides 4–5 the two residuals share an i key but have different packed IDs and a total count of six. On slides 9–10 expect V = {1,3,4,5,6}, packed IDs [1,2,3,4] and i clauses (1,−4), (3,4). Use direct view fixtures so preprocessing cannot erase the distinction. Force bucket collisions to verify full comparison.
- **Lifecycle.** Exercise eviction with surviving descendants separately from recursive invalidation. Run debug assertions and ASan/UBSan. Track pre-existing issues independently and add a regression alongside each fix.
- **Packed overhead.** Compare the default path against the C++20 build after the gap fix. Require identical results, decisions and hit traces on runs without eviction. Compare entry sizes, allocations per probe and optimized assembly for indirect calls, copies and residual scans.
- **Performance.** Alternate baseline and candidate runs on the same host, flags and memory budget. Include hit-heavy, miss-heavy and memory-limited workloads. Report medians and dispersion of solve time and peak RSS, plus binary size. Investigate differences beyond run-to-run variation. Record key bytes, key construction time, occupied-bucket lookups, live entries and evictions in dedicated benchmark builds.
- **Symmetry.** Use slides 11–15 to check renamed and flipped examples with the graph size gate adjusted for the fixture. Permit Cara's documented phase-tie miss.

Defer probe-before-allocation until after the packed baseline passes. Moving the probe earlier changes eviction timing, statistics and which candidates survive, making it difficult to attribute performance differences to modularization.
