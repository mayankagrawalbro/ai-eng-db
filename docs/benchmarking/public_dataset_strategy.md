# Public Dataset Strategy

This project now needs to prove one main thing clearly:

- the hybrid load-once design is useful for a real developer workflow

That means the dataset strategy should favor structured corpora with meaningful equality and range filters.

## Primary Dataset: CodeSearchNet Metadata

The best public benchmark for the current product direction is CodeSearchNet, but used as a metadata corpus rather than as a vector-search problem.

Why it fits:

- public and recognizable
- directly relevant to AI-assisted software development
- naturally structured around `language`, `repo`, `split`, `path`, and function-level metadata
- easy to explain as corpus prep, eval slicing, and prompt/example selection
- comfortably supports a one-million-row benchmark story

What it proves:

- Balarama can bulk-load a large structured dataset once
- sorted per-column access paths help repeated local filtering
- counts, sums, and example selection are practical local workflows
- the hybrid design can be compared against DuckDB on the same slice workload

Current entry point:

```sh
make benchmark-codesearchnet-hybrid
```

Official source:

- [CodeSearchNet official repository](https://github.com/github/CodeSearchNet)

## Secondary Dataset: Official Python Docs

The official Python docs benchmark remains useful, but now as the older experimental vector-path reference rather than the primary product benchmark.

Why it still matters:

- small and reproducible
- versioned
- useful for the old filtered-retrieval experiment

Current entry points:

```sh
make benchmark-python-docs
make benchmark-python-docs-all
```

Official sources:

- [Python 3.11 docs download page](https://docs.python.org/3.11/download.html)
- [Python 3.12 docs download page](https://docs.python.org/3.12/download.html)
- [Python 3.13 docs download page](https://docs.python.org/3.13/download.html)

## Recommended Order

1. keep CodeSearchNet metadata as the main benchmark and storytelling dataset
2. publish the one-million-row hybrid slice results with DuckDB as the comparator
3. keep the Python-docs vector benchmark as an experimental side path
