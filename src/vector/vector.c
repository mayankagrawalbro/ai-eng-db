#include "balarama/vector.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static size_t bounded_strnlen(const char *text, size_t max_len) {
    size_t len = 0;

    if (text == NULL) {
        return 0U;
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

static int vector_metric_prefers_lower(VectorMetric metric) {
    return metric == VECTOR_METRIC_L2;
}

static int vector_score_is_better(VectorMetric metric, float lhs, float rhs) {
    if (vector_metric_prefers_lower(metric)) {
        return lhs < rhs;
    }
    return lhs > rhs;
}

static int vector_hit_better(VectorMetric metric, VectorSearchHit lhs, VectorSearchHit rhs) {
    if (vector_score_is_better(metric, lhs.score, rhs.score)) {
        return 1;
    }
    if (vector_score_is_better(metric, rhs.score, lhs.score)) {
        return 0;
    }
    if (lhs.id == NULL && rhs.id == NULL) {
        return lhs.row_index < rhs.row_index;
    }
    if (lhs.id == NULL) {
        return 0;
    }
    if (rhs.id == NULL) {
        return 1;
    }
    return strcmp(lhs.id, rhs.id) < 0;
}

static void vector_insert_hit(
    VectorMetric metric,
    VectorSearchHit hit,
    VectorSearchHit *hits,
    size_t *count,
    size_t cap
) {
    size_t i = 0;

    if (cap == 0U) {
        return;
    }

    if (*count < cap) {
        hits[*count] = hit;
        (*count)++;
        i = *count - 1U;
    } else {
        if (!vector_hit_better(metric, hit, hits[*count - 1U])) {
            return;
        }
        hits[*count - 1U] = hit;
        i = *count - 1U;
    }

    while (i > 0U && vector_hit_better(metric, hits[i], hits[i - 1U])) {
        VectorSearchHit tmp = hits[i - 1U];
        hits[i - 1U] = hits[i];
        hits[i] = tmp;
        i--;
    }
}

static float vector_norm_squared(const float *values, size_t dimension) {
    size_t i = 0;
    float sum = 0.0f;

    for (i = 0; i < dimension; i++) {
        sum += values[i] * values[i];
    }
    return sum;
}

float vector_dot_product(const float *lhs, const float *rhs, size_t dimension) {
    size_t i = 0;
    float sum = 0.0f;

    for (i = 0; i < dimension; i++) {
        sum += lhs[i] * rhs[i];
    }

    return sum;
}

float vector_l2_squared(const float *lhs, const float *rhs, size_t dimension) {
    size_t i = 0;
    float sum = 0.0f;

    for (i = 0; i < dimension; i++) {
        float delta = lhs[i] - rhs[i];
        sum += delta * delta;
    }

    return sum;
}

VectorStatus vector_cosine_similarity(
    const float *lhs,
    const float *rhs,
    size_t dimension,
    float *out_score
) {
    float lhs_norm_sq = 0.0f;
    float rhs_norm_sq = 0.0f;
    float dot = 0.0f;

    if (lhs == NULL || rhs == NULL || out_score == NULL || dimension == 0U) {
        return VECTOR_ERR_ARGUMENT;
    }

    dot = vector_dot_product(lhs, rhs, dimension);
    lhs_norm_sq = vector_norm_squared(lhs, dimension);
    rhs_norm_sq = vector_norm_squared(rhs, dimension);
    if (lhs_norm_sq <= 0.0f || rhs_norm_sq <= 0.0f) {
        return VECTOR_ERR_ARGUMENT;
    }

    *out_score = dot / (sqrtf(lhs_norm_sq) * sqrtf(rhs_norm_sq));
    return VECTOR_OK;
}

VectorStatus vector_metric_score(
    VectorMetric metric,
    const float *lhs,
    const float *rhs,
    size_t dimension,
    float *out_score
) {
    if (lhs == NULL || rhs == NULL || out_score == NULL || dimension == 0U) {
        return VECTOR_ERR_ARGUMENT;
    }

    switch (metric) {
    case VECTOR_METRIC_COSINE:
        return vector_cosine_similarity(lhs, rhs, dimension, out_score);
    case VECTOR_METRIC_DOT:
        *out_score = vector_dot_product(lhs, rhs, dimension);
        return VECTOR_OK;
    case VECTOR_METRIC_L2:
        *out_score = vector_l2_squared(lhs, rhs, dimension);
        return VECTOR_OK;
    default:
        return VECTOR_ERR_ARGUMENT;
    }
}

static void free_cell_value(VectorCellValue *cell) {
    if (cell == NULL) {
        return;
    }
    if (cell->type == VECTOR_FIELD_STRING) {
        free(cell->as.string_value);
        cell->as.string_value = NULL;
    }
}

static void clear_record(VectorCollection *collection, size_t row_index) {
    VectorRecordSlot *record = NULL;
    unsigned int i = 0;

    record = &collection->records[row_index];
    free(record->id);
    record->id = NULL;
    free(record->vector);
    record->vector = NULL;
    for (i = 0; i < collection->field_count; i++) {
        free_cell_value(&record->fields[i]);
    }
    free(record->payload);
    record->payload = NULL;
    record->alive = 0U;
}

static VectorStatus copy_vector_data(float **out_vector, const float *values, size_t dimension) {
    float *copy = NULL;

    if (out_vector == NULL || values == NULL || dimension == 0U) {
        return VECTOR_ERR_ARGUMENT;
    }

    copy = (float *) malloc(sizeof(float) * dimension);
    if (copy == NULL) {
        return VECTOR_ERR_ALLOC;
    }
    memcpy(copy, values, sizeof(float) * dimension);
    *out_vector = copy;
    return VECTOR_OK;
}

static VectorStatus init_cell_value(VectorCellValue *out_cell, VectorValueRef value) {
    char *string_copy = NULL;

    if (out_cell == NULL) {
        return VECTOR_ERR_ARGUMENT;
    }

    out_cell->type = value.type;
    if (value.type == VECTOR_FIELD_STRING) {
        if (value.as.string_value == NULL) {
            return VECTOR_ERR_ARGUMENT;
        }
        string_copy = dup_string(value.as.string_value);
        if (string_copy == NULL) {
            return VECTOR_ERR_ALLOC;
        }
        out_cell->as.string_value = string_copy;
        return VECTOR_OK;
    }
    if (value.type == VECTOR_FIELD_INT64) {
        out_cell->as.int64_value = value.as.int64_value;
        return VECTOR_OK;
    }
    if (value.type == VECTOR_FIELD_FLOAT64) {
        out_cell->as.float64_value = value.as.float64_value;
        return VECTOR_OK;
    }
    if (value.type == VECTOR_FIELD_BOOL) {
        out_cell->as.bool_value = value.as.bool_value ? 1 : 0;
        return VECTOR_OK;
    }
    return VECTOR_ERR_TYPE;
}

static VectorStatus validate_fields(const VectorCollection *collection, const VectorValueRef *fields) {
    unsigned int i = 0;

    if (collection == NULL) {
        return VECTOR_ERR_ARGUMENT;
    }
    if (collection->field_count == 0U) {
        return VECTOR_OK;
    }
    if (fields == NULL) {
        return VECTOR_ERR_ARGUMENT;
    }

    for (i = 0; i < collection->field_count; i++) {
        if (fields[i].type != collection->fields[i].type) {
            return VECTOR_ERR_TYPE;
        }
        if (fields[i].type == VECTOR_FIELD_STRING && fields[i].as.string_value == NULL) {
            return VECTOR_ERR_ARGUMENT;
        }
    }
    return VECTOR_OK;
}

static int value_matches_type(const VectorCellValue *cell, VectorValueRef value) {
    return cell != NULL && cell->type == value.type;
}

static int compare_value_ref_to_cell(const VectorCellValue *cell, VectorValueRef value) {
    if (!value_matches_type(cell, value)) {
        return 0;
    }

    if (cell->type == VECTOR_FIELD_STRING) {
        return strcmp(cell->as.string_value, value.as.string_value);
    }
    if (cell->type == VECTOR_FIELD_INT64) {
        if (cell->as.int64_value < value.as.int64_value) {
            return -1;
        }
        if (cell->as.int64_value > value.as.int64_value) {
            return 1;
        }
        return 0;
    }
    if (cell->type == VECTOR_FIELD_FLOAT64) {
        if (cell->as.float64_value < value.as.float64_value) {
            return -1;
        }
        if (cell->as.float64_value > value.as.float64_value) {
            return 1;
        }
        return 0;
    }

    if (cell->as.bool_value < (value.as.bool_value ? 1 : 0)) {
        return -1;
    }
    if (cell->as.bool_value > (value.as.bool_value ? 1 : 0)) {
        return 1;
    }
    return 0;
}

static int compare_matches_filter(int cmp, VectorFilterOp op) {
    if (op == VECTOR_FILTER_EQ) {
        return cmp == 0;
    }
    if (op == VECTOR_FILTER_LT) {
        return cmp < 0;
    }
    if (op == VECTOR_FILTER_LE) {
        return cmp <= 0;
    }
    if (op == VECTOR_FILTER_GT) {
        return cmp > 0;
    }
    if (op == VECTOR_FILTER_GE) {
        return cmp >= 0;
    }
    return 0;
}

static int filter_is_valid_for_type(VectorFieldType type, VectorFilterOp op) {
    if (op == VECTOR_FILTER_EQ) {
        return 1;
    }
    return type == VECTOR_FIELD_INT64 || type == VECTOR_FIELD_FLOAT64;
}

static int record_matches_filters(
    const VectorCollection *collection,
    const VectorRecordSlot *record,
    const VectorFilterClause *filters,
    size_t filter_count
) {
    size_t i = 0;

    if (filter_count == 0U) {
        return 1;
    }
    if (collection == NULL || record == NULL || filters == NULL) {
        return 0;
    }

    for (i = 0; i < filter_count; i++) {
        const VectorFilterClause *filter = &filters[i];
        const VectorCellValue *cell = NULL;
        int cmp = 0;

        if (filter->field_index >= collection->field_count) {
            return 0;
        }
        cell = &record->fields[filter->field_index];
        if (!value_matches_type(cell, filter->value)) {
            return 0;
        }
        if (!filter_is_valid_for_type(cell->type, filter->op)) {
            return 0;
        }
        cmp = compare_value_ref_to_cell(cell, filter->value);
        if (!compare_matches_filter(cmp, filter->op)) {
            return 0;
        }
    }
    return 1;
}

static int find_live_row_by_id(const VectorCollection *collection, const char *id) {
    size_t i = 0;

    if (collection == NULL || id == NULL) {
        return -1;
    }

    for (i = 0; i < collection->row_count; i++) {
        const VectorRecordSlot *record = &collection->records[i];
        if (record->alive != 0U && record->id != NULL && strcmp(record->id, id) == 0) {
            return (int) i;
        }
    }
    return -1;
}

static int find_reusable_row(const VectorCollection *collection) {
    size_t i = 0;

    if (collection == NULL) {
        return -1;
    }
    for (i = 0; i < collection->row_count; i++) {
        const VectorRecordSlot *record = &collection->records[i];
        if (record->alive == 0U && record->id == NULL && record->vector == NULL && record->payload == NULL) {
            return (int) i;
        }
    }
    return -1;
}

static VectorStatus ensure_capacity(VectorCollection *collection) {
    VectorRecordSlot *grown = NULL;
    size_t new_capacity = 0;
    size_t i = 0;

    if (collection == NULL) {
        return VECTOR_ERR_ARGUMENT;
    }
    if (collection->row_count < collection->row_capacity) {
        return VECTOR_OK;
    }

    new_capacity = collection->row_capacity == 0U ? VECTOR_DEFAULT_CAPACITY : collection->row_capacity * 2U;
    grown = (VectorRecordSlot *) realloc(collection->records, sizeof(VectorRecordSlot) * new_capacity);
    if (grown == NULL) {
        return VECTOR_ERR_ALLOC;
    }

    collection->records = grown;
    for (i = collection->row_capacity; i < new_capacity; i++) {
        memset(&collection->records[i], 0, sizeof(VectorRecordSlot));
    }
    collection->row_capacity = new_capacity;
    return VECTOR_OK;
}

void vector_collection_init_empty(VectorCollection *collection) {
    if (collection == NULL) {
        return;
    }
    memset(collection, 0, sizeof(*collection));
}

VectorStatus vector_collection_create(
    VectorCollection *collection,
    const char *name,
    size_t dimension,
    VectorMetric metric,
    const VectorFieldDef *fields,
    unsigned int field_count,
    size_t initial_capacity
) {
    size_t capacity = 0;
    size_t i = 0;

    if (collection == NULL || name == NULL || dimension == 0U) {
        return VECTOR_ERR_ARGUMENT;
    }
    if (bounded_strnlen(name, VECTOR_MAX_NAME_LEN) >= VECTOR_MAX_NAME_LEN) {
        return VECTOR_ERR_ARGUMENT;
    }
    if (field_count > VECTOR_MAX_FIELDS) {
        return VECTOR_ERR_ARGUMENT;
    }
    if (field_count > 0U && fields == NULL) {
        return VECTOR_ERR_ARGUMENT;
    }

    vector_collection_destroy(collection);
    vector_collection_init_empty(collection);

    memcpy(collection->name, name, strlen(name) + 1U);
    collection->dimension = dimension;
    collection->metric = metric;
    collection->field_count = field_count;
    for (i = 0; i < field_count; i++) {
        if (bounded_strnlen(fields[i].name, VECTOR_MAX_NAME_LEN) >= VECTOR_MAX_NAME_LEN) {
            vector_collection_destroy(collection);
            return VECTOR_ERR_ARGUMENT;
        }
        collection->fields[i] = fields[i];
    }

    capacity = initial_capacity == 0U ? VECTOR_DEFAULT_CAPACITY : initial_capacity;
    collection->records = (VectorRecordSlot *) calloc(capacity, sizeof(VectorRecordSlot));
    if (collection->records == NULL) {
        vector_collection_destroy(collection);
        return VECTOR_ERR_ALLOC;
    }
    collection->row_capacity = capacity;
    return VECTOR_OK;
}

void vector_collection_destroy(VectorCollection *collection) {
    size_t i = 0;

    if (collection == NULL) {
        return;
    }
    for (i = 0; i < collection->row_count; i++) {
        clear_record(collection, i);
    }
    free(collection->records);
    memset(collection, 0, sizeof(*collection));
}

int vector_field_index(const VectorCollection *collection, const char *name) {
    unsigned int i = 0;

    if (collection == NULL || name == NULL) {
        return -1;
    }
    for (i = 0; i < collection->field_count; i++) {
        if (strcmp(collection->fields[i].name, name) == 0) {
            return (int) i;
        }
    }
    return -1;
}

size_t vector_collection_row_count(const VectorCollection *collection) {
    if (collection == NULL) {
        return 0U;
    }
    return collection->row_count;
}

size_t vector_collection_count_live(const VectorCollection *collection) {
    if (collection == NULL) {
        return 0U;
    }
    return collection->live_count;
}

VectorStatus vector_collection_upsert(
    VectorCollection *collection,
    const char *id,
    const float *vector,
    size_t vector_dim,
    const VectorValueRef *fields,
    const char *payload,
    size_t *out_row_index
) {
    int existing_index = -1;
    int reusable_index = -1;
    size_t row_index = 0;
    VectorRecordSlot *record = NULL;
    float *vector_copy = NULL;
    char *id_copy = NULL;
    char *payload_copy = NULL;
    VectorCellValue field_copies[VECTOR_MAX_FIELDS];
    int inserting_new = 0;
    unsigned int i = 0;
    VectorStatus status = VECTOR_OK;

    if (collection == NULL || id == NULL || vector == NULL) {
        return VECTOR_ERR_ARGUMENT;
    }
    if (id[0] == '\0') {
        return VECTOR_ERR_ARGUMENT;
    }
    if (vector_dim != collection->dimension) {
        return VECTOR_ERR_DIMENSION;
    }
    if (collection->metric == VECTOR_METRIC_COSINE && vector_norm_squared(vector, collection->dimension) <= 0.0f) {
        return VECTOR_ERR_ARGUMENT;
    }

    status = validate_fields(collection, fields);
    if (status != VECTOR_OK) {
        return status;
    }

    memset(field_copies, 0, sizeof(field_copies));

    existing_index = find_live_row_by_id(collection, id);
    reusable_index = existing_index >= 0 ? existing_index : find_reusable_row(collection);
    if (existing_index < 0 && reusable_index < 0) {
        status = ensure_capacity(collection);
        if (status != VECTOR_OK) {
            return status;
        }
        row_index = collection->row_count;
        collection->row_count++;
    } else if (reusable_index >= 0) {
        row_index = (size_t) reusable_index;
    } else {
        row_index = (size_t) existing_index;
    }

    status = copy_vector_data(&vector_copy, vector, collection->dimension);
    if (status != VECTOR_OK) {
        return status;
    }

    if (existing_index < 0) {
        id_copy = dup_string(id);
        if (id_copy == NULL) {
            free(vector_copy);
            return VECTOR_ERR_ALLOC;
        }
    }
    if (payload != NULL) {
        payload_copy = dup_string(payload);
        if (payload_copy == NULL) {
            free(vector_copy);
            free(id_copy);
            return VECTOR_ERR_ALLOC;
        }
    }

    record = &collection->records[row_index];
    inserting_new = record->alive == 0U;
    for (i = 0; i < collection->field_count; i++) {
        status = init_cell_value(&field_copies[i], fields[i]);
        if (status != VECTOR_OK) {
            unsigned int j = 0;
            for (j = 0; j < i; j++) {
                free_cell_value(&field_copies[j]);
            }
            free(vector_copy);
            free(payload_copy);
            free(id_copy);
            return status;
        }
    }

    if (record->alive != 0U) {
        free(record->vector);
        record->vector = NULL;
        for (i = 0; i < collection->field_count; i++) {
            free_cell_value(&record->fields[i]);
        }
        free(record->payload);
        record->payload = NULL;
    } else {
        if (record->id != NULL) {
            free(record->id);
        }
        record->id = id_copy;
        id_copy = NULL;
        collection->live_count++;
    }

    record->vector = vector_copy;
    record->payload = payload_copy;
    for (i = 0; i < collection->field_count; i++) {
        record->fields[i] = field_copies[i];
    }
    record->alive = 1U;

    if (out_row_index != NULL) {
        *out_row_index = row_index;
    }
    (void) inserting_new;
    return VECTOR_OK;
}

const VectorRecordSlot *vector_collection_get(const VectorCollection *collection, const char *id) {
    int index = find_live_row_by_id(collection, id);

    if (index < 0) {
        return NULL;
    }
    return &collection->records[index];
}

VectorStatus vector_collection_delete(VectorCollection *collection, const char *id) {
    int index = find_live_row_by_id(collection, id);

    if (index < 0) {
        return VECTOR_OK;
    }

    clear_record(collection, (size_t) index);
    collection->live_count--;
    return VECTOR_OK;
}

void vector_search_result_init(VectorSearchResult *result) {
    if (result == NULL) {
        return;
    }
    memset(result, 0, sizeof(*result));
}

void vector_search_result_destroy(VectorSearchResult *result) {
    if (result == NULL) {
        return;
    }
    free(result->hits);
    memset(result, 0, sizeof(*result));
}

VectorStatus vector_collection_search(
    const VectorCollection *collection,
    const float *query_vector,
    size_t query_dim,
    const VectorFilterClause *filters,
    size_t filter_count,
    size_t top_k,
    VectorSearchResult *out_result
) {
    VectorSearchHit *hits = NULL;
    size_t hit_cap = 0;
    size_t hit_count = 0;
    size_t row_index = 0;

    if (collection == NULL || query_vector == NULL || out_result == NULL || top_k == 0U) {
        return VECTOR_ERR_ARGUMENT;
    }
    if (query_dim != collection->dimension) {
        return VECTOR_ERR_DIMENSION;
    }
    if (filter_count > 0U && filters == NULL) {
        return VECTOR_ERR_ARGUMENT;
    }

    vector_search_result_destroy(out_result);
    hit_cap = top_k < collection->live_count ? top_k : collection->live_count;
    if (hit_cap == 0U) {
        out_result->metric = collection->metric;
        return VECTOR_OK;
    }

    hits = (VectorSearchHit *) malloc(sizeof(VectorSearchHit) * hit_cap);
    if (hits == NULL) {
        return VECTOR_ERR_ALLOC;
    }

    for (row_index = 0; row_index < collection->row_count; row_index++) {
        const VectorRecordSlot *record = &collection->records[row_index];
        float score = 0.0f;
        VectorStatus status = VECTOR_OK;

        if (record->alive == 0U) {
            continue;
        }
        if (!record_matches_filters(collection, record, filters, filter_count)) {
            continue;
        }

        status = vector_metric_score(collection->metric, record->vector, query_vector, collection->dimension, &score);
        if (status != VECTOR_OK) {
            free(hits);
            return status;
        }

        vector_insert_hit(
            collection->metric,
            (VectorSearchHit){record->id, score, row_index},
            hits,
            &hit_count,
            hit_cap
        );
    }

    out_result->hits = hits;
    out_result->hit_count = hit_count;
    out_result->metric = collection->metric;
    return VECTOR_OK;
}

const char *vector_status_str(VectorStatus status) {
    switch (status) {
    case VECTOR_OK:
        return "VECTOR_OK";
    case VECTOR_ERR_ARGUMENT:
        return "VECTOR_ERR_ARGUMENT";
    case VECTOR_ERR_CAPACITY:
        return "VECTOR_ERR_CAPACITY";
    case VECTOR_ERR_TYPE:
        return "VECTOR_ERR_TYPE";
    case VECTOR_ERR_DIMENSION:
        return "VECTOR_ERR_DIMENSION";
    case VECTOR_ERR_NOT_FOUND:
        return "VECTOR_ERR_NOT_FOUND";
    case VECTOR_ERR_ALLOC:
        return "VECTOR_ERR_ALLOC";
    case VECTOR_ERR_STATE:
        return "VECTOR_ERR_STATE";
    default:
        return "VECTOR_ERR_UNKNOWN";
    }
}

const char *vector_metric_str(VectorMetric metric) {
    switch (metric) {
    case VECTOR_METRIC_COSINE:
        return "cosine";
    case VECTOR_METRIC_DOT:
        return "dot";
    case VECTOR_METRIC_L2:
        return "l2";
    default:
        return "unknown";
    }
}

const char *vector_field_type_str(VectorFieldType type) {
    switch (type) {
    case VECTOR_FIELD_STRING:
        return "string";
    case VECTOR_FIELD_INT64:
        return "int64";
    case VECTOR_FIELD_FLOAT64:
        return "float64";
    case VECTOR_FIELD_BOOL:
        return "bool";
    default:
        return "unknown";
    }
}
