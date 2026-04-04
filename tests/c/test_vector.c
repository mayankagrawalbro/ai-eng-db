#include "balarama/vector.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*TestFn)(void);

static int g_failures = 0;

#define CHECK(cond) check_true((cond), #cond, __FILE__, __LINE__)
#define CHECK_STATUS(actual, expected) check_status((actual), (expected), #actual, __FILE__, __LINE__)
#define CHECK_SIZE(actual, expected) check_size((actual), (expected), #actual, __FILE__, __LINE__)
#define CHECK_STR(actual, expected) check_string((actual), (expected), #actual, __FILE__, __LINE__)
#define CHECK_FLOAT(actual, expected, epsilon) check_float((actual), (expected), (epsilon), #actual, __FILE__, __LINE__)

static void fail_now(const char *file, int line, const char *message) {
    fprintf(stderr, "FAIL %s:%d: %s\n", file, line, message);
    g_failures++;
}

static void check_true(int cond, const char *expr, const char *file, int line) {
    if (!cond) {
        fail_now(file, line, expr);
    }
}

static void check_status(
    VectorStatus actual,
    VectorStatus expected,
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
            vector_status_str(expected),
            vector_status_str(actual)
        );
        fail_now(file, line, message);
    }
}

static void check_size(size_t actual, size_t expected, const char *expr, const char *file, int line) {
    if (actual != expected) {
        char message[256];
        snprintf(message, sizeof(message), "%s expected=%zu actual=%zu", expr, expected, actual);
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

static void check_float(
    float actual,
    float expected,
    float epsilon,
    const char *expr,
    const char *file,
    int line
) {
    if (fabsf(actual - expected) > epsilon) {
        char message[256];
        snprintf(message, sizeof(message), "%s expected=%f actual=%f", expr, expected, actual);
        fail_now(file, line, message);
    }
}

static VectorValueRef make_string_field(const char *value) {
    VectorValueRef ref;
    ref.type = VECTOR_FIELD_STRING;
    ref.as.string_value = value;
    return ref;
}

static VectorValueRef make_int64_field(long long value) {
    VectorValueRef ref;
    ref.type = VECTOR_FIELD_INT64;
    ref.as.int64_value = value;
    return ref;
}

static VectorValueRef make_float64_field(double value) {
    VectorValueRef ref;
    ref.type = VECTOR_FIELD_FLOAT64;
    ref.as.float64_value = value;
    return ref;
}

static VectorValueRef make_bool_field(int value) {
    VectorValueRef ref;
    ref.type = VECTOR_FIELD_BOOL;
    ref.as.bool_value = value ? 1 : 0;
    return ref;
}

static VectorCollection make_collection(void) {
    VectorCollection collection;
    VectorFieldDef fields[] = {
        {"product", VECTOR_FIELD_STRING},
        {"updated_at", VECTOR_FIELD_INT64},
        {"priority", VECTOR_FIELD_FLOAT64},
        {"featured", VECTOR_FIELD_BOOL},
    };

    vector_collection_init_empty(&collection);
    CHECK_STATUS(
        vector_collection_create(
            &collection,
            "docs",
            3U,
            VECTOR_METRIC_COSINE,
            fields,
            4U,
            4U
        ),
        VECTOR_OK
    );
    return collection;
}

static void test_metric_primitives(void) {
    const float lhs[] = {1.0f, 2.0f, 3.0f};
    const float rhs[] = {4.0f, 5.0f, 6.0f};
    const float orth_a[] = {1.0f, 0.0f};
    const float orth_b[] = {0.0f, 1.0f};
    const float same_a[] = {3.0f, 0.0f};
    const float same_b[] = {9.0f, 0.0f};
    float score = 0.0f;

    CHECK_FLOAT(vector_dot_product(lhs, rhs, 3U), 32.0f, 0.0001f);
    CHECK_FLOAT(vector_l2_squared(lhs, lhs, 3U), 0.0f, 0.0001f);

    CHECK_STATUS(vector_cosine_similarity(orth_a, orth_b, 2U, &score), VECTOR_OK);
    CHECK_FLOAT(score, 0.0f, 0.0001f);

    CHECK_STATUS(vector_cosine_similarity(same_a, same_b, 2U, &score), VECTOR_OK);
    CHECK_FLOAT(score, 1.0f, 0.0001f);
}

static void test_create_upsert_get_and_delete(void) {
    VectorCollection collection = make_collection();
    float vec_a[] = {1.0f, 0.0f, 0.0f};
    float vec_b[] = {0.0f, 1.0f, 0.0f};
    VectorValueRef fields_a[] = {
        make_string_field("sdk"),
        make_int64_field(20260403),
        make_float64_field(0.95),
        make_bool_field(1),
    };
    VectorValueRef fields_b[] = {
        make_string_field("docs"),
        make_int64_field(20240101),
        make_float64_field(0.20),
        make_bool_field(0),
    };
    const VectorRecordSlot *record = NULL;

    CHECK_STATUS(vector_collection_upsert(&collection, "doc_a", vec_a, 3U, fields_a, "Payload A", NULL), VECTOR_OK);
    CHECK_STATUS(vector_collection_upsert(&collection, "doc_b", vec_b, 3U, fields_b, "Payload B", NULL), VECTOR_OK);
    CHECK_SIZE(vector_collection_count_live(&collection), 2U);

    record = vector_collection_get(&collection, "doc_a");
    CHECK(record != NULL);
    CHECK_STR(record->id, "doc_a");
    CHECK_FLOAT(record->vector[0], 1.0f, 0.0001f);
    CHECK_STR(record->fields[0].as.string_value, "sdk");
    CHECK((long long) record->fields[1].as.int64_value == 20260403LL);
    CHECK(record->fields[3].as.bool_value == 1);
    CHECK_STR(record->payload, "Payload A");

    CHECK_STATUS(vector_collection_delete(&collection, "doc_b"), VECTOR_OK);
    CHECK_SIZE(vector_collection_count_live(&collection), 1U);
    CHECK(vector_collection_get(&collection, "doc_b") == NULL);

    vector_collection_destroy(&collection);
}

static void test_upsert_replaces_existing_record(void) {
    VectorCollection collection = make_collection();
    float vec_a[] = {1.0f, 0.0f, 0.0f};
    float vec_b[] = {0.0f, 1.0f, 0.0f};
    VectorValueRef fields_a[] = {
        make_string_field("sdk"),
        make_int64_field(20260403),
        make_float64_field(0.95),
        make_bool_field(1),
    };
    VectorValueRef fields_b[] = {
        make_string_field("sdk"),
        make_int64_field(20270101),
        make_float64_field(0.25),
        make_bool_field(0),
    };
    const VectorRecordSlot *record = NULL;

    CHECK_STATUS(vector_collection_upsert(&collection, "doc_a", vec_a, 3U, fields_a, "Payload A", NULL), VECTOR_OK);
    CHECK_STATUS(vector_collection_upsert(&collection, "doc_a", vec_b, 3U, fields_b, "Payload B", NULL), VECTOR_OK);
    CHECK_SIZE(vector_collection_count_live(&collection), 1U);

    record = vector_collection_get(&collection, "doc_a");
    CHECK(record != NULL);
    CHECK_FLOAT(record->vector[1], 1.0f, 0.0001f);
    CHECK((long long) record->fields[1].as.int64_value == 20270101LL);
    CHECK_FLOAT((float) record->fields[2].as.float64_value, 0.25f, 0.0001f);
    CHECK(record->fields[3].as.bool_value == 0);
    CHECK_STR(record->payload, "Payload B");

    vector_collection_destroy(&collection);
}

static void test_search_returns_best_hits_without_filters(void) {
    VectorCollection collection = make_collection();
    VectorSearchResult result;
    float query[] = {1.0f, 0.0f, 0.0f};
    float vec_a[] = {1.0f, 0.0f, 0.0f};
    float vec_b[] = {0.8f, 0.2f, 0.0f};
    float vec_c[] = {0.0f, 1.0f, 0.0f};
    VectorValueRef fields[] = {
        make_string_field("sdk"),
        make_int64_field(20260403),
        make_float64_field(1.0),
        make_bool_field(1),
    };

    vector_search_result_init(&result);
    CHECK_STATUS(vector_collection_upsert(&collection, "doc_a", vec_a, 3U, fields, "Payload A", NULL), VECTOR_OK);
    CHECK_STATUS(vector_collection_upsert(&collection, "doc_b", vec_b, 3U, fields, "Payload B", NULL), VECTOR_OK);
    CHECK_STATUS(vector_collection_upsert(&collection, "doc_c", vec_c, 3U, fields, "Payload C", NULL), VECTOR_OK);

    CHECK_STATUS(vector_collection_search(&collection, query, 3U, NULL, 0U, 2U, &result), VECTOR_OK);
    CHECK_SIZE(result.hit_count, 2U);
    CHECK_STR(result.hits[0].id, "doc_a");
    CHECK_STR(result.hits[1].id, "doc_b");
    CHECK(result.hits[0].score >= result.hits[1].score);

    vector_search_result_destroy(&result);
    vector_collection_destroy(&collection);
}

static void test_search_respects_filters(void) {
    VectorCollection collection = make_collection();
    VectorSearchResult result;
    float query[] = {1.0f, 0.0f, 0.0f};
    float vec_a[] = {1.0f, 0.0f, 0.0f};
    float vec_b[] = {1.0f, 0.0f, 0.0f};
    float vec_c[] = {1.0f, 0.0f, 0.0f};
    VectorValueRef fields_a[] = {
        make_string_field("sdk"),
        make_int64_field(20260403),
        make_float64_field(0.95),
        make_bool_field(1),
    };
    VectorValueRef fields_b[] = {
        make_string_field("sdk"),
        make_int64_field(20240101),
        make_float64_field(0.10),
        make_bool_field(0),
    };
    VectorValueRef fields_c[] = {
        make_string_field("docs"),
        make_int64_field(20270101),
        make_float64_field(0.80),
        make_bool_field(1),
    };
    VectorFilterClause filters[3];
    int product_index = 0;
    int updated_at_index = 0;
    int featured_index = 0;

    vector_search_result_init(&result);
    CHECK_STATUS(vector_collection_upsert(&collection, "doc_a", vec_a, 3U, fields_a, "Payload A", NULL), VECTOR_OK);
    CHECK_STATUS(vector_collection_upsert(&collection, "doc_b", vec_b, 3U, fields_b, "Payload B", NULL), VECTOR_OK);
    CHECK_STATUS(vector_collection_upsert(&collection, "doc_c", vec_c, 3U, fields_c, "Payload C", NULL), VECTOR_OK);

    product_index = vector_field_index(&collection, "product");
    updated_at_index = vector_field_index(&collection, "updated_at");
    featured_index = vector_field_index(&collection, "featured");
    CHECK(product_index >= 0);
    CHECK(updated_at_index >= 0);
    CHECK(featured_index >= 0);

    filters[0].field_index = (unsigned int) product_index;
    filters[0].op = VECTOR_FILTER_EQ;
    filters[0].value = make_string_field("sdk");

    filters[1].field_index = (unsigned int) updated_at_index;
    filters[1].op = VECTOR_FILTER_GE;
    filters[1].value = make_int64_field(20250000);

    filters[2].field_index = (unsigned int) featured_index;
    filters[2].op = VECTOR_FILTER_EQ;
    filters[2].value = make_bool_field(1);

    CHECK_STATUS(vector_collection_search(&collection, query, 3U, filters, 3U, 5U, &result), VECTOR_OK);
    CHECK_SIZE(result.hit_count, 1U);
    CHECK_STR(result.hits[0].id, "doc_a");

    vector_search_result_destroy(&result);
    vector_collection_destroy(&collection);
}

static void run_test(const char *name, TestFn fn) {
    int before = g_failures;

    printf("RUN  %s\n", name);
    fn();
    if (g_failures == before) {
        printf("PASS %s\n", name);
    }
}

int main(void) {
    run_test("metric_primitives", test_metric_primitives);
    run_test("create_upsert_get_and_delete", test_create_upsert_get_and_delete);
    run_test("upsert_replaces_existing_record", test_upsert_replaces_existing_record);
    run_test("search_returns_best_hits_without_filters", test_search_returns_best_hits_without_filters);
    run_test("search_respects_filters", test_search_respects_filters);

    if (g_failures != 0) {
        fprintf(stderr, "TESTS FAILED failures=%d\n", g_failures);
        return 1;
    }

    printf("ALL TESTS PASSED\n");
    return 0;
}
