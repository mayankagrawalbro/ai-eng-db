# User Guide

Balarama is a local in-memory hybrid analytical index for load-once, query-many workflows in Python.

This guide explains how to use the current product surface well.

## Best Fit Workloads

Balarama is strongest when:

- the dataset is structured
- you load it once
- you query it many times
- equality and range filters matter
- you want counts, sums, row inspection, and simple grouped counts

The clearest current example is code-corpus slicing for AI-assisted software development.

## Product Model

The current product shape is:

- one row store as source of truth
- one sorted per-column access path
- local in-memory execution
- Python API on top of a native C engine

The current public Python surface has two levels:

- generic hybrid table API
- `CodeCorpusExplorer` convenience API

## Install

For local source use:

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install -e .
```

Once the package is published to PyPI, the standard install path should be:

```sh
python -m pip install balarama
```

## Main Workflow

The common workflow is:

1. define or choose a structured dataset
2. load it from CSV or Python rows
3. slice it repeatedly with filters
4. inspect counts, sums, examples, and top values

## Generic Hybrid Table API

Create a table:

```python
import balarama as br

table = br.create_hybrid_table(
    "functions",
    schema={
        "language": br.text,
        "repo": br.text,
        "code_len_chars": br.int32,
        "doc_len_chars": br.int32,
    },
    capacity=1000,
)
```

Load rows from Python:

```python
table.load_rows(
    [
        {
            "language": "python",
            "repo": "openai/sdk-python",
            "code_len_chars": 120,
            "doc_len_chars": 34,
        }
    ]
)
```

Or load from CSV:

```python
from pathlib import Path

table.load_csv(Path("functions.csv"), header=True)
```

Filter and query:

```python
count = table.count({"language": "python"})
total = table.sum("code_len_chars", {"language": "python"})
rows = table.rows(
    filters={"language": "python", "doc_len_chars": {"gte": 20}},
    limit=5,
    columns=("repo", "code_len_chars"),
)
top_repos = table.value_counts("repo", filters={"language": "python"}, top_n=5)
```

## Filter Language

Text columns currently support:

- equality

Numeric columns currently support:

- equality
- `gte`
- `gt`
- `lte`
- `lt`

Examples:

```python
{"language": "python"}
{"doc_len_chars": {"gte": 20}}
{"code_line_count": {"lte": 120}}
{
    "language": "python",
    "doc_len_chars": {"gte": 20},
    "code_line_count": {"lte": 120},
}
```

## Code Corpus Explorer

For the main launch use case, use `CodeCorpusExplorer`.

Example:

```python
from pathlib import Path

import balarama as br

explorer = br.CodeCorpusExplorer.from_csv(Path("examples/data/code_corpus_sample.csv"))

examples = explorer.examples(
    language="python",
    split="test",
    has_docstring=True,
    limit=3,
)

count = explorer.count(
    language="python",
    split="train",
    has_docstring=True,
    min_doc_len=40,
)

total = explorer.sum_code_length(
    language="python",
    split="train",
    has_docstring=True,
    min_doc_len=40,
)

top_repos = explorer.top_repos(
    language="python",
    has_docstring=True,
    top_n=5,
)
```

## Typical Questions Balarama Handles Well

- “How many rows match this structural slice?”
- “What is the total code length after filtering?”
- “Show me a few example rows from this slice.”
- “What are the top repos or languages after filtering?”

## Sample Programs

Recommended examples:

- [code_corpus_slice_explorer.py](/Users/mayankagrawal/Documents/Balarama/examples/python/code_corpus_slice_explorer.py)
- [prepare_prompt_examples.py](/Users/mayankagrawal/Documents/Balarama/examples/python/prepare_prompt_examples.py)

## Current Limits

- local only
- in-memory only
- load-once analytics is the primary story
- no persistence layer yet
- no mutation-heavy workflow story
- no general SQL story for the main hybrid product

The older vector path remains in the repo, but it is secondary and experimental.

## Benchmark Story

The current public benchmark uses a 1,000,000-row CodeSearchNet metadata slice and compares Balarama with DuckDB on repeated slice/count/sum/example/top-repo queries.

See:

- [codesearchnet_hybrid_results.md](/Users/mayankagrawal/Documents/Balarama/docs/benchmarking/codesearchnet_hybrid_results.md)
- [benchmarks/python/README.md](/Users/mayankagrawal/Documents/Balarama/benchmarks/python/README.md)

## Recommended Reading Order

If you are new to Balarama, read in this order:

1. [README.md](/Users/mayankagrawal/Documents/Balarama/README.md)
2. [quickstart.md](/Users/mayankagrawal/Documents/Balarama/docs/product/quickstart.md)
3. this guide
4. [python_api_reference.md](/Users/mayankagrawal/Documents/Balarama/docs/product/python_api_reference.md)
5. [code_corpus_slice_explorer.md](/Users/mayankagrawal/Documents/Balarama/docs/product/code_corpus_slice_explorer.md)
