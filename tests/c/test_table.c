#include "balarama/sql.h"
#include "balarama/table.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef void (*TestFn)(void);

static int g_failures = 0;

#define CHECK(cond) check_true((cond), #cond, __FILE__, __LINE__)
#define CHECK_STATUS(actual, expected) check_status((actual), (expected), #actual, __FILE__, __LINE__)
#define CHECK_INT(actual, expected) check_long_long((long long) (actual), (long long) (expected), #actual, __FILE__, __LINE__)
#define CHECK_STR(actual, expected) check_string((actual), (expected), #actual, __FILE__, __LINE__)

static void fail_now(const char *file, int line, const char *message) {
    fprintf(stderr, "FAIL %s:%d: %s\n", file, line, message);
    g_failures++;
}

static void check_true(int cond, const char *expr, const char *file, int line) {
    if (!cond) {
        fail_now(file, line, expr);
    }
}

static void check_long_long(long long actual, long long expected, const char *expr, const char *file, int line) {
    if (actual != expected) {
        char message[256];
        snprintf(message, sizeof(message), "%s expected=%lld actual=%lld", expr, expected, actual);
        fail_now(file, line, message);
    }
}

static void check_status(
    TableStatus actual,
    TableStatus expected,
    const char *expr,
    const char *file,
    int line
) {
    if (actual != expected) {
        char message[256];
        snprintf(
            message,
            sizeof(message),
            "%s expected=%s actual=%s",
            expr,
            table_status_str(expected),
            table_status_str(actual)
        );
        fail_now(file, line, message);
    }
}

static void check_string(const char *actual, const char *expected, const char *expr, const char *file, int line) {
    if (actual == NULL || expected == NULL || strcmp(actual, expected) != 0) {
        char message[256];
        snprintf(
            message,
            sizeof(message),
            "%s expected=\"%s\" actual=\"%s\"",
            expr,
            expected == NULL ? "(null)" : expected,
            actual == NULL ? "(null)" : actual
        );
        fail_now(file, line, message);
    }
}

static ValueRef make_int(int value) {
    ValueRef ref;
    ref.type = COL_TYPE_INT;
    ref.as.int_value = value;
    return ref;
}

static ValueRef make_string(const char *value) {
    ValueRef ref;
    ref.type = COL_TYPE_STRING;
    ref.as.string_value = value;
    return ref;
}

static TablePredicate make_predicate(unsigned int column_index, TableFilterOp op, ValueRef value) {
    TablePredicate predicate;
    predicate.column_index = column_index;
    predicate.op = op;
    predicate.value = value;
    return predicate;
}

static void assert_sorted_indexes(const Table *table) {
    unsigned int col = 0;
    size_t i = 1;

    for (col = 0; col < table->column_count; col++) {
        for (i = 1; i < table->row_count; i++) {
            const IndexEntry *prev = &table->indexes[col][i - 1U];
            const IndexEntry *curr = &table->indexes[col][i];
            if (table->columns[col].type == COL_TYPE_INT) {
                CHECK(prev->as.int_value <= curr->as.int_value);
                if (prev->as.int_value == curr->as.int_value) {
                    CHECK(prev->rowid <= curr->rowid);
                }
            } else {
                int cmp = strcmp(prev->as.string_value, curr->as.string_value);
                CHECK(cmp <= 0);
                if (cmp == 0) {
                    CHECK(prev->rowid <= curr->rowid);
                }
            }
        }
    }
}

static void assert_live_row_coverage(const Table *table) {
    size_t row = 0;
    unsigned int col = 0;

    for (row = 0; row < table->row_count; row++) {
        if (table->rows[row].alive == 0U) {
            continue;
        }
        for (col = 0; col < table->column_count; col++) {
            size_t matches = 0;
            size_t i = 0;
            for (i = 0; i < table->row_count; i++) {
                if (table->indexes[col][i].rowid == row) {
                    matches++;
                }
            }
            CHECK_INT(matches, 1);
        }
    }
}

static void test_create_schema_and_empty_queries(void) {
    Table table;
    ColumnDef cols[] = {
        {"id", COL_TYPE_INT},
        {"name", COL_TYPE_STRING},
        {"score", COL_TYPE_INT}
    };
    RowID out[4];
    long long sum = -1;

    table_init_empty(&table);
    CHECK_STATUS(table_create(&table, "people", cols, 3U, 32U), TABLE_OK);
    CHECK_INT(table.column_count, 3);
    CHECK_INT(table.row_capacity, 32);
    CHECK_INT(table.row_count, 0);
    CHECK_INT(table_count_live(&table), 0);
    CHECK_INT(table_find_eq(&table, 0U, make_int(1), out, 4U), 0);
    CHECK_INT(table_find_eq(&table, 1U, make_string("alice"), out, 4U), 0);
    CHECK_STATUS(table_sum_live(&table, 2U, &sum), TABLE_OK);
    CHECK_INT(sum, 0);
    CHECK_INT(table_column_index(&table, "NAME"), 1);

    table_destroy(&table);
}

static void test_insert_and_sorted_indexes_mixed_types(void) {
    Table table;
    ColumnDef cols[] = {
        {"id", COL_TYPE_INT},
        {"name", COL_TYPE_STRING},
        {"score", COL_TYPE_INT}
    };
    ValueRef row0[] = {make_int(1), make_string("mango"), make_int(50)};
    ValueRef row1[] = {make_int(3), make_string("apple"), make_int(70)};
    ValueRef row2[] = {make_int(2), make_string("banana"), make_int(60)};
    RowID rowid = 999U;

    table_init_empty(&table);
    CHECK_STATUS(table_create(&table, "fruit_scores", cols, 3U, 16U), TABLE_OK);
    CHECK_STATUS(table_insert(&table, row0, &rowid), TABLE_OK);
    CHECK_INT(rowid, 0);
    CHECK_STATUS(table_insert(&table, row1, &rowid), TABLE_OK);
    CHECK_INT(rowid, 1);
    CHECK_STATUS(table_insert(&table, row2, &rowid), TABLE_OK);
    CHECK_INT(rowid, 2);

    assert_sorted_indexes(&table);
    assert_live_row_coverage(&table);

    CHECK_INT(table.indexes[0][0].as.int_value, 1);
    CHECK_INT(table.indexes[0][0].rowid, 0);
    CHECK_INT(table.indexes[0][1].as.int_value, 2);
    CHECK_INT(table.indexes[0][1].rowid, 2);
    CHECK_INT(table.indexes[0][2].as.int_value, 3);
    CHECK_INT(table.indexes[0][2].rowid, 1);

    CHECK_STR(table.indexes[1][0].as.string_value, "apple");
    CHECK_INT(table.indexes[1][0].rowid, 1);
    CHECK_STR(table.indexes[1][1].as.string_value, "banana");
    CHECK_INT(table.indexes[1][1].rowid, 2);
    CHECK_STR(table.indexes[1][2].as.string_value, "mango");
    CHECK_INT(table.indexes[1][2].rowid, 0);

    CHECK_INT(table.indexes[2][0].as.int_value, 50);
    CHECK_INT(table.indexes[2][0].rowid, 0);
    CHECK_INT(table.indexes[2][1].as.int_value, 60);
    CHECK_INT(table.indexes[2][1].rowid, 2);
    CHECK_INT(table.indexes[2][2].as.int_value, 70);
    CHECK_INT(table.indexes[2][2].rowid, 1);

    table_destroy(&table);
}

static void test_eq_range_delete_and_sum(void) {
    Table table;
    ColumnDef cols[] = {
        {"id", COL_TYPE_INT},
        {"name", COL_TYPE_STRING},
        {"score", COL_TYPE_INT}
    };
    ValueRef rows[][3] = {
        {make_int(10), make_string("alice"), make_int(500)},
        {make_int(10), make_string("bob"), make_int(300)},
        {make_int(20), make_string("carol"), make_int(700)},
        {make_int(15), make_string("bob"), make_int(450)}
    };
    RowID found[8];
    long long sum = 0;
    size_t count = 0;
    unsigned int i = 0;

    table_init_empty(&table);
    CHECK_STATUS(table_create(&table, "scores", cols, 3U, 16U), TABLE_OK);
    for (i = 0; i < 4U; i++) {
        CHECK_STATUS(table_insert(&table, rows[i], NULL), TABLE_OK);
    }

    count = table_find_eq(&table, 0U, make_int(10), found, 8U);
    CHECK_INT(count, 2);
    CHECK_INT(found[0], 0);
    CHECK_INT(found[1], 1);

    count = table_find_eq(&table, 1U, make_string("bob"), found, 8U);
    CHECK_INT(count, 2);
    CHECK_INT(found[0], 1);
    CHECK_INT(found[1], 3);

    count = table_find_range(&table, 2U, make_int(400), make_int(700), found, 8U);
    CHECK_INT(count, 3);
    CHECK_INT(found[0], 3);
    CHECK_INT(found[1], 0);
    CHECK_INT(found[2], 2);

    CHECK_STATUS(table_sum_live(&table, 2U, &sum), TABLE_OK);
    CHECK_INT(sum, 1950);

    CHECK_STATUS(table_delete(&table, 3U), TABLE_OK);
    CHECK_INT(table_count_live(&table), 3);
    CHECK_STATUS(table_sum_live(&table, 2U, &sum), TABLE_OK);
    CHECK_INT(sum, 1500);

    count = table_find_eq(&table, 1U, make_string("bob"), found, 8U);
    CHECK_INT(count, 1);
    CHECK_INT(found[0], 1);

    CHECK_STATUS(table_delete(&table, 3U), TABLE_ERR_NOT_FOUND);
    CHECK_STATUS(table_delete(&table, 99U), TABLE_ERR_NOT_FOUND);

    table_destroy(&table);
}

static void test_sql_create_and_insert(void) {
    Table table;
    RowID rowid = 0;
    RowID found[4];

    table_init_empty(&table);
    CHECK_STATUS(
        sql_execute(&table, "CREATE TABLE people (id INTEGER, name TEXT, age INT);", 32U, NULL),
        TABLE_OK
    );
    CHECK_STR(table.name, "people");
    CHECK_INT(table.column_count, 3);

    CHECK_STATUS(
        sql_execute(&table, "INSERT INTO people VALUES (1, 'Ada', 35);", 0U, &rowid),
        TABLE_OK
    );
    CHECK_INT(rowid, 0);
    CHECK_STATUS(
        sql_execute(&table, "INSERT INTO people VALUES (2, 'O''Neil', 41);", 0U, &rowid),
        TABLE_OK
    );
    CHECK_INT(rowid, 1);

    CHECK_INT(table.row_count, 2);
    CHECK_INT(table_find_eq(&table, 1U, make_string("O'Neil"), found, 4U), 1);
    CHECK_INT(found[0], 1);

    table_destroy(&table);
}

static void test_sql_select_queries(void) {
    Table table;
    SqlSelectResult result;
    const CellValue *cell = NULL;

    table_init_empty(&table);
    sql_select_result_init(&result);

    CHECK_STATUS(
        sql_execute(
            &table,
            "CREATE TABLE people (id INTEGER, name TEXT, city TEXT, age INT);",
            32U,
            NULL
        ),
        TABLE_OK
    );
    CHECK_STATUS(sql_execute(&table, "INSERT INTO people VALUES (1, 'Alice', 'Paris', 30);", 0U, NULL), TABLE_OK);
    CHECK_STATUS(sql_execute(&table, "INSERT INTO people VALUES (2, 'Bob', 'London', 25);", 0U, NULL), TABLE_OK);
    CHECK_STATUS(sql_execute(&table, "INSERT INTO people VALUES (3, 'Carla', 'Paris', 40);", 0U, NULL), TABLE_OK);
    CHECK_STATUS(sql_execute(&table, "INSERT INTO people VALUES (4, 'Dylan', 'Rome', 31);", 0U, NULL), TABLE_OK);

    CHECK_STATUS(sql_select(&table, "SELECT * FROM people;", &result), TABLE_OK);
    CHECK_INT(result.selected_count, 4);
    CHECK_INT(result.row_count, 4);
    CHECK_INT(result.rowids[0], 0);
    CHECK_INT(result.rowids[3], 3);

    CHECK_STATUS(sql_select(&table, "SELECT name, age FROM people WHERE city = 'Paris';", &result), TABLE_OK);
    CHECK_INT(result.selected_count, 2);
    CHECK_INT(result.row_count, 2);
    CHECK_INT(result.selected_columns[0], 1);
    CHECK_INT(result.selected_columns[1], 3);
    CHECK_INT(result.rowids[0], 0);
    CHECK_INT(result.rowids[1], 2);
    cell = sql_select_result_cell(&result, 1U, 0U);
    CHECK(cell != NULL);
    CHECK_STR(cell->as.string_value, "Carla");
    cell = sql_select_result_cell(&result, 1U, 1U);
    CHECK(cell != NULL);
    CHECK_INT(cell->as.int_value, 40);

    CHECK_STATUS(
        sql_select(
            &table,
            "SELECT id, name FROM people WHERE age >= 30 AND city = 'Paris';",
            &result
        ),
        TABLE_OK
    );
    CHECK_INT(result.selected_count, 2);
    CHECK_INT(result.row_count, 2);
    CHECK_INT(result.rowids[0], 0);
    CHECK_INT(result.rowids[1], 2);
    cell = sql_select_result_cell(&result, 0U, 0U);
    CHECK(cell != NULL);
    CHECK_INT(cell->as.int_value, 1);
    cell = sql_select_result_cell(&result, 0U, 1U);
    CHECK(cell != NULL);
    CHECK_STR(cell->as.string_value, "Alice");

    CHECK_STATUS(
        sql_select(
            &table,
            "SELECT name FROM people WHERE age > 30 AND city = 'Rome';",
            &result
        ),
        TABLE_OK
    );
    CHECK_INT(result.selected_count, 1);
    CHECK_INT(result.row_count, 1);
    CHECK_INT(result.rowids[0], 3);
    cell = sql_select_result_cell(&result, 0U, 0U);
    CHECK(cell != NULL);
    CHECK_STR(cell->as.string_value, "Dylan");

    sql_select_result_destroy(&result);
    table_destroy(&table);
}

static void test_csv_import_with_header(void) {
    Table table;
    ColumnDef cols[] = {
        {"id", COL_TYPE_INT},
        {"name", COL_TYPE_STRING},
        {"city", COL_TYPE_STRING},
        {"age", COL_TYPE_INT}
    };
    char path_template[] = "/tmp/balarama_csv_XXXXXX";
    int fd = -1;
    FILE *file = NULL;
    size_t inserted = 0;
    RowID found[4];

    table_init_empty(&table);
    CHECK_STATUS(table_create(&table, "people", cols, 4U, 16U), TABLE_OK);

    fd = mkstemp(path_template);
    CHECK(fd >= 0);
    file = fdopen(fd, "w");
    CHECK(file != NULL);
    fprintf(file, "id,name,city,age\n");
    fprintf(file, "1,Alice,Paris,30\n");
    fprintf(file, "2,Bob,London,25\n");
    fprintf(file, "3,\"D\"\"Angelo\",Rome,38\n");
    fclose(file);

    CHECK_STATUS(table_import_csv(&table, path_template, CSV_WITH_HEADER, &inserted), TABLE_OK);
    CHECK_INT(inserted, 3);
    CHECK_INT(table.row_count, 3);
    CHECK_INT(table_find_eq(&table, 1U, make_string("D\"Angelo"), found, 4U), 1);
    CHECK_INT(found[0], 2);
    assert_sorted_indexes(&table);

    unlink(path_template);
    table_destroy(&table);
}

static void test_append_build_indexes_and_query(void) {
    Table table;
    ColumnDef cols[] = {
        {"language", COL_TYPE_STRING},
        {"repo", COL_TYPE_STRING},
        {"split", COL_TYPE_STRING},
        {"path", COL_TYPE_STRING},
        {"func_name", COL_TYPE_STRING},
        {"code_len_chars", COL_TYPE_INT},
        {"doc_len_chars", COL_TYPE_INT},
        {"code_line_count", COL_TYPE_INT},
        {"has_docstring", COL_TYPE_INT}
    };
    ValueRef rows[][9] = {
        {
            make_string("python"),
            make_string("repo_b"),
            make_string("train"),
            make_string("pkg/b.py"),
            make_string("beta"),
            make_int(220),
            make_int(68),
            make_int(18),
            make_int(1)
        },
        {
            make_string("go"),
            make_string("repo_a"),
            make_string("test"),
            make_string("pkg/a_test.go"),
            make_string("alpha"),
            make_int(140),
            make_int(32),
            make_int(12),
            make_int(1)
        },
        {
            make_string("python"),
            make_string("repo_a"),
            make_string("test"),
            make_string("pkg/a.py"),
            make_string("gamma"),
            make_int(95),
            make_int(0),
            make_int(7),
            make_int(0)
        }
    };
    RowID found[8];
    size_t count = 0;
    unsigned int i = 0;

    table_init_empty(&table);
    CHECK_STATUS(table_create(&table, "code_corpus", cols, 9U, 16U), TABLE_OK);
    for (i = 0; i < 3U; i++) {
        CHECK_STATUS(table_append(&table, rows[i], NULL), TABLE_OK);
    }

    CHECK_INT(table_indexes_ready(&table), 0);
    CHECK_INT(table_find_eq(&table, 0U, make_string("python"), found, 8U), 0);
    CHECK_STATUS(table_build_indexes(&table), TABLE_OK);
    CHECK_INT(table_indexes_ready(&table), 1);

    count = table_find_eq(&table, 0U, make_string("python"), found, 8U);
    CHECK_INT(count, 2);
    count = table_find_range(&table, 5U, make_int(90), make_int(150), found, 8U);
    CHECK_INT(count, 2);
    CHECK_INT(found[0], 2);
    CHECK_INT(found[1], 1);
    assert_sorted_indexes(&table);

    table_destroy(&table);
}

static void test_native_filter_and_sum_filtered(void) {
    Table table;
    ColumnDef cols[] = {
        {"language", COL_TYPE_STRING},
        {"repo", COL_TYPE_STRING},
        {"split", COL_TYPE_STRING},
        {"code_len_chars", COL_TYPE_INT},
        {"doc_len_chars", COL_TYPE_INT}
    };
    ValueRef rows[][5] = {
        {make_string("python"), make_string("repo_a"), make_string("train"), make_int(120), make_int(30)},
        {make_string("python"), make_string("repo_a"), make_string("train"), make_int(140), make_int(60)},
        {make_string("python"), make_string("repo_b"), make_string("test"), make_int(90), make_int(5)},
        {make_string("go"), make_string("repo_a"), make_string("train"), make_int(200), make_int(40)}
    };
    TablePredicate predicates[] = {
        make_predicate(0U, TABLE_FILTER_EQ, make_string("python")),
        make_predicate(4U, TABLE_FILTER_GE, make_int(20))
    };
    TablePredicate python_only[] = {
        make_predicate(0U, TABLE_FILTER_EQ, make_string("python"))
    };
    RowID found[4];
    size_t count = 0;
    long long sum = 0;
    TableValueCounts value_counts;
    unsigned int i = 0;

    table_init_empty(&table);
    table_value_counts_init(&value_counts);
    CHECK_STATUS(table_create(&table, "code_corpus", cols, 5U, 16U), TABLE_OK);
    for (i = 0; i < 4U; i++) {
        CHECK_STATUS(table_append(&table, rows[i], NULL), TABLE_OK);
    }
    CHECK_STATUS(table_build_indexes(&table), TABLE_OK);

    count = table_filter(&table, predicates, 2U, found, 4U, 0U);
    CHECK_INT(count, 2);
    CHECK_INT(found[0], 0);
    CHECK_INT(found[1], 1);

    count = table_filter(&table, predicates, 2U, found, 1U, 1U);
    CHECK_INT(count, 1);
    CHECK_INT(found[0], 0);

    CHECK_STATUS(table_sum_filtered(&table, 3U, predicates, 2U, &sum), TABLE_OK);
    CHECK_INT(sum, 260);

    CHECK_STATUS(table_value_counts(&table, 1U, python_only, 1U, 2U, &value_counts), TABLE_OK);
    CHECK_INT(value_counts.entry_count, 2);
    CHECK_STR(value_counts.entries[0].as.string_value, "repo_a");
    CHECK_INT(value_counts.entries[0].count, 2);
    CHECK_STR(value_counts.entries[1].as.string_value, "repo_b");
    CHECK_INT(value_counts.entries[1].count, 1);
    table_value_counts_destroy(&value_counts);

    CHECK_STATUS(table_value_counts(&table, 1U, predicates, 2U, 2U, &value_counts), TABLE_OK);
    CHECK_INT(value_counts.entry_count, 1);
    CHECK_STR(value_counts.entries[0].as.string_value, "repo_a");
    CHECK_INT(value_counts.entries[0].count, 2);
    table_value_counts_destroy(&value_counts);

    table_destroy(&table);
}

static void test_bulk_load_and_native_projection(void) {
    Table table;
    ColumnDef cols[] = {
        {"language", COL_TYPE_STRING},
        {"repo", COL_TYPE_STRING},
        {"doc_len_chars", COL_TYPE_INT},
        {"has_docstring", COL_TYPE_INT}
    };
    ValueRef rows[][4] = {
        {make_string("python"), make_string("repo_b"), make_int(72), make_int(1)},
        {make_string("go"), make_string("repo_a"), make_int(18), make_int(1)},
        {make_string("python"), make_string("repo_a"), make_int(0), make_int(0)}
    };
    TablePredicate predicates[] = {
        make_predicate(0U, TABLE_FILTER_EQ, make_string("python"))
    };
    TableProjection projection;
    unsigned int columns[] = {1U, 2U};
    size_t loaded = 0U;

    table_init_empty(&table);
    table_projection_init(&projection);
    CHECK_STATUS(table_create(&table, "mini_corpus", cols, 4U, 8U), TABLE_OK);
    CHECK_STATUS(table_load_rows(&table, &rows[0][0], 3U, &loaded), TABLE_OK);
    CHECK_INT(loaded, 3);
    CHECK_INT(table_indexes_ready(&table), 1);

    CHECK_STATUS(table_project(&table, columns, 2U, predicates, 1U, 10U, &projection), TABLE_OK);
    CHECK_INT(projection.row_count, 2);
    CHECK_INT(projection.column_count, 2);
    CHECK_INT(projection.rowids[0], 0);
    CHECK_INT(projection.rowids[1], 2);
    CHECK_STR(projection.cells[0].as.string_value, "repo_b");
    CHECK_INT(projection.cells[1].as.int_value, 72);
    CHECK_STR(projection.cells[2].as.string_value, "repo_a");
    CHECK_INT(projection.cells[3].as.int_value, 0);

    table_projection_destroy(&projection);
    table_destroy(&table);
}

static void test_max_column_schema_and_types(void) {
    Table table;
    ColumnDef cols[] = {
        {"c1", COL_TYPE_INT},
        {"c2", COL_TYPE_STRING},
        {"c3", COL_TYPE_INT},
        {"c4", COL_TYPE_STRING},
        {"c5", COL_TYPE_INT},
        {"c6", COL_TYPE_STRING},
        {"c7", COL_TYPE_INT},
        {"c8", COL_TYPE_STRING},
        {"c9", COL_TYPE_INT},
        {"c10", COL_TYPE_STRING},
        {"c11", COL_TYPE_INT}
    };
    ValueRef values[] = {
        make_int(1),
        make_string("two"),
        make_int(3),
        make_string("four"),
        make_int(5),
        make_string("six"),
        make_int(7),
        make_string("eight"),
        make_int(9),
        make_string("ten"),
        make_int(11)
    };
    const RowSlot *row = NULL;

    table_init_empty(&table);
    CHECK_STATUS(table_create(&table, "wide_table", cols, 11U, 8U), TABLE_OK);
    CHECK_STATUS(table_insert(&table, values, NULL), TABLE_OK);
    row = table_get_row(&table, 0U);
    CHECK(row != NULL);
    CHECK_INT(row->values[0].as.int_value, 1);
    CHECK_STR(row->values[1].as.string_value, "two");
    CHECK_INT(row->values[6].as.int_value, 7);
    CHECK_STR(row->values[7].as.string_value, "eight");
    CHECK_INT(row->values[10].as.int_value, 11);
    table_destroy(&table);
}

static void test_capacity_100k(void) {
    Table table;
    ColumnDef cols[] = {
        {"value", COL_TYPE_INT}
    };
    ValueRef value[] = {
        make_int(0)
    };
    long long sum = 0;
    RowID found[2];
    size_t i = 0;

    table_init_empty(&table);
    CHECK_STATUS(table_create(&table, "big_table", cols, 1U, 100000U), TABLE_OK);

    for (i = 0; i < 100000U; i++) {
        value[0].as.int_value = (int) i;
        CHECK_STATUS(table_insert(&table, value, NULL), TABLE_OK);
    }

    CHECK_INT(table.row_count, 100000);
    value[0].as.int_value = 100000;
    CHECK_STATUS(table_insert(&table, value, NULL), TABLE_ERR_CAPACITY);
    CHECK_INT(table_find_eq(&table, 0U, make_int(99999), found, 2U), 1);
    CHECK_INT(found[0], 99999);
    CHECK_STATUS(table_sum_live(&table, 0U, &sum), TABLE_OK);
    CHECK_INT(sum, 4999950000LL);

    table_destroy(&table);
}

static void run_test(const char *name, TestFn fn) {
    int before = g_failures;
    printf("RUN  %s\n", name);
    fn();
    if (g_failures == before) {
        printf("PASS %s\n", name);
    } else {
        printf("FAIL %s\n", name);
    }
}

int main(void) {
    run_test("create_schema_and_empty_queries", test_create_schema_and_empty_queries);
    run_test("insert_and_sorted_indexes_mixed_types", test_insert_and_sorted_indexes_mixed_types);
    run_test("eq_range_delete_and_sum", test_eq_range_delete_and_sum);
    run_test("sql_create_and_insert", test_sql_create_and_insert);
    run_test("sql_select_queries", test_sql_select_queries);
    run_test("csv_import_with_header", test_csv_import_with_header);
    run_test("append_build_indexes_and_query", test_append_build_indexes_and_query);
    run_test("native_filter_and_sum_filtered", test_native_filter_and_sum_filtered);
    run_test("bulk_load_and_native_projection", test_bulk_load_and_native_projection);
    run_test("max_column_schema_and_types", test_max_column_schema_and_types);
    run_test("capacity_100k", test_capacity_100k);

    if (g_failures != 0) {
        printf("TOTAL FAILURES: %d\n", g_failures);
        return 1;
    }

    printf("ALL TESTS PASSED\n");
    return 0;
}
