# User Guide

## What This Repo Is Today

This repository currently provides:

- a C library for a hybrid in-memory table
- a test executable named `test_table`
- an optimized benchmark executable named `benchmark_table`
- support for:
  - `1` to `7` columns
  - `INT` and `STRING` column types
  - fixed capacity chosen at table creation time
  - simple SQL `CREATE TABLE`, `INSERT`, and `SELECT`
  - CSV batch import through the C API

This is not yet a full command-line database program.  
At the moment, the main runnable binary is the **test harness**.

## Which Binary to Run

### Validate the Build

Build and run the current executable with:

```sh
make test
```

This builds and runs:

```sh
./test_table
```

You can also run the binary directly after building:

```sh
make
./test_table
```

### Run the Performance Benchmark

Build and run the optimized benchmark with:

```sh
make benchmark
```

This builds and runs:

```sh
./benchmark_table
```

## What `test_table` Does

`test_table` is a validation binary, not an interactive shell.

It runs the implemented test suite and verifies:

- schema creation
- mixed-type inserts
- sorted index maintenance
- equality and range lookup
- logical delete
- SQL create/insert/select
- CSV import
- `7`-column schema support
- `100000` row capacity behavior

## What `benchmark_table` Does

`benchmark_table` is a release-build performance harness.

It currently measures:

- ordered load throughput
- point equality lookup throughput
- duplicate-key equality lookup throughput
- range lookup throughput
- repeated full-column integer sums
- memory estimates for larger capacities
- a capacity probe at `10000000` rows

## Current User-Facing Reality

Right now there is **no standalone CLI binary** where you can type SQL commands interactively or pass a CSV file on the command line.

The supported usage modes today are:

1. run `./test_table` to validate the system
2. run `./benchmark_table` to measure local performance
3. link against `table.c` and `sql.c` from your own C program

## Building Your Own Program Against the Library

If you want to use the table in a small custom program, compile your code together with the library sources:

```sh
cc -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic -g \
  your_program.c table.c sql.c -o your_program
```

Your program should include:

```c
#include "table.h"
#include "sql.h"
```

## Basic C API Usage

### 1. Create a Table

```c
Table table;
ColumnDef cols[] = {
    {"id", COL_TYPE_INT},
    {"name", COL_TYPE_STRING},
    {"age", COL_TYPE_INT}
};

table_init_empty(&table);
table_create(&table, "people", cols, 3U, 100000U);
```

### 2. Insert Rows Through the C API

```c
ValueRef row[] = {
    {.type = COL_TYPE_INT, .as.int_value = 1},
    {.type = COL_TYPE_STRING, .as.string_value = "Ada"},
    {.type = COL_TYPE_INT, .as.int_value = 35}
};

table_insert(&table, row, NULL);
```

### 3. Use the SQL Helper for Create and Insert

```c
sql_execute(&table, "CREATE TABLE people (id INTEGER, name TEXT, age INT);", 100000U, NULL);
sql_execute(&table, "INSERT INTO people VALUES (1, 'Ada', 35);", 0U, NULL);
```

Note:

- `sql_execute` handles `CREATE TABLE`
- `sql_execute` handles `INSERT INTO ... VALUES (...)`
- `sql_select` handles `SELECT`

## Running a `SELECT`

Example:

```c
SqlSelectResult result;
sql_select_result_init(&result);

sql_select(&table, "SELECT name, age FROM people WHERE age >= 30;", &result);
```

You can then inspect the returned rows and projected columns with:

```c
const CellValue *cell = sql_select_result_cell(&result, 0, 0);
```

When done:

```c
sql_select_result_destroy(&result);
```

## Supported SQL Today

### Create Table

```sql
CREATE TABLE people (id INTEGER, name TEXT, city TEXT, age INT);
```

### Insert

```sql
INSERT INTO people VALUES (1, 'Ada', 'London', 35);
```

### Select

```sql
SELECT * FROM people;
SELECT name, age FROM people WHERE city = 'London';
SELECT id, name FROM people WHERE age >= 30 AND city = 'London';
```

### Current SQL Limits

- no `OR`
- no `ORDER BY`
- no `GROUP BY`
- no joins
- no SQL aggregates yet
- no SQL `DELETE` yet
- `INSERT` must supply every column in schema order

## Batch CSV Import

CSV batch import is currently available through:

```c
TableStatus table_import_csv(
    Table *table,
    const char *path,
    CsvHeaderMode header_mode,
    size_t *out_inserted
);
```

### Example

```c
size_t inserted = 0;
table_import_csv(&table, "people.csv", CSV_WITH_HEADER, &inserted);
```

### Expected CSV Shape

If you use `CSV_WITH_HEADER`, the first row must match the schema column names in order.

Example:

```csv
id,name,city,age
1,Ada,London,35
2,Bob,Paris,28
3,"O""Neil",Rome,41
```

Rules:

- integer columns must contain valid integers
- string columns are read as text
- quoted CSV strings are supported
- doubled double-quotes inside quoted CSV fields are supported
- columns must appear in schema order

## Cleaning Up

When you finish using a table:

```c
table_destroy(&table);
```

This frees:

- row storage
- per-column index storage
- owned string values

## Current Limitations

Be aware of these current prototype limits:

- one table per `Table` object
- capacity does not auto-grow yet
- deletes are logical, not physical
- no standalone CLI shell yet
- no built-in command for CSV import from the terminal yet
- no SQL aggregates such as `SUM(age)` yet

The current benchmark is strongest for lookup-heavy or ordered-load scenarios.  
Large random insert workloads are not yet optimized.

## If You Want a Simpler End-User Workflow Next

The most natural next improvement would be a small `main.c` CLI binary that can:

- create a table from SQL
- load a CSV file from a command-line argument
- execute a small sequence of SQL statements
- print `SELECT` results to stdout

That would let this guide point to a true end-user executable instead of the test harness.

## Performance Report

For the latest local benchmark write-up in this repo, see `performance_report.md`.
