#include "balarama/sql.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    SQL_OP_EQ = 0,
    SQL_OP_LT,
    SQL_OP_LE,
    SQL_OP_GT,
    SQL_OP_GE
} SqlOperator;

typedef struct {
    unsigned int column_index;
    SqlOperator op;
    ValueRef value;
    char *owned_string;
} SqlPredicate;

typedef struct {
    unsigned int selected_count;
    unsigned int selected_columns[TABLE_MAX_COLUMNS];
    unsigned int predicate_count;
    SqlPredicate predicates[2];
} ParsedSelect;

static void sql_skip_ws(const char **cursor) {
    while (**cursor != '\0' && isspace((unsigned char) **cursor)) {
        (*cursor)++;
    }
}

static int sql_is_ident_char(char ch) {
    return isalnum((unsigned char) ch) || ch == '_';
}

static int sql_identifier_equals(const char *lhs, const char *rhs) {
    unsigned char a = 0;
    unsigned char b = 0;

    if (lhs == NULL || rhs == NULL) {
        return 0;
    }

    while (*lhs != '\0' && *rhs != '\0') {
        a = (unsigned char) *lhs;
        b = (unsigned char) *rhs;
        if (tolower(a) != tolower(b)) {
            return 0;
        }
        lhs++;
        rhs++;
    }

    return *lhs == '\0' && *rhs == '\0';
}

static int sql_consume_keyword(const char **cursor, const char *keyword) {
    const char *p = *cursor;
    size_t len = strlen(keyword);
    size_t i = 0;

    sql_skip_ws(&p);
    for (i = 0; i < len; i++) {
        if (tolower((unsigned char) p[i]) != tolower((unsigned char) keyword[i])) {
            return 0;
        }
    }

    if (sql_is_ident_char(p[len])) {
        return 0;
    }

    *cursor = p + len;
    return 1;
}

static int sql_try_char(const char **cursor, char expected) {
    const char *p = *cursor;
    sql_skip_ws(&p);
    if (*p != expected) {
        return 0;
    }
    *cursor = p + 1;
    return 1;
}

static TableStatus sql_parse_identifier(const char **cursor, char *out, size_t out_cap) {
    const char *p = *cursor;
    const char *start = NULL;
    size_t len = 0;

    sql_skip_ws(&p);
    if (!(isalpha((unsigned char) *p) || *p == '_')) {
        return TABLE_ERR_PARSE;
    }

    start = p;
    while (sql_is_ident_char(*p)) {
        p++;
    }

    len = (size_t) (p - start);
    if (len == 0U || len >= out_cap) {
        return TABLE_ERR_PARSE;
    }

    memcpy(out, start, len);
    out[len] = '\0';
    *cursor = p;
    return TABLE_OK;
}

static TableStatus sql_parse_int_literal(const char **cursor, int *out_value) {
    const char *p = *cursor;
    char *end = NULL;
    long parsed = 0;

    sql_skip_ws(&p);
    errno = 0;
    parsed = strtol(p, &end, 10);
    if (p == end || errno == ERANGE || parsed < INT_MIN || parsed > INT_MAX) {
        return TABLE_ERR_PARSE;
    }

    *out_value = (int) parsed;
    *cursor = end;
    return TABLE_OK;
}

static char *sql_dup_string(const char *text) {
    size_t len = strlen(text);
    char *copy = (char *) malloc(len + 1U);
    if (copy != NULL) {
        memcpy(copy, text, len + 1U);
    }
    return copy;
}

static TableStatus sql_grow_buffer(char **buffer, size_t *cap, size_t needed) {
    char *new_buffer = NULL;
    size_t new_cap = *cap;

    while (new_cap < needed) {
        new_cap = (new_cap == 0U) ? 32U : (new_cap * 2U);
    }

    new_buffer = (char *) realloc(*buffer, new_cap);
    if (new_buffer == NULL) {
        return TABLE_ERR_ALLOC;
    }

    *buffer = new_buffer;
    *cap = new_cap;
    return TABLE_OK;
}

static TableStatus sql_parse_string_literal(const char **cursor, char **out_value) {
    const char *p = *cursor;
    char *buffer = NULL;
    size_t len = 0;
    size_t cap = 0;
    int closed = 0;
    TableStatus status = TABLE_OK;

    sql_skip_ws(&p);
    if (*p != '\'') {
        return TABLE_ERR_PARSE;
    }
    p++;

    while (*p != '\0') {
        if (*p == '\'') {
            if (p[1] == '\'') {
                status = sql_grow_buffer(&buffer, &cap, len + 2U);
                if (status != TABLE_OK) {
                    free(buffer);
                    return status;
                }
                buffer[len++] = '\'';
                p += 2;
                continue;
            }
            closed = 1;
            p++;
            break;
        }

        status = sql_grow_buffer(&buffer, &cap, len + 2U);
        if (status != TABLE_OK) {
            free(buffer);
            return status;
        }
        buffer[len++] = *p;
        p++;
    }

    if (buffer == NULL) {
        buffer = sql_dup_string("");
        if (buffer == NULL) {
            return TABLE_ERR_ALLOC;
        }
    } else {
        status = sql_grow_buffer(&buffer, &cap, len + 1U);
        if (status != TABLE_OK) {
            free(buffer);
            return status;
        }
        buffer[len] = '\0';
    }

    if (!closed) {
        free(buffer);
        return TABLE_ERR_PARSE;
    }

    *cursor = p;
    *out_value = buffer;
    return TABLE_OK;
}

static TableStatus sql_expect_end(const char **cursor) {
    const char *p = *cursor;

    sql_skip_ws(&p);
    if (*p == ';') {
        p++;
    }
    sql_skip_ws(&p);
    if (*p != '\0') {
        return TABLE_ERR_PARSE;
    }

    *cursor = p;
    return TABLE_OK;
}

static int sql_compare_literal_values(ValueRef lhs, ValueRef rhs) {
    if (lhs.type != rhs.type) {
        return (int) lhs.type - (int) rhs.type;
    }

    if (lhs.type == COL_TYPE_INT) {
        if (lhs.as.int_value < rhs.as.int_value) {
            return -1;
        }
        if (lhs.as.int_value > rhs.as.int_value) {
            return 1;
        }
        return 0;
    }

    return strcmp(lhs.as.string_value, rhs.as.string_value);
}

static ValueRef sql_value_from_cell(const CellValue *cell) {
    ValueRef value;
    value.type = cell->type;
    if (cell->type == COL_TYPE_INT) {
        value.as.int_value = cell->as.int_value;
    } else {
        value.as.string_value = cell->as.string_value;
    }
    return value;
}

static ValueRef sql_value_from_index_entry(const IndexEntry *entry, ColumnType type) {
    ValueRef value;
    value.type = type;
    if (type == COL_TYPE_INT) {
        value.as.int_value = entry->as.int_value;
    } else {
        value.as.string_value = entry->as.string_value;
    }
    return value;
}

static int sql_compare_index_entry_to_value(const IndexEntry *entry, ColumnType type, ValueRef target) {
    return sql_compare_literal_values(sql_value_from_index_entry(entry, type), target);
}

static size_t sql_lower_bound_entries(
    const IndexEntry *entries,
    size_t count,
    ColumnType type,
    ValueRef target
) {
    size_t left = 0;
    size_t right = count;

    while (left < right) {
        size_t mid = left + (right - left) / 2U;
        if (sql_compare_index_entry_to_value(&entries[mid], type, target) < 0) {
            left = mid + 1U;
        } else {
            right = mid;
        }
    }

    return left;
}

static size_t sql_upper_bound_entries(
    const IndexEntry *entries,
    size_t count,
    ColumnType type,
    ValueRef target
) {
    size_t left = 0;
    size_t right = count;

    while (left < right) {
        size_t mid = left + (right - left) / 2U;
        if (sql_compare_index_entry_to_value(&entries[mid], type, target) <= 0) {
            left = mid + 1U;
        } else {
            right = mid;
        }
    }

    return left;
}

static int sql_compare_against_operator(int cmp, SqlOperator op) {
    switch (op) {
        case SQL_OP_EQ:
            return cmp == 0;
        case SQL_OP_LT:
            return cmp < 0;
        case SQL_OP_LE:
            return cmp <= 0;
        case SQL_OP_GT:
            return cmp > 0;
        case SQL_OP_GE:
            return cmp >= 0;
        default:
            return 0;
    }
}

static int sql_row_matches_predicate(const Table *table, RowID rowid, const SqlPredicate *predicate) {
    const CellValue *cell = NULL;
    int cmp = 0;

    if (table == NULL || predicate == NULL || rowid >= table->row_count) {
        return 0;
    }
    if (table->rows[rowid].alive == 0U) {
        return 0;
    }

    cell = &table->rows[rowid].values[predicate->column_index];
    cmp = sql_compare_literal_values(sql_value_from_cell(cell), predicate->value);
    return sql_compare_against_operator(cmp, predicate->op);
}

static size_t sql_collect_predicate_matches(
    const Table *table,
    const SqlPredicate *predicate,
    RowID *out_rowids,
    size_t out_cap
) {
    const IndexEntry *entries = NULL;
    ColumnType type;
    size_t begin = 0;
    size_t end = 0;
    size_t i = 0;
    size_t count = 0;

    if (table == NULL || predicate == NULL) {
        return 0U;
    }

    type = table->columns[predicate->column_index].type;
    entries = table->indexes[predicate->column_index];

    switch (predicate->op) {
        case SQL_OP_EQ:
            begin = sql_lower_bound_entries(entries, table->row_count, type, predicate->value);
            end = sql_upper_bound_entries(entries, table->row_count, type, predicate->value);
            break;
        case SQL_OP_LT:
            begin = 0U;
            end = sql_lower_bound_entries(entries, table->row_count, type, predicate->value);
            break;
        case SQL_OP_LE:
            begin = 0U;
            end = sql_upper_bound_entries(entries, table->row_count, type, predicate->value);
            break;
        case SQL_OP_GT:
            begin = sql_upper_bound_entries(entries, table->row_count, type, predicate->value);
            end = table->row_count;
            break;
        case SQL_OP_GE:
            begin = sql_lower_bound_entries(entries, table->row_count, type, predicate->value);
            end = table->row_count;
            break;
        default:
            return 0U;
    }

    for (i = begin; i < end; i++) {
        RowID rowid = entries[i].rowid;
        if (table->rows[rowid].alive != 0U) {
            if (count < out_cap && out_rowids != NULL) {
                out_rowids[count] = rowid;
            }
            count++;
        }
    }

    return count;
}

static size_t sql_filter_rowids_in_place(const Table *table, RowID *rowids, size_t count, const SqlPredicate *predicate) {
    size_t read_idx = 0;
    size_t write_idx = 0;

    if (table == NULL || rowids == NULL || predicate == NULL) {
        return 0U;
    }

    for (read_idx = 0; read_idx < count; read_idx++) {
        if (sql_row_matches_predicate(table, rowids[read_idx], predicate)) {
            rowids[write_idx++] = rowids[read_idx];
        }
    }

    return write_idx;
}

static void sql_free_predicates(ParsedSelect *parsed) {
    unsigned int i = 0;

    if (parsed == NULL) {
        return;
    }

    for (i = 0; i < parsed->predicate_count; i++) {
        free(parsed->predicates[i].owned_string);
        parsed->predicates[i].owned_string = NULL;
        if (parsed->predicates[i].value.type == COL_TYPE_STRING) {
            parsed->predicates[i].value.as.string_value = NULL;
        }
    }
    parsed->predicate_count = 0U;
}

static TableStatus sql_parse_operator(const char **cursor, SqlOperator *out_op) {
    const char *p = *cursor;

    sql_skip_ws(&p);
    if (p[0] == '<' && p[1] == '=') {
        *out_op = SQL_OP_LE;
        *cursor = p + 2;
        return TABLE_OK;
    }
    if (p[0] == '>' && p[1] == '=') {
        *out_op = SQL_OP_GE;
        *cursor = p + 2;
        return TABLE_OK;
    }
    if (p[0] == '=') {
        *out_op = SQL_OP_EQ;
        *cursor = p + 1;
        return TABLE_OK;
    }
    if (p[0] == '<') {
        *out_op = SQL_OP_LT;
        *cursor = p + 1;
        return TABLE_OK;
    }
    if (p[0] == '>') {
        *out_op = SQL_OP_GT;
        *cursor = p + 1;
        return TABLE_OK;
    }

    return TABLE_ERR_PARSE;
}

static TableStatus sql_parse_predicate(const Table *table, const char **cursor, SqlPredicate *out_predicate) {
    char column_name[TABLE_MAX_NAME_LEN];
    int column_index = -1;
    TableStatus status = TABLE_OK;

    if (table == NULL || cursor == NULL || out_predicate == NULL) {
        return TABLE_ERR_ARGUMENT;
    }

    memset(out_predicate, 0, sizeof(*out_predicate));
    status = sql_parse_identifier(cursor, column_name, sizeof(column_name));
    if (status != TABLE_OK) {
        return status;
    }

    column_index = table_column_index(table, column_name);
    if (column_index < 0) {
        return TABLE_ERR_NOT_FOUND;
    }
    out_predicate->column_index = (unsigned int) column_index;
    out_predicate->value.type = table->columns[out_predicate->column_index].type;

    status = sql_parse_operator(cursor, &out_predicate->op);
    if (status != TABLE_OK) {
        return status;
    }

    if (out_predicate->value.type == COL_TYPE_INT) {
        status = sql_parse_int_literal(cursor, &out_predicate->value.as.int_value);
    } else {
        status = sql_parse_string_literal(cursor, &out_predicate->owned_string);
        if (status == TABLE_OK) {
            out_predicate->value.as.string_value = out_predicate->owned_string;
        }
    }

    return status;
}

static TableStatus sql_parse_projection(
    const Table *table,
    const char **cursor,
    ParsedSelect *parsed
) {
    TableStatus status = TABLE_OK;

    if (sql_try_char(cursor, '*')) {
        unsigned int col = 0;
        parsed->selected_count = table->column_count;
        for (col = 0; col < table->column_count; col++) {
            parsed->selected_columns[col] = col;
        }
        return TABLE_OK;
    }

    while (1) {
        char column_name[TABLE_MAX_NAME_LEN];
        int column_index = -1;

        if (parsed->selected_count >= TABLE_MAX_COLUMNS) {
            return TABLE_ERR_ARGUMENT;
        }

        status = sql_parse_identifier(cursor, column_name, sizeof(column_name));
        if (status != TABLE_OK) {
            return status;
        }

        column_index = table_column_index(table, column_name);
        if (column_index < 0) {
            return TABLE_ERR_NOT_FOUND;
        }
        parsed->selected_columns[parsed->selected_count++] = (unsigned int) column_index;

        if (!sql_try_char(cursor, ',')) {
            break;
        }
    }

    return TABLE_OK;
}

static TableStatus sql_parse_select(const Table *table, const char *sql, ParsedSelect *out_parsed) {
    const char *p = sql;
    char table_name[TABLE_MAX_NAME_LEN];
    TableStatus status = TABLE_OK;

    if (table == NULL || sql == NULL || out_parsed == NULL || table->rows == NULL) {
        return TABLE_ERR_ARGUMENT;
    }

    memset(out_parsed, 0, sizeof(*out_parsed));
    if (!sql_consume_keyword(&p, "SELECT")) {
        return TABLE_ERR_PARSE;
    }

    status = sql_parse_projection(table, &p, out_parsed);
    if (status != TABLE_OK) {
        sql_free_predicates(out_parsed);
        return status;
    }

    if (!sql_consume_keyword(&p, "FROM")) {
        sql_free_predicates(out_parsed);
        return TABLE_ERR_PARSE;
    }

    status = sql_parse_identifier(&p, table_name, sizeof(table_name));
    if (status != TABLE_OK) {
        sql_free_predicates(out_parsed);
        return status;
    }
    if (!sql_identifier_equals(table_name, table->name)) {
        sql_free_predicates(out_parsed);
        return TABLE_ERR_NOT_FOUND;
    }

    if (sql_consume_keyword(&p, "WHERE")) {
        status = sql_parse_predicate(table, &p, &out_parsed->predicates[out_parsed->predicate_count]);
        if (status != TABLE_OK) {
            sql_free_predicates(out_parsed);
            return status;
        }
        out_parsed->predicate_count++;

        if (sql_consume_keyword(&p, "AND")) {
            status = sql_parse_predicate(table, &p, &out_parsed->predicates[out_parsed->predicate_count]);
            if (status != TABLE_OK) {
                sql_free_predicates(out_parsed);
                return status;
            }
            out_parsed->predicate_count++;
            if (sql_consume_keyword(&p, "AND")) {
                sql_free_predicates(out_parsed);
                return TABLE_ERR_PARSE;
            }
        }
    }

    status = sql_expect_end(&p);
    if (status != TABLE_OK) {
        sql_free_predicates(out_parsed);
    }
    return status;
}

static TableStatus sql_execute_create(Table *table, const char *sql, size_t default_row_capacity) {
    const char *p = sql;
    ColumnDef columns[TABLE_MAX_COLUMNS];
    unsigned int column_count = 0;
    char table_name[TABLE_MAX_NAME_LEN];
    TableStatus status = TABLE_OK;

    if (table == NULL || sql == NULL) {
        return TABLE_ERR_ARGUMENT;
    }
    if (table->rows != NULL) {
        return TABLE_ERR_STATE;
    }

    if (!sql_consume_keyword(&p, "CREATE") || !sql_consume_keyword(&p, "TABLE")) {
        return TABLE_ERR_PARSE;
    }

    status = sql_parse_identifier(&p, table_name, sizeof(table_name));
    if (status != TABLE_OK) {
        return status;
    }
    if (!sql_try_char(&p, '(')) {
        return TABLE_ERR_PARSE;
    }

    while (1) {
        if (column_count >= TABLE_MAX_COLUMNS) {
            return TABLE_ERR_ARGUMENT;
        }

        status = sql_parse_identifier(&p, columns[column_count].name, sizeof(columns[column_count].name));
        if (status != TABLE_OK) {
            return status;
        }

        if (sql_consume_keyword(&p, "INT") || sql_consume_keyword(&p, "INTEGER")) {
            columns[column_count].type = COL_TYPE_INT;
        } else if (sql_consume_keyword(&p, "STRING") || sql_consume_keyword(&p, "TEXT")) {
            columns[column_count].type = COL_TYPE_STRING;
        } else {
            return TABLE_ERR_PARSE;
        }

        column_count++;
        if (sql_try_char(&p, ',')) {
            continue;
        }
        break;
    }

    if (!sql_try_char(&p, ')')) {
        return TABLE_ERR_PARSE;
    }

    status = sql_expect_end(&p);
    if (status != TABLE_OK) {
        return status;
    }

    return table_create(table, table_name, columns, column_count, default_row_capacity);
}

static TableStatus sql_execute_insert(Table *table, const char *sql, RowID *out_rowid) {
    const char *p = sql;
    char target_table[TABLE_MAX_NAME_LEN];
    ValueRef values[TABLE_MAX_COLUMNS];
    char *owned_strings[TABLE_MAX_COLUMNS] = {0};
    unsigned int col = 0;
    TableStatus status = TABLE_OK;

    if (table == NULL || sql == NULL || table->rows == NULL) {
        return TABLE_ERR_ARGUMENT;
    }

    if (!sql_consume_keyword(&p, "INSERT") || !sql_consume_keyword(&p, "INTO")) {
        return TABLE_ERR_PARSE;
    }

    status = sql_parse_identifier(&p, target_table, sizeof(target_table));
    if (status != TABLE_OK) {
        return status;
    }
    if (!sql_identifier_equals(table->name, target_table)) {
        return TABLE_ERR_NOT_FOUND;
    }
    if (!sql_consume_keyword(&p, "VALUES")) {
        return TABLE_ERR_PARSE;
    }
    if (!sql_try_char(&p, '(')) {
        return TABLE_ERR_PARSE;
    }

    for (col = 0; col < table->column_count; col++) {
        values[col].type = table->columns[col].type;
        if (table->columns[col].type == COL_TYPE_INT) {
            status = sql_parse_int_literal(&p, &values[col].as.int_value);
        } else {
            status = sql_parse_string_literal(&p, &owned_strings[col]);
            if (status == TABLE_OK) {
                values[col].as.string_value = owned_strings[col];
            }
        }
        if (status != TABLE_OK) {
            break;
        }

        if (col + 1U < table->column_count) {
            if (!sql_try_char(&p, ',')) {
                status = TABLE_ERR_PARSE;
                break;
            }
        }
    }

    if (status == TABLE_OK && !sql_try_char(&p, ')')) {
        status = TABLE_ERR_PARSE;
    }
    if (status == TABLE_OK) {
        status = sql_expect_end(&p);
    }
    if (status == TABLE_OK) {
        status = table_insert(table, values, out_rowid);
    }

    for (col = 0; col < table->column_count; col++) {
        free(owned_strings[col]);
    }

    return status;
}

TableStatus sql_execute(
    Table *table,
    const char *sql,
    size_t default_row_capacity,
    RowID *out_rowid
) {
    const char *p = sql;

    if (table == NULL || sql == NULL) {
        return TABLE_ERR_ARGUMENT;
    }

    sql_skip_ws(&p);
    if (sql_consume_keyword(&p, "CREATE")) {
        return sql_execute_create(table, sql, default_row_capacity);
    }
    if (sql_consume_keyword(&p, "INSERT")) {
        return sql_execute_insert(table, sql, out_rowid);
    }

    return TABLE_ERR_PARSE;
}

void sql_select_result_init(SqlSelectResult *result) {
    if (result != NULL) {
        memset(result, 0, sizeof(*result));
    }
}

void sql_select_result_destroy(SqlSelectResult *result) {
    if (result == NULL) {
        return;
    }

    free(result->rowids);
    memset(result, 0, sizeof(*result));
}

const CellValue *sql_select_result_cell(
    const SqlSelectResult *result,
    size_t row_index,
    unsigned int projected_column_index
) {
    unsigned int column_index = 0;
    RowID rowid = 0;

    if (result == NULL || result->table == NULL) {
        return NULL;
    }
    if (row_index >= result->row_count || projected_column_index >= result->selected_count) {
        return NULL;
    }

    rowid = result->rowids[row_index];
    if (rowid >= result->table->row_count) {
        return NULL;
    }

    column_index = result->selected_columns[projected_column_index];
    return &result->table->rows[rowid].values[column_index];
}

TableStatus sql_select(
    const Table *table,
    const char *sql,
    SqlSelectResult *out_result
) {
    ParsedSelect parsed;
    RowID *rowids = NULL;
    size_t row_count = 0;
    TableStatus status = TABLE_OK;

    if (table == NULL || sql == NULL || out_result == NULL || table->rows == NULL) {
        return TABLE_ERR_ARGUMENT;
    }

    status = sql_parse_select(table, sql, &parsed);
    if (status != TABLE_OK) {
        return status;
    }

    if (table->row_count > 0U) {
        rowids = (RowID *) malloc(table->row_count * sizeof(RowID));
        if (rowids == NULL) {
            sql_free_predicates(&parsed);
            return TABLE_ERR_ALLOC;
        }
    }

    if (parsed.predicate_count == 0U) {
        size_t row = 0;
        for (row = 0; row < table->row_count; row++) {
            if (table->rows[row].alive != 0U) {
                rowids[row_count++] = (RowID) row;
            }
        }
    } else {
        row_count = sql_collect_predicate_matches(
            table,
            &parsed.predicates[0],
            rowids,
            table->row_count
        );
        if (parsed.predicate_count == 2U) {
            row_count = sql_filter_rowids_in_place(
                table,
                rowids,
                row_count,
                &parsed.predicates[1]
            );
        }
    }

    sql_select_result_destroy(out_result);
    out_result->table = table;
    out_result->selected_count = parsed.selected_count;
    memcpy(
        out_result->selected_columns,
        parsed.selected_columns,
        parsed.selected_count * sizeof(parsed.selected_columns[0])
    );
    out_result->rowids = rowids;
    out_result->row_count = row_count;

    sql_free_predicates(&parsed);
    return TABLE_OK;
}
