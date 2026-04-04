# Marketing Copy

## One-Line Product Summary

Balarama is a local in-memory hybrid analytical index for Python.

## Short Tagline Options

- Load a structured dataset once. Slice it instantly from Python.
- Row store plus sorted per-column access paths, built for local analytics.
- Fast local dataset slicing for AI-assisted software development.
- `pip install balarama` for local structured slicing from Python.

## Short Repo / Profile Blurb

Balarama gives Python programs a load-once, query-many analytical helper: one row store, one sorted access path per column, and a simple API for counts, sums, and row inspection over large local datasets.

## PyPI Install Line

Install with:

```sh
python -m pip install balarama
```

## Slightly Longer Product Description

Balarama is focused on a narrow but useful wedge: large structured datasets that are loaded once, kept in memory, and sliced repeatedly with equality and range filters. Instead of trying to be a full database or a vector platform, it leans into a hybrid row-plus-column design that is easy to reason about and useful for real developer workflows like code-corpus slicing, eval preparation, and prompt/example selection.

## Value Bullets

- Load once and query many times locally.
- Filter through sorted per-column access paths instead of repeated scans.
- Reconstruct full rows quickly through stable `rowid`.
- Count, sum, and inspect slices from Python without a separate service.
- Use a design that matches structured AI-engineering workflows honestly.

## Good Current Claims

- local and in-memory
- hybrid row-plus-column analytical index
- load-once analytics
- code corpus slice explorer as the primary use case
- DuckDB comparator on the public benchmark path

## Claims To Avoid For Now

- general-purpose database claims
- broad SQL compatibility claims
- mutation-heavy workload claims
- hosted or distributed deployment claims
- “first hybrid system” claims
