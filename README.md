# Balarama

A hybrid in-memory table proof of concept in pure C.

This project explores a simple but powerful idea: a table does not have to choose between row-oriented and column-oriented access.

Instead, the current prototype keeps:

- full rows for efficient record reconstruction
- sorted per-column indexes for fast equality lookup and range scans
- a stable `rowid` that ties both views together

The result is a small, test-backed, benchmarked system that demonstrates how a well-scoped architecture idea can be turned into working software quickly with a human-led, AI-assisted engineering workflow.

## What It Supports

- `1` to `7` named columns per table
- `INT` and `STRING` column types
- creation-time capacity, with `100000` as the default target
- equality lookup and range lookup through the C API
- logical delete
- integer aggregation through `table_sum_live`
- simple SQL:
  - `CREATE TABLE`
  - `INSERT INTO ... VALUES (...)`
  - `SELECT ... FROM ...`
  - optional `WHERE` with one or two predicates joined by `AND`
- CSV batch import
- a release-mode benchmark harness

## Why This Project Exists

This repo is both:

1. a data-structure and systems design experiment
2. an example of AI-assisted software engineering done with design discipline

The human role in this project was to define the idea, scope the architecture, make the invariants explicit, write the test strategy, and evaluate the results.

The AI role was to accelerate implementation, iteration, bug fixing, benchmarking, and refinement.

## Quick Start

Run the test suite:

```sh
make test
```

Run the benchmark harness:

```sh
make benchmark
```

## Repository Guide

- [USERS.md](USERS.md): how to build and use the current prototype
- [design_and_principles.md](design_and_principles.md): architecture principles and invariants
- [detailed_design.md](detailed_design.md): data structures and implementation details
- [test_plan.md](test_plan.md): implemented test coverage and validation strategy
- [performance_report.md](performance_report.md): benchmark summary and scaling discussion

## Current Benchmark Snapshot

On an Apple M2 Pro with 32 GB RAM, the current 1M-row lookup-heavy benchmark showed:

- about `10.2M` point lookups/sec
- about `1.09M` range lookups/sec
- about `14.3M` rows/sec on the ordered-load benchmark path

These numbers are for the current benchmark workload and machine, not a universal database comparison. See [performance_report.md](performance_report.md) for details and caveats.

## Current Limits

This is still a prototype, not a production database engine.

Current limitations include:

- no standalone interactive CLI yet
- no SQL `DELETE`
- no SQL aggregate functions yet
- no `OR`, `ORDER BY`, or joins
- no automatic growth after creation-time capacity
- inserts maintain sorted indexes eagerly, which is simple and good for lookup behavior but not ideal for very large unordered loads

## Next Logical Steps

- bulk-load path with deferred index construction
- SQL aggregates such as `SUM`, `MIN`, and `MAX`
- auto-growing storage
- SQL `DELETE`
- richer multi-predicate query handling
