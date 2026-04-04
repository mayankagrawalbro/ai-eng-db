#ifndef SQL_H
#define SQL_H

#include <stddef.h>

#include "balarama/table.h"

typedef struct {
    const Table *table;
    unsigned int selected_count;
    unsigned int selected_columns[TABLE_MAX_COLUMNS];
    RowID *rowids;
    size_t row_count;
} SqlSelectResult;

void sql_select_result_init(SqlSelectResult *result);
void sql_select_result_destroy(SqlSelectResult *result);
const CellValue *sql_select_result_cell(
    const SqlSelectResult *result,
    size_t row_index,
    unsigned int projected_column_index
);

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

#endif
