# Repository Layout

## Goal

The repo should separate:

- current prototype implementation
- future vector-engine implementation
- tests and benchmarks
- product and design docs
- artifacts and media

That keeps the project easy to navigate as it grows from a flat prototype into a library-oriented repository.

## Current Layout

```text
/
  Makefile
  README.md
  artifacts/
    benchmarks/
    media/
  benchmarks/
    c/
    data/
  docs/
    architecture/
    benchmarking/
    product/
    research/
  examples/
    c/
    python/
  include/
    balarama/
  internal/
    AGENTS.md
  python/
  scripts/
  src/
    core/
    sql/
    vector/
  tests/
    c/
    data/
```

## Directory Responsibilities

### `include/balarama/`

Public C headers that define the engine-facing API.

### `src/core/`

Current non-vector prototype foundations, especially typed row/index logic that may inform metadata storage.

### `src/sql/`

Current lightweight SQL layer.

### `src/vector/`

Landing zone for the new vector-search-specific modules.

### `tests/c/`

C unit tests and integration tests for the prototype and later vector engine.

### `benchmarks/c/`

Repeatable benchmark entrypoints for current and future performance work.

### `docs/`

Long-lived project documentation.

- `docs/product/`: positioning, scope, user-facing direction
- `docs/architecture/`: engine and repo design
- `docs/benchmarking/`: benchmark plans, reports, validation notes
- `docs/research/`: external library and market research

### `examples/`

Small end-to-end examples for both C and Python usage.

### `python/`

Planned home for the Python package and binding/build configuration.

### `artifacts/`

Supporting media and saved benchmark outputs that are useful to keep but are not source code.

## Layout Rules Going Forward

1. Keep the repo root thin.
2. Put generated build outputs in `build/`, not beside source files.
3. Add new vector modules under `src/vector/` rather than renaming current prototype files prematurely.
4. Keep user-facing narrative docs under `docs/product/`.
5. Keep benchmark plans and benchmark reports under `docs/benchmarking/`.

## Safe Evolution Path

The current table and SQL modules remain where they are until vector-specific replacements exist.

That means we can:

- preserve the current prototype build
- add vector code incrementally
- avoid risky renames before the new engine surface is clear
