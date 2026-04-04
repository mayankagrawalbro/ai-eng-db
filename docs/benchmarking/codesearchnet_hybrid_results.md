# CodeSearchNet Hybrid Benchmark Results

Snapshot date: 2026-04-04

Artifact:

- [codesearchnet_hybrid_benchmark.json](/Users/mayankagrawal/Documents/Balarama/artifacts/benchmarks/codesearchnet_hybrid_benchmark.json)

## Dataset

- public source: [CodeSearchNet](https://github.com/github/CodeSearchNet)
- prepared slice size: `1,000,000` rows
- language counts:
  - `go`: `213,823`
  - `java`: `213,823`
  - `javascript`: `91,429`
  - `php`: `213,823`
  - `python`: `213,823`
  - `ruby`: `53,279`
- split counts:
  - `train`: `815,111`
  - `validation`: `86,402`
  - `test`: `98,487`

## Balarama

- ingest time: `2.56 s`
- count latency: p50 `28.11 ms`, p95 `38.09 ms`
- sum latency: p50 `27.19 ms`, p95 `38.38 ms`
- example latency: p50 `28.08 ms`, p95 `38.64 ms`
- top-repo latency: p50 `38.85 ms`, p95 `39.10 ms`

## DuckDB Comparator

- ingest time: `0.34 s`
- count latency: p50 `1.82 ms`, p95 `2.64 ms`
- sum latency: p50 `1.81 ms`, p95 `2.36 ms`
- example latency: p50 `4.21 ms`, p95 `5.75 ms`
- top-repo latency: p50 `3.40 ms`, p95 `4.33 ms`

## Correctness

Agreement against DuckDB on the benchmark query set:

- count match rate: `1.0`
- sum match rate: `1.0`
- example count match rate: `1.0`
- top-repo match rate: `1.0`

## Benchmark Families

The artifact now reports two benchmark families so we can separate broad analytical slices from the more selective repeated-slice story Balarama is designed around.

### Selective Repo Slices

- Balarama count / sum / examples p50: `26.00 ms` / `25.31 ms` / `25.59 ms`
- DuckDB count / sum / examples p50: `2.19 ms` / `1.99 ms` / `3.02 ms`

### Broad Language Slices

- Balarama count / sum / examples / top-repos p50: `37.27 ms` / `37.87 ms` / `38.18 ms` / `38.85 ms`
- DuckDB count / sum / examples / top-repos p50: `1.69 ms` / `1.68 ms` / `4.81 ms` / `3.40 ms`

## Honest Interpretation

This benchmark proves the end-to-end product slice:

- public dataset
- one-million-row prepared corpus
- load-once hybrid table
- repeated code-corpus slicing from Python
- correct answers on counts and sums

It also shows the current state of the DuckDB-gap push clearly:

- the bulk load path is already strong enough for the product story
- the native execution work materially improved `top_repos` and modestly improved count and sum versus the earlier snapshot
- correctness remained perfect while moving projection, candidate intersection, encoded strings, hot arrays, and grouped counts into the native engine
- Balarama still trails DuckDB on both broad and selective slices, so the remaining gap is now mainly about deeper C-side execution strategy rather than wrapper overhead
