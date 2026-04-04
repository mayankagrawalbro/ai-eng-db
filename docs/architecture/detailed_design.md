# Detailed C Design

## Objective

Implement a pure C hybrid in-memory table with:

- one row store
- one sorted index array per column
- stable identity through `rowid`
- support for mixed `INT` and `STRING` schemas
- a minimal SQL interface for create, insert, and select

## Key Constants

```c
#define TABLE_MAX_COLUMNS 7U
#define TABLE_MAX_NAME_LEN 64U
#define TABLE_DEFAULT_CAPACITY 100000U
```

## Core Data Types

### RowID

```c
typedef unsigned int RowID;
```

### Column Metadata

Each column has a name and a type:

```c
typedef enum {
    COL_TYPE_INT = 0,
    COL_TYPE_STRING = 1
} ColumnType;

typedef struct {
    char name[TABLE_MAX_NAME_LEN];
    ColumnType type;
} ColumnDef;
```

### External Value Representation

`ValueRef` is used when inserting or comparing values through the API:

```c
typedef struct {
    ColumnType type;
    union {
        int int_value;
        const char *string_value;
    } as;
} ValueRef;
```

### Stored Cell Representation

`CellValue` is the owned value stored in a row:

```c
typedef struct {
    ColumnType type;
    union {
        int int_value;
        char *string_value;
    } as;
} CellValue;
```

### Row Structure

Each row stores up to `TABLE_MAX_COLUMNS` values plus an `alive` flag:

```c
typedef struct {
    CellValue values[TABLE_MAX_COLUMNS];
    unsigned int alive;
} RowSlot;
```

### Column Index Entry

Each index entry stores a typed value plus the stable row identity:

```c
typedef struct {
    RowID rowid;
    union {
        int int_value;
        const char *string_value;
    } as;
} IndexEntry;
```

### Table Structure

The current implementation allocates rows and indexes dynamically at table creation time:

```c
typedef struct {
    char name[TABLE_MAX_NAME_LEN];
    unsigned int column_count;
    ColumnDef columns[TABLE_MAX_COLUMNS];
    RowSlot *rows;
    size_t row_count;
    size_t live_count;
    size_t row_capacity;
    IndexEntry *indexes[TABLE_MAX_COLUMNS];
} Table;
```

## Memory Model

The current model is simple and explicit:

- `rows` is a dynamically allocated array sized to `row_capacity`
- each `indexes[col]` array is also allocated to `row_capacity`
- `row_count` tracks inserted rows
- `live_count` tracks rows where `alive != 0`
- string values are duplicated into row storage on insert
- string index entries point at the corresponding row-owned strings

This keeps the design clear while allowing large fixed-capacity tables such as `100000` rows.

## Public Table API

The current table API includes:

```c
void table_init_empty(Table *table);

TableStatus table_create(
    Table *table,
    const char *name,
    const ColumnDef *columns,
    unsigned int column_count,
    size_t row_capacity
);

void table_destroy(Table *table);

const RowSlot *table_get_row(const Table *table, RowID rowid);
TableStatus table_insert(Table *table, const ValueRef *values, RowID *out_rowid);
TableStatus table_delete(Table *table, RowID rowid);

size_t table_find_eq(
    const Table *table,
    unsigned int column_index,
    ValueRef value,
    RowID *out_rowids,
    size_t out_cap
);

size_t table_find_range(
    const Table *table,
    unsigned int column_index,
    ValueRef low,
    ValueRef high,
    RowID *out_rowids,
    size_t out_cap
);

TableStatus table_sum_live(const Table *table, unsigned int column_index, long long *out_sum);
size_t table_count_live(const Table *table);
int table_column_index(const Table *table, const char *name);

TableStatus table_import_csv(
    Table *table,
    const char *path,
    CsvHeaderMode header_mode,
    size_t *out_inserted
);
```

## SQL API

The SQL layer is intentionally separate and small:

```c
TableStatus sql_execute(
    Table *table,
    const char *sql,
    size_t default_row_capacity,
    RowID *out_rowid
);

TableStatus sql_select(
    const Table *table,
    const char *sql,
    SqlSelectResult *out_result
);
```

`sql_execute` currently handles:

- `CREATE TABLE`
- `INSERT INTO ... VALUES (...)`

`sql_select` handles:

- projection by `*` or named columns
- `FROM table_name`
- optional `WHERE`
- one or two predicates joined by `AND`

The select result object is:

```c
typedef struct {
    const Table *table;
    unsigned int selected_count;
    unsigned int selected_columns[TABLE_MAX_COLUMNS];
    RowID *rowids;
    size_t row_count;
} SqlSelectResult;
```

This result object references table data rather than copying rows into a second owned buffer.

## Supported SQL Grammar Today

### `CREATE TABLE`

```sql
CREATE TABLE people (id INTEGER, name TEXT, age INT);
```

Supported type names:

- `INT`
- `INTEGER`
- `STRING`
- `TEXT`

### `INSERT`

```sql
INSERT INTO people VALUES (1, 'Ada', 35);
```

Notes:

- values must appear in schema order
- every column must be supplied
- string escaping uses doubled single quotes, for example `'O''Neil'`

### `SELECT`

```sql
SELECT * FROM people;
SELECT name, age FROM people WHERE city = 'Paris';
SELECT id, name FROM people WHERE age >= 30 AND city = 'Paris';
```

Supported operators:

- `=`
- `<`
- `<=`
- `>`
- `>=`

Current `WHERE` shape:

- zero predicates
- one predicate
- two predicates joined by `AND`

## Operational Behavior

### Create Flow

1. Validate column count and column names.
2. Allocate `rows` for the requested capacity.
3. Allocate one index array per column.
4. Copy schema metadata into the table object.

### Insert Flow

1. Validate capacity and per-column types.
2. Assign `rowid = row_count`.
3. Copy values into `rows[rowid]`.
4. Duplicate any inserted strings.
5. Mark the row alive.
6. Insert one index entry into each column index in sorted order.
7. Increment `row_count` and `live_count`.

### Index Ordering Rule

Indexes are sorted by:

1. column value
2. `rowid` as a deterministic tiebreaker

For `STRING` columns, ordering is lexicographic via `strcmp`.

### Equality Query Flow

1. Use the target column’s index.
2. Binary search to the first matching value.
3. Scan the matching range.
4. Ignore rows where `alive == 0`.
5. Return matching `rowid` values.

### Range Query Flow

1. Use the target column’s index.
2. Binary search to the lower bound.
3. Scan until the upper bound is exceeded.
4. Ignore deleted rows.
5. Return rowids in index-scan order.

### Delete Flow

1. Validate `rowid`.
2. Fail on invalid rowid or double delete.
3. Set `alive = 0`.
4. Leave index entries in place.

### Aggregate Flow

The current aggregate support is intentionally small:

- `table_sum_live` works for integer columns only
- deleted rows are skipped
- the result uses `long long`

### CSV Import Flow

1. Open the file.
2. Optionally validate the first row as a header.
3. Parse one CSV row at a time.
4. Convert fields to typed values using schema information.
5. Insert rows through the normal table insertion path.

## Current Limitations

The current implementation is intentionally incomplete in these areas:

- no automatic growth after `row_capacity` is reached
- no physical delete from indexes
- no SQL `DELETE`
- no SQL aggregates
- no `ORDER BY`
- no `OR`
- no joins
- no persistence

## Practical Meaning of the Current Design

This code is now beyond the original 3-integer toy design, but it is still deliberately small:

- the storage model is real and test-backed
- the schema is configurable
- the SQL layer is useful but minimal
- the implementation is structured so we can add aggregates and richer select support incrementally
