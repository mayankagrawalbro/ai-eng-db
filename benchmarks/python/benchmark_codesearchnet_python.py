from __future__ import annotations

import argparse
from functools import lru_cache
import json
import math
import statistics
import time
from pathlib import Path
from typing import Any

import balarama as br
from balarama import api as br_api

from codesearchnet_python_dataset import (
    DEFAULT_BATCH_SIZE,
    DEFAULT_DIMENSION,
    DEFAULT_QUERY_COUNT,
    CodeSearchNetPythonQuery,
    embed_text,
    iter_document_batches,
    load_repo_documents,
    prepare_codesearchnet_python_dataset,
)


DEFAULT_TOP_K = 5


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


def metadata_matches(metadata: dict[str, str], where: dict[str, str]) -> bool:
    return all(metadata.get(key) == value for key, value in where.items())


def cosine_similarity(lhs: list[float], rhs: list[float]) -> float:
    return float(sum(left * right for left, right in zip(lhs, rhs)))


def serialize_collection_stats(stats: dict[str, Any]) -> dict[str, Any]:
    metadata_schema = {
        field_name: field_type.name
        for field_name, field_type in stats["metadata_schema"].items()
    }
    return {
        "name": stats["name"],
        "dimension": stats["dimension"],
        "metric": stats["metric"],
        "record_count": stats["record_count"],
        "live_count": stats["live_count"],
        "deleted_count": stats["deleted_count"],
        "metadata_schema": metadata_schema,
    }


def brute_force_search(
    documents: list[dict[str, Any]],
    query_vector: list[float],
    where: dict[str, str],
    top_k: int,
) -> list[dict[str, Any]]:
    hits: list[dict[str, Any]] = []
    for document in documents:
        if not metadata_matches(document["metadata"], where):
            continue
        hits.append(
            {
                "id": document["id"],
                "score": cosine_similarity(query_vector, document["vector"]),
                "metadata": document["metadata"],
                "payload": document["payload"],
            }
        )
    hits.sort(key=lambda hit: (-hit["score"], hit["id"]))
    return hits[:top_k]


def build_collection(
    dataset_db_path: Path,
    *,
    dimension: int,
    row_count: int,
    batch_size: int,
) -> tuple[br.Database, br.Collection, float]:
    database = br.connect()
    collection = database.create_collection(
        "codesearchnet_python",
        dimension=dimension,
        metric="dot",
        metadata_schema={
            "repo": br.string,
            "path": br.string,
            "partition": br.string,
            "func_name": br.string,
        },
        capacity=row_count,
    )

    start = time.perf_counter()
    for batch in iter_document_batches(dataset_db_path, batch_size=batch_size):
        collection.upsert(batch)
    ingest_seconds = time.perf_counter() - start
    return database, collection, ingest_seconds


def benchmark_search_scenario(
    collection: br.Collection,
    queries: list[CodeSearchNetPythonQuery],
    *,
    dimension: int,
    top_k: int,
    dataset_db_path: Path,
) -> dict[str, Any]:
    query_latencies_ms: list[float] = []
    baseline_latencies_ms: list[float] = []
    agreement_hits = 0
    expected_top1_hits = 0
    compliant_hits = 0
    total_hits = 0
    returned_hit_counts: list[int] = []
    payload_bytes = 0
    sample_queries: list[dict[str, Any]] = []

    @lru_cache(maxsize=64)
    def repo_documents(repo: str) -> tuple[dict[str, Any], ...]:
        return tuple(load_repo_documents(dataset_db_path, repo))

    for index, query in enumerate(queries):
        query_vector = embed_text(query.text, dimension)

        start = time.perf_counter()
        hits = collection.search(
            query_vector=query_vector,
            top_k=top_k,
            where=query.where,
        )
        query_latencies_ms.append((time.perf_counter() - start) * 1000.0)

        start = time.perf_counter()
        baseline_hits = brute_force_search(list(repo_documents(query.where["repo"])), query_vector, query.where, top_k)
        baseline_latencies_ms.append((time.perf_counter() - start) * 1000.0)

        hit_ids = [hit["id"] for hit in hits]
        baseline_ids = [hit["id"] for hit in baseline_hits]
        agreement_hits += hit_ids == baseline_ids
        expected_top1_hits += bool(hit_ids) and hit_ids[0] == query.expected_id

        returned_hit_counts.append(len(hits))
        for hit in hits:
            compliant_hits += metadata_matches(hit["metadata"], query.where)
            total_hits += 1
            if hit["payload"] is not None:
                payload_bytes += len(hit["payload"].encode("utf-8"))

        if index < 3:
            sample_queries.append(
                {
                    "id": query.id,
                    "query": query.text,
                    "where": query.where,
                    "expected_id": query.expected_id,
                    "expected_path": query.expected_path,
                    "expected_func_name": query.expected_func_name,
                    "hit_ids": hit_ids,
                    "baseline_ids": baseline_ids,
                }
            )

    query_count = len(queries)
    total_seconds = sum(query_latencies_ms) / 1000.0
    return {
        "name": "search_repo_filtered_python_code",
        "query_count": query_count,
        "collection_stats": serialize_collection_stats(collection.stats()),
        "metrics": {
            "p50_ms": percentile(query_latencies_ms, 0.50),
            "p95_ms": percentile(query_latencies_ms, 0.95),
            "p99_ms": percentile(query_latencies_ms, 0.99),
            "mean_ms": statistics.fmean(query_latencies_ms),
            "max_ms": max(query_latencies_ms) if query_latencies_ms else 0.0,
            "qps": query_count / total_seconds if total_seconds > 0 else 0.0,
            "baseline_p50_ms": percentile(baseline_latencies_ms, 0.50),
            "baseline_p95_ms": percentile(baseline_latencies_ms, 0.95),
            "exact_topk_agreement_rate": agreement_hits / query_count if query_count else 1.0,
            "expected_top1_rate": expected_top1_hits / query_count if query_count else 1.0,
            "filter_compliance_rate": compliant_hits / total_hits if total_hits else 1.0,
            "average_returned_hits": statistics.fmean(returned_hit_counts) if returned_hit_counts else 0.0,
            "payload_bytes_returned": payload_bytes,
        },
        "sample_queries": sample_queries,
    }


def benchmark_batch_scenario(
    collection: br.Collection,
    queries: list[CodeSearchNetPythonQuery],
    *,
    dimension: int,
    top_k: int,
    dataset_db_path: Path,
) -> dict[str, Any]:
    total_seconds = 0.0
    expected_top1_hits = 0
    agreement_hits = 0
    compliant_hits = 0
    total_hits = 0

    @lru_cache(maxsize=64)
    def repo_documents(repo: str) -> tuple[dict[str, Any], ...]:
        return tuple(load_repo_documents(dataset_db_path, repo))

    grouped: dict[str, list[CodeSearchNetPythonQuery]] = {}
    for query in queries:
        repo = query.where["repo"]
        grouped.setdefault(repo, []).append(query)

    for repo, repo_queries in grouped.items():
        query_vectors = [embed_text(query.text, dimension) for query in repo_queries]
        start = time.perf_counter()
        batch_hits = collection.batch_search(
            query_vectors=query_vectors,
            top_k=top_k,
            where={"repo": repo},
        )
        total_seconds += time.perf_counter() - start

        repo_docs = list(repo_documents(repo))
        for query, query_vector, hits in zip(repo_queries, query_vectors, batch_hits):
            baseline_hits = brute_force_search(repo_docs, query_vector, query.where, top_k)
            hit_ids = [hit["id"] for hit in hits]
            baseline_ids = [hit["id"] for hit in baseline_hits]
            expected_top1_hits += bool(hit_ids) and hit_ids[0] == query.expected_id
            agreement_hits += hit_ids == baseline_ids
            for hit in hits:
                compliant_hits += metadata_matches(hit["metadata"], query.where)
                total_hits += 1

    query_count = len(queries)
    return {
        "name": "batch_repo_filtered_python_code",
        "query_count": query_count,
        "collection_stats": serialize_collection_stats(collection.stats()),
        "metrics": {
            "total_ms": total_seconds * 1000.0,
            "per_query_ms": (total_seconds * 1000.0) / query_count if query_count else 0.0,
            "qps": query_count / total_seconds if total_seconds > 0 else 0.0,
            "expected_top1_rate": expected_top1_hits / query_count if query_count else 1.0,
            "exact_topk_agreement_rate": agreement_hits / query_count if query_count else 1.0,
            "filter_compliance_rate": compliant_hits / total_hits if total_hits else 1.0,
        },
    }


def build_artifact(
    *,
    dataset_rows: int,
    dataset_splits: dict[str, int],
    dataset_dimension: int,
    dataset_query_count: int,
    dataset_source_urls: dict[str, Any],
    dataset_cache_dir: Path,
    prepared_db_path: Path,
    manifest_path: Path,
    downloaded_bytes_this_run: int,
    cached_dataset_bytes: int,
    max_rows: int | None,
    ingest_seconds: float,
    search_scenario: dict[str, Any],
    batch_scenario: dict[str, Any] | None,
) -> dict[str, Any]:
    library_path = str(br_api._shared_library_path())
    benchmark_mode = "debug" if "/debug/" in library_path else "release"
    return {
        "benchmark_name": "balarama_codesearchnet_python_vector",
        "benchmark_mode": benchmark_mode,
        "native_lib": library_path,
        "dataset": {
            "name": "codesearchnet_python_public",
            "rows": dataset_rows,
            "splits": dataset_splits,
            "dimension": dataset_dimension,
            "metric": "dot",
            "query_count": dataset_query_count,
            "source_urls": dataset_source_urls,
            "downloaded_bytes_this_run": downloaded_bytes_this_run,
            "cached_dataset_bytes": cached_dataset_bytes,
            "cache_dir": str(dataset_cache_dir),
            "manifest_path": str(manifest_path),
            "prepared_db_path": str(prepared_db_path),
            "max_rows": max_rows,
            "filter_shape": {"repo": "string"},
        },
        "ingest": {
            "seconds": ingest_seconds,
            "rows_per_second": dataset_rows / ingest_seconds if ingest_seconds > 0 else 0.0,
        },
        "scenarios": [scenario for scenario in (search_scenario, batch_scenario) if scenario is not None],
    }


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Benchmark the Balarama Python vector path on the Python-only CodeSearchNet corpus."
    )
    parser.add_argument(
        "--output",
        default="artifacts/benchmarks/codesearchnet_python_benchmark.json",
        help="Path to the JSON artifact to write.",
    )
    parser.add_argument(
        "--cache-dir",
        default="artifacts/datasets/codesearchnet-python",
        help="Directory used for the downloaded archive and prepared dataset cache.",
    )
    parser.add_argument(
        "--refresh",
        action="store_true",
        help="Redownload the CodeSearchNet Python archive even if it is already cached.",
    )
    parser.add_argument(
        "--rebuild-cache",
        action="store_true",
        help="Rebuild the prepared CodeSearchNet cache even if it already exists.",
    )
    parser.add_argument(
        "--top-k",
        type=int,
        default=DEFAULT_TOP_K,
        help="Top-k value for search scenarios.",
    )
    parser.add_argument(
        "--max-rows",
        type=int,
        default=None,
        help="Optional row cap for development-sized verification runs.",
    )
    parser.add_argument(
        "--max-queries",
        type=int,
        default=DEFAULT_QUERY_COUNT,
        help="Maximum number of benchmark queries to generate.",
    )
    parser.add_argument(
        "--batch-size",
        type=int,
        default=DEFAULT_BATCH_SIZE,
        help="Chunk size used while ingesting the prepared dataset into Balarama.",
    )
    parser.add_argument(
        "--skip-batch",
        action="store_true",
        help="Skip the grouped batch-search scenario for faster full-corpus runs.",
    )
    return parser.parse_args()


def main() -> None:
    args = parse_args()
    dataset = prepare_codesearchnet_python_dataset(
        Path(args.cache_dir),
        refresh=args.refresh,
        rebuild=args.rebuild_cache,
        dimension=DEFAULT_DIMENSION,
        max_rows=args.max_rows,
        max_queries=args.max_queries,
    )

    database, collection, ingest_seconds = build_collection(
        dataset.db_path,
        dimension=dataset.dimension,
        row_count=dataset.row_count,
        batch_size=args.batch_size,
    )
    try:
        search_scenario = benchmark_search_scenario(
            collection,
            dataset.queries,
            dimension=dataset.dimension,
            top_k=args.top_k,
            dataset_db_path=dataset.db_path,
        )
        batch_scenario = None
        if not args.skip_batch:
            batch_scenario = benchmark_batch_scenario(
                collection,
                dataset.queries,
                dimension=dataset.dimension,
                top_k=args.top_k,
                dataset_db_path=dataset.db_path,
            )
    finally:
        database.close()

    artifact = build_artifact(
        dataset_rows=dataset.row_count,
        dataset_splits=dataset.split_counts,
        dataset_dimension=dataset.dimension,
        dataset_query_count=dataset.query_count,
        dataset_source_urls=dataset.source_urls,
        dataset_cache_dir=dataset.cache_dir,
        prepared_db_path=dataset.db_path,
        manifest_path=dataset.manifest_path,
        downloaded_bytes_this_run=dataset.downloaded_bytes_this_run,
        cached_dataset_bytes=dataset.cached_dataset_bytes,
        max_rows=dataset.max_rows,
        ingest_seconds=ingest_seconds,
        search_scenario=search_scenario,
        batch_scenario=batch_scenario,
    )

    output_path = Path(args.output)
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_text(json.dumps(artifact, indent=2) + "\n", encoding="utf-8")

    print(f"benchmark_name={artifact['benchmark_name']}")
    print(f"benchmark_mode={artifact['benchmark_mode']}")
    print(f"rows={artifact['dataset']['rows']}")
    print(f"dimension={artifact['dataset']['dimension']}")
    print(f"query_count={artifact['dataset']['query_count']}")
    print(f"ingest_seconds={artifact['ingest']['seconds']:.6f}")
    print(f"ingest_rows_per_second={artifact['ingest']['rows_per_second']:.2f}")

    search_metrics = search_scenario["metrics"]
    print(f"search_p50_ms={search_metrics['p50_ms']:.6f}")
    print(f"search_p95_ms={search_metrics['p95_ms']:.6f}")
    print(f"search_exact_topk_agreement_rate={search_metrics['exact_topk_agreement_rate']:.6f}")
    print(f"search_expected_top1_rate={search_metrics['expected_top1_rate']:.6f}")
    print(f"search_filter_compliance_rate={search_metrics['filter_compliance_rate']:.6f}")

    if batch_scenario is not None:
        batch_metrics = batch_scenario["metrics"]
        print(f"batch_total_ms={batch_metrics['total_ms']:.6f}")
        print(f"batch_per_query_ms={batch_metrics['per_query_ms']:.6f}")
        print(f"batch_qps={batch_metrics['qps']:.2f}")
    print(f"artifact_path={output_path}")


if __name__ == "__main__":
    main()
