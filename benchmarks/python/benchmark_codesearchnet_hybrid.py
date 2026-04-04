from __future__ import annotations

import argparse
import csv
from dataclasses import dataclass
import json
import math
import os
from pathlib import Path
import statistics
import time
from typing import Any

import balarama as br

from codesearchnet_metadata_dataset import (
    DEFAULT_MAX_ROWS,
    LANGUAGE_CONFIGS,
    CodeSearchNetMetadataDataset,
    prepare_codesearchnet_metadata_dataset,
)

try:
    import duckdb
except ImportError as exc:  # pragma: no cover
    raise RuntimeError(
        "duckdb is required for the hybrid benchmark; install with `pip install -e '.[benchmark]'`"
    ) from exc


DEFAULT_QUERIES_PER_LANGUAGE = 3
DEFAULT_EXAMPLE_LIMIT = 5
DEFAULT_TOP_REPO_LIMIT = 5


@dataclass(frozen=True)
class SliceQuery:
    id: str
    description: str
    filters: dict[str, Any]


def percentile(values: list[float], fraction: float) -> float:
    if not values:
        return 0.0
    if len(values) == 1:
        return values[0]
    ordered = sorted(values)
    rank = fraction * (len(ordered) - 1)
    lower = int(math.floor(rank))
    upper = int(math.ceil(rank))
    if lower == upper:
        return ordered[lower]
    weight = rank - lower
    return ordered[lower] * (1.0 - weight) + ordered[upper] * weight


def discover_top_repos(csv_path: Path, *, per_language: int) -> dict[str, list[str]]:
    repo_counts: dict[str, dict[str, int]] = {}
    with csv_path.open("r", encoding="utf-8", newline="") as handle:
        reader = csv.DictReader(handle)
        for row in reader:
            language = row["language"]
            repo = row["repo"]
            repo_counts.setdefault(language, {})
            repo_counts[language][repo] = repo_counts[language].get(repo, 0) + 1

    top_repos: dict[str, list[str]] = {}
    for language in LANGUAGE_CONFIGS:
        counts = repo_counts.get(language, {})
        ordered = sorted(counts.items(), key=lambda item: (-item[1], item[0]))
        top_repos[language] = [repo for repo, _count in ordered[:per_language]]
    return top_repos


def build_queries(csv_path: Path, *, per_language: int) -> list[SliceQuery]:
    top_repos = discover_top_repos(csv_path, per_language=per_language)
    queries: list[SliceQuery] = []

    for language in LANGUAGE_CONFIGS:
        top_repo = top_repos.get(language, [])
        if top_repo:
            repo = top_repo[0]
            queries.append(
                SliceQuery(
                    id=f"{language}_repo_test_docs",
                    description=f"{language} test slice in repo {repo}",
                    filters={
                        "language": language,
                        "repo": repo,
                        "split": "test",
                        "has_docstring": True,
                        "min_doc_len": 20,
                    },
                )
            )
            queries.append(
                SliceQuery(
                    id=f"{language}_repo_train_short",
                    description=f"{language} train slice in repo {repo}",
                    filters={
                        "language": language,
                        "repo": repo,
                        "split": "train",
                        "has_docstring": True,
                        "max_code_lines": 120,
                        "min_doc_len": 10,
                    },
                )
            )

        queries.append(
            SliceQuery(
                id=f"{language}_language_slice",
                description=f"{language} language-wide filtered slice",
                filters={
                    "language": language,
                    "has_docstring": True,
                    "min_doc_len": 20,
                    "max_code_lines": 160,
                    "min_path_depth": 1,
                },
            )
        )

    return queries


def filter_queries_with_results(
    connection: duckdb.DuckDBPyConnection,
    queries: list[SliceQuery],
) -> list[SliceQuery]:
    filtered: list[SliceQuery] = []
    for query in queries:
        where_sql, params = _duckdb_where(_filters_for_table(query.filters))
        count_value = connection.execute(
            f"SELECT COUNT(*) FROM corpus WHERE {where_sql}",
            params,
        ).fetchone()[0]
        if int(count_value) > 0:
            filtered.append(query)
    return filtered


def build_explorer(dataset: CodeSearchNetMetadataDataset) -> tuple[br.CodeCorpusExplorer, float]:
    start = time.perf_counter()
    explorer = br.CodeCorpusExplorer.from_csv(
        dataset.csv_path,
        name="codesearchnet_metadata",
        capacity=dataset.row_count,
    )
    return explorer, time.perf_counter() - start


def prepare_duckdb(csv_path: Path) -> tuple[duckdb.DuckDBPyConnection, float]:
    connection = duckdb.connect(database=":memory:")
    start = time.perf_counter()
    path_sql = str(csv_path).replace("'", "''")
    connection.execute(
        f"""
        CREATE TABLE corpus AS
        SELECT *
        FROM read_csv(
            '{path_sql}',
            header=true,
            delim=',',
            quote='"',
            escape='"',
            columns={{
                'language': 'VARCHAR',
                'repo': 'VARCHAR',
                'split': 'VARCHAR',
                'path': 'VARCHAR',
                'func_name': 'VARCHAR',
                'code_len_chars': 'INTEGER',
                'doc_len_chars': 'INTEGER',
                'code_line_count': 'INTEGER',
                'has_docstring': 'INTEGER',
                'path_depth': 'INTEGER'
            }}
        )
        """,
    )
    return connection, time.perf_counter() - start


def _duckdb_where(filters: dict[str, Any]) -> tuple[str, list[Any]]:
    clauses: list[str] = []
    params: list[Any] = []
    for column_name, value in filters.items():
        if isinstance(value, dict):
            for op_name, bound in value.items():
                operator = {
                    "gte": ">=",
                    "gt": ">",
                    "lte": "<=",
                    "lt": "<",
                    "eq": "=",
                }[op_name]
                clauses.append(f"{column_name} {operator} ?")
                params.append(bound)
        else:
            clauses.append(f"{column_name} = ?")
            params.append(value)
    if not clauses:
        return "TRUE", []
    return " AND ".join(clauses), params


def _filters_for_table(filters: dict[str, Any]) -> dict[str, Any]:
    where: dict[str, Any] = {}
    for key, value in filters.items():
        if key in {"language", "repo", "split"}:
            where[key] = value
        elif key == "has_docstring":
            where[key] = 1 if value else 0
        elif key == "min_doc_len":
            where.setdefault("doc_len_chars", {})["gte"] = value
        elif key == "max_doc_len":
            where.setdefault("doc_len_chars", {})["lte"] = value
        elif key == "min_code_len":
            where.setdefault("code_len_chars", {})["gte"] = value
        elif key == "max_code_len":
            where.setdefault("code_len_chars", {})["lte"] = value
        elif key == "min_code_lines":
            where.setdefault("code_line_count", {})["gte"] = value
        elif key == "max_code_lines":
            where.setdefault("code_line_count", {})["lte"] = value
        elif key == "min_path_depth":
            where.setdefault("path_depth", {})["gte"] = value
        elif key == "max_path_depth":
            where.setdefault("path_depth", {})["lte"] = value
        else:
            raise ValueError(f"unsupported filter key {key!r}")
    return where


def run_balarama_queries(explorer: br.CodeCorpusExplorer, queries: list[SliceQuery]) -> dict[str, Any]:
    count_latencies_ms: list[float] = []
    sum_latencies_ms: list[float] = []
    example_latencies_ms: list[float] = []
    top_repo_latencies_ms: list[float] = []
    query_results: list[dict[str, Any]] = []
    top_repo_results: list[dict[str, Any]] = []
    query_metrics: list[dict[str, Any]] = []

    for query in queries:
        start = time.perf_counter()
        count_value = explorer.count(**query.filters)
        count_latency_ms = (time.perf_counter() - start) * 1000.0
        count_latencies_ms.append(count_latency_ms)

        start = time.perf_counter()
        sum_value = explorer.sum_code_length(**query.filters)
        sum_latency_ms = (time.perf_counter() - start) * 1000.0
        sum_latencies_ms.append(sum_latency_ms)

        start = time.perf_counter()
        examples = explorer.examples(limit=DEFAULT_EXAMPLE_LIMIT, **query.filters)
        example_latency_ms = (time.perf_counter() - start) * 1000.0
        example_latencies_ms.append(example_latency_ms)
        top_repo_latency_ms: float | None = None

        if "repo" not in query.filters:
            start = time.perf_counter()
            top_repos = explorer.top_repos(top_n=DEFAULT_TOP_REPO_LIMIT, **query.filters)
            top_repo_latency_ms = (time.perf_counter() - start) * 1000.0
            top_repo_latencies_ms.append(top_repo_latency_ms)
            top_repo_results.append(
                {
                    "id": query.id,
                    "top_repos": top_repos,
                }
            )

        query_results.append(
            {
                "id": query.id,
                "description": query.description,
                "filters": query.filters,
                "count": count_value,
                "sum_code_len_chars": sum_value,
                "example_count": len(examples),
            }
        )
        query_metrics.append(
            {
                "id": query.id,
                "family": "selective_repo_slices" if "repo" in query.filters else "broad_language_slices",
                "count_latency_ms": count_latency_ms,
                "sum_latency_ms": sum_latency_ms,
                "example_latency_ms": example_latency_ms,
                "top_repo_latency_ms": top_repo_latency_ms,
            }
        )

    return {
        "query_results": query_results,
        "count_latencies_ms": count_latencies_ms,
        "sum_latencies_ms": sum_latencies_ms,
        "example_latencies_ms": example_latencies_ms,
        "top_repo_latencies_ms": top_repo_latencies_ms,
        "top_repo_results": top_repo_results,
        "query_metrics": query_metrics,
    }


def run_duckdb_queries(connection: duckdb.DuckDBPyConnection, queries: list[SliceQuery]) -> dict[str, Any]:
    count_latencies_ms: list[float] = []
    sum_latencies_ms: list[float] = []
    example_latencies_ms: list[float] = []
    top_repo_latencies_ms: list[float] = []
    query_results: list[dict[str, Any]] = []
    top_repo_results: list[dict[str, Any]] = []
    query_metrics: list[dict[str, Any]] = []

    for query in queries:
        filters = _filters_for_table(query.filters)
        where_sql, params = _duckdb_where(filters)

        start = time.perf_counter()
        count_value = connection.execute(
            f"SELECT COUNT(*) FROM corpus WHERE {where_sql}",
            params,
        ).fetchone()[0]
        count_latency_ms = (time.perf_counter() - start) * 1000.0
        count_latencies_ms.append(count_latency_ms)

        start = time.perf_counter()
        sum_value = connection.execute(
            f"SELECT COALESCE(SUM(code_len_chars), 0) FROM corpus WHERE {where_sql}",
            params,
        ).fetchone()[0]
        sum_latency_ms = (time.perf_counter() - start) * 1000.0
        sum_latencies_ms.append(sum_latency_ms)

        start = time.perf_counter()
        example_count = len(
            connection.execute(
                f"""
                SELECT language, repo, split, path, func_name
                FROM corpus
                WHERE {where_sql}
                ORDER BY language, repo, path, func_name
                LIMIT {DEFAULT_EXAMPLE_LIMIT}
                """,
                params,
            ).fetchall()
        )
        example_latency_ms = (time.perf_counter() - start) * 1000.0
        example_latencies_ms.append(example_latency_ms)
        top_repo_latency_ms: float | None = None

        if "repo" not in query.filters:
            start = time.perf_counter()
            top_repos = connection.execute(
                f"""
                SELECT repo, COUNT(*) AS row_count
                FROM corpus
                WHERE {where_sql}
                GROUP BY repo
                ORDER BY row_count DESC, repo ASC
                LIMIT {DEFAULT_TOP_REPO_LIMIT}
                """,
                params,
            ).fetchall()
            top_repo_latency_ms = (time.perf_counter() - start) * 1000.0
            top_repo_latencies_ms.append(top_repo_latency_ms)
            top_repo_results.append(
                {
                    "id": query.id,
                    "top_repos": [
                        {"value": repo, "count": int(row_count)}
                        for repo, row_count in top_repos
                    ],
                }
            )

        query_results.append(
            {
                "id": query.id,
                "description": query.description,
                "filters": query.filters,
                "count": int(count_value),
                "sum_code_len_chars": int(sum_value or 0),
                "example_count": int(example_count),
            }
        )
        query_metrics.append(
            {
                "id": query.id,
                "family": "selective_repo_slices" if "repo" in query.filters else "broad_language_slices",
                "count_latency_ms": count_latency_ms,
                "sum_latency_ms": sum_latency_ms,
                "example_latency_ms": example_latency_ms,
                "top_repo_latency_ms": top_repo_latency_ms,
            }
        )

    return {
        "query_results": query_results,
        "count_latencies_ms": count_latencies_ms,
        "sum_latencies_ms": sum_latencies_ms,
        "example_latencies_ms": example_latencies_ms,
        "top_repo_latencies_ms": top_repo_latencies_ms,
        "top_repo_results": top_repo_results,
        "query_metrics": query_metrics,
    }


def summarize_latencies(values: list[float]) -> dict[str, float]:
    total_seconds = sum(values) / 1000.0
    return {
        "p50_ms": percentile(values, 0.50),
        "p95_ms": percentile(values, 0.95),
        "mean_ms": statistics.fmean(values) if values else 0.0,
        "qps": len(values) / total_seconds if total_seconds > 0 else 0.0,
    }


def summarize_query_families(query_metrics: list[dict[str, Any]]) -> dict[str, Any]:
    families = {
        "all_queries": query_metrics,
        "selective_repo_slices": [metric for metric in query_metrics if metric["family"] == "selective_repo_slices"],
        "broad_language_slices": [metric for metric in query_metrics if metric["family"] == "broad_language_slices"],
    }
    summary: dict[str, Any] = {}
    for family_name, metrics in families.items():
        summary[family_name] = {
            "count": summarize_latencies([metric["count_latency_ms"] for metric in metrics]),
            "sum_code_len_chars": summarize_latencies([metric["sum_latency_ms"] for metric in metrics]),
            "examples": summarize_latencies([metric["example_latency_ms"] for metric in metrics]),
            "top_repos": summarize_latencies(
                [metric["top_repo_latency_ms"] for metric in metrics if metric["top_repo_latency_ms"] is not None]
            ),
        }
    return summary


def compare_results(
    balarama_results: list[dict[str, Any]],
    duckdb_results: list[dict[str, Any]],
    balarama_top_repo_results: list[dict[str, Any]],
    duckdb_top_repo_results: list[dict[str, Any]],
) -> dict[str, float]:
    comparisons = list(zip(balarama_results, duckdb_results))
    count_matches = sum(1 for left, right in comparisons if left["count"] == right["count"])
    sum_matches = sum(1 for left, right in comparisons if left["sum_code_len_chars"] == right["sum_code_len_chars"])
    example_count_matches = sum(1 for left, right in comparisons if left["example_count"] == right["example_count"])
    top_repo_comparisons = list(zip(balarama_top_repo_results, duckdb_top_repo_results))
    top_repo_matches = sum(1 for left, right in top_repo_comparisons if left["top_repos"] == right["top_repos"])
    total = len(comparisons) or 1
    top_repo_total = len(top_repo_comparisons) or 1
    return {
        "count_match_rate": count_matches / total,
        "sum_match_rate": sum_matches / total,
        "example_count_match_rate": example_count_matches / total,
        "top_repo_match_rate": top_repo_matches / top_repo_total,
    }


def benchmark(args: argparse.Namespace) -> dict[str, Any]:
    cache_dir = Path("artifacts/datasets/codesearchnet-metadata")
    dataset = prepare_codesearchnet_metadata_dataset(
        cache_dir,
        refresh=args.refresh,
        rebuild=args.rebuild_cache,
        max_rows=args.max_rows,
    )
    duckdb_connection, duckdb_ingest_seconds = prepare_duckdb(dataset.csv_path)
    try:
        queries = filter_queries_with_results(
            duckdb_connection,
            build_queries(dataset.csv_path, per_language=DEFAULT_QUERIES_PER_LANGUAGE),
        )
        duckdb_results = run_duckdb_queries(duckdb_connection, queries)
    finally:
        duckdb_connection.close()

    explorer, ingest_seconds = build_explorer(dataset)
    try:
        balarama = run_balarama_queries(explorer, queries)
    finally:
        explorer.close()

    comparison = compare_results(
        balarama["query_results"],
        duckdb_results["query_results"],
        balarama["top_repo_results"],
        duckdb_results["top_repo_results"],
    )
    return {
        "benchmark_name": "codesearchnet_hybrid_slice_explorer",
        "benchmark_mode": "release" if "release" in (os.environ.get("BALARAMA_TABLE_LIB", "")) else "debug",
        "dataset": {
            "csv_path": str(dataset.csv_path),
            "metadata_path": str(dataset.metadata_path),
            "row_count": dataset.row_count,
            "max_rows": dataset.max_rows,
            "language_counts": dataset.language_counts,
            "split_counts": dataset.split_counts,
            "downloaded_bytes_this_run": dataset.downloaded_bytes_this_run,
            "cached_dataset_bytes": dataset.cached_dataset_bytes,
            "source_urls": dataset.source_urls,
        },
        "queries": [query.__dict__ for query in queries],
        "balarama": {
            "ingest_seconds": ingest_seconds,
            "stats": {
                "count": summarize_latencies(balarama["count_latencies_ms"]),
                "sum_code_len_chars": summarize_latencies(balarama["sum_latencies_ms"]),
                "examples": summarize_latencies(balarama["example_latencies_ms"]),
                "top_repos": summarize_latencies(balarama["top_repo_latencies_ms"]),
            },
            "families": summarize_query_families(balarama["query_metrics"]),
            "query_results": balarama["query_results"][:6],
            "top_repo_results": balarama["top_repo_results"][:6],
        },
        "duckdb": {
            "ingest_seconds": duckdb_ingest_seconds,
            "stats": {
                "count": summarize_latencies(duckdb_results["count_latencies_ms"]),
                "sum_code_len_chars": summarize_latencies(duckdb_results["sum_latencies_ms"]),
                "examples": summarize_latencies(duckdb_results["example_latencies_ms"]),
                "top_repos": summarize_latencies(duckdb_results["top_repo_latencies_ms"]),
            },
            "families": summarize_query_families(duckdb_results["query_metrics"]),
            "query_results": duckdb_results["query_results"][:6],
            "top_repo_results": duckdb_results["top_repo_results"][:6],
        },
        "correctness": comparison,
    }


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Benchmark the hybrid CodeSearchNet slice explorer")
    parser.add_argument(
        "--max-rows",
        type=int,
        default=DEFAULT_MAX_ROWS,
        help="maximum number of CodeSearchNet metadata rows to prepare and benchmark",
    )
    parser.add_argument(
        "--rebuild-cache",
        action="store_true",
        help="rebuild the prepared metadata csv even if it already exists",
    )
    parser.add_argument(
        "--refresh",
        action="store_true",
        help="refresh the downloaded manifest and parquet files",
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=Path("artifacts/benchmarks/codesearchnet_hybrid_benchmark.json"),
        help="path for the benchmark artifact json",
    )
    return parser.parse_args()


def main() -> None:
    args = parse_args()
    result = benchmark(args)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, indent=2, sort_keys=True), encoding="utf-8")
    print(json.dumps(result, indent=2, sort_keys=True))


if __name__ == "__main__":
    main()
