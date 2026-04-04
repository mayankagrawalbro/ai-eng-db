# Test Plan and Incremental Validation

## Purpose

The documentation in this file now reflects the **tests that have actually been implemented and run** in the current repository.

The project still follows the same basic workflow:

1. add or extend tests
2. compile
3. run tests
4. inspect failures
5. fix implementation
6. rerun until green

## Current Test Command

Run the suite with:

```sh
make test
```

The current `Makefile` builds `test_table` and runs the full suite.

## Current Passing Test Suite

The following tests currently exist in [../../tests/c/test_table.c](../../tests/c/test_table.c) and are exercised by `make test`.

### 1. `test_create_schema_and_empty_queries`

Purpose:

- verify schema creation for a mixed-type table
- verify empty-table behavior

Checks:

- `table_create` succeeds for a three-column mixed schema
- `column_count`, `row_capacity`, and `row_count` are correct
- live-row count starts at `0`
- equality lookup on empty indexes returns no rows
- integer sum on an empty table returns `0`
- column lookup by name is case-insensitive

### 2. `test_insert_and_sorted_indexes_mixed_types`

Purpose:

- verify mixed `INT` and `STRING` inserts
- verify sorted index maintenance

Checks:

- inserted rows receive sequential rowids
- integer indexes are sorted ascending
- string indexes are sorted lexicographically
- duplicate ordering rules stay deterministic
- every live row has exactly one index entry per column

### 3. `test_eq_range_delete_and_sum`

Purpose:

- verify the basic query and delete pipeline

Checks:

- equality lookup works on integer columns
- equality lookup works on string columns
- range lookup returns rowids in index-scan order
- `table_sum_live` returns the expected total
- logical delete hides rows from later queries
- double delete and invalid delete fail cleanly

### 4. `test_sql_create_and_insert`

Purpose:

- verify the initial SQL write path

Checks:

- `CREATE TABLE` parses and creates the expected schema
- `INSERT INTO ... VALUES (...)` inserts rows correctly
- SQL string escaping with doubled single quotes works
- rows inserted through SQL are visible through indexed lookup

### 5. `test_sql_select_queries`

Purpose:

- verify the current SQL read/query path

Checks:

- `SELECT * FROM table` returns all live rows
- projected-column selects work
- `WHERE` with one predicate works
- `WHERE` with two predicates joined by `AND` works
- projected result cells can be read through `SqlSelectResult`
- mixed `INT` and `STRING` predicates work together

### 6. `test_csv_import_with_header`

Purpose:

- verify CSV batch loading

Checks:

- CSV import succeeds with a validated header row
- mixed-type CSV rows are converted according to schema
- quoted CSV strings are parsed correctly
- imported rows become visible through normal index lookup
- index sortedness remains valid after batch load

### 7. `test_max_column_schema_and_types`

Purpose:

- verify the top-end schema width currently supported

Checks:

- a table with `7` columns can be created
- alternating `INT` and `STRING` columns work in the same row
- row reconstruction preserves values across the widest supported schema

### 8. `test_capacity_100k`

Purpose:

- verify large fixed-capacity behavior from the start

Checks:

- a table can be created with capacity `100000`
- all `100000` inserts succeed
- insert `100001` fails cleanly with `TABLE_ERR_CAPACITY`
- lookup still works at the upper boundary
- integer sum across the large table remains correct

## Shared Validation Helpers

The suite also includes reusable invariant checks:

### Index Sortedness

For every column index:

- values are nondecreasing
- ties are ordered by ascending `rowid`

### Live-Row Coverage

For every live row:

- there is exactly one index entry for that row in each column index

These checks are especially important because the project’s correctness depends on the row store and per-column indexes staying consistent.

## What Has Been Verified So Far

The current suite gives us confidence in:

- mixed-type schema creation
- row insertion correctness
- stable sorted per-column indexes
- equality and range lookups
- logical delete behavior
- integer aggregation through the C API
- SQL `CREATE`
- SQL `INSERT`
- SQL `SELECT`
- CSV batch import
- max-width schema support
- fixed-capacity operation at `100000` rows

## Important Gaps Still Worth Testing Next

The next useful tests to add are:

- SQL aggregate queries such as `SELECT SUM(age) ...`
- SQL `MAX` and `MIN`
- malformed SQL input cases beyond the current surface
- malformed CSV rows and type-conversion failures
- duplicate-heavy string workloads
- string range query coverage through both C API and SQL
- additional delete/query interleavings

## Current Minimum Passing Bar

For the repository in its present state, the minimum passing bar is:

- `make test` completes successfully
- all eight tests above pass
- no compiler warnings are introduced during the normal build

That is the current documented status of the repo.
