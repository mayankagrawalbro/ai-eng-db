# Overall Design and Principles

## Problem Statement

We want an in-memory table in pure C that supports both:

- **row-style access**, for reconstructing full rows
- **column-style access**, for fast single-column lookup and filtering

We also want a very small SQL-facing layer so the table can be created, populated, and queried in a familiar way without building a full database engine.

## Current Scope

The current implementation is intentionally bounded:

- `1` to `7` columns per table
- column types are `INT` and `STRING`
- capacity is chosen when the table is created
- the default intended capacity is `100000` rows
- one sorted index per column
- logical delete only
- simple SQL for `CREATE TABLE`, `INSERT`, and `SELECT`
- optional CSV import for batch loading

This is a prototype, not a general-purpose SQL engine.

## Core Hybrid Idea

Represent the same logical table in two complementary ways:

### 1. Row Store

- Each row is stored as a `RowSlot`.
- Each row receives a stable `rowid`.
- The row store is the source of truth for reconstructing complete records.
- String data is owned by the row store.

### 2. Column Indexes

- Each column has its own sorted array of `(value, rowid)` entries.
- The index value is typed: integer for `INT` columns and string pointer for `STRING` columns.
- Lookups use the appropriate column index to find candidate `rowid` values quickly.
- Matching `rowid` values bridge back to the row store.

## Stable Identity Rule

The most important rule remains:

> `rowid` is the stable identity of a row.

Indexes store `rowid`, not unstable pointers back into mutable index arrays.  
That lets us reorder index arrays freely while keeping row identity intact.

## Design Principles

### 1. Correctness First

This project should remain easy to reason about before it becomes ambitious.

### 2. Contiguous Memory

Rows and indexes are stored in contiguous arrays sized at table creation time.

### 3. Explicit Ownership

String memory is duplicated into row storage and freed when the table is destroyed.

### 4. RowID Bridging

All movement between row and column views happens through `rowid`.

### 5. Deterministic Ordering

Indexes are sorted by typed value, then by `rowid` for duplicates.

### 6. Logical Delete First

Deleted rows stay in the row array and remain referenced by index entries, but query logic must ignore them.

### 7. Small SQL Surface

SQL support should grow only where it maps cleanly onto the underlying hybrid structure.

## Main Invariants

The implementation should maintain these invariants:

1. `rowid` is the row’s position in `rows[]` for the current prototype.
2. Every live row has exactly one index entry in every column index.
3. Every column index is sorted ascending by typed value.
4. Duplicate values are secondarily ordered by ascending `rowid`.
5. Deleted rows remain allocated but have `alive == 0`.
6. Lookup and SQL query code must ignore rows where `alive == 0`.
7. String pointers stored in string indexes point to row-owned string memory.

## Why This Structure Works

The row store is good at returning complete records.  
The column indexes are good at lookup and filtering on individual columns.

The hybrid design combines those strengths without requiring a full columnar engine or a full relational executor.

## Supported Operations Today

The current code supports:

- initialize an empty `Table`
- create a schema with named columns
- insert typed rows through the C API
- fetch rows by `rowid`
- equality lookup on a chosen column
- range lookup on a chosen column
- logical delete by `rowid`
- sum live values of an integer column
- import rows from CSV
- SQL `CREATE TABLE`
- SQL `INSERT INTO ... VALUES (...)`
- SQL `SELECT` with projection and optional `WHERE`

## Query Flow

### Equality Lookup

1. Choose a column index.
2. Binary search to the first matching value.
3. Scan the matching range.
4. Ignore deleted rows.
5. Return matching `rowid` values.

### Range Lookup

1. Choose a column index.
2. Binary search to the lower bound.
3. Scan until the high bound is exceeded.
4. Ignore deleted rows.
5. Return matching `rowid` values.

### SQL `SELECT`

1. Parse the projection list or `*`.
2. Parse the table name and validate it.
3. Optionally parse one or two `WHERE` predicates joined by `AND`.
4. Use the first predicate’s column index as the driving scan when a predicate exists.
5. Filter candidates through any second predicate.
6. Return matching rowids plus the projected column list through `SqlSelectResult`.

## Non-Goals for the Current Phase

These remain out of scope for now:

- joins
- transactions
- persistence
- concurrency control
- compaction
- background merge threads
- a multi-table SQL catalog
- `ORDER BY`
- `GROUP BY`
- SQL aggregate functions
- optimizer-style cost-based planning

## Future Extensions

Once the current base stays stable, good next steps include:

- SQL aggregates such as `SUM`, `MIN`, and `MAX`
- auto-growing capacity
- SQL `DELETE`
- `OR` support in `WHERE`
- `INSERT` with explicit column lists
- better multi-predicate planning
- multiple tables managed by a lightweight catalog
