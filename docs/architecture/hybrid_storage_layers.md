# Hybrid Storage Layers

Snapshot date: 2026-04-04

## Why This Note Exists

There was an important design clarification:

- Balarama already stores one sorted index array per column
- that is not the same thing as full row-aligned columnar value storage

This note makes the current design explicit and shows the next design layer that would improve benchmark numbers while staying faithful to the original vision.

## The Three Layers

Balarama should be understood as three related layers:

1. row store
2. sorted per-column index arrays
3. optional row-aligned hot column arrays

Today, layers `1` and `2` exist in the C engine. Layer `3` is the next major optimization opportunity.

## Current Core Design

The current C engine already implements:

- one row store as the source of truth
- one sorted index array per column
- stable `rowid` as the bridge between them

That structure is defined in [table.h](/Users/mayankagrawal/Documents/Balarama/include/balarama/table.h).

## Layer 1: Row Store

The row store owns the full record:

```text
rows[rowid] = {
  language,
  repo,
  split,
  path,
  func_name,
  code_len_chars,
  doc_len_chars,
  code_line_count,
  has_docstring,
  path_depth
}
```

Properties:

- source of truth
- owns string memory
- best for reconstructing full rows
- accessed through stable `rowid`

## Layer 2: Sorted Per-Column Index Arrays

Each column also has its own sorted array of `(value, rowid)` entries:

```text
language_index:
  ("go", 9)
  ("go", 21)
  ("java", 2)
  ("python", 0)
  ("python", 5)
  ...

code_len_chars_index:
  (18, 4)
  (25, 11)
  (90, 2)
  (120, 0)
  (140, 6)
  ...
```

Properties:

- sorted by value, then by `rowid`
- ideal for equality and range lookup
- returns candidate `rowid`s quickly
- does not itself store full rows

## What We Do Not Have Yet

We do not yet have row-aligned hot column arrays such as:

```text
language_id_by_rowid[rowid]
repo_id_by_rowid[rowid]
split_id_by_rowid[rowid]
code_len_chars_by_rowid[rowid]
doc_len_chars_by_rowid[rowid]
code_line_count_by_rowid[rowid]
```

These arrays are different from the sorted index arrays.

Sorted index arrays are ordered by column value.

Hot column arrays would be ordered by `rowid`.

That distinction matters because:

- filtering wants value order
- aggregation and projection often want row order

## Visual Model

```mermaid
flowchart LR
    R["Row Store<br/>rows[rowid] -> full record"] --> I1["language index<br/>(value, rowid) sorted"]
    R --> I2["repo index<br/>(value, rowid) sorted"]
    R --> I3["code_len index<br/>(value, rowid) sorted"]
    R --> H["Future hot arrays<br/>value_by_rowid[rowid]"]

    I1 --> Q["Filter planning"]
    I2 --> Q
    I3 --> Q
    Q --> C["Candidate rowids"]
    C --> R
    C --> H
```

## Concrete Example

Suppose these three rows exist:

```text
rowid 0 -> {language="python", repo="repo_b", code_len_chars=220}
rowid 1 -> {language="go",     repo="repo_a", code_len_chars=140}
rowid 2 -> {language="python", repo="repo_a", code_len_chars=95}
```

Then the row store is:

```text
rows[0] -> full row for python/repo_b
rows[1] -> full row for go/repo_a
rows[2] -> full row for python/repo_a
```

The sorted index arrays are:

```text
language_index:
  ("go", 1)
  ("python", 0)
  ("python", 2)

repo_index:
  ("repo_a", 1)
  ("repo_a", 2)
  ("repo_b", 0)

code_len_chars_index:
  (95, 2)
  (140, 1)
  (220, 0)
```

And a future hot numeric array would look like:

```text
code_len_chars_by_rowid:
  [220, 140, 95]
```

## Why Sorted Index Arrays Are Not Enough By Themselves

The sorted arrays are excellent for finding matching row ids.

But after we find the row ids, we often still need to:

- jump back to the row store for row reconstruction
- jump back to the row store for aggregating some other column
- decode strings repeatedly during grouped counts

That is why the current engine is faithful to the original design, but still not as analytically efficient as it could become.

## Current Query Algorithm

Today, a typical filtered query looks like this:

```mermaid
flowchart TD
    A["Compile predicates"] --> B["Choose one seed predicate"]
    B --> C["Use one sorted index to collect candidate rowids"]
    C --> D["Check remaining predicates row by row"]
    D --> E["If count/sum/value_counts, aggregate in native C"]
    D --> F["If examples/rows, reconstruct rows"]
```

More concretely:

1. compile Python filter dictionaries into native predicates
2. choose the cheapest-looking predicate as the seed
3. pull candidate `rowid`s from that seed column's sorted index
4. check the remaining predicates against each candidate row
5. aggregate or reconstruct rows

This is already much better than a full table scan, but it is still simpler than a full multi-index execution engine.

## Target Query Algorithm

The next stronger version should look like this:

```mermaid
flowchart TD
    A["Compile predicates"] --> B["Produce candidate sets from multiple sorted indexes"]
    B --> C["Intersect candidate sets in native C"]
    C --> D["Aggregate over hot arrays by rowid"]
    C --> E["Reconstruct rows only if caller asked for rows"]
```

This adds two capabilities that do not exist fully today:

- multi-index intersection instead of seed-plus-row-check
- row-aligned hot arrays for cheap aggregation after filtering

## Load-Once Algorithm

The load path should remain simple:

```mermaid
flowchart TD
    A["Append rows into row store"] --> B["Assign stable rowid"]
    B --> C["Build all sorted indexes once"]
    C --> D["Optionally derive encoded hot arrays"]
    D --> E["Serve repeated local queries"]
```

That is still fully aligned with the original product vision.

## Dictionary Encoding Fits This Design

For hot string columns such as:

- `language`
- `repo`
- `split`

we should likely add dictionary encoding:

```text
language dictionary:
  0 -> "go"
  1 -> "java"
  2 -> "python"

language_id_by_rowid:
  [2, 0, 2, ...]
```

That keeps the row store readable while making filtering and grouped counts cheaper in native code.

## Relationship To The Python Layer

The intended responsibility split is:

- `C` owns storage, indexing, filtering, aggregation, and row projection primitives
- `Python` owns the user-facing API, schema declarations, exception mapping, and convenience wrappers

Today, Balarama is already correct on the C side for filtering, counts, sums, and value counts.

The remaining hot path still in Python is mostly:

- row materialization into Python dicts
- some row-by-row load helpers
- convenience translation from explorer-style arguments into filter dictionaries

## Design Summary

The most precise description of Balarama’s architecture is now:

- row store as source of truth
- sorted per-column `(value, rowid)` access paths for filtering
- future row-aligned hot arrays for fast aggregation

That is still the same original hybrid vision, just stated more precisely.

## Immediate Engineering Consequence

If we want better benchmark numbers while staying faithful to the core idea, the next structural additions should be:

1. native row projection/materialization primitives
2. multi-index candidate-set intersection
3. dictionary encoding for hot string columns
4. row-aligned hot arrays for hot analytic columns

