# Python Benchmarks

This directory now contains two benchmark families:

- the older vector-path benchmarks
- the new hybrid load-once analytics benchmark for the code-corpus explorer

## Recommended Current Benchmark

Run the hybrid CodeSearchNet metadata benchmark:

```sh
make benchmark-codesearchnet-hybrid
```

That benchmark:

- prepares a public CodeSearchNet metadata CSV
- loads it into Balarama’s hybrid table engine
- runs repeated slice/count/sum/example/top-repo workloads
- compares the same workload against DuckDB

The JSON artifact is written to:

- `artifacts/benchmarks/codesearchnet_hybrid_benchmark.json`

## Older Vector Benchmarks

These remain available as experimental reference points:

- `benchmark_python_docs.py`
- `benchmark_codesearchnet_python.py`

Useful commands:

```sh
make benchmark-python-docs
make benchmark-python-docs-lancedb
make benchmark-python-docs-duckdb
make benchmark-python-docs-all
make benchmark-codesearchnet-python
make benchmark-codesearchnet-python-small
```

## Dataset Preparation

The hybrid benchmark uses:

- [CodeSearchNet](https://github.com/github/CodeSearchNet) as the public source-of-truth
- the Hugging Face parquet mirror for reproducible downloads
- derived metadata columns instead of embeddings

The prepared dataset cache lives under:

- `artifacts/datasets/codesearchnet-metadata/`

The benchmark target defaults to a one-million-row slice so the story matches the product direction: load a large structured corpus once, then query it many times locally.

Latest reference run from [codesearchnet_hybrid_benchmark.json](/Users/mayankagrawal/Documents/Balarama/artifacts/benchmarks/codesearchnet_hybrid_benchmark.json):

- rows: `1,000,000`
- Balarama ingest: `2.56 s`
- DuckDB ingest: `0.34 s`
- Balarama count p50 / p95: `28.11 ms` / `38.09 ms`
- Balarama sum p50 / p95: `27.19 ms` / `38.38 ms`
- Balarama examples p50 / p95: `28.08 ms` / `38.64 ms`
- Balarama top_repos p50 / p95: `38.85 ms` / `39.10 ms`
- DuckDB count p50 / p95: `1.82 ms` / `2.64 ms`
- DuckDB sum p50 / p95: `1.81 ms` / `2.36 ms`
- DuckDB examples p50 / p95: `4.21 ms` / `5.75 ms`
- DuckDB top_repos p50 / p95: `3.40 ms` / `4.33 ms`
- correctness against DuckDB: `count=1.0`, `sum=1.0`, `example_count=1.0`, `top_repo=1.0`

The artifact now also splits results into two benchmark families:

- `selective_repo_slices`: repo-specific repeated slices that exercise the sorted-index path more heavily
- `broad_language_slices`: wider language-level slices that behave more like general analytical scans

Latest family-level p50 reference points:

- selective repo slices, Balarama count / sum / examples: `26.00 ms` / `25.31 ms` / `25.59 ms`
- selective repo slices, DuckDB count / sum / examples: `2.19 ms` / `1.99 ms` / `3.02 ms`
- broad language slices, Balarama count / sum / examples / top_repos: `37.27 ms` / `37.87 ms` / `38.18 ms` / `38.85 ms`
- broad language slices, DuckDB count / sum / examples / top_repos: `1.69 ms` / `1.68 ms` / `4.81 ms` / `3.40 ms`

Current honest takeaway:

- the hybrid load-once path is implemented and correct on a real one-million-row public corpus
- the bulk load is already fast
- the DuckDB gap plan has now been executed through native projection, adaptive candidate intersection, string encoding, hot arrays, grouped native counts, and lightweight plan caching
- the largest win in the latest run is `top_repos`, which dropped from the earlier `70.24 ms` p50 snapshot to `38.85 ms`
- count and sum also improved modestly from the earlier snapshot, while example fetches remain in the same general interactive range
- Balarama is still slower than DuckDB on both broad and selective slices, so the next speed work should focus on deeper C-side execution strategy rather than more Python wrapper cleanup
