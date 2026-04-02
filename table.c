#include "table.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int identifier_equals(const char *lhs, const char *rhs) {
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

static size_t bounded_strnlen(const char *text, size_t max_len) {
    size_t len = 0;
    if (text == NULL) {
        return 0;
    }
    while (len < max_len && text[len] != '\0') {
        len++;
    }
    return len;
}

static char *dup_string(const char *text) {
    size_t len = 0;
    char *copy = NULL;

    if (text == NULL) {
        return NULL;
    }

    len = strlen(text);
    copy = (char *) malloc(len + 1U);
    if (copy == NULL) {
        return NULL;
    }

    memcpy(copy, text, len + 1U);
    return copy;
}

static int value_types_match(ColumnType column_type, ValueRef value) {
    return column_type == value.type;
}

static ValueRef value_ref_from_index(const IndexEntry *entry, ColumnType type) {
    ValueRef value;
    value.type = type;
    if (type == COL_TYPE_INT) {
        value.as.int_value = entry->as.int_value;
    } else {
        value.as.string_value = entry->as.string_value;
    }
    return value;
}

static int compare_values(ValueRef lhs, ValueRef rhs) {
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

static int compare_index_to_value(const IndexEntry *entry, ColumnType type, ValueRef target) {
    return compare_values(value_ref_from_index(entry, type), target);
}

static int compare_index_to_insert_candidate(
    const IndexEntry *entry,
    ColumnType type,
    ValueRef target,
    RowID rowid
) {
    int cmp = compare_index_to_value(entry, type, target);
    if (cmp != 0) {
        return cmp;
    }

    if (entry->rowid < rowid) {
        return -1;
    }
    if (entry->rowid > rowid) {
        return 1;
    }
    return 0;
}

static size_t lower_bound_value(
    const IndexEntry *entries,
    size_t count,
    ColumnType type,
    ValueRef target
) {
    size_t left = 0;
    size_t right = count;

    while (left < right) {
        size_t mid = left + (right - left) / 2U;
        if (compare_index_to_value(&entries[mid], type, target) < 0) {
            left = mid + 1U;
        } else {
            right = mid;
        }
    }

    return left;
}

static size_t lower_bound_insert(
    const IndexEntry *entries,
    size_t count,
    ColumnType type,
    ValueRef target,
    RowID rowid
) {
    size_t left = 0;
    size_t right = count;

    while (left < right) {
        size_t mid = left + (right - left) / 2U;
        if (compare_index_to_insert_candidate(&entries[mid], type, target, rowid) < 0) {
            left = mid + 1U;
        } else {
            right = mid;
        }
    }

    return left;
}

static void free_row_strings(const Table *table, RowSlot *row, unsigned int column_limit) {
    unsigned int col = 0;

    if (table == NULL || row == NULL) {
        return;
    }

    for (col = 0; col < column_limit; col++) {
        if (table->columns[col].type == COL_TYPE_STRING) {
            free(row->values[col].as.string_value);
            row->values[col].as.string_value = NULL;
        }
        row->values[col].type = table->columns[col].type;
    }
}

static TableStatus copy_value_to_cell(ColumnType type, ValueRef input, CellValue *out_cell) {
    if (out_cell == NULL) {
        return TABLE_ERR_ARGUMENT;
    }
    if (!value_types_match(type, input)) {
        return TABLE_ERR_TYPE;
    }

    out_cell->type = type;
    if (type == COL_TYPE_INT) {
        out_cell->as.int_value = input.as.int_value;
        return TABLE_OK;
    }

    if (input.as.string_value == NULL) {
        return TABLE_ERR_ARGUMENT;
    }

    out_cell->as.string_value = dup_string(input.as.string_value);
    if (out_cell->as.string_value == NULL) {
        return TABLE_ERR_ALLOC;
    }

    return TABLE_OK;
}

static IndexEntry make_index_entry(const Table *table, unsigned int column_index, RowID rowid) {
    IndexEntry entry;
    const CellValue *cell = &table->rows[rowid].values[column_index];

    entry.rowid = rowid;
    if (table->columns[column_index].type == COL_TYPE_INT) {
        entry.as.int_value = cell->as.int_value;
    } else {
        entry.as.string_value = cell->as.string_value;
    }

    return entry;
}

static void insert_into_index(Table *table, unsigned int column_index, RowID rowid) {
    IndexEntry *entries = table->indexes[column_index];
    IndexEntry new_entry = make_index_entry(table, column_index, rowid);
    size_t insert_pos = lower_bound_insert(
        entries,
        table->row_count,
        table->columns[column_index].type,
        value_ref_from_index(&new_entry, table->columns[column_index].type),
        rowid
    );

    if (insert_pos < table->row_count) {
        memmove(
            &entries[insert_pos + 1U],
            &entries[insert_pos],
            (table->row_count - insert_pos) * sizeof(IndexEntry)
        );
    }
    entries[insert_pos] = new_entry;
}

static int parse_int_strict(const char *text, int *out_value) {
    char *end = NULL;
    long parsed = 0;

    if (text == NULL || out_value == NULL) {
        return 0;
    }

    while (isspace((unsigned char) *text)) {
        text++;
    }

    errno = 0;
    parsed = strtol(text, &end, 10);
    if (text == end || errno == ERANGE || parsed < INT_MIN || parsed > INT_MAX) {
        return 0;
    }

    while (end != NULL && isspace((unsigned char) *end)) {
        end++;
    }
    if (end == NULL || *end != '\0') {
        return 0;
    }

    *out_value = (int) parsed;
    return 1;
}

static TableStatus csv_append_char(char **buffer, size_t *len, size_t *cap, char ch) {
    char *new_buffer = NULL;

    if (*len + 1U >= *cap) {
        size_t new_cap = (*cap == 0U) ? 32U : (*cap * 2U);
        new_buffer = (char *) realloc(*buffer, new_cap);
        if (new_buffer == NULL) {
            return TABLE_ERR_ALLOC;
        }
        *buffer = new_buffer;
        *cap = new_cap;
    }

    (*buffer)[*len] = ch;
    *len += 1U;
    return TABLE_OK;
}

static TableStatus parse_quoted_csv_field(const char **cursor, char **out_field) {
    const char *p = *cursor;
    char *buffer = NULL;
    size_t len = 0;
    size_t cap = 0;
    int closed = 0;
    TableStatus status = TABLE_OK;

    p++;
    while (*p != '\0') {
        if (*p == '"') {
            if (p[1] == '"') {
                status = csv_append_char(&buffer, &len, &cap, '"');
                if (status != TABLE_OK) {
                    free(buffer);
                    return status;
                }
                p += 2;
                continue;
            }
            closed = 1;
            p++;
            break;
        }
        if (*p == '\n' || *p == '\r') {
            free(buffer);
            return TABLE_ERR_PARSE;
        }
        status = csv_append_char(&buffer, &len, &cap, *p);
        if (status != TABLE_OK) {
            free(buffer);
            return status;
        }
        p++;
    }

    if (!closed) {
        free(buffer);
        return TABLE_ERR_PARSE;
    }

    status = csv_append_char(&buffer, &len, &cap, '\0');
    if (status != TABLE_OK) {
        free(buffer);
        return status;
    }

    while (*p == ' ' || *p == '\t') {
        p++;
    }

    *cursor = p;
    *out_field = buffer;
    return TABLE_OK;
}

static TableStatus parse_unquoted_csv_field(const char **cursor, char **out_field) {
    const char *start = *cursor;
    const char *p = start;
    size_t len = 0;
    char *buffer = NULL;

    while (*p != '\0' && *p != ',' && *p != '\n' && *p != '\r') {
        p++;
    }

    len = (size_t) (p - start);
    buffer = (char *) malloc(len + 1U);
    if (buffer == NULL) {
        return TABLE_ERR_ALLOC;
    }

    memcpy(buffer, start, len);
    buffer[len] = '\0';

    *cursor = p;
    *out_field = buffer;
    return TABLE_OK;
}

static void free_csv_fields(char **fields, size_t count) {
    size_t i = 0;
    for (i = 0; i < count; i++) {
        free(fields[i]);
        fields[i] = NULL;
    }
}

static TableStatus parse_csv_line(
    const char *line,
    char **fields,
    size_t expected_count,
    size_t *out_count
) {
    const char *p = line;
    size_t count = 0;
    TableStatus status = TABLE_OK;

    if (line == NULL || fields == NULL || out_count == NULL) {
        return TABLE_ERR_ARGUMENT;
    }

    while (1) {
        if (count >= expected_count) {
            free_csv_fields(fields, count);
            return TABLE_ERR_PARSE;
        }

        if (*p == '"') {
            status = parse_quoted_csv_field(&p, &fields[count]);
        } else {
            status = parse_unquoted_csv_field(&p, &fields[count]);
        }
        if (status != TABLE_OK) {
            free_csv_fields(fields, count);
            return status;
        }
        count++;

        if (*p == ',') {
            p++;
            continue;
        }

        while (*p == '\r' || *p == '\n') {
            p++;
        }
        if (*p == '\0') {
            break;
        }

        free_csv_fields(fields, count);
        return TABLE_ERR_PARSE;
    }

    if (count != expected_count) {
        free_csv_fields(fields, count);
        return TABLE_ERR_PARSE;
    }

    *out_count = count;
    return TABLE_OK;
}

static int line_is_blank(const char *line) {
    if (line == NULL) {
        return 1;
    }

    while (*line != '\0') {
        if (!isspace((unsigned char) *line)) {
            return 0;
        }
        line++;
    }

    return 1;
}

void table_init_empty(Table *table) {
    if (table != NULL) {
        memset(table, 0, sizeof(*table));
    }
}

TableStatus table_create(
    Table *table,
    const char *name,
    const ColumnDef *columns,
    unsigned int column_count,
    size_t row_capacity
) {
    unsigned int col = 0;

    if (table == NULL || columns == NULL) {
        return TABLE_ERR_ARGUMENT;
    }
    if (table->rows != NULL) {
        return TABLE_ERR_STATE;
    }
    if (column_count == 0U || column_count > TABLE_MAX_COLUMNS) {
        return TABLE_ERR_ARGUMENT;
    }
    if (row_capacity == 0U) {
        row_capacity = TABLE_DEFAULT_CAPACITY;
    }

    memset(table->name, 0, sizeof(table->name));
    if (name != NULL && name[0] != '\0') {
        size_t name_len = bounded_strnlen(name, TABLE_MAX_NAME_LEN);
        if (name_len >= TABLE_MAX_NAME_LEN) {
            return TABLE_ERR_ARGUMENT;
        }
        memcpy(table->name, name, name_len + 1U);
    }

    for (col = 0; col < column_count; col++) {
        size_t name_len = bounded_strnlen(columns[col].name, TABLE_MAX_NAME_LEN);
        unsigned int prior = 0;

        if (name_len == 0U || name_len >= TABLE_MAX_NAME_LEN) {
            return TABLE_ERR_ARGUMENT;
        }
        if (columns[col].type != COL_TYPE_INT && columns[col].type != COL_TYPE_STRING) {
            return TABLE_ERR_ARGUMENT;
        }
        for (prior = 0; prior < col; prior++) {
            if (identifier_equals(columns[prior].name, columns[col].name)) {
                return TABLE_ERR_ARGUMENT;
            }
        }
    }

    table->rows = (RowSlot *) calloc(row_capacity, sizeof(RowSlot));
    if (table->rows == NULL) {
        table_init_empty(table);
        return TABLE_ERR_ALLOC;
    }

    for (col = 0; col < column_count; col++) {
        table->indexes[col] = (IndexEntry *) calloc(row_capacity, sizeof(IndexEntry));
        if (table->indexes[col] == NULL) {
            table_destroy(table);
            return TABLE_ERR_ALLOC;
        }
    }

    table->column_count = column_count;
    table->row_capacity = row_capacity;
    for (col = 0; col < column_count; col++) {
        memcpy(&table->columns[col], &columns[col], sizeof(ColumnDef));
    }

    return TABLE_OK;
}

void table_destroy(Table *table) {
    unsigned int col = 0;
    size_t row = 0;

    if (table == NULL) {
        return;
    }

    if (table->rows != NULL) {
        for (row = 0; row < table->row_count; row++) {
            free_row_strings(table, &table->rows[row], table->column_count);
        }
    }

    free(table->rows);
    table->rows = NULL;

    for (col = 0; col < TABLE_MAX_COLUMNS; col++) {
        free(table->indexes[col]);
        table->indexes[col] = NULL;
    }

    memset(table->columns, 0, sizeof(table->columns));
    memset(table->name, 0, sizeof(table->name));
    table->column_count = 0U;
    table->row_count = 0U;
    table->live_count = 0U;
    table->row_capacity = 0U;
}

const RowSlot *table_get_row(const Table *table, RowID rowid) {
    if (table == NULL || rowid >= table->row_count) {
        return NULL;
    }
    return &table->rows[rowid];
}

TableStatus table_insert(Table *table, const ValueRef *values, RowID *out_rowid) {
    RowID rowid = 0;
    unsigned int col = 0;
    RowSlot *row = NULL;
    TableStatus status = TABLE_OK;

    if (table == NULL || values == NULL || table->rows == NULL) {
        return TABLE_ERR_ARGUMENT;
    }
    if (table->row_count >= table->row_capacity) {
        return TABLE_ERR_CAPACITY;
    }

    rowid = (RowID) table->row_count;
    row = &table->rows[rowid];
    row->alive = 1U;

    for (col = 0; col < table->column_count; col++) {
        status = copy_value_to_cell(table->columns[col].type, values[col], &row->values[col]);
        if (status != TABLE_OK) {
            free_row_strings(table, row, col);
            row->alive = 0U;
            return status;
        }
    }

    for (col = 0; col < table->column_count; col++) {
        insert_into_index(table, col, rowid);
    }

    table->row_count += 1U;
    table->live_count += 1U;
    if (out_rowid != NULL) {
        *out_rowid = rowid;
    }

    return TABLE_OK;
}

TableStatus table_delete(Table *table, RowID rowid) {
    if (table == NULL || table->rows == NULL) {
        return TABLE_ERR_ARGUMENT;
    }
    if (rowid >= table->row_count) {
        return TABLE_ERR_NOT_FOUND;
    }
    if (table->rows[rowid].alive == 0U) {
        return TABLE_ERR_NOT_FOUND;
    }

    table->rows[rowid].alive = 0U;
    table->live_count -= 1U;
    return TABLE_OK;
}

size_t table_find_eq(
    const Table *table,
    unsigned int column_index,
    ValueRef value,
    RowID *out_rowids,
    size_t out_cap
) {
    size_t pos = 0;
    size_t matches = 0;
    ColumnType type;
    const IndexEntry *entries = NULL;

    if (table == NULL || table->rows == NULL || column_index >= table->column_count) {
        return 0U;
    }

    type = table->columns[column_index].type;
    if (!value_types_match(type, value)) {
        return 0U;
    }

    entries = table->indexes[column_index];
    pos = lower_bound_value(entries, table->row_count, type, value);
    while (pos < table->row_count && compare_index_to_value(&entries[pos], type, value) == 0) {
        if (table->rows[entries[pos].rowid].alive != 0U) {
            if (matches < out_cap && out_rowids != NULL) {
                out_rowids[matches] = entries[pos].rowid;
            }
            matches++;
        }
        pos++;
    }

    return matches;
}

size_t table_find_range(
    const Table *table,
    unsigned int column_index,
    ValueRef low,
    ValueRef high,
    RowID *out_rowids,
    size_t out_cap
) {
    size_t pos = 0;
    size_t matches = 0;
    ColumnType type;
    const IndexEntry *entries = NULL;

    if (table == NULL || table->rows == NULL || column_index >= table->column_count) {
        return 0U;
    }

    type = table->columns[column_index].type;
    if (!value_types_match(type, low) || !value_types_match(type, high)) {
        return 0U;
    }
    if (compare_values(low, high) > 0) {
        return 0U;
    }

    entries = table->indexes[column_index];
    pos = lower_bound_value(entries, table->row_count, type, low);
    while (pos < table->row_count) {
        if (compare_index_to_value(&entries[pos], type, high) > 0) {
            break;
        }
        if (table->rows[entries[pos].rowid].alive != 0U) {
            if (matches < out_cap && out_rowids != NULL) {
                out_rowids[matches] = entries[pos].rowid;
            }
            matches++;
        }
        pos++;
    }

    return matches;
}

TableStatus table_sum_live(const Table *table, unsigned int column_index, long long *out_sum) {
    size_t row = 0;
    long long sum = 0;

    if (table == NULL || out_sum == NULL || column_index >= table->column_count) {
        return TABLE_ERR_ARGUMENT;
    }
    if (table->columns[column_index].type != COL_TYPE_INT) {
        return TABLE_ERR_TYPE;
    }

    for (row = 0; row < table->row_count; row++) {
        if (table->rows[row].alive != 0U) {
            sum += (long long) table->rows[row].values[column_index].as.int_value;
        }
    }

    *out_sum = sum;
    return TABLE_OK;
}

size_t table_count_live(const Table *table) {
    if (table == NULL) {
        return 0U;
    }
    return table->live_count;
}

int table_column_index(const Table *table, const char *name) {
    unsigned int col = 0;

    if (table == NULL || name == NULL) {
        return -1;
    }

    for (col = 0; col < table->column_count; col++) {
        if (identifier_equals(table->columns[col].name, name)) {
            return (int) col;
        }
    }

    return -1;
}

TableStatus table_import_csv(
    Table *table,
    const char *path,
    CsvHeaderMode header_mode,
    size_t *out_inserted
) {
    FILE *file = NULL;
    char *line = NULL;
    size_t line_cap = 0;
    ssize_t line_len = 0;
    size_t inserted = 0;
    int header_consumed = 0;
    TableStatus status = TABLE_OK;

    if (out_inserted != NULL) {
        *out_inserted = 0U;
    }
    if (table == NULL || path == NULL || table->rows == NULL) {
        return TABLE_ERR_ARGUMENT;
    }

    file = fopen(path, "r");
    if (file == NULL) {
        return TABLE_ERR_NOT_FOUND;
    }

    while ((line_len = getline(&line, &line_cap, file)) >= 0) {
        char *fields[TABLE_MAX_COLUMNS] = {0};
        ValueRef values[TABLE_MAX_COLUMNS];
        size_t field_count = 0;
        unsigned int col = 0;

        (void) line_len;
        if (line_is_blank(line)) {
            continue;
        }

        status = parse_csv_line(line, fields, table->column_count, &field_count);
        if (status != TABLE_OK) {
            break;
        }

        if (header_mode == CSV_WITH_HEADER && !header_consumed) {
            for (col = 0; col < table->column_count; col++) {
                if (!identifier_equals(fields[col], table->columns[col].name)) {
                    status = TABLE_ERR_PARSE;
                    break;
                }
            }
            free_csv_fields(fields, field_count);
            if (status != TABLE_OK) {
                break;
            }
            header_consumed = 1;
            continue;
        }

        for (col = 0; col < table->column_count; col++) {
            values[col].type = table->columns[col].type;
            if (table->columns[col].type == COL_TYPE_INT) {
                int parsed = 0;
                if (!parse_int_strict(fields[col], &parsed)) {
                    status = TABLE_ERR_PARSE;
                    break;
                }
                values[col].as.int_value = parsed;
            } else {
                values[col].as.string_value = fields[col];
            }
        }

        if (status == TABLE_OK) {
            status = table_insert(table, values, NULL);
            if (status == TABLE_OK) {
                inserted++;
            }
        }

        free_csv_fields(fields, field_count);
        if (status != TABLE_OK) {
            break;
        }
    }

    free(line);
    fclose(file);

    if (status == TABLE_OK && header_mode == CSV_WITH_HEADER && !header_consumed) {
        status = TABLE_ERR_PARSE;
    }

    if (out_inserted != NULL) {
        *out_inserted = inserted;
    }
    return status;
}

const char *table_status_str(TableStatus status) {
    switch (status) {
        case TABLE_OK:
            return "TABLE_OK";
        case TABLE_ERR_ARGUMENT:
            return "TABLE_ERR_ARGUMENT";
        case TABLE_ERR_CAPACITY:
            return "TABLE_ERR_CAPACITY";
        case TABLE_ERR_TYPE:
            return "TABLE_ERR_TYPE";
        case TABLE_ERR_NOT_FOUND:
            return "TABLE_ERR_NOT_FOUND";
        case TABLE_ERR_ALLOC:
            return "TABLE_ERR_ALLOC";
        case TABLE_ERR_PARSE:
            return "TABLE_ERR_PARSE";
        case TABLE_ERR_STATE:
            return "TABLE_ERR_STATE";
        default:
            return "TABLE_ERR_UNKNOWN";
    }
}

const char *column_type_str(ColumnType type) {
    switch (type) {
        case COL_TYPE_INT:
            return "INT";
        case COL_TYPE_STRING:
            return "STRING";
        default:
            return "UNKNOWN";
    }
}

void table_print_rows(const Table *table) {
    size_t row = 0;
    unsigned int col = 0;

    if (table == NULL) {
        return;
    }

    printf("rows=%zu live=%zu capacity=%zu\n", table->row_count, table->live_count, table->row_capacity);
    for (row = 0; row < table->row_count; row++) {
        printf("row[%zu] alive=%u", row, table->rows[row].alive);
        for (col = 0; col < table->column_count; col++) {
            if (table->columns[col].type == COL_TYPE_INT) {
                printf(" %s=%d", table->columns[col].name, table->rows[row].values[col].as.int_value);
            } else {
                printf(" %s=\"%s\"", table->columns[col].name, table->rows[row].values[col].as.string_value);
            }
        }
        printf("\n");
    }
}

void table_print_index(const Table *table, unsigned int column_index) {
    size_t i = 0;
    ColumnType type;

    if (table == NULL || column_index >= table->column_count) {
        return;
    }

    type = table->columns[column_index].type;
    printf("index[%s]\n", table->columns[column_index].name);
    for (i = 0; i < table->row_count; i++) {
        if (type == COL_TYPE_INT) {
            printf("  [%zu] value=%d rowid=%u\n", i, table->indexes[column_index][i].as.int_value, table->indexes[column_index][i].rowid);
        } else {
            printf(
                "  [%zu] value=\"%s\" rowid=%u\n",
                i,
                table->indexes[column_index][i].as.string_value,
                table->indexes[column_index][i].rowid
            );
        }
    }
}
