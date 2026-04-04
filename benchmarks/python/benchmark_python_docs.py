from __future__ import annotations

import argparse
from array import array
from functools import lru_cache
import hashlib
import json
import math
import re
import shutil
import sqlite3
import statistics
import time
from pathlib import Path
from typing import Any

import balarama as br
from balarama import api as br_api
try:
    import duckdb
except ImportError:  # pragma: no cover
    duckdb = None
try:
    import lancedb
except ImportError:  # pragma: no cover
    lancedb = None

from python_docs_dataset import DEFAULT_VERSIONS, PythonDocQuery, load_python_docs_dataset


DEFAULT_DIMENSION = 1024
DEFAULT_TOP_K = 5
DEFAULT_DELETE_FRACTION = 0.10


def tokenize(text: str) -> list[str]:
    return re.findall(r"[a-z0-9]+", text.lower())


def embed_text(text: str, dimension: int) -> list[float]:
    vector = [0.0] * dimension
    for token in tokenize(text):
        digest = hashlib.blake2b(token.encode("utf-8"), digest_size=8).digest()
        index = int.from_bytes(digest[:4], "little") % dimension
        sign = 1.0 if (digest[4] & 1) == 0 else -1.0
        vector[index] += sign
    norm = math.sqrt(sum(value * value for value in vector))
    if norm == 0.0:
        raise ValueError(f"text produced an all-zero vector: {text!r}")
    return [value / norm for value in vector]


def cosine_similarity(lhs: list[float], rhs: list[float]) -> float:
    return float(sum(left * right for left, right in zip(lhs, rhs)))


def vector_to_blob(vector: list[float]) -> bytes:
    values = array("f", vector)
    return values.tobytes()


@lru_cache(maxsize=4096)
def decode_blob_vector(blob: bytes) -> tuple[float, ...]:
    values = array("f")
    values.frombytes(blob)
    return tuple(values)


def sqlite_dot_score(vector_blob: bytes, query_blob: bytes) -> float:
    document_vector = decode_blob_vector(bytes(vector_blob))
    query_vector = decode_blob_vector(bytes(query_blob))
    return float(sum(left * right for left, right in zip(document_vector, query_vector)))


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


def sql_string_literal(value: str) -> str:
    return "'" + value.replace("'", "''") + "'"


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


def prepare_documents(dimension: int, refresh: bool, cache_dir: Path) -> tuple[dict[str, Any], list[dict[str, Any]], list[PythonDocQuery]]:
    dataset = load_python_docs_dataset(cache_dir, versions=DEFAULT_VERSIONS, refresh=refresh)
    documents = [
        {
            "id": record.id,
            "vector": embed_text(record.text, dimension),
            "metadata": dict(record.metadata),
            "payload": record.payload,
        }
        for record in dataset.documents
    ]
    metadata = {
        "source_urls": dataset.source_urls,
        "downloaded_bytes_this_run": dataset.downloaded_bytes_this_run,
        "cached_archive_bytes": dataset.cached_archive_bytes,
        "cache_dir": str(dataset.cache_dir),
    }
    return metadata, documents, dataset.queries


def build_collection(documents: list[dict[str, Any]], *, dimension: int) -> tuple[br.Database, br.Collection, float]:
    start = time.perf_counter()
    database = br.connect()
    collection = database.create_collection(
        "python_docs",
        dimension=dimension,
        metric="cosine",
        metadata_schema={
            "product": br.string,
            "version": br.string,
            "section": br.string,
            "page": br.string,
        },
        capacity=len(documents),
    )
    collection.upsert(documents)
    ingest_seconds = time.perf_counter() - start
    return database, collection, ingest_seconds


def build_sqlite_backend(documents: list[dict[str, Any]]) -> tuple[sqlite3.Connection, float]:
    connection = sqlite3.connect(":memory:")
    connection.row_factory = sqlite3.Row
    connection.create_function("dot_score", 2, sqlite_dot_score)

    start = time.perf_counter()
    connection.executescript(
        """
        CREATE TABLE docs (
            id TEXT PRIMARY KEY,
            product TEXT NOT NULL,
            version TEXT NOT NULL,
            section TEXT NOT NULL,
            page TEXT NOT NULL,
            vector BLOB NOT NULL,
            payload TEXT NOT NULL
        );
        CREATE INDEX docs_filter_idx ON docs(product, version, section, id);
        """
    )
    connection.executemany(
        """
        INSERT INTO docs (id, product, version, section, page, vector, payload)
        VALUES (?, ?, ?, ?, ?, ?, ?)
        """,
        [
            (
                document["id"],
                document["metadata"]["product"],
                document["metadata"]["version"],
                document["metadata"]["section"],
                document["metadata"]["page"],
                sqlite3.Binary(vector_to_blob(document["vector"])),
                document["payload"],
            )
            for document in documents
        ],
    )
    ingest_seconds = time.perf_counter() - start
    return connection, ingest_seconds


def build_duckdb_backend(documents: list[dict[str, Any]], *, dimension: int) -> tuple[Any, float]:
    if duckdb is None:
        raise RuntimeError("duckdb is not installed; install with `pip install -e '.[benchmark]'`")

    connection = duckdb.connect(":memory:")
    vector_type = f"FLOAT[{dimension}]"

    start = time.perf_counter()
    connection.execute(
        f"""
        CREATE TABLE docs (
            id VARCHAR,
            product VARCHAR,
            version VARCHAR,
            section VARCHAR,
            page VARCHAR,
            vector {vector_type},
            payload VARCHAR
        )
        """
    )
    connection.executemany(
        "INSERT INTO docs VALUES (?, ?, ?, ?, ?, ?, ?)",
        [
            (
                document["id"],
                document["metadata"]["product"],
                document["metadata"]["version"],
                document["metadata"]["section"],
                document["metadata"]["page"],
                document["vector"],
                document["payload"],
            )
            for document in documents
        ],
    )
    ingest_seconds = time.perf_counter() - start
    return connection, ingest_seconds


def build_lancedb_backend(documents: list[dict[str, Any]], db_path: Path) -> tuple[Any, Any, float]:
    if lancedb is None:
        raise RuntimeError("lancedb is not installed; install with `pip install -e '.[benchmark]'`")

    if db_path.exists():
        shutil.rmtree(db_path)
    db_path.parent.mkdir(parents=True, exist_ok=True)

    database = lancedb.connect(str(db_path))
    rows = [
        {
            "id": document["id"],
            "vector": document["vector"],
            "product": document["metadata"]["product"],
            "version": document["metadata"]["version"],
            "section": document["metadata"]["section"],
            "page": document["metadata"]["page"],
            "payload": document["payload"],
        }
        for document in documents
    ]
    start = time.perf_counter()
    table = database.create_table("docs", data=rows, mode="overwrite")
    ingest_seconds = time.perf_counter() - start
    return database, table, ingest_seconds


def benchmark_search_scenario(
    name: str,
    collection: br.Collection,
    documents: list[dict[str, Any]],
    queries: list[PythonDocQuery],
    *,
    top_k: int,
    include_payload: bool = True,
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

    for index, query in enumerate(queries):
        query_vector = embed_text(query.text, DEFAULT_DIMENSION)

        start = time.perf_counter()
        hits = collection.search(
            query_vector=query_vector,
            top_k=top_k,
            where=query.where,
            include_payload=include_payload,
        )
        query_latencies_ms.append((time.perf_counter() - start) * 1000.0)

        start = time.perf_counter()
        baseline_hits = brute_force_search(documents, query_vector, query.where, top_k)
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
                    "hit_ids": hit_ids,
                    "baseline_ids": baseline_ids,
                }
            )

    query_count = len(queries)
    total_seconds = sum(query_latencies_ms) / 1000.0
    return {
        "name": name,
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
    documents: list[dict[str, Any]],
    queries: list[PythonDocQuery],
    *,
    top_k: int,
) -> dict[str, Any]:
    total_seconds = 0.0
    expected_top1_hits = 0
    agreement_hits = 0
    compliant_hits = 0
    total_hits = 0

    grouped: dict[str, list[PythonDocQuery]] = {}
    for query in queries:
        version = query.where["version"]
        grouped.setdefault(version, []).append(query)

    for version, version_queries in grouped.items():
        query_vectors = [embed_text(query.text, DEFAULT_DIMENSION) for query in version_queries]
        start = time.perf_counter()
        batch_hits = collection.batch_search(
            query_vectors=query_vectors,
            top_k=top_k,
            where=version_queries[0].where,
        )
        total_seconds += time.perf_counter() - start

        for query, query_vector, hits in zip(version_queries, query_vectors, batch_hits):
            baseline_hits = brute_force_search(documents, query_vector, query.where, top_k)
            hit_ids = [hit["id"] for hit in hits]
            baseline_ids = [hit["id"] for hit in baseline_hits]
            expected_top1_hits += bool(hit_ids) and hit_ids[0] == query.expected_id
            agreement_hits += hit_ids == baseline_ids
            for hit in hits:
                compliant_hits += metadata_matches(hit["metadata"], query.where)
                total_hits += 1

    query_count = len(queries)
    return {
        "name": "batch_versioned_library",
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


def benchmark_sqlite_scenario(
    connection: sqlite3.Connection,
    documents: list[dict[str, Any]],
    queries: list[PythonDocQuery],
    *,
    top_k: int,
) -> dict[str, Any]:
    query_latencies_ms: list[float] = []
    agreement_hits = 0
    expected_top1_hits = 0
    compliant_hits = 0
    total_hits = 0
    payload_bytes = 0
    sample_queries: list[dict[str, Any]] = []

    for index, query in enumerate(queries):
        query_vector = embed_text(query.text, DEFAULT_DIMENSION)
        query_blob = sqlite3.Binary(vector_to_blob(query_vector))

        start = time.perf_counter()
        rows = connection.execute(
            """
            SELECT id, product, version, section, page, payload, dot_score(vector, ?) AS score
            FROM docs
            WHERE product = ? AND version = ? AND section = ?
            ORDER BY score DESC, id ASC
            LIMIT ?
            """,
            (
                query_blob,
                query.where["product"],
                query.where["version"],
                query.where["section"],
                top_k,
            ),
        ).fetchall()
        query_latencies_ms.append((time.perf_counter() - start) * 1000.0)

        baseline_hits = brute_force_search(documents, query_vector, query.where, top_k)
        hit_ids = [row["id"] for row in rows]
        baseline_ids = [hit["id"] for hit in baseline_hits]
        agreement_hits += hit_ids == baseline_ids
        expected_top1_hits += bool(hit_ids) and hit_ids[0] == query.expected_id

        for row in rows:
            metadata = {
                "product": row["product"],
                "version": row["version"],
                "section": row["section"],
                "page": row["page"],
            }
            compliant_hits += metadata_matches(metadata, query.where)
            total_hits += 1
            payload_bytes += len(row["payload"].encode("utf-8"))

        if index < 3:
            sample_queries.append(
                {
                    "id": query.id,
                    "query": query.text,
                    "where": query.where,
                    "expected_id": query.expected_id,
                    "hit_ids": hit_ids,
                    "baseline_ids": baseline_ids,
                }
            )

    total_seconds = sum(query_latencies_ms) / 1000.0
    query_count = len(queries)
    return {
        "name": "sqlite_in_memory_versioned_library",
        "query_count": query_count,
        "metrics": {
            "p50_ms": percentile(query_latencies_ms, 0.50),
            "p95_ms": percentile(query_latencies_ms, 0.95),
            "p99_ms": percentile(query_latencies_ms, 0.99),
            "mean_ms": statistics.fmean(query_latencies_ms),
            "max_ms": max(query_latencies_ms) if query_latencies_ms else 0.0,
            "qps": query_count / total_seconds if total_seconds > 0 else 0.0,
            "exact_topk_agreement_rate": agreement_hits / query_count if query_count else 1.0,
            "expected_top1_rate": expected_top1_hits / query_count if query_count else 1.0,
            "filter_compliance_rate": compliant_hits / total_hits if total_hits else 1.0,
            "payload_bytes_returned": payload_bytes,
        },
        "sample_queries": sample_queries,
    }


def benchmark_duckdb_scenario(
    connection: Any,
    documents: list[dict[str, Any]],
    queries: list[PythonDocQuery],
    *,
    top_k: int,
    dimension: int,
) -> dict[str, Any]:
    query_latencies_ms: list[float] = []
    agreement_hits = 0
    expected_top1_hits = 0
    compliant_hits = 0
    total_hits = 0
    payload_bytes = 0
    sample_queries: list[dict[str, Any]] = []
    vector_cast = f"FLOAT[{dimension}]"

    for index, query in enumerate(queries):
        query_vector = embed_text(query.text, dimension)

        start = time.perf_counter()
        rows = connection.execute(
            f"""
            SELECT id, product, version, section, page, payload,
                   array_cosine_similarity(vector, ?::{vector_cast}) AS score
            FROM docs
            WHERE product = ? AND version = ? AND section = ?
            ORDER BY score DESC, id ASC
            LIMIT ?
            """,
            [
                query_vector,
                query.where["product"],
                query.where["version"],
                query.where["section"],
                top_k,
            ],
        ).fetchall()
        query_latencies_ms.append((time.perf_counter() - start) * 1000.0)

        baseline_hits = brute_force_search(documents, query_vector, query.where, top_k)
        hit_ids = [row[0] for row in rows]
        baseline_ids = [hit["id"] for hit in baseline_hits]
        agreement_hits += hit_ids == baseline_ids
        expected_top1_hits += bool(hit_ids) and hit_ids[0] == query.expected_id

        for row in rows:
            metadata = {
                "product": row[1],
                "version": row[2],
                "section": row[3],
                "page": row[4],
            }
            compliant_hits += metadata_matches(metadata, query.where)
            total_hits += 1
            payload_bytes += len(row[5].encode("utf-8"))

        if index < 3:
            sample_queries.append(
                {
                    "id": query.id,
                    "query": query.text,
                    "where": query.where,
                    "expected_id": query.expected_id,
                    "hit_ids": hit_ids,
                    "baseline_ids": baseline_ids,
                }
            )

    total_seconds = sum(query_latencies_ms) / 1000.0
    query_count = len(queries)
    return {
        "name": "duckdb_in_memory_versioned_library",
        "query_count": query_count,
        "metrics": {
            "p50_ms": percentile(query_latencies_ms, 0.50),
            "p95_ms": percentile(query_latencies_ms, 0.95),
            "p99_ms": percentile(query_latencies_ms, 0.99),
            "mean_ms": statistics.fmean(query_latencies_ms),
            "max_ms": max(query_latencies_ms) if query_latencies_ms else 0.0,
            "qps": query_count / total_seconds if total_seconds > 0 else 0.0,
            "exact_topk_agreement_rate": agreement_hits / query_count if query_count else 1.0,
            "expected_top1_rate": expected_top1_hits / query_count if query_count else 1.0,
            "filter_compliance_rate": compliant_hits / total_hits if total_hits else 1.0,
            "payload_bytes_returned": payload_bytes,
        },
        "sample_queries": sample_queries,
    }


def benchmark_lancedb_scenario(
    table: Any,
    documents: list[dict[str, Any]],
    queries: list[PythonDocQuery],
    *,
    top_k: int,
) -> dict[str, Any]:
    query_latencies_ms: list[float] = []
    agreement_hits = 0
    expected_top1_hits = 0
    compliant_hits = 0
    total_hits = 0
    payload_bytes = 0
    sample_queries: list[dict[str, Any]] = []

    for index, query in enumerate(queries):
        query_vector = embed_text(query.text, DEFAULT_DIMENSION)
        where = " AND ".join(
            f"{field} = {sql_string_literal(value)}"
            for field, value in query.where.items()
        )

        start = time.perf_counter()
        rows = (
            table.search(query_vector)
            .metric("cosine")
            .where(where, prefilter=True)
            .limit(top_k)
            .to_list()
        )
        query_latencies_ms.append((time.perf_counter() - start) * 1000.0)

        baseline_hits = brute_force_search(documents, query_vector, query.where, top_k)
        hit_ids = [row["id"] for row in rows]
        baseline_ids = [hit["id"] for hit in baseline_hits]
        agreement_hits += hit_ids == baseline_ids
        expected_top1_hits += bool(hit_ids) and hit_ids[0] == query.expected_id

        for row in rows:
            metadata = {
                "product": row["product"],
                "version": row["version"],
                "section": row["section"],
                "page": row["page"],
            }
            compliant_hits += metadata_matches(metadata, query.where)
            total_hits += 1
            payload_bytes += len(row["payload"].encode("utf-8"))

        if index < 3:
            sample_queries.append(
                {
                    "id": query.id,
                    "query": query.text,
                    "where": query.where,
                    "expected_id": query.expected_id,
                    "hit_ids": hit_ids,
                    "baseline_ids": baseline_ids,
                }
            )

    total_seconds = sum(query_latencies_ms) / 1000.0
    query_count = len(queries)
    return {
        "name": "lancedb_local_versioned_library",
        "query_count": query_count,
        "metrics": {
            "p50_ms": percentile(query_latencies_ms, 0.50),
            "p95_ms": percentile(query_latencies_ms, 0.95),
            "p99_ms": percentile(query_latencies_ms, 0.99),
            "mean_ms": statistics.fmean(query_latencies_ms),
            "max_ms": max(query_latencies_ms) if query_latencies_ms else 0.0,
            "qps": query_count / total_seconds if total_seconds > 0 else 0.0,
            "exact_topk_agreement_rate": agreement_hits / query_count if query_count else 1.0,
            "expected_top1_rate": expected_top1_hits / query_count if query_count else 1.0,
            "filter_compliance_rate": compliant_hits / total_hits if total_hits else 1.0,
            "payload_bytes_returned": payload_bytes,
        },
        "sample_queries": sample_queries,
    }


def build_delete_ids(documents: list[dict[str, Any]], queries: list[PythonDocQuery], fraction: float) -> list[str]:
    protected_ids = {query.expected_id for query in queries}
    candidates = [document["id"] for document in documents if document["id"] not in protected_ids]
    delete_count = max(1, int(len(documents) * fraction))
    return candidates[:delete_count]


def benchmark_after_delete(
    documents: list[dict[str, Any]],
    queries: list[PythonDocQuery],
    *,
    dimension: int,
    top_k: int,
    delete_fraction: float,
) -> dict[str, Any]:
    database, collection, ingest_seconds = build_collection(documents, dimension=dimension)
    try:
        delete_ids = build_delete_ids(documents, queries, delete_fraction)
        collection.delete(delete_ids)
        survivors = [document for document in documents if document["id"] not in set(delete_ids)]
        scenario = benchmark_search_scenario(
            "search_versioned_library_after_delete",
            collection,
            survivors,
            queries,
            top_k=top_k,
        )
        scenario["metrics"]["deleted_fraction"] = delete_fraction
        scenario["metrics"]["deleted_records"] = len(delete_ids)
        scenario["metrics"]["rebuild_ingest_seconds"] = ingest_seconds
        return scenario
    finally:
        database.close()


def build_artifact(
    dataset_metadata: dict[str, Any],
    documents: list[dict[str, Any]],
    queries: list[PythonDocQuery],
    *,
    ingest_seconds: float,
    search_scenario: dict[str, Any],
    batch_scenario: dict[str, Any],
    delete_scenario: dict[str, Any],
    sqlite_ingest_seconds: float,
    sqlite_scenario: dict[str, Any],
    comparator_entries: list[dict[str, Any]],
) -> dict[str, Any]:
    library_path = str(br_api._shared_library_path())
    benchmark_mode = "debug" if "/debug/" in library_path else "release"
    return {
        "benchmark_name": "balarama_python_docs_vector",
        "benchmark_mode": benchmark_mode,
        "native_lib": library_path,
        "dataset": {
            "name": "python_docs_public",
            "versions": list(DEFAULT_VERSIONS),
            "rows": len(documents),
            "dimension": DEFAULT_DIMENSION,
            "metric": "cosine",
            "query_count": len(queries),
            "source_urls": dataset_metadata["source_urls"],
            "downloaded_bytes_this_run": dataset_metadata["downloaded_bytes_this_run"],
            "cached_archive_bytes": dataset_metadata["cached_archive_bytes"],
            "cache_dir": dataset_metadata["cache_dir"],
        },
        "ingest": {
            "seconds": ingest_seconds,
            "rows_per_second": len(documents) / ingest_seconds if ingest_seconds > 0 else 0.0,
        },
        "scenarios": [
            search_scenario,
            batch_scenario,
            delete_scenario,
        ],
        "comparators": comparator_entries,
    }


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Benchmark the Balarama Python vector path on the public Python docs corpus."
    )
    parser.add_argument(
        "--output",
        default="artifacts/benchmarks/python_docs_benchmark.json",
        help="Path to the JSON artifact to write.",
    )
    parser.add_argument(
        "--cache-dir",
        default="artifacts/datasets/python-docs",
        help="Directory used for downloaded docs archives.",
    )
    parser.add_argument(
        "--refresh",
        action="store_true",
        help="Redownload the docs archives even if they already exist in the cache.",
    )
    parser.add_argument(
        "--top-k",
        type=int,
        default=DEFAULT_TOP_K,
        help="Top-k value for search scenarios.",
    )
    parser.add_argument(
        "--with-lancedb",
        action="store_true",
        help="Run the optional LanceDB comparator if the dependency is installed.",
    )
    parser.add_argument(
        "--with-duckdb",
        action="store_true",
        help="Run the optional DuckDB comparator if the dependency is installed.",
    )
    parser.add_argument(
        "--lancedb-path",
        default="artifacts/datasets/lancedb-python-docs",
        help="Directory used for the temporary local LanceDB database.",
    )
    return parser.parse_args()


def main() -> None:
    args = parse_args()
    cache_dir = Path(args.cache_dir)
    dataset_metadata, documents, queries = prepare_documents(DEFAULT_DIMENSION, args.refresh, cache_dir)

    database, collection, ingest_seconds = build_collection(documents, dimension=DEFAULT_DIMENSION)
    sqlite_connection, sqlite_ingest_seconds = build_sqlite_backend(documents)
    comparator_entries = [
        {
            "name": "sqlite_in_memory",
            "ingest": {
                "seconds": sqlite_ingest_seconds,
                "rows_per_second": len(documents) / sqlite_ingest_seconds if sqlite_ingest_seconds > 0 else 0.0,
            },
        }
    ]
    try:
        search_scenario = benchmark_search_scenario(
            "search_versioned_library",
            collection,
            documents,
            queries,
            top_k=args.top_k,
        )
        batch_scenario = benchmark_batch_scenario(collection, documents, queries, top_k=args.top_k)
        sqlite_scenario = benchmark_sqlite_scenario(sqlite_connection, documents, queries, top_k=args.top_k)
        comparator_entries[0]["scenario"] = sqlite_scenario
    finally:
        database.close()
        sqlite_connection.close()

    lancedb_ingest_seconds = None
    lancedb_scenario = None
    if args.with_lancedb:
        lancedb_database, lancedb_table, lancedb_ingest_seconds = build_lancedb_backend(
            documents,
            Path(args.lancedb_path),
        )
        try:
            lancedb_scenario = benchmark_lancedb_scenario(
                lancedb_table,
                documents,
                queries,
                top_k=args.top_k,
            )
        finally:
            del lancedb_table
            del lancedb_database
        comparator_entries.append(
            {
                "name": "lancedb_local",
                "ingest": {
                    "seconds": lancedb_ingest_seconds,
                    "rows_per_second": len(documents) / lancedb_ingest_seconds if lancedb_ingest_seconds > 0 else 0.0,
                },
                "scenario": lancedb_scenario,
            }
        )

    duckdb_ingest_seconds = None
    duckdb_scenario = None
    if args.with_duckdb:
        duckdb_connection, duckdb_ingest_seconds = build_duckdb_backend(
            documents,
            dimension=DEFAULT_DIMENSION,
        )
        try:
            duckdb_scenario = benchmark_duckdb_scenario(
                duckdb_connection,
                documents,
                queries,
                top_k=args.top_k,
                dimension=DEFAULT_DIMENSION,
            )
        finally:
            duckdb_connection.close()
        comparator_entries.append(
            {
                "name": "duckdb_in_memory",
                "ingest": {
                    "seconds": duckdb_ingest_seconds,
                    "rows_per_second": len(documents) / duckdb_ingest_seconds if duckdb_ingest_seconds > 0 else 0.0,
                },
                "scenario": duckdb_scenario,
            }
        )

    delete_scenario = benchmark_after_delete(
        documents,
        queries,
        dimension=DEFAULT_DIMENSION,
        top_k=args.top_k,
        delete_fraction=DEFAULT_DELETE_FRACTION,
    )

    artifact = build_artifact(
        dataset_metadata,
        documents,
        queries,
        ingest_seconds=ingest_seconds,
        search_scenario=search_scenario,
        batch_scenario=batch_scenario,
        delete_scenario=delete_scenario,
        sqlite_ingest_seconds=sqlite_ingest_seconds,
        sqlite_scenario=sqlite_scenario,
        comparator_entries=comparator_entries,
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

    batch_metrics = batch_scenario["metrics"]
    print(f"batch_total_ms={batch_metrics['total_ms']:.6f}")
    print(f"batch_per_query_ms={batch_metrics['per_query_ms']:.6f}")
    print(f"batch_qps={batch_metrics['qps']:.2f}")

    delete_metrics = delete_scenario["metrics"]
    print(f"after_delete_p95_ms={delete_metrics['p95_ms']:.6f}")
    print(f"after_delete_deleted_records={delete_metrics['deleted_records']}")

    sqlite_metrics = sqlite_scenario["metrics"]
    print(f"sqlite_ingest_seconds={sqlite_ingest_seconds:.6f}")
    print(f"sqlite_search_p50_ms={sqlite_metrics['p50_ms']:.6f}")
    print(f"sqlite_search_p95_ms={sqlite_metrics['p95_ms']:.6f}")
    print(f"sqlite_search_exact_topk_agreement_rate={sqlite_metrics['exact_topk_agreement_rate']:.6f}")
    if lancedb_scenario is not None and lancedb_ingest_seconds is not None:
        lancedb_metrics = lancedb_scenario["metrics"]
        print(f"lancedb_ingest_seconds={lancedb_ingest_seconds:.6f}")
        print(f"lancedb_search_p50_ms={lancedb_metrics['p50_ms']:.6f}")
        print(f"lancedb_search_p95_ms={lancedb_metrics['p95_ms']:.6f}")
        print(f"lancedb_search_exact_topk_agreement_rate={lancedb_metrics['exact_topk_agreement_rate']:.6f}")
    if duckdb_scenario is not None and duckdb_ingest_seconds is not None:
        duckdb_metrics = duckdb_scenario["metrics"]
        print(f"duckdb_ingest_seconds={duckdb_ingest_seconds:.6f}")
        print(f"duckdb_search_p50_ms={duckdb_metrics['p50_ms']:.6f}")
        print(f"duckdb_search_p95_ms={duckdb_metrics['p95_ms']:.6f}")
        print(f"duckdb_search_exact_topk_agreement_rate={duckdb_metrics['exact_topk_agreement_rate']:.6f}")
    print(f"artifact_path={output_path}")


if __name__ == "__main__":
    main()
