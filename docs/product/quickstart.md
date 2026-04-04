# Quick Start: Code Corpus Slice Explorer In Python

Balarama is a local in-memory hybrid analytical index for load-once, query-many workflows.

The fastest way to understand it today is the code corpus slice explorer:

- load function metadata once
- filter by `language`, `repo`, `split`, and numeric size columns
- count, sum, inspect examples, and compute simple value counts locally

## Install

For a standard install after PyPI publish:

```sh
python -m pip install balarama
```

For local source development:

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install -e .
```

## Run The Local Sample

The repo includes a small checked-in sample CSV for the code-corpus use case:

```sh
make demo-code-corpus
```

That runs [code_corpus_slice_explorer.py](/Users/mayankagrawal/Documents/Balarama/examples/python/code_corpus_slice_explorer.py) against [code_corpus_sample.csv](/Users/mayankagrawal/Documents/Balarama/examples/data/code_corpus_sample.csv).

## Minimal Example

```python
from pathlib import Path

import balarama as br

csv_path = Path("examples/data/code_corpus_sample.csv")
explorer = br.CodeCorpusExplorer.from_csv(csv_path)

python_tests = explorer.examples(
    language="python",
    split="test",
    has_docstring=True,
    limit=3,
)

docstring_rich_train_chars = explorer.sum_code_length(
    language="python",
    split="train",
    has_docstring=True,
    min_doc_len=40,
)

top_python_repos = explorer.top_repos(
    language="python",
    has_docstring=True,
    top_n=5,
)
```

## Core Hybrid API

The lower-level hybrid table API is also available:

- `br.create_hybrid_table(name, schema, capacity)`
- `HybridTable.load_csv(path, header=True)`
- `HybridTable.load_rows(rows)`
- `HybridTable.where(filters)`
- `HybridTable.count(filters=None)`
- `HybridTable.sum(column, filters=None)`
- `HybridTable.rows(filters=None, limit=None, columns=None)`
- `HybridTable.value_counts(column, filters=None, top_n=10)`

The code-corpus explorer is a small convenience layer on top of that hybrid table.

## Public Dataset Benchmark

Run the current public benchmark with the CodeSearchNet metadata workflow:

```sh
make benchmark-codesearchnet-hybrid
```

That benchmark:

- prepares a public CodeSearchNet metadata CSV
- loads it into Balarama’s hybrid engine
- runs repeated slice/count/sum/example/top-repo queries
- compares the same workload against DuckDB

## Current Limits

- local and in-memory only
- no persistence story yet
- load-once analytics is the main path
- no update/upsert/delete story in the main product narrative
- no joins or broad SQL compatibility in the Python API
- the vector path is still experimental and secondary

## Best Next Read

If you want the product story behind this quick start, read [code_corpus_slice_explorer.md](/Users/mayankagrawal/Documents/Balarama/docs/product/code_corpus_slice_explorer.md).
