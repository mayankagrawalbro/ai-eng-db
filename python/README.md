# Python Package

This directory contains the Python package layer for Balarama’s hybrid in-memory analytical index.

The main user-facing paths are:

- `create_hybrid_table(...)` for the generic load-once table API
- `CodeCorpusExplorer.from_csv(...)` for the primary code-corpus use case

Current capabilities:

- local in-memory execution
- row store plus sorted per-column access paths
- load rows from Python or bulk-load from CSV
- equality and range filtering
- counts, sums, row reconstruction, and value counts
- code-corpus slicing helpers for AI-assisted software-development workflows

Minimal example:

```python
from pathlib import Path

import balarama as br

explorer = br.CodeCorpusExplorer.from_csv(Path("examples/data/code_corpus_sample.csv"))
examples = explorer.examples(language="python", split="test", has_docstring=True, limit=3)
```

The current implementation uses thin `ctypes` wrappers over package-local native shared libraries for both the older vector path and the new hybrid table path.

Recommended install path today:

```sh
python -m pip install balarama
```

For local source development:

```sh
python -m pip install -e .
```

Useful commands:

- `make python-lib`
- `make python-lib-release`
- `make python-test`
- `make demo-code-corpus`
- `make benchmark-codesearchnet-hybrid`
- `make wheel`
- `make wheel-smoke`

User docs:

- `../docs/product/quickstart.md`
- `../docs/product/code_corpus_slice_explorer.md`
- `../docs/product/python_api_reference.md`
