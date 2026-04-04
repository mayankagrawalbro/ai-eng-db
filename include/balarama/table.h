#ifndef TABLE_H
#define TABLE_H

#include <stddef.h>

#define TABLE_MAX_COLUMNS 16U
#define TABLE_MAX_NAME_LEN 64U
#define TABLE_DEFAULT_CAPACITY 100000U

typedef unsigned int RowID;

typedef enum {
    TABLE_OK = 0,
    TABLE_ERR_ARGUMENT,
    TABLE_ERR_CAPACITY,
    TABLE_ERR_TYPE,
    TABLE_ERR_NOT_FOUND,
    TABLE_ERR_ALLOC,
    TABLE_ERR_PARSE,
    TABLE_ERR_STATE
} TableStatus;

typedef enum {
    COL_TYPE_INT = 0,
    COL_TYPE_STRING = 1
} ColumnType;

typedef enum {
    CSV_NO_HEADER = 0,
    CSV_WITH_HEADER = 1
} CsvHeaderMode;

typedef struct {
    char name[TABLE_MAX_NAME_LEN];
    ColumnType type;
} ColumnDef;

typedef struct {
    ColumnType type;
    union {
        int int_value;
        const char *string_value;
    } as;
} ValueRef;

typedef enum {
    TABLE_FILTER_EQ = 0,
    TABLE_FILTER_LT,
    TABLE_FILTER_LE,
    TABLE_FILTER_GT,
    TABLE_FILTER_GE
} TableFilterOp;

typedef struct {
    unsigned int column_index;
    TableFilterOp op;
    ValueRef value;
} TablePredicate;

typedef struct {
    ColumnType type;
    size_t count;
    union {
        int int_value;
        const char *string_value;
    } as;
} TableValueCountEntry;

typedef struct {
    TableValueCountEntry *entries;
    size_t entry_count;
} TableValueCounts;

typedef struct {
    ColumnType type;
    union {
        int int_value;
        char *string_value;
    } as;
} CellValue;

typedef struct {
    CellValue values[TABLE_MAX_COLUMNS];
    unsigned int alive;
} RowSlot;

typedef struct {
    RowID *rowids;
    CellValue *cells;
    size_t row_count;
    unsigned int column_count;
    unsigned int column_indexes[TABLE_MAX_COLUMNS];
} TableProjection;

typedef struct {
    RowID rowid;
    union {
        int int_value;
        const char *string_value;
    } as;
} IndexEntry;

typedef struct {
    char name[TABLE_MAX_NAME_LEN];
    unsigned int column_count;
    ColumnDef columns[TABLE_MAX_COLUMNS];
    RowSlot *rows;
    size_t row_count;
    size_t live_count;
    size_t row_capacity;
    unsigned int indexes_ready;
    IndexEntry *indexes[TABLE_MAX_COLUMNS];
    int *int_columns[TABLE_MAX_COLUMNS];
    unsigned int *string_codes[TABLE_MAX_COLUMNS];
    const char **string_dictionary_values[TABLE_MAX_COLUMNS];
    size_t string_dictionary_counts[TABLE_MAX_COLUMNS];
} Table;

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
TableStatus table_append(Table *table, const ValueRef *values, RowID *out_rowid);
TableStatus table_load_rows(
    Table *table,
    const ValueRef *values,
    size_t row_count,
    size_t *out_loaded
);
TableStatus table_build_indexes(Table *table);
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

size_t table_filter(
    const Table *table,
    const TablePredicate *predicates,
    size_t predicate_count,
    RowID *out_rowids,
    size_t out_cap,
    size_t stop_after
);

TableStatus table_sum_live(const Table *table, unsigned int column_index, long long *out_sum);
TableStatus table_sum_filtered(
    const Table *table,
    unsigned int column_index,
    const TablePredicate *predicates,
    size_t predicate_count,
    long long *out_sum
);
void table_value_counts_init(TableValueCounts *counts);
void table_value_counts_destroy(TableValueCounts *counts);
TableStatus table_value_counts(
    const Table *table,
    unsigned int column_index,
    const TablePredicate *predicates,
    size_t predicate_count,
    size_t top_n,
    TableValueCounts *out_counts
);
void table_projection_init(TableProjection *projection);
void table_projection_destroy(TableProjection *projection);
TableStatus table_project(
    const Table *table,
    const unsigned int *column_indexes,
    size_t column_count,
    const TablePredicate *predicates,
    size_t predicate_count,
    size_t limit,
    TableProjection *out_projection
);
size_t table_count_live(const Table *table);
int table_column_index(const Table *table, const char *name);
int table_indexes_ready(const Table *table);

TableStatus table_import_csv(
    Table *table,
    const char *path,
    CsvHeaderMode header_mode,
    size_t *out_inserted
);

const char *table_status_str(TableStatus status);
const char *column_type_str(ColumnType type);

void table_print_rows(const Table *table);
void table_print_index(const Table *table, unsigned int column_index);

#endif
