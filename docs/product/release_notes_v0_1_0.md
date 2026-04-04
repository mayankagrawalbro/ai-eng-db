# Balarama 0.1.0

Initial public release of Balarama as a Python library for local load-once, query-many analytics.

## What Balarama Is

Balarama is a local in-memory hybrid analytical index for Python.

It is designed for structured datasets that are:

- loaded once
- kept in memory
- sliced repeatedly with equality and range filters

## Launch Use Case

The primary launch story is a code corpus slice explorer for AI-assisted software development.

With the current Python API, users can:

- load function metadata from CSV
- filter by `language`, `repo`, `split`, and numeric size columns
- count rows
- sum numeric columns
- inspect example rows
- compute simple top-value summaries such as top repos

## Included In 0.1.0

- native C hybrid table engine
- Python `HybridTable` API
- `CodeCorpusExplorer` convenience API
- sample Python programs
- wheel and source distribution build path
- public CodeSearchNet benchmark path with DuckDB comparator

## Installation

After PyPI publish:

```sh
python -m pip install balarama
```

From source:

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install -e .
```

## Notes

- local only
- in-memory only
- load-once analytics is the primary product story
- vector-path work remains experimental and secondary
