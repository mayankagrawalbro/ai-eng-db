#ifndef BALARAMA_VECTOR_H
#define BALARAMA_VECTOR_H

#include <stddef.h>

#define VECTOR_MAX_FIELDS 16U
#define VECTOR_MAX_NAME_LEN 64U
#define VECTOR_DEFAULT_CAPACITY 1024U

typedef enum {
    VECTOR_OK = 0,
    VECTOR_ERR_ARGUMENT,
    VECTOR_ERR_CAPACITY,
    VECTOR_ERR_TYPE,
    VECTOR_ERR_DIMENSION,
    VECTOR_ERR_NOT_FOUND,
    VECTOR_ERR_ALLOC,
    VECTOR_ERR_STATE
} VectorStatus;

typedef enum {
    VECTOR_FIELD_STRING = 0,
    VECTOR_FIELD_INT64,
    VECTOR_FIELD_FLOAT64,
    VECTOR_FIELD_BOOL
} VectorFieldType;

typedef enum {
    VECTOR_METRIC_COSINE = 0,
    VECTOR_METRIC_DOT,
    VECTOR_METRIC_L2
} VectorMetric;

typedef enum {
    VECTOR_FILTER_EQ = 0,
    VECTOR_FILTER_LT,
    VECTOR_FILTER_LE,
    VECTOR_FILTER_GT,
    VECTOR_FILTER_GE
} VectorFilterOp;

typedef struct {
    char name[VECTOR_MAX_NAME_LEN];
    VectorFieldType type;
} VectorFieldDef;

typedef struct {
    VectorFieldType type;
    union {
        const char *string_value;
        long long int64_value;
        double float64_value;
        int bool_value;
    } as;
} VectorValueRef;

typedef struct {
    VectorFieldType type;
    union {
        char *string_value;
        long long int64_value;
        double float64_value;
        int bool_value;
    } as;
} VectorCellValue;

typedef struct {
    char *id;
    float *vector;
    VectorCellValue fields[VECTOR_MAX_FIELDS];
    char *payload;
    unsigned int alive;
} VectorRecordSlot;

typedef struct {
    unsigned int field_index;
    VectorFilterOp op;
    VectorValueRef value;
} VectorFilterClause;

typedef struct {
    const char *id;
    float score;
    size_t row_index;
} VectorSearchHit;

typedef struct {
    VectorSearchHit *hits;
    size_t hit_count;
    VectorMetric metric;
} VectorSearchResult;

typedef struct {
    char name[VECTOR_MAX_NAME_LEN];
    size_t dimension;
    VectorMetric metric;
    unsigned int field_count;
    VectorFieldDef fields[VECTOR_MAX_FIELDS];
    VectorRecordSlot *records;
    size_t row_count;
    size_t live_count;
    size_t row_capacity;
} VectorCollection;

float vector_dot_product(const float *lhs, const float *rhs, size_t dimension);
float vector_l2_squared(const float *lhs, const float *rhs, size_t dimension);

VectorStatus vector_cosine_similarity(
    const float *lhs,
    const float *rhs,
    size_t dimension,
    float *out_score
);

VectorStatus vector_metric_score(
    VectorMetric metric,
    const float *lhs,
    const float *rhs,
    size_t dimension,
    float *out_score
);

void vector_collection_init_empty(VectorCollection *collection);
VectorStatus vector_collection_create(
    VectorCollection *collection,
    const char *name,
    size_t dimension,
    VectorMetric metric,
    const VectorFieldDef *fields,
    unsigned int field_count,
    size_t initial_capacity
);
void vector_collection_destroy(VectorCollection *collection);

int vector_field_index(const VectorCollection *collection, const char *name);
size_t vector_collection_row_count(const VectorCollection *collection);
size_t vector_collection_count_live(const VectorCollection *collection);

VectorStatus vector_collection_upsert(
    VectorCollection *collection,
    const char *id,
    const float *vector,
    size_t vector_dim,
    const VectorValueRef *fields,
    const char *payload,
    size_t *out_row_index
);

const VectorRecordSlot *vector_collection_get(const VectorCollection *collection, const char *id);
VectorStatus vector_collection_delete(VectorCollection *collection, const char *id);

void vector_search_result_init(VectorSearchResult *result);
void vector_search_result_destroy(VectorSearchResult *result);

VectorStatus vector_collection_search(
    const VectorCollection *collection,
    const float *query_vector,
    size_t query_dim,
    const VectorFilterClause *filters,
    size_t filter_count,
    size_t top_k,
    VectorSearchResult *out_result
);

const char *vector_status_str(VectorStatus status);
const char *vector_metric_str(VectorMetric metric);
const char *vector_field_type_str(VectorFieldType type);

#endif
