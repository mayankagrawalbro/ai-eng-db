# Plan To Beat DuckDB On The Right Benchmark

Snapshot date: 2026-04-04

## Goal

The goal is not to beat DuckDB at everything.

The goal is to beat DuckDB on a narrow, honest benchmark family that matches Balarama’s intended product shape:

- local
- in-memory
- load once
- query many
- repeated indexed slice queries

That means the target workload is:

- filtered counts
- filtered sums
- filtered example fetches
- filtered top-N value counts such as `top_repos`

## Current Baseline

Latest artifact:

- [codesearchnet_hybrid_benchmark.json](/Users/mayankagrawal/Documents/Balarama/artifacts/benchmarks/codesearchnet_hybrid_benchmark.json)

Original pre-push snapshot:

- Balarama ingest: `2.41 s`
- DuckDB ingest: `0.34 s`
- Balarama count p50 / p95: `31.43 ms` / `46.91 ms`
- DuckDB count p50 / p95: `1.81 ms` / `2.36 ms`
- Balarama sum p50 / p95: `30.90 ms` / `45.07 ms`
- DuckDB sum p50 / p95: `2.11 ms` / `2.55 ms`
- Balarama examples p50 / p95: `25.78 ms` / `27.90 ms`
- DuckDB examples p50 / p95: `4.05 ms` / `5.60 ms`
- Balarama `top_repos` p50 / p95: `70.24 ms` / `71.79 ms`
- DuckDB `top_repos` p50 / p95: `4.45 ms` / `5.40 ms`
- correctness against DuckDB: `1.0` for count, sum, example count, and top-repo results

Post-execution snapshot after implementing the plan steps:

- Balarama ingest: `2.56 s`
- DuckDB ingest: `0.34 s`
- Balarama count p50 / p95: `28.11 ms` / `38.09 ms`
- DuckDB count p50 / p95: `1.82 ms` / `2.64 ms`
- Balarama sum p50 / p95: `27.19 ms` / `38.38 ms`
- DuckDB sum p50 / p95: `1.81 ms` / `2.36 ms`
- Balarama examples p50 / p95: `28.08 ms` / `38.64 ms`
- DuckDB examples p50 / p95: `4.21 ms` / `5.75 ms`
- Balarama `top_repos` p50 / p95: `38.85 ms` / `39.10 ms`
- DuckDB `top_repos` p50 / p95: `3.40 ms` / `4.33 ms`
- correctness against DuckDB: still `1.0` for count, sum, example count, and top-repo results

## Honest Reading Of The Gap

Today we are:

- correct
- architecture-aligned
- materially improved from the earlier Python-heavy path
- still clearly slower than DuckDB

The gap is no longer mainly a packaging or Python-wrapper problem.

The remaining gap is mostly in core execution strategy.

## Why DuckDB Is Still Ahead

The current C engine still has three major limits:

1. multi-predicate filtering is still too simple
2. grouped aggregation is still not index-aware enough
3. string-heavy columns are still too expensive compared with encoded integer keys

There is also a smaller but still real remaining Python cost on row materialization.

## Win Condition

We should define success as:

- Balarama beats DuckDB on selective repeated slice workloads over immutable in-memory datasets
- results remain exactly correct
- the story stays faithful to the original hybrid design

We should not define success as:

- faster ingest than DuckDB
- broader SQL support than DuckDB
- better performance on every analytical query shape

## Improvement Plan

### Phase 1: Remove Remaining Python Hot Paths

Move the remaining heavy execution work out of Python and into C:

- native row projection/materialization
- native bulk row load path for Python `load_rows()`

Expected benchmark effect:

- best improvement on `examples()`
- small reduction in wrapper overhead for all query paths
- little direct effect on the CSV-based benchmark ingest path

Why it matters:

- it makes Python closer to a true library wrapper over the C engine
- it removes overhead before deeper C work

### Phase 2: Replace Seed-Predicate Execution With Real Candidate-Set Intersection

Current flow:

- choose one seed predicate
- collect candidate row ids from one index
- check remaining predicates row by row

Target flow:

- derive candidate sets from multiple indexes
- intersect them in native C
- produce a tighter candidate list before aggregation or row fetch

Expected benchmark effect:

- strong improvement on `count`
- strong improvement on `sum`
- strong improvement on `examples`
- moderate improvement on `top_repos`

This is the single most important structural change.

### Phase 3: Dictionary-Encode Hot String Columns

Hot string columns:

- `language`
- `repo`
- `split`

Target:

- map strings to integer ids at load time
- keep dictionaries for decoding back to Python
- filter and group on integer ids in native code

Expected benchmark effect:

- moderate to strong improvement on `count`
- moderate improvement on `examples`
- strong improvement on `top_repos`

This should also reduce memory traffic.

### Phase 4: Add Row-Aligned Hot Column Arrays

Keep the row store as source of truth, but also derive dense per-row arrays for hot columns:

- `code_len_chars_by_rowid`
- `doc_len_chars_by_rowid`
- `code_line_count_by_rowid`
- encoded `language_id_by_rowid`
- encoded `repo_id_by_rowid`
- encoded `split_id_by_rowid`

Expected benchmark effect:

- strong improvement on `sum`
- moderate improvement on `count`
- strong improvement on grouped value counts

This is the step that turns the design from “hybrid and correct” into “hybrid and analytically aggressive.”

### Phase 5: Make Grouped Counts Index-Aware

Current `top_repos` is native, but still too broad.

Target:

- execute grouped counts over a filtered candidate representation
- exploit encoded ids and hot arrays
- avoid repeated string decoding until final result formatting

Expected benchmark effect:

- strongest improvement on `top_repos`

This is the key step if we want the explorer story to beat DuckDB on a visible user-facing query.

### Phase 6: Add Lightweight Query Plan Caching

Because the product story is load once, query many, repeated query structure should help us.

Candidates:

- compiled predicate plans
- reusable candidate-set layouts for hot filters
- cached dictionary lookups for common string predicates

Expected benchmark effect:

- reduced repeated-query latency
- especially useful for notebook and tool workflows that reuse the same slice shapes

### Phase 7: Split Benchmarks Into Honest Subfamilies

We should keep one broad public benchmark, but report two modes:

1. broad slice benchmark
2. selective repeated indexed-slice benchmark

This lets us say something honest:

- DuckDB remains stronger on broad general analytical execution
- Balarama is optimized to win on repeated indexed slice queries in a local immutable dataset workflow

## Proposed Implementation Order

The recommended order is:

1. native row projection/materialization
2. multi-index candidate-set intersection
3. dictionary encoding for `language`, `repo`, `split`
4. row-aligned hot arrays
5. index-aware grouped counts
6. query-plan caching

This order is important.

It removes obvious wrapper overhead first, then attacks the real algorithmic gap.

## Metric-By-Metric Impact Map

```text
examples():
  biggest wins from native row projection + better candidate intersection

count():
  biggest wins from candidate intersection + encoded hot string columns

sum():
  biggest wins from candidate intersection + row-aligned numeric arrays

top_repos():
  biggest wins from encoded repo ids + index-aware grouped counts
```

## Milestones

### Milestone 1

- all hot query execution moved fully into C
- `examples()` materially faster

### Milestone 2

- count and sum cut by at least another `2x`
- candidate-set engine replaces the current seed-predicate approach

### Milestone 3

- `top_repos` becomes much closer to DuckDB
- encoded string columns are in place

### Milestone 4

- Balarama beats DuckDB on the selective repeated-slice benchmark
- correctness remains `1.0`

## Non-Goals During This Push

To keep the effort focused, we should not spend this phase on:

- broader SQL
- joins
- persistence
- general mutation support
- distributed execution
- ANN/vector retrieval

## Summary

The path to beating DuckDB is real, but it is not a thin-wrapper task.

The plan steps in this document are now implemented in the current codebase. The outcome is mixed but useful:

- `top_repos` improved substantially
- count and sum improved modestly
- example fetches stayed roughly flat overall
- DuckDB still wins clearly on both broad and selective slices

So the next big wins must come from:

- stronger native query execution
- more aggressive multi-index execution
- tighter grouped-count algorithms
- more specialization for the selective repeated-slice family

That keeps the product faithful to the original vision and gives us a fair chance to win on the benchmark family that actually matches Balarama’s intended use.
