# Performance Report

## Purpose

This report is meant to showcase the current prototype as a **successful Codex-driven engineering experiment**:

- the design was scoped deliberately
- the tests were written incrementally
- the implementation was grown around explicit invariants
- the result is a working in-memory hybrid table with measurable lookup performance

The right way to present it is:

1. this is a real proof of concept, not a slide deck
2. the code is test-backed
3. the lookup path is already fast enough to demonstrate the value of the design
4. the next scaling step is now clear from the measurements

## Machine Used

Local benchmark machine:

- CPU: Apple M2 Pro
- RAM: 32 GB
- OS: local macOS environment

## Build Used

The benchmark binary is built in release mode through:

```sh
make benchmark
```

That compiles [benchmark_table.c](../../benchmarks/c/benchmark_table.c) and [table.c](../../src/core/table.c) with `-O3 -DNDEBUG`.

## Benchmark Workload

The current benchmark uses a `3` integer column schema:

- `id`
- `bucket`
- `score`

Rows are loaded in monotonic order so that the benchmark isolates the **lookup engine** and the append-friendly path rather than measuring worst-case index reshuffling.

The main benchmark run uses:

- `1,000,000` rows
- `5,000,000` point equality lookups on `id`
- `1,000,000` equality lookups on `bucket`
- `500,000` range lookups on `id`
- `200` full-column sums on `score`

This is intentionally a lookup-heavy benchmark, because that is the strongest part of the current design.

## Local Results

One full benchmark run on this machine produced:

- load: `1,000,000` rows in `0.070` seconds
- load throughput: about `14.3 million rows/sec`
- point equality lookups: about `10.2 million ops/sec`
- duplicate-key equality lookups: about `1.15 million ops/sec`
- range lookups with `100` hits each: about `1.09 million ops/sec`
- full integer sums: about `525 ops/sec`
- peak memory footprint during the run: about `169 MB`

Three repeat runs showed similar numbers:

- load throughput range: about `16.7M` to `17.2M rows/sec`
- point lookup range: about `9.77M` to `10.42M ops/sec`
- bucket lookup range: about `1.15M` to `1.16M ops/sec`
- range lookup range: about `1.09M` to `1.10M ops/sec`
- repeated sum range: about `523` to `526 ops/sec`

## Why These Numbers Matter

Even as a prototype, the implementation is already demonstrating the intended value proposition:

- all data is in memory
- lookup columns are pre-sorted
- equality lookup is binary-search based
- range lookup scans only the relevant slice
- the row store reconstructs full records from stable `rowid`

That combination is exactly what the design set out to prove.

## 10 Million Row Discussion

### Is `10,000,000` Rows Possible Right Now?

Yes, in an important sense: the current implementation already accepts a creation-time capacity larger than `100000`.  
The benchmark harness performed a `10,000,000` row capacity probe and `table_create(...)` succeeded on this machine.

### Memory Model

On this machine:

- `sizeof(RowSlot) = 120`
- `sizeof(IndexEntry) = 16`

That gives these approximate in-memory footprints before allocator overhead and string payload:

- `10M` rows, `1` indexed column: about `1.36 GB`
- `10M` rows, `3` indexed columns: about `1.68 GB`
- `10M` rows, `7` indexed columns: about `2.32 GB`

For string-heavy tables, add the actual string storage on top of those estimates.

### What Actually Blocks a Smooth 10M Story Today

The main limiter is not the capacity field.  
The main limiter is the current insert algorithm.

Each insert maintains sorted column indexes immediately, and that means suffixes of index arrays can be shifted with `memmove(...)` during insert. See:

- [../../src/core/table.c](../../src/core/table.c)

That is excellent for lookup simplicity, but for unordered or random insert workloads it turns loading into an `O(n^2)` style process.

So the honest current position is:

- `10M` rows is feasible in memory on a machine like this
- `10M` ordered or append-friendly loads are plausible
- `10M` general random inserts are not the right workload for the current insertion path

## What Would Take This from Strong POC to Strong 10M Story

The next engineering step is very clear:

1. support a true bulk-load path
2. ingest rows into unsorted buffers or row storage first
3. sort each column index once after load
4. optionally keep the current per-row insert path for smaller or interactive workloads

That one design change would preserve the current lookup behavior while making large unordered loads much more realistic.

## Benchmark Framing Against Other Databases

Cross-database benchmark claims need to be careful because hardware, workload shape, durability guarantees, and parser overhead all matter.

Two useful primary-source references:

- SQLite’s official speed comparison includes a historical indexed-select workload with `5000 SELECTs with an index`, which is close in spirit to the lookup-heavy style used here. SQLite itself labels that page as **very old** and says the numbers are historical, so it is best used as workload inspiration rather than a direct numeric comparison: [sqlite.org/speed.html](https://www.sqlite.org/speed.html)
- DuckDB’s official benchmark suite documentation emphasizes repeatable benchmark runs and captures multiple timings per benchmark, which is the right spirit for performance reporting: [duckdb.org/docs/1.3/dev/benchmark](https://duckdb.org/docs/1.3/dev/benchmark)

An additional useful SQLite note is their current guidance that benchmark results vary by hardware and should be run multiple times, not taken from a single lucky execution: [sqlite.org/fasterthanfs.html](https://www.sqlite.org/fasterthanfs.html)

## Recommended Public Narrative

If you want to showcase this project publicly, the strongest honest framing is:

- Codex helped turn a design brief and test plan into a functioning in-memory engine prototype quickly
- the implementation is not just code-complete, it is benchmarked
- the lookup path is already fast on a million-row workload
- the benchmark also made the next optimization target obvious: bulk index construction for large unordered loads

That is exactly what a successful AI-assisted engineering experiment should look like:

- clear design
- clear tests
- measurable results
- a credible next roadmap
