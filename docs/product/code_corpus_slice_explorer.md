# Code Corpus Slice Explorer

This is the primary Balarama use case today.

## The Story

People building AI-assisted software tools constantly need to carve structured slices out of large code corpora.

Typical questions are not semantic-search questions. They are structural questions:

- show Python test examples from repo `X`
- count rows with docstrings longer than `40` characters
- sum code length for training examples
- find short, well-documented functions for prompt exemplars

Those are load-once, query-many questions. That is why they fit Balarama’s hybrid design.

## Why Balarama Fits

The current design is strongest when:

- rows are stable after ingest
- equality filters matter
- numeric range filters matter
- row reconstruction matters after filtering
- repeated local analytics matter more than mutation

The code-corpus explorer hits all of those conditions.

## Data Shape

The current explorer schema is:

- `language`
- `repo`
- `split`
- `path`
- `func_name`
- `code_len_chars`
- `doc_len_chars`
- `code_line_count`
- `has_docstring`
- `path_depth`

The first five are structural identity. The last five are the numeric columns that make repeated slicing useful.

## Example Workflow

```python
from pathlib import Path

import balarama as br

csv_path = Path("examples/data/code_corpus_sample.csv")
explorer = br.CodeCorpusExplorer.from_csv(csv_path)

examples = explorer.examples(
    language="python",
    split="test",
    has_docstring=True,
    limit=5,
)

count = explorer.count(
    language="python",
    split="train",
    has_docstring=True,
    min_doc_len=40,
)

total_code_chars = explorer.sum_code_length(
    language="python",
    split="train",
    has_docstring=True,
    min_doc_len=40,
)

top_repos = explorer.top_repos(
    language="python",
    has_docstring=True,
    top_n=10,
)
```

## Real Questions This Supports

- “How many Python test examples in this repo have docstrings?”
- “What are the largest repos in this corpus after filtering to documented code?”
- “How much training-set code do we have for a specific language?”
- “Which rows should I inspect as prompt exemplars?”

## Public Dataset Story

The public benchmark path uses CodeSearchNet metadata rather than embeddings.

That keeps the story aligned with the product:

- load structured rows once
- filter through sorted per-column access paths
- reconstruct rows
- do repeated local counts, sums, and example lookups

The benchmark entry point is [benchmark_codesearchnet_hybrid.py](/Users/mayankagrawal/Documents/Balarama/benchmarks/python/benchmark_codesearchnet_hybrid.py).

The latest public results are summarized in [codesearchnet_hybrid_results.md](/Users/mayankagrawal/Documents/Balarama/docs/benchmarking/codesearchnet_hybrid_results.md).

## Why This Is A Better First Story Than Vector Search

This use case keeps Balarama on top of its real USP:

- row store plus sorted per-column indexes
- stable `rowid`
- load-once analytics

It does not force the engine into a scan-based vector path that drifts away from the original design.
