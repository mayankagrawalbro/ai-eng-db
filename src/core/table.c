#include "balarama/table.h"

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

static size_t upper_bound_value(
    const IndexEntry *entries,
    size_t count,
    ColumnType type,
    ValueRef target
) {
    size_t left = 0;
    size_t right = count;

    while (left < right) {
        size_t mid = left + (right - left) / 2U;
        if (compare_index_to_value(&entries[mid], type, target) <= 0) {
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

static int compare_int_index_entries(const void *lhs_ptr, const void *rhs_ptr) {
    const IndexEntry *lhs = (const IndexEntry *) lhs_ptr;
    const IndexEntry *rhs = (const IndexEntry *) rhs_ptr;

    if (lhs->as.int_value < rhs->as.int_value) {
        return -1;
    }
    if (lhs->as.int_value > rhs->as.int_value) {
        return 1;
    }
    if (lhs->rowid < rhs->rowid) {
        return -1;
    }
    if (lhs->rowid > rhs->rowid) {
        return 1;
    }
    return 0;
}

static int compare_string_index_entries(const void *lhs_ptr, const void *rhs_ptr) {
    const IndexEntry *lhs = (const IndexEntry *) lhs_ptr;
    const IndexEntry *rhs = (const IndexEntry *) rhs_ptr;
    int cmp = strcmp(lhs->as.string_value, rhs->as.string_value);

    if (cmp != 0) {
        return cmp;
    }
    if (lhs->rowid < rhs->rowid) {
        return -1;
    }
    if (lhs->rowid > rhs->rowid) {
        return 1;
    }
    return 0;
}

static int compare_rowids(const void *lhs_ptr, const void *rhs_ptr) {
    RowID lhs = *(const RowID *) lhs_ptr;
    RowID rhs = *(const RowID *) rhs_ptr;

    if (lhs < rhs) {
        return -1;
    }
    if (lhs > rhs) {
        return 1;
    }
    return 0;
}

static void free_string_dictionary(Table *table, unsigned int column_index) {
    if (table == NULL || column_index >= TABLE_MAX_COLUMNS) {
        return;
    }

    free(table->string_dictionary_values[column_index]);
    table->string_dictionary_values[column_index] = NULL;
    table->string_dictionary_counts[column_index] = 0U;
}

static int compare_value_count_entries(const void *lhs_ptr, const void *rhs_ptr) {
    const TableValueCountEntry *lhs = (const TableValueCountEntry *) lhs_ptr;
    const TableValueCountEntry *rhs = (const TableValueCountEntry *) rhs_ptr;

    if (lhs->count > rhs->count) {
        return -1;
    }
    if (lhs->count < rhs->count) {
        return 1;
    }

    if (lhs->type == COL_TYPE_INT) {
        if (lhs->as.int_value < rhs->as.int_value) {
            return -1;
        }
        if (lhs->as.int_value > rhs->as.int_value) {
            return 1;
        }
        return 0;
    }

    return strcmp(lhs->as.string_value, rhs->as.string_value);
}

static TableStatus append_value_count_entry(
    TableValueCounts *counts,
    size_t *entry_cap,
    ColumnType type,
    ValueRef value,
    size_t count
) {
    TableValueCountEntry *entries = NULL;
    size_t new_cap = 0;
    TableValueCountEntry *entry = NULL;

    if (counts == NULL || entry_cap == NULL || count == 0U) {
        return TABLE_ERR_ARGUMENT;
    }

    if (counts->entry_count >= *entry_cap) {
        new_cap = (*entry_cap == 0U) ? 16U : (*entry_cap * 2U);
        entries = (TableValueCountEntry *) realloc(
            counts->entries,
            new_cap * sizeof(TableValueCountEntry)
        );
        if (entries == NULL) {
            return TABLE_ERR_ALLOC;
        }
        counts->entries = entries;
        *entry_cap = new_cap;
    }

    entry = &counts->entries[counts->entry_count];
    entry->type = type;
    entry->count = count;
    if (type == COL_TYPE_INT) {
        entry->as.int_value = value.as.int_value;
    } else {
        entry->as.string_value = value.as.string_value;
    }
    counts->entry_count += 1U;
    return TABLE_OK;
}

static void insert_into_index(Table *table, unsigned int column_index, RowID rowid, size_t existing_count) {
    IndexEntry *entries = table->indexes[column_index];
    IndexEntry new_entry = make_index_entry(table, column_index, rowid);
    size_t insert_pos = lower_bound_insert(
        entries,
        existing_count,
        table->columns[column_index].type,
        value_ref_from_index(&new_entry, table->columns[column_index].type),
        rowid
    );

    if (insert_pos < existing_count) {
        memmove(
            &entries[insert_pos + 1U],
            &entries[insert_pos],
            (existing_count - insert_pos) * sizeof(IndexEntry)
        );
    }
    entries[insert_pos] = new_entry;
}

static TableStatus append_row_values(Table *table, const ValueRef *values, RowID *out_rowid) {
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
        if (table->columns[col].type == COL_TYPE_INT && table->int_columns[col] != NULL) {
            table->int_columns[col][rowid] = values[col].as.int_value;
        }
    }

    table->row_count += 1U;
    table->live_count += 1U;
    if (out_rowid != NULL) {
        *out_rowid = rowid;
    }

    return TABLE_OK;
}

static ValueRef value_ref_from_cell(const CellValue *cell) {
    ValueRef value;
    value.type = cell->type;
    if (cell->type == COL_TYPE_INT) {
        value.as.int_value = cell->as.int_value;
    } else {
        value.as.string_value = cell->as.string_value;
    }
    return value;
}

static int predicate_is_valid(const Table *table, const TablePredicate *predicate);

static int compare_against_operator(int cmp, TableFilterOp op) {
    switch (op) {
        case TABLE_FILTER_EQ:
            return cmp == 0;
        case TABLE_FILTER_LT:
            return cmp < 0;
        case TABLE_FILTER_LE:
            return cmp <= 0;
        case TABLE_FILTER_GT:
            return cmp > 0;
        case TABLE_FILTER_GE:
            return cmp >= 0;
        default:
            return 0;
    }
}

typedef struct {
    unsigned int column_index;
    ColumnType type;
    TableFilterOp op;
    int int_value;
    unsigned int string_code;
    int code_found;
} ResolvedPredicate;

static int string_dictionary_code_for_value(
    const Table *table,
    unsigned int column_index,
    const char *value,
    unsigned int *out_code
) {
    size_t left = 0U;
    size_t right = 0U;

    if (
        table == NULL ||
        value == NULL ||
        out_code == NULL ||
        column_index >= table->column_count ||
        table->string_dictionary_values[column_index] == NULL
    ) {
        return 0;
    }

    right = table->string_dictionary_counts[column_index];
    while (left < right) {
        size_t mid = left + (right - left) / 2U;
        int cmp = strcmp(table->string_dictionary_values[column_index][mid], value);
        if (cmp < 0) {
            left = mid + 1U;
        } else {
            right = mid;
        }
    }

    if (
        left < table->string_dictionary_counts[column_index] &&
        strcmp(table->string_dictionary_values[column_index][left], value) == 0
    ) {
        *out_code = (unsigned int) left;
        return 1;
    }

    return 0;
}

static TableStatus resolve_predicate(
    const Table *table,
    const TablePredicate *predicate,
    ResolvedPredicate *out_resolved
) {
    if (!predicate_is_valid(table, predicate) || out_resolved == NULL) {
        return TABLE_ERR_ARGUMENT;
    }

    memset(out_resolved, 0, sizeof(*out_resolved));
    out_resolved->column_index = predicate->column_index;
    out_resolved->type = table->columns[predicate->column_index].type;
    out_resolved->op = predicate->op;

    if (out_resolved->type == COL_TYPE_INT) {
        out_resolved->int_value = predicate->value.as.int_value;
        out_resolved->code_found = 1;
        return TABLE_OK;
    }

    if (
        predicate->op == TABLE_FILTER_EQ &&
        table->string_codes[predicate->column_index] != NULL &&
        string_dictionary_code_for_value(
            table,
            predicate->column_index,
            predicate->value.as.string_value,
            &out_resolved->string_code
        )
    ) {
        out_resolved->code_found = 1;
        return TABLE_OK;
    }

    out_resolved->code_found = 0;
    return TABLE_OK;
}

static int row_matches_resolved_predicate(
    const Table *table,
    RowID rowid,
    const ResolvedPredicate *predicate
) {
    int cmp = 0;

    if (table == NULL || predicate == NULL || rowid >= table->row_count) {
        return 0;
    }
    if (table->rows[rowid].alive == 0U) {
        return 0;
    }

    if (predicate->type == COL_TYPE_INT) {
        int cell_value = table->int_columns[predicate->column_index] != NULL
            ? table->int_columns[predicate->column_index][rowid]
            : table->rows[rowid].values[predicate->column_index].as.int_value;
        if (cell_value < predicate->int_value) {
            cmp = -1;
        } else if (cell_value > predicate->int_value) {
            cmp = 1;
        } else {
            cmp = 0;
        }
        return compare_against_operator(cmp, predicate->op);
    }

    if (!predicate->code_found) {
        return 0;
    }
    if (table->string_codes[predicate->column_index] == NULL) {
        return 0;
    }

    if (table->string_codes[predicate->column_index][rowid] < predicate->string_code) {
        cmp = -1;
    } else if (table->string_codes[predicate->column_index][rowid] > predicate->string_code) {
        cmp = 1;
    } else {
        cmp = 0;
    }
    return compare_against_operator(cmp, predicate->op);
}

static int predicate_is_valid(const Table *table, const TablePredicate *predicate) {
    if (table == NULL || predicate == NULL) {
        return 0;
    }
    if (predicate->column_index >= table->column_count) {
        return 0;
    }
    return value_types_match(table->columns[predicate->column_index].type, predicate->value);
}

static int predicate_bounds(
    const Table *table,
    const TablePredicate *predicate,
    size_t *out_begin,
    size_t *out_end
) {
    const IndexEntry *entries = NULL;
    ColumnType type;

    if (!predicate_is_valid(table, predicate) || out_begin == NULL || out_end == NULL) {
        return 0;
    }

    entries = table->indexes[predicate->column_index];
    type = table->columns[predicate->column_index].type;

    switch (predicate->op) {
        case TABLE_FILTER_EQ:
            *out_begin = lower_bound_value(entries, table->row_count, type, predicate->value);
            *out_end = upper_bound_value(entries, table->row_count, type, predicate->value);
            return 1;
        case TABLE_FILTER_LT:
            *out_begin = 0U;
            *out_end = lower_bound_value(entries, table->row_count, type, predicate->value);
            return 1;
        case TABLE_FILTER_LE:
            *out_begin = 0U;
            *out_end = upper_bound_value(entries, table->row_count, type, predicate->value);
            return 1;
        case TABLE_FILTER_GT:
            *out_begin = upper_bound_value(entries, table->row_count, type, predicate->value);
            *out_end = table->row_count;
            return 1;
        case TABLE_FILTER_GE:
            *out_begin = lower_bound_value(entries, table->row_count, type, predicate->value);
            *out_end = table->row_count;
            return 1;
        default:
            return 0;
    }
}

static size_t collect_predicate_matches(
    const Table *table,
    const TablePredicate *predicate,
    RowID *out_rowids,
    size_t out_cap,
    size_t stop_after
) {
    const IndexEntry *entries = NULL;
    size_t begin = 0;
    size_t end = 0;
    size_t pos = 0;
    size_t matches = 0;

    if (
        table == NULL ||
        table->rows == NULL ||
        table->indexes_ready == 0U ||
        predicate_bounds(table, predicate, &begin, &end) == 0
    ) {
        return 0U;
    }

    entries = table->indexes[predicate->column_index];
    for (pos = begin; pos < end; pos++) {
        RowID rowid = entries[pos].rowid;
        if (table->rows[rowid].alive == 0U) {
            continue;
        }
        if (out_rowids != NULL && matches < out_cap) {
            out_rowids[matches] = rowid;
        }
        matches++;
        if (stop_after > 0U && matches >= stop_after) {
            break;
        }
    }

    return matches;
}

static TableStatus intersect_predicates(
    const Table *table,
    const TablePredicate *predicates,
    size_t predicate_count,
    RowID **out_rowids,
    size_t *out_row_count,
    int sort_output
) {
    size_t *counts = NULL;
    size_t *order = NULL;
    ResolvedPredicate *resolved = NULL;
    unsigned char *marks = NULL;
    RowID *selected_rowids = NULL;
    size_t selected_count = 0U;
    size_t selected_cap = 0U;
    size_t predicate_index = 0U;
    size_t temp_count = 0U;
    RowID *temp_rowids = NULL;
    size_t write_index = 0U;
    size_t row = 0U;
    TableStatus status = TABLE_OK;

    if (out_rowids == NULL || out_row_count == NULL) {
        return TABLE_ERR_ARGUMENT;
    }

    *out_rowids = NULL;
    *out_row_count = 0U;

    if (table == NULL || predicates == NULL || predicate_count == 0U) {
        return TABLE_ERR_ARGUMENT;
    }
    if (table->rows == NULL || table->indexes_ready == 0U) {
        return TABLE_ERR_STATE;
    }

    counts = (size_t *) calloc(predicate_count, sizeof(size_t));
    order = (size_t *) calloc(predicate_count, sizeof(size_t));
    resolved = (ResolvedPredicate *) calloc(predicate_count, sizeof(ResolvedPredicate));
    marks = (unsigned char *) calloc(table->row_count == 0U ? 1U : table->row_count, sizeof(unsigned char));
    if (counts == NULL || order == NULL || resolved == NULL || marks == NULL) {
        status = TABLE_ERR_ALLOC;
        goto cleanup;
    }

    for (predicate_index = 0U; predicate_index < predicate_count; predicate_index++) {
        if (!predicate_is_valid(table, &predicates[predicate_index])) {
            status = TABLE_ERR_ARGUMENT;
            goto cleanup;
        }
        counts[predicate_index] = collect_predicate_matches(table, &predicates[predicate_index], NULL, 0U, 0U);
        status = resolve_predicate(table, &predicates[predicate_index], &resolved[predicate_index]);
        if (status != TABLE_OK) {
            goto cleanup;
        }
        order[predicate_index] = predicate_index;
    }

    for (predicate_index = 0U; predicate_index < predicate_count; predicate_index++) {
        size_t scan = predicate_index + 1U;
        size_t best = predicate_index;
        while (scan < predicate_count) {
            if (counts[order[scan]] < counts[order[best]]) {
                best = scan;
            }
            scan++;
        }
        if (best != predicate_index) {
            size_t swap = order[predicate_index];
            order[predicate_index] = order[best];
            order[best] = swap;
        }
    }

    selected_cap = counts[order[0]];
    if (selected_cap == 0U) {
        goto cleanup;
    }

    selected_rowids = (RowID *) malloc(selected_cap * sizeof(RowID));
    if (selected_rowids == NULL) {
        status = TABLE_ERR_ALLOC;
        goto cleanup;
    }

    selected_count = collect_predicate_matches(
        table,
        &predicates[order[0]],
        selected_rowids,
        selected_cap,
        0U
    );

    for (predicate_index = 1U; predicate_index < predicate_count && selected_count > 0U; predicate_index++) {
        size_t ordered_index = order[predicate_index];

        temp_count = counts[ordered_index];
        if (temp_count == 0U) {
            selected_count = 0U;
            break;
        }

        if (temp_count > (selected_count * 2U)) {
            write_index = 0U;
            for (row = 0U; row < selected_count; row++) {
                RowID rowid = selected_rowids[row];
                if (row_matches_resolved_predicate(table, rowid, &resolved[ordered_index])) {
                    selected_rowids[write_index] = rowid;
                    write_index += 1U;
                }
            }
            selected_count = write_index;
        } else {
            memset(marks, 0, table->row_count * sizeof(unsigned char));
            temp_rowids = (RowID *) malloc(temp_count * sizeof(RowID));
            if (temp_rowids == NULL) {
                status = TABLE_ERR_ALLOC;
                goto cleanup;
            }

            collect_predicate_matches(
                table,
                &predicates[ordered_index],
                temp_rowids,
                temp_count,
                0U
            );

            for (row = 0U; row < temp_count; row++) {
                marks[temp_rowids[row]] = 1U;
            }

            write_index = 0U;
            for (row = 0U; row < selected_count; row++) {
                RowID rowid = selected_rowids[row];
                if (marks[rowid] != 0U) {
                    selected_rowids[write_index] = rowid;
                    write_index += 1U;
                }
            }
            selected_count = write_index;
            free(temp_rowids);
            temp_rowids = NULL;
        }
    }

    if (sort_output && selected_count > 1U) {
        qsort(selected_rowids, selected_count, sizeof(RowID), compare_rowids);
    }

    *out_rowids = selected_rowids;
    *out_row_count = selected_count;
    selected_rowids = NULL;

cleanup:
    free(counts);
    free(order);
    free(resolved);
    free(marks);
    free(temp_rowids);
    free(selected_rowids);
    return status;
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

static TableStatus rebuild_string_dictionary_for_column(Table *table, unsigned int column_index) {
    const IndexEntry *entries = NULL;
    const char **dictionary = NULL;
    size_t dictionary_count = 0U;
    size_t pos = 0U;
    const char *last_value = NULL;

    if (table == NULL || column_index >= table->column_count) {
        return TABLE_ERR_ARGUMENT;
    }
    if (table->columns[column_index].type != COL_TYPE_STRING) {
        return TABLE_OK;
    }
    if (table->string_codes[column_index] == NULL) {
        return TABLE_ERR_STATE;
    }

    free_string_dictionary(table, column_index);

    if (table->row_count == 0U) {
        return TABLE_OK;
    }

    dictionary = (const char **) calloc(table->row_count, sizeof(const char *));
    if (dictionary == NULL) {
        return TABLE_ERR_ALLOC;
    }

    entries = table->indexes[column_index];
    for (pos = 0U; pos < table->row_count; pos++) {
        const char *value = entries[pos].as.string_value;
        if (last_value == NULL || strcmp(last_value, value) != 0) {
            dictionary[dictionary_count] = value;
            dictionary_count += 1U;
            last_value = value;
        }
        table->string_codes[column_index][entries[pos].rowid] = (unsigned int) (dictionary_count - 1U);
    }

    table->string_dictionary_values[column_index] = dictionary;
    table->string_dictionary_counts[column_index] = dictionary_count;
    return TABLE_OK;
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
        if (columns[col].type == COL_TYPE_INT) {
            table->int_columns[col] = (int *) calloc(row_capacity, sizeof(int));
            if (table->int_columns[col] == NULL) {
                table_destroy(table);
                return TABLE_ERR_ALLOC;
            }
        } else {
            table->string_codes[col] = (unsigned int *) calloc(row_capacity, sizeof(unsigned int));
            if (table->string_codes[col] == NULL) {
                table_destroy(table);
                return TABLE_ERR_ALLOC;
            }
        }
    }

    table->column_count = column_count;
    table->row_capacity = row_capacity;
    table->indexes_ready = 1U;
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
        free(table->int_columns[col]);
        table->int_columns[col] = NULL;
        free(table->string_codes[col]);
        table->string_codes[col] = NULL;
        free_string_dictionary(table, col);
    }

    memset(table->columns, 0, sizeof(table->columns));
    memset(table->name, 0, sizeof(table->name));
    table->column_count = 0U;
    table->row_count = 0U;
    table->live_count = 0U;
    table->row_capacity = 0U;
    table->indexes_ready = 0U;
}

const RowSlot *table_get_row(const Table *table, RowID rowid) {
    if (table == NULL || rowid >= table->row_count) {
        return NULL;
    }
    return &table->rows[rowid];
}

TableStatus table_append(Table *table, const ValueRef *values, RowID *out_rowid) {
    TableStatus status = append_row_values(table, values, out_rowid);
    if (status == TABLE_OK && table->row_count > 0U) {
        table->indexes_ready = 0U;
    }
    return status;
}

TableStatus table_load_rows(
    Table *table,
    const ValueRef *values,
    size_t row_count,
    size_t *out_loaded
) {
    size_t row = 0U;
    TableStatus status = TABLE_OK;

    if (table == NULL || values == NULL) {
        return TABLE_ERR_ARGUMENT;
    }

    if (out_loaded != NULL) {
        *out_loaded = 0U;
    }

    for (row = 0U; row < row_count; row++) {
        const ValueRef *row_values = &values[row * table->column_count];
        status = append_row_values(table, row_values, NULL);
        if (status != TABLE_OK) {
            return status;
        }
        if (out_loaded != NULL) {
            *out_loaded += 1U;
        }
    }

    table->indexes_ready = 0U;
    return table_build_indexes(table);
}

TableStatus table_build_indexes(Table *table) {
    unsigned int col = 0;
    size_t row = 0;
    TableStatus status = TABLE_OK;

    if (table == NULL || table->rows == NULL) {
        return TABLE_ERR_ARGUMENT;
    }

    for (col = 0; col < table->column_count; col++) {
        for (row = 0; row < table->row_count; row++) {
            table->indexes[col][row] = make_index_entry(table, col, (RowID) row);
        }
        if (table->columns[col].type == COL_TYPE_INT) {
            qsort(table->indexes[col], table->row_count, sizeof(IndexEntry), compare_int_index_entries);
        } else {
            qsort(table->indexes[col], table->row_count, sizeof(IndexEntry), compare_string_index_entries);
            status = rebuild_string_dictionary_for_column(table, col);
            if (status != TABLE_OK) {
                return status;
            }
        }
    }

    table->indexes_ready = 1U;
    return TABLE_OK;
}

TableStatus table_insert(Table *table, const ValueRef *values, RowID *out_rowid) {
    RowID rowid = 0;
    unsigned int col = 0;
    TableStatus status = TABLE_OK;

    if (table == NULL || values == NULL || table->rows == NULL) {
        return TABLE_ERR_ARGUMENT;
    }
    if (table->indexes_ready == 0U) {
        return TABLE_ERR_STATE;
    }

    status = append_row_values(table, values, &rowid);
    if (status != TABLE_OK) {
        return status;
    }

    for (col = 0; col < table->column_count; col++) {
        insert_into_index(table, col, rowid, (size_t) rowid);
        if (table->columns[col].type == COL_TYPE_STRING) {
            status = rebuild_string_dictionary_for_column(table, col);
            if (status != TABLE_OK) {
                return status;
            }
        }
    }
    table->indexes_ready = 1U;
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

    if (table == NULL || table->rows == NULL || column_index >= table->column_count || table->indexes_ready == 0U) {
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

    if (table == NULL || table->rows == NULL || column_index >= table->column_count || table->indexes_ready == 0U) {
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

size_t table_filter(
    const Table *table,
    const TablePredicate *predicates,
    size_t predicate_count,
    RowID *out_rowids,
    size_t out_cap,
    size_t stop_after
) {
    size_t matches = 0;
    size_t row = 0;
    RowID *selected_rowids = NULL;
    size_t selected_count = 0U;
    TableStatus status = TABLE_OK;

    if (table == NULL || table->rows == NULL || table->indexes_ready == 0U) {
        return 0U;
    }

    if (predicate_count == 0U) {
        for (row = 0; row < table->row_count; row++) {
            if (table->rows[row].alive == 0U) {
                continue;
            }
            if (out_rowids != NULL && matches < out_cap) {
                out_rowids[matches] = (RowID) row;
            }
            matches++;
            if (stop_after > 0U && matches >= stop_after) {
                break;
            }
        }
        return matches;
    }

    for (row = 0U; row < predicate_count; row++) {
        if (!predicate_is_valid(table, &predicates[row])) {
            return 0U;
        }
    }

    status = intersect_predicates(
        table,
        predicates,
        predicate_count,
        &selected_rowids,
        &selected_count,
        out_rowids != NULL
    );
    if (status != TABLE_OK) {
        return 0U;
    }

    for (row = 0U; row < selected_count; row++) {
        if (out_rowids != NULL && matches < out_cap) {
            out_rowids[matches] = selected_rowids[row];
        }
        matches++;
        if (stop_after > 0U && matches >= stop_after) {
            break;
        }
    }

    free(selected_rowids);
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

    if (table->int_columns[column_index] != NULL) {
        for (row = 0; row < table->row_count; row++) {
            if (table->rows[row].alive != 0U) {
                sum += (long long) table->int_columns[column_index][row];
            }
        }
    } else {
        for (row = 0; row < table->row_count; row++) {
            if (table->rows[row].alive != 0U) {
                sum += (long long) table->rows[row].values[column_index].as.int_value;
            }
        }
    }

    *out_sum = sum;
    return TABLE_OK;
}

TableStatus table_sum_filtered(
    const Table *table,
    unsigned int column_index,
    const TablePredicate *predicates,
    size_t predicate_count,
    long long *out_sum
) {
    long long sum = 0;
    RowID *selected_rowids = NULL;
    size_t selected_count = 0U;
    size_t row = 0U;
    TableStatus status = TABLE_OK;

    if (table == NULL || out_sum == NULL || column_index >= table->column_count) {
        return TABLE_ERR_ARGUMENT;
    }
    if (table->columns[column_index].type != COL_TYPE_INT) {
        return TABLE_ERR_TYPE;
    }
    if (predicate_count == 0U) {
        return table_sum_live(table, column_index, out_sum);
    }
    if (table->rows == NULL || table->indexes_ready == 0U) {
        return TABLE_ERR_STATE;
    }
    status = intersect_predicates(table, predicates, predicate_count, &selected_rowids, &selected_count, 0);
    if (status != TABLE_OK) {
        return status;
    }

    for (row = 0U; row < selected_count; row++) {
        RowID rowid = selected_rowids[row];
        if (table->int_columns[column_index] != NULL) {
            sum += (long long) table->int_columns[column_index][rowid];
        } else {
            sum += (long long) table->rows[rowid].values[column_index].as.int_value;
        }
    }

    free(selected_rowids);
    *out_sum = sum;
    return TABLE_OK;
}

void table_value_counts_init(TableValueCounts *counts) {
    if (counts != NULL) {
        counts->entries = NULL;
        counts->entry_count = 0U;
    }
}

void table_value_counts_destroy(TableValueCounts *counts) {
    if (counts == NULL) {
        return;
    }

    free(counts->entries);
    counts->entries = NULL;
    counts->entry_count = 0U;
}

TableStatus table_value_counts(
    const Table *table,
    unsigned int column_index,
    const TablePredicate *predicates,
    size_t predicate_count,
    size_t top_n,
    TableValueCounts *out_counts
) {
    const IndexEntry *entries = NULL;
    ColumnType type;
    RowID *selected_rowids = NULL;
    size_t selected_count = 0U;
    size_t pos = 0U;
    size_t entry_cap = 0U;
    ValueRef current_value;
    size_t current_count = 0U;
    int have_group = 0;
    TableStatus status = TABLE_OK;
    size_t row = 0U;

    if (table == NULL || out_counts == NULL || top_n == 0U) {
        return TABLE_ERR_ARGUMENT;
    }
    if (column_index >= table->column_count) {
        return TABLE_ERR_ARGUMENT;
    }
    if (table->rows == NULL || table->indexes_ready == 0U) {
        return TABLE_ERR_STATE;
    }

    table_value_counts_init(out_counts);
    type = table->columns[column_index].type;

    if (predicate_count > 0U) {
        if (predicates == NULL) {
            return TABLE_ERR_ARGUMENT;
        }
        status = intersect_predicates(table, predicates, predicate_count, &selected_rowids, &selected_count, 0);
        if (status != TABLE_OK) {
            return status;
        }
        if (selected_count == 0U) {
            free(selected_rowids);
            return TABLE_OK;
        }

        if (type == COL_TYPE_STRING && table->string_codes[column_index] != NULL) {
            size_t dictionary_count = table->string_dictionary_counts[column_index];
            size_t *counts_by_code = (size_t *) calloc(dictionary_count == 0U ? 1U : dictionary_count, sizeof(size_t));
            if (counts_by_code == NULL) {
                free(selected_rowids);
                return TABLE_ERR_ALLOC;
            }

            for (row = 0U; row < selected_count; row++) {
                unsigned int code = table->string_codes[column_index][selected_rowids[row]];
                if ((size_t) code < dictionary_count) {
                    counts_by_code[code] += 1U;
                }
            }

            for (pos = 0U; pos < dictionary_count; pos++) {
                if (counts_by_code[pos] == 0U) {
                    continue;
                }
                current_value.type = COL_TYPE_STRING;
                current_value.as.string_value = table->string_dictionary_values[column_index][pos];
                status = append_value_count_entry(out_counts, &entry_cap, type, current_value, counts_by_code[pos]);
                if (status != TABLE_OK) {
                    free(counts_by_code);
                    free(selected_rowids);
                    table_value_counts_destroy(out_counts);
                    return status;
                }
            }

            free(counts_by_code);
            free(selected_rowids);
        } else {
            for (row = 0U; row < selected_count; row++) {
                ValueRef value = value_ref_from_cell(&table->rows[selected_rowids[row]].values[column_index]);
                int found = 0;
                size_t entry_index = 0U;

                for (entry_index = 0U; entry_index < out_counts->entry_count; entry_index++) {
                    if (compare_values(value, (ValueRef) {
                        .type = out_counts->entries[entry_index].type,
                        .as = {
                            .int_value = out_counts->entries[entry_index].as.int_value
                        }
                    }) == 0) {
                        out_counts->entries[entry_index].count += 1U;
                        found = 1;
                        break;
                    }
                }

                if (!found) {
                    status = append_value_count_entry(out_counts, &entry_cap, type, value, 1U);
                    if (status != TABLE_OK) {
                        free(selected_rowids);
                        table_value_counts_destroy(out_counts);
                        return status;
                    }
                }
            }
            free(selected_rowids);
        }
    } else {
        entries = table->indexes[column_index];
        for (pos = 0U; pos < table->row_count; pos++) {
            RowID rowid = entries[pos].rowid;
            ValueRef entry_value = value_ref_from_index(&entries[pos], type);

            if (!have_group || compare_values(current_value, entry_value) != 0) {
                if (have_group && current_count > 0U) {
                    status = append_value_count_entry(out_counts, &entry_cap, type, current_value, current_count);
                    if (status != TABLE_OK) {
                        table_value_counts_destroy(out_counts);
                        return status;
                    }
                }
                current_value = entry_value;
                current_count = 0U;
                have_group = 1;
            }

            if (table->rows[rowid].alive != 0U) {
                current_count += 1U;
            }
        }
    
        if (have_group && current_count > 0U) {
            status = append_value_count_entry(out_counts, &entry_cap, type, current_value, current_count);
            if (status != TABLE_OK) {
                table_value_counts_destroy(out_counts);
                return status;
            }
        }
    }

    if (out_counts->entry_count > 1U) {
        qsort(
            out_counts->entries,
            out_counts->entry_count,
            sizeof(TableValueCountEntry),
            compare_value_count_entries
        );
    }
    if (out_counts->entry_count > top_n) {
        out_counts->entry_count = top_n;
    }

    return TABLE_OK;
}

void table_projection_init(TableProjection *projection) {
    if (projection != NULL) {
        memset(projection, 0, sizeof(*projection));
    }
}

void table_projection_destroy(TableProjection *projection) {
    if (projection == NULL) {
        return;
    }

    free(projection->rowids);
    free(projection->cells);
    projection->rowids = NULL;
    projection->cells = NULL;
    projection->row_count = 0U;
    projection->column_count = 0U;
    memset(projection->column_indexes, 0, sizeof(projection->column_indexes));
}

TableStatus table_project(
    const Table *table,
    const unsigned int *column_indexes,
    size_t column_count,
    const TablePredicate *predicates,
    size_t predicate_count,
    size_t limit,
    TableProjection *out_projection
) {
    RowID *selected_rowids = NULL;
    size_t selected_count = 0U;
    size_t row = 0U;
    size_t write_row = 0U;
    TableStatus status = TABLE_OK;

    if (table == NULL || out_projection == NULL) {
        return TABLE_ERR_ARGUMENT;
    }

    table_projection_destroy(out_projection);
    table_projection_init(out_projection);

    if (column_count == 0U || column_count > table->column_count || column_indexes == NULL) {
        return TABLE_ERR_ARGUMENT;
    }
    if (table->rows == NULL || table->indexes_ready == 0U) {
        return TABLE_ERR_STATE;
    }
    for (row = 0U; row < column_count; row++) {
        if (column_indexes[row] >= table->column_count) {
            return TABLE_ERR_ARGUMENT;
        }
        out_projection->column_indexes[row] = column_indexes[row];
    }
    out_projection->column_count = (unsigned int) column_count;

    if (predicate_count == 0U) {
        selected_count = table->live_count;
        if (limit > 0U && selected_count > limit) {
            selected_count = limit;
        }
        if (selected_count == 0U) {
            return TABLE_OK;
        }

        out_projection->rowids = (RowID *) malloc(selected_count * sizeof(RowID));
        out_projection->cells = (CellValue *) calloc(selected_count * column_count, sizeof(CellValue));
        if (out_projection->rowids == NULL || out_projection->cells == NULL) {
            table_projection_destroy(out_projection);
            return TABLE_ERR_ALLOC;
        }

        for (row = 0U; row < table->row_count && write_row < selected_count; row++) {
            size_t column_pos = 0U;
            if (table->rows[row].alive == 0U) {
                continue;
            }
            out_projection->rowids[write_row] = (RowID) row;
            for (column_pos = 0U; column_pos < column_count; column_pos++) {
                unsigned int column_index = column_indexes[column_pos];
                out_projection->cells[(write_row * column_count) + column_pos] = table->rows[row].values[column_index];
            }
            write_row += 1U;
        }
        out_projection->row_count = write_row;
        return TABLE_OK;
    }

    status = intersect_predicates(table, predicates, predicate_count, &selected_rowids, &selected_count, 1);
    if (status != TABLE_OK) {
        return status;
    }

    if (limit > 0U && selected_count > limit) {
        selected_count = limit;
    }
    if (selected_count == 0U) {
        free(selected_rowids);
        return TABLE_OK;
    }

    out_projection->rowids = (RowID *) malloc(selected_count * sizeof(RowID));
    out_projection->cells = (CellValue *) calloc(selected_count * column_count, sizeof(CellValue));
    if (out_projection->rowids == NULL || out_projection->cells == NULL) {
        free(selected_rowids);
        table_projection_destroy(out_projection);
        return TABLE_ERR_ALLOC;
    }

    for (row = 0U; row < selected_count; row++) {
        size_t column_pos = 0U;
        RowID rowid = selected_rowids[row];
        out_projection->rowids[row] = rowid;
        for (column_pos = 0U; column_pos < column_count; column_pos++) {
            unsigned int column_index = column_indexes[column_pos];
            out_projection->cells[(row * column_count) + column_pos] = table->rows[rowid].values[column_index];
        }
    }
    out_projection->row_count = selected_count;
    free(selected_rowids);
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

int table_indexes_ready(const Table *table) {
    if (table == NULL) {
        return 0;
    }
    return table->indexes_ready != 0U;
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
            status = table_append(table, values, NULL);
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
    if (status == TABLE_OK) {
        status = table_build_indexes(table);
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
