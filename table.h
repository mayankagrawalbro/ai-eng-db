#ifndef TABLE_H
#define TABLE_H

#include <stddef.h>

#define TABLE_MAX_COLUMNS 7U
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
    IndexEntry *indexes[TABLE_MAX_COLUMNS];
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

const char *table_status_str(TableStatus status);
const char *column_type_str(ColumnType type);

void table_print_rows(const Table *table);
void table_print_index(const Table *table, unsigned int column_index);

#endif
