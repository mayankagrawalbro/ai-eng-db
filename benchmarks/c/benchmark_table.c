#include "balarama/table.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    size_t rows;
    size_t point_lookups;
    size_t bucket_lookups;
    size_t range_lookups;
    size_t sum_runs;
    unsigned int bucket_size;
    size_t capacity_probe_rows;
} BenchConfig;

static double now_seconds(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double) ts.tv_sec + ((double) ts.tv_nsec / 1000000000.0);
}

static uint32_t next_u32(uint32_t *state) {
    *state = (*state * 1664525u) + 1013904223u;
    return *state;
}

static size_t parse_size_arg(const char *text) {
    char *end = NULL;
    unsigned long long value = 0;

    value = strtoull(text, &end, 10);
    if (text == end || end == NULL || *end != '\0') {
        fprintf(stderr, "invalid numeric value: %s\n", text);
        exit(2);
    }

    return (size_t) value;
}

static void parse_args(BenchConfig *config, int argc, char **argv) {
    int i = 0;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--rows") == 0 && i + 1 < argc) {
            config->rows = parse_size_arg(argv[++i]);
        } else if (strcmp(argv[i], "--point-lookups") == 0 && i + 1 < argc) {
            config->point_lookups = parse_size_arg(argv[++i]);
        } else if (strcmp(argv[i], "--bucket-lookups") == 0 && i + 1 < argc) {
            config->bucket_lookups = parse_size_arg(argv[++i]);
        } else if (strcmp(argv[i], "--range-lookups") == 0 && i + 1 < argc) {
            config->range_lookups = parse_size_arg(argv[++i]);
        } else if (strcmp(argv[i], "--sum-runs") == 0 && i + 1 < argc) {
            config->sum_runs = parse_size_arg(argv[++i]);
        } else if (strcmp(argv[i], "--bucket-size") == 0 && i + 1 < argc) {
            config->bucket_size = (unsigned int) parse_size_arg(argv[++i]);
        } else if (strcmp(argv[i], "--capacity-probe") == 0 && i + 1 < argc) {
            config->capacity_probe_rows = parse_size_arg(argv[++i]);
        } else {
            fprintf(stderr, "unknown or incomplete argument: %s\n", argv[i]);
            exit(2);
        }
    }
}

static void print_usage_defaults(const BenchConfig *config) {
    printf("benchmark_mode=release\n");
    printf("rows=%zu\n", config->rows);
    printf("point_lookups=%zu\n", config->point_lookups);
    printf("bucket_lookups=%zu\n", config->bucket_lookups);
    printf("range_lookups=%zu\n", config->range_lookups);
    printf("sum_runs=%zu\n", config->sum_runs);
    printf("bucket_size=%u\n", config->bucket_size);
    printf("capacity_probe_rows=%zu\n", config->capacity_probe_rows);
}

static unsigned long long estimate_table_bytes(size_t rows, unsigned int column_count) {
    return (unsigned long long) rows * (unsigned long long) sizeof(RowSlot) +
           (unsigned long long) rows * (unsigned long long) column_count * (unsigned long long) sizeof(IndexEntry);
}

static void print_memory_estimates(void) {
    printf("sizeof_rowslot=%zu\n", sizeof(RowSlot));
    printf("sizeof_indexentry=%zu\n", sizeof(IndexEntry));
    printf("estimated_bytes_per_row_1col=%llu\n", estimate_table_bytes(1U, 1U));
    printf("estimated_bytes_per_row_3col=%llu\n", estimate_table_bytes(1U, 3U));
    printf("estimated_bytes_per_row_7col=%llu\n", estimate_table_bytes(1U, 7U));
    printf("estimated_bytes_10m_rows_1col=%llu\n", estimate_table_bytes(10000000ULL, 1U));
    printf("estimated_bytes_10m_rows_3col=%llu\n", estimate_table_bytes(10000000ULL, 3U));
    printf("estimated_bytes_10m_rows_7col=%llu\n", estimate_table_bytes(10000000ULL, 7U));
}

static TableStatus populate_ordered_int_table(Table *table, size_t rows, unsigned int bucket_size) {
    size_t i = 0;
    ValueRef values[3];

    values[0].type = COL_TYPE_INT;
    values[1].type = COL_TYPE_INT;
    values[2].type = COL_TYPE_INT;

    for (i = 0; i < rows; i++) {
        values[0].as.int_value = (int) i;
        values[1].as.int_value = (int) (i / bucket_size);
        values[2].as.int_value = (int) (i * 2U);
        if (table_insert(table, values, NULL) != TABLE_OK) {
            return TABLE_ERR_STATE;
        }
    }

    return TABLE_OK;
}

int main(int argc, char **argv) {
    BenchConfig config = {
        1000000U,
        5000000U,
        1000000U,
        500000U,
        200U,
        100U,
        10000000U
    };
    ColumnDef columns[] = {
        {"id", COL_TYPE_INT},
        {"bucket", COL_TYPE_INT},
        {"score", COL_TYPE_INT}
    };
    Table table;
    Table probe;
    RowID *rowids = NULL;
    double t0 = 0.0;
    double t1 = 0.0;
    double load_seconds = 0.0;
    double point_seconds = 0.0;
    double bucket_seconds = 0.0;
    double range_seconds = 0.0;
    double sum_seconds = 0.0;
    uint32_t state = 0xC0D3D00DU;
    volatile unsigned long long sink = 0ULL;
    size_t i = 0;
    size_t bucket_domain = 0;
    long long sum_value = 0;
    TableStatus status = TABLE_OK;

    parse_args(&config, argc, argv);

    printf("benchmark_name=balarama_lookup_benchmark\n");
    print_usage_defaults(&config);
    print_memory_estimates();

    table_init_empty(&probe);
    t0 = now_seconds();
    status = table_create(&probe, "probe", columns, 3U, config.capacity_probe_rows);
    t1 = now_seconds();
    printf("capacity_probe_status=%s\n", table_status_str(status));
    printf("capacity_probe_seconds=%.6f\n", t1 - t0);
    if (status == TABLE_OK) {
        table_destroy(&probe);
    }

    table_init_empty(&table);
    status = table_create(&table, "bench", columns, 3U, config.rows);
    if (status != TABLE_OK) {
        fprintf(stderr, "table_create failed: %s\n", table_status_str(status));
        return 1;
    }

    rowids = (RowID *) malloc(config.bucket_size * sizeof(RowID));
    if (rowids == NULL) {
        fprintf(stderr, "malloc failed for rowids buffer\n");
        table_destroy(&table);
        return 1;
    }

    t0 = now_seconds();
    status = populate_ordered_int_table(&table, config.rows, config.bucket_size);
    t1 = now_seconds();
    if (status != TABLE_OK) {
        fprintf(stderr, "populate failed: %s\n", table_status_str(status));
        free(rowids);
        table_destroy(&table);
        return 1;
    }
    load_seconds = t1 - t0;

    t0 = now_seconds();
    for (i = 0; i < config.point_lookups; i++) {
        size_t target = (size_t) (next_u32(&state) % (uint32_t) config.rows);
        sink += table_find_eq(&table, 0U, (ValueRef) {.type = COL_TYPE_INT, .as.int_value = (int) target}, rowids, 1U);
    }
    t1 = now_seconds();
    point_seconds = t1 - t0;

    bucket_domain = (config.rows + (size_t) config.bucket_size - 1U) / (size_t) config.bucket_size;
    t0 = now_seconds();
    for (i = 0; i < config.bucket_lookups; i++) {
        size_t target = (size_t) (next_u32(&state) % (uint32_t) bucket_domain);
        sink += table_find_eq(
            &table,
            1U,
            (ValueRef) {.type = COL_TYPE_INT, .as.int_value = (int) target},
            rowids,
            config.bucket_size
        );
    }
    t1 = now_seconds();
    bucket_seconds = t1 - t0;

    t0 = now_seconds();
    for (i = 0; i < config.range_lookups; i++) {
        size_t low = (size_t) (next_u32(&state) % (uint32_t) (config.rows - config.bucket_size));
        size_t high = low + config.bucket_size - 1U;
        sink += table_find_range(
            &table,
            0U,
            (ValueRef) {.type = COL_TYPE_INT, .as.int_value = (int) low},
            (ValueRef) {.type = COL_TYPE_INT, .as.int_value = (int) high},
            rowids,
            config.bucket_size
        );
    }
    t1 = now_seconds();
    range_seconds = t1 - t0;

    t0 = now_seconds();
    for (i = 0; i < config.sum_runs; i++) {
        if (table_sum_live(&table, 2U, &sum_value) != TABLE_OK) {
            fprintf(stderr, "table_sum_live failed\n");
            free(rowids);
            table_destroy(&table);
            return 1;
        }
        sink += (unsigned long long) sum_value;
    }
    t1 = now_seconds();
    sum_seconds = t1 - t0;

    printf("rows_loaded=%zu\n", table.row_count);
    printf("load_seconds=%.6f\n", load_seconds);
    printf("load_rows_per_second=%.2f\n", ((double) config.rows) / load_seconds);
    printf("point_lookup_seconds=%.6f\n", point_seconds);
    printf("point_lookup_ops_per_second=%.2f\n", ((double) config.point_lookups) / point_seconds);
    printf("bucket_lookup_seconds=%.6f\n", bucket_seconds);
    printf("bucket_lookup_ops_per_second=%.2f\n", ((double) config.bucket_lookups) / bucket_seconds);
    printf("range_lookup_seconds=%.6f\n", range_seconds);
    printf("range_lookup_ops_per_second=%.2f\n", ((double) config.range_lookups) / range_seconds);
    printf("range_lookup_average_hits=%u\n", config.bucket_size);
    printf("sum_seconds=%.6f\n", sum_seconds);
    printf("sum_ops_per_second=%.2f\n", ((double) config.sum_runs) / sum_seconds);
    printf("sum_last_value=%lld\n", sum_value);
    printf("sink=%llu\n", sink);

    free(rowids);
    table_destroy(&table);
    return 0;
}
