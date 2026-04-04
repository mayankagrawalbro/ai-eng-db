# Python API Reference

This page documents the current hybrid Python API.

Recommended install path today:

```sh
python -m pip install balarama
```

For local source development:

```sh
python -m pip install -e .
```

## Hybrid Types

Use the built-in hybrid type objects when creating a low-level table schema:

- `br.text`
- `br.int32`

## `create_hybrid_table(...)`

```python
import balarama as br

table = br.create_hybrid_table(
    "code_corpus",
    schema={
        "language": br.text,
        "repo": br.text,
        "code_len_chars": br.int32,
    },
    capacity=1000000,
)
```

Arguments:

- `name`: non-empty string
- `schema`: mapping from column name to `br.text` or `br.int32`
- `capacity`: fixed in-memory capacity for the load-once table

## `HybridTable`

### Loading

#### `HybridTable.load_csv(path, header=True)`

Loads rows from CSV and builds the sorted column indexes once at the end.

This is the preferred path for large load-once datasets.

#### `HybridTable.load_rows(rows)`

Loads rows from Python mappings and then builds indexes once.

This is useful for tests and small in-memory examples.

Each row must match the declared schema exactly.

### Querying

#### `HybridTable.where(filters=None)`

Returns a `HybridSlice`.

Equality filter:

```python
table.where({"repo": "openai/sdk-python"})
```

Range filter:

```python
table.where({"doc_len_chars": {"gte": 40, "lte": 200}})
```

Mixed filters:

```python
table.where(
    {
        "language": "python",
        "split": "test",
        "doc_len_chars": {"gte": 20},
        "code_line_count": {"lte": 120},
    }
)
```

Supported operators:

- `eq`
- `lt`
- `lte`
- `gt`
- `gte`

String columns support equality only.

#### `HybridTable.count(filters=None)`

Returns the number of matching live rows.

#### `HybridTable.sum(column, filters=None)`

Returns the sum of a numeric column over the matching rows.

#### `HybridTable.rows(filters=None, limit=None, columns=None)`

Returns matching rows as Python dictionaries.

Arguments:

- `limit`: optional maximum number of rows to return
- `columns`: optional sequence of column names to project

#### `HybridTable.value_counts(column, filters=None, top_n=10)`

Returns the most frequent values for one column inside the filtered slice.

Return shape:

```python
[
    {"value": "openai/sdk-python", "count": 42},
    {"value": "pallets/flask", "count": 19},
]
```

#### `HybridTable.stats()`

Returns:

- `name`
- `row_count`
- `live_count`
- `capacity`
- `column_count`
- `schema`
- `indexes_ready`

## `HybridSlice`

`HybridSlice` is the result of `HybridTable.where(...)`.

Methods:

- `count()`
- `sum(column)`
- `rows(limit=None, columns=None)`
- `value_counts(column, top_n=10)`

## `CodeCorpusExplorer`

This is the higher-level user API for the recommended use case.

### Constructors

#### `CodeCorpusExplorer.from_csv(path, name="code_corpus", capacity=None, header=True)`

Creates the standard code-corpus table and loads a CSV.

#### `CodeCorpusExplorer.from_rows(rows, name="code_corpus", capacity=None)`

Creates the standard code-corpus table from Python mappings.

### Methods

#### `CodeCorpusExplorer.slice(...)`

Supported keyword filters:

- `language`
- `repo`
- `split`
- `has_docstring`
- `min_doc_len`
- `max_doc_len`
- `min_code_len`
- `max_code_len`
- `min_code_lines`
- `max_code_lines`
- `min_path_depth`
- `max_path_depth`

Returns a `HybridSlice`.

#### `CodeCorpusExplorer.count(...)`

Convenience wrapper around `slice(...).count()`.

#### `CodeCorpusExplorer.sum_code_length(...)`

Convenience wrapper around `slice(...).sum("code_len_chars")`.

#### `CodeCorpusExplorer.examples(limit=5, columns=..., ...)`

Returns matching example rows.

#### `CodeCorpusExplorer.top_repos(top_n=10, ...)`

Returns repo value counts inside the filtered slice.

#### `CodeCorpusExplorer.top_languages(top_n=10, ...)`

Returns language value counts inside the filtered slice.

#### `CodeCorpusExplorer.stats()`

Returns the underlying table stats.

## Current Limits

- local in-memory execution only
- load-once analytics is the main path
- fixed schema and fixed capacity
- no persistence
- no joins
- no broad SQL user path
- no update-heavy mutation story

## Experimental Vector API

The older vector collection API still exists in `python/balarama/api.py`, but it is now secondary to the hybrid analytical path documented above.
