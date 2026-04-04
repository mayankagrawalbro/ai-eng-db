from __future__ import annotations

from array import array
from dataclasses import dataclass
import hashlib
import json
import math
import re
import sqlite3
import urllib.parse
import urllib.request
from pathlib import Path
from typing import Any, Iterator

try:
    import pyarrow.parquet as pq
except ImportError as exc:  # pragma: no cover
    raise RuntimeError(
        "pyarrow is required for the CodeSearchNet benchmark; install with `pip install -e '.[benchmark]'`"
    ) from exc


OFFICIAL_SOURCE_URL = "https://github.com/github/CodeSearchNet"
DATASET_NAME = "claudios/code_search_net"
DATASET_CONFIG = "python"
DATASET_MANIFEST_URL = "https://datasets-server.huggingface.co/parquet"
USER_AGENT = "balarama-benchmark/0.1"

DEFAULT_DIMENSION = 128
DEFAULT_QUERY_COUNT = 100
DEFAULT_TOP_REPOS = 20
DEFAULT_MIN_REPO_SIZE = 100
DEFAULT_BATCH_SIZE = 2000
DEFAULT_SPLITS = ("train", "validation", "test")
REQUIRED_METADATA_KEYS = (
    "official_source_url",
    "dataset_name",
    "dataset_config",
    "manifest_url",
    "manifest_path",
    "dimension",
    "max_rows",
    "row_count",
    "cached_dataset_bytes",
    "split_counts",
)

_TOKEN_RE = re.compile(r"[a-z0-9]+")
_WHITESPACE_RE = re.compile(r"\s+")


@dataclass(frozen=True)
class CodeSearchNetPythonQuery:
    id: str
    text: str
    where: dict[str, str]
    expected_id: str
    expected_repo: str
    expected_path: str
    expected_func_name: str


@dataclass(frozen=True)
class CodeSearchNetPythonDataset:
    db_path: Path
    cache_dir: Path
    manifest_path: Path
    source_urls: dict[str, Any]
    row_count: int
    query_count: int
    dimension: int
    queries: list[CodeSearchNetPythonQuery]
    downloaded_bytes_this_run: int
    cached_dataset_bytes: int
    max_rows: int | None
    split_counts: dict[str, int]


def tokenize(text: str) -> list[str]:
    return _TOKEN_RE.findall(text.lower())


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


def vector_to_blob(vector: list[float]) -> bytes:
    values = array("f", vector)
    return values.tobytes()


def blob_to_array(blob: bytes) -> array:
    values = array("f")
    values.frombytes(blob)
    return values


def _compact_text(text: str | None) -> str:
    if not text:
        return ""
    return _WHITESPACE_RE.sub(" ", text).strip()


def _record_id(repository_name: str, path: str, func_name: str, url: str) -> str:
    digest_input = f"{repository_name}\n{path}\n{func_name}\n{url}"
    digest = hashlib.blake2b(digest_input.encode("utf-8"), digest_size=12).hexdigest()
    return f"codesearchnet-python:{digest}"


def _document_text(query_text: str, func_name: str, path: str, code: str) -> str:
    code_preview = _compact_text(code)[:2048]
    return f"{query_text} {query_text} {func_name.replace('.', ' ')} {path} {code_preview}".strip()


def _payload(func_name: str, path: str, url: str) -> str:
    payload = f"{func_name} {path} {url}".strip()
    return payload[:320]


def _request(url: str) -> urllib.request.Request:
    return urllib.request.Request(url, headers={"User-Agent": USER_AGENT})


def _load_json(url: str) -> tuple[dict[str, Any], bytes]:
    with urllib.request.urlopen(_request(url)) as response:
        payload = response.read()
    return json.loads(payload.decode("utf-8")), payload


def _download(url: str, destination: Path, *, refresh: bool = False) -> int:
    destination.parent.mkdir(parents=True, exist_ok=True)
    if destination.exists() and not refresh:
        return 0
    with urllib.request.urlopen(_request(url)) as response:
        data = response.read()
    destination.write_bytes(data)
    return len(data)


def _load_manifest(cache_dir: Path, *, refresh: bool = False) -> tuple[dict[str, Any], Path, int]:
    cache_dir.mkdir(parents=True, exist_ok=True)
    manifest_path = cache_dir / "parquet_manifest.json"
    manifest_query = urllib.parse.urlencode({"dataset": DATASET_NAME, "config": DATASET_CONFIG})
    manifest_url = f"{DATASET_MANIFEST_URL}?{manifest_query}"
    downloaded_bytes = 0

    if refresh or not manifest_path.exists():
        manifest_data, payload = _load_json(manifest_url)
        manifest_path.write_bytes(payload)
        downloaded_bytes += len(payload)
    else:
        manifest_data = json.loads(manifest_path.read_text(encoding="utf-8"))

    manifest_data["_manifest_url"] = manifest_url
    return manifest_data, manifest_path, downloaded_bytes


def _download_parquet_files(cache_dir: Path, manifest_data: dict[str, Any], *, refresh: bool = False) -> tuple[list[dict[str, Any]], int, int]:
    parquet_root = cache_dir / "parquet"
    downloaded_bytes = 0
    entries: list[dict[str, Any]] = []

    for entry in manifest_data["parquet_files"]:
        split = entry["split"]
        if split not in DEFAULT_SPLITS:
            continue
        local_path = parquet_root / split / entry["filename"]
        downloaded_bytes += _download(entry["url"], local_path, refresh=refresh)
        entries.append(
            {
                "split": split,
                "url": entry["url"],
                "filename": entry["filename"],
                "local_path": str(local_path),
            }
        )

    cached_dataset_bytes = sum(Path(entry["local_path"]).stat().st_size for entry in entries)
    return entries, downloaded_bytes, cached_dataset_bytes


def _prepared_db_path(cache_dir: Path, *, dimension: int, max_rows: int | None) -> Path:
    row_label = "full" if max_rows is None else f"m{max_rows}"
    return cache_dir / f"codesearchnet_python_d{dimension}_{row_label}.sqlite3"


def _remove_sqlite_files(db_path: Path) -> None:
    for suffix in ("", "-wal", "-shm"):
        candidate = Path(str(db_path) + suffix)
        if candidate.exists():
            candidate.unlink()


def _iter_parquet_rows(parquet_entries: list[dict[str, Any]]) -> Iterator[tuple[str, dict[str, Any]]]:
    columns = [
        "repository_name",
        "func_path_in_repository",
        "func_name",
        "func_code_string",
        "whole_func_string",
        "func_documentation_string",
        "func_code_url",
    ]
    split_order = {"test": 0, "validation": 1, "train": 2}
    ordered = sorted(parquet_entries, key=lambda entry: (split_order[entry["split"]], entry["filename"]))
    for entry in ordered:
        parquet = pq.ParquetFile(entry["local_path"])
        for batch in parquet.iter_batches(batch_size=1024, columns=columns):
            for row in batch.to_pylist():
                yield entry["split"], row


def _configure_sqlite(connection: sqlite3.Connection) -> None:
    connection.execute("PRAGMA journal_mode = MEMORY")
    connection.execute("PRAGMA synchronous = OFF")
    connection.execute("PRAGMA temp_store = MEMORY")
    connection.execute("PRAGMA cache_size = -200000")


def _create_schema(connection: sqlite3.Connection) -> None:
    connection.executescript(
        """
        DROP TABLE IF EXISTS metadata;
        DROP TABLE IF EXISTS docs;
        DROP TABLE IF EXISTS queries;

        CREATE TABLE metadata (
            key TEXT PRIMARY KEY,
            value TEXT NOT NULL
        );

        CREATE TABLE docs (
            id TEXT PRIMARY KEY,
            repo TEXT NOT NULL,
            path TEXT NOT NULL,
            partition TEXT NOT NULL,
            func_name TEXT NOT NULL,
            query_text TEXT NOT NULL,
            vector BLOB NOT NULL,
            payload TEXT NOT NULL
        );

        CREATE TABLE queries (
            query_id TEXT PRIMARY KEY,
            query_text TEXT NOT NULL,
            repo TEXT NOT NULL,
            expected_id TEXT NOT NULL,
            expected_path TEXT NOT NULL,
            expected_func_name TEXT NOT NULL
        );

        CREATE INDEX docs_repo_idx ON docs(repo, id);
        CREATE INDEX docs_partition_repo_idx ON docs(partition, repo, id);
        """
    )


def _insert_metadata(connection: sqlite3.Connection, metadata: dict[str, str]) -> None:
    connection.executemany(
        "INSERT OR REPLACE INTO metadata (key, value) VALUES (?, ?)",
        list(metadata.items()),
    )


def _build_prepared_docs_db(
    db_path: Path,
    parquet_entries: list[dict[str, Any]],
    *,
    dimension: int,
    max_rows: int | None,
    source_urls: dict[str, Any],
    manifest_path: Path,
    cached_dataset_bytes: int,
) -> None:
    db_path.parent.mkdir(parents=True, exist_ok=True)
    _remove_sqlite_files(db_path)

    connection = sqlite3.connect(db_path)
    try:
        _configure_sqlite(connection)
        _create_schema(connection)

        batch: list[tuple[str, str, str, str, str, str, bytes, str]] = []
        inserted = 0
        split_counts: dict[str, int] = {split: 0 for split in DEFAULT_SPLITS}

        for partition, row in _iter_parquet_rows(parquet_entries):
            query_text = _compact_text(row.get("func_documentation_string"))
            if not query_text:
                continue

            path = _compact_text(row.get("func_path_in_repository"))
            repo = _compact_text(row.get("repository_name"))
            func_name = _compact_text(row.get("func_name"))
            code = row.get("func_code_string") or row.get("whole_func_string") or ""
            url = _compact_text(row.get("func_code_url"))
            if not path or not repo or not func_name or not url:
                continue

            document_vector = embed_text(_document_text(query_text, func_name, path, code), dimension)
            batch.append(
                (
                    _record_id(repo, path, func_name, url),
                    repo,
                    path,
                    partition,
                    func_name,
                    query_text,
                    vector_to_blob(document_vector),
                    _payload(func_name, path, url),
                )
            )
            inserted += 1
            split_counts[partition] += 1

            if len(batch) >= 1000:
                connection.executemany(
                    """
                    INSERT INTO docs (
                        id,
                        repo,
                        path,
                        partition,
                        func_name,
                        query_text,
                        vector,
                        payload
                    )
                    VALUES (?, ?, ?, ?, ?, ?, ?, ?)
                    """,
                    batch,
                )
                connection.commit()
                batch.clear()

            if max_rows is not None and inserted >= max_rows:
                break

        if batch:
            connection.executemany(
                """
                INSERT INTO docs (
                    id,
                    repo,
                    path,
                    partition,
                    func_name,
                    query_text,
                    vector,
                    payload
                )
                VALUES (?, ?, ?, ?, ?, ?, ?, ?)
                """,
                batch,
            )
            connection.commit()

        _insert_metadata(
            connection,
            {
                "official_source_url": OFFICIAL_SOURCE_URL,
                "dataset_name": DATASET_NAME,
                "dataset_config": DATASET_CONFIG,
                "manifest_url": source_urls["manifest_url"],
                "manifest_path": str(manifest_path),
                "dimension": str(dimension),
                "max_rows": "full" if max_rows is None else str(max_rows),
                "row_count": str(inserted),
                "cached_dataset_bytes": str(cached_dataset_bytes),
                "split_counts": json.dumps(split_counts, sort_keys=True),
            },
        )
        connection.commit()
    finally:
        connection.close()


def _eligible_query_text(text: str) -> bool:
    token_count = len(tokenize(text))
    return 4 <= token_count <= 18


def _refresh_queries(
    connection: sqlite3.Connection,
    *,
    max_queries: int,
    top_repos: int,
    min_repo_size: int,
) -> list[CodeSearchNetPythonQuery]:
    connection.execute("DELETE FROM queries")

    repo_rows = connection.execute(
        """
        SELECT repo, COUNT(*) AS row_count
        FROM docs
        GROUP BY repo
        HAVING COUNT(*) >= ?
        ORDER BY row_count DESC, repo ASC
        LIMIT ?
        """,
        (min_repo_size, top_repos),
    ).fetchall()
    selected_repos = [row[0] for row in repo_rows]
    if not selected_repos:
        raise RuntimeError("could not find enough repositories to build CodeSearchNet queries")

    per_repo_candidates: dict[str, list[sqlite3.Row]] = {}
    for repo in selected_repos:
        seen_queries: set[str] = set()
        candidates: list[sqlite3.Row] = []
        rows = connection.execute(
            """
            SELECT id, query_text, path, func_name
            FROM docs
            WHERE repo = ? AND partition = 'test'
            ORDER BY id ASC
            """,
            (repo,),
        ).fetchall()
        for row in rows:
            normalized = " ".join(tokenize(row["query_text"]))
            if not normalized or normalized in seen_queries:
                continue
            if not _eligible_query_text(row["query_text"]):
                continue
            seen_queries.add(normalized)
            candidates.append(row)
        if candidates:
            per_repo_candidates[repo] = candidates

    ordered_queries: list[CodeSearchNetPythonQuery] = []
    repo_cycle = [repo for repo in selected_repos if repo in per_repo_candidates]
    round_index = 0
    while repo_cycle and len(ordered_queries) < max_queries:
        repo = repo_cycle[round_index % len(repo_cycle)]
        candidates = per_repo_candidates[repo]
        if candidates:
            row = candidates.pop(0)
            ordered_queries.append(
                CodeSearchNetPythonQuery(
                    id=f"codesearchnet-python:q{len(ordered_queries) + 1:03d}",
                    text=row["query_text"],
                    where={"repo": repo},
                    expected_id=row["id"],
                    expected_repo=repo,
                    expected_path=row["path"],
                    expected_func_name=row["func_name"],
                )
            )
        if not candidates:
            repo_cycle.remove(repo)
            if not repo_cycle:
                break
            round_index -= 1
        round_index += 1

    if not ordered_queries:
        raise RuntimeError("could not build any CodeSearchNet queries from the cached dataset")

    connection.executemany(
        """
        INSERT INTO queries (
            query_id,
            query_text,
            repo,
            expected_id,
            expected_path,
            expected_func_name
        )
        VALUES (?, ?, ?, ?, ?, ?)
        """,
        [
            (
                query.id,
                query.text,
                query.where["repo"],
                query.expected_id,
                query.expected_path,
                query.expected_func_name,
            )
            for query in ordered_queries
        ],
    )
    _insert_metadata(
        connection,
        {
            "query_count": str(len(ordered_queries)),
            "top_repos": str(top_repos),
            "min_repo_size": str(min_repo_size),
        },
    )
    connection.commit()
    return ordered_queries


def _load_queries(connection: sqlite3.Connection) -> list[CodeSearchNetPythonQuery]:
    rows = connection.execute(
        """
        SELECT query_id, query_text, repo, expected_id, expected_path, expected_func_name
        FROM queries
        ORDER BY query_id ASC
        """
    ).fetchall()
    return [
        CodeSearchNetPythonQuery(
            id=row["query_id"],
            text=row["query_text"],
            where={"repo": row["repo"]},
            expected_id=row["expected_id"],
            expected_repo=row["repo"],
            expected_path=row["expected_path"],
            expected_func_name=row["expected_func_name"],
        )
        for row in rows
    ]


def _load_metadata(connection: sqlite3.Connection) -> dict[str, str]:
    return {row["key"]: row["value"] for row in connection.execute("SELECT key, value FROM metadata")}


def prepare_codesearchnet_python_dataset(
    cache_dir: Path,
    *,
    refresh: bool = False,
    rebuild: bool = False,
    dimension: int = DEFAULT_DIMENSION,
    max_rows: int | None = None,
    max_queries: int = DEFAULT_QUERY_COUNT,
    top_repos: int = DEFAULT_TOP_REPOS,
    min_repo_size: int = DEFAULT_MIN_REPO_SIZE,
) -> CodeSearchNetPythonDataset:
    manifest_data, manifest_path, manifest_downloaded_bytes = _load_manifest(cache_dir, refresh=refresh)
    parquet_entries, parquet_downloaded_bytes, cached_dataset_bytes = _download_parquet_files(
        cache_dir,
        manifest_data,
        refresh=refresh,
    )
    db_path = _prepared_db_path(cache_dir, dimension=dimension, max_rows=max_rows)
    source_urls = {
        "official": OFFICIAL_SOURCE_URL,
        "manifest_url": manifest_data["_manifest_url"],
        "parquet_files": {
            split: [entry["url"] for entry in parquet_entries if entry["split"] == split]
            for split in DEFAULT_SPLITS
        },
    }

    def ensure_prepared_db() -> None:
        _build_prepared_docs_db(
            db_path,
            parquet_entries,
            dimension=dimension,
            max_rows=max_rows,
            source_urls=source_urls,
            manifest_path=manifest_path,
            cached_dataset_bytes=cached_dataset_bytes,
        )

    if rebuild or not db_path.exists():
        ensure_prepared_db()

    for attempt in range(2):
        connection = sqlite3.connect(db_path)
        connection.row_factory = sqlite3.Row
        try:
            metadata = _load_metadata(connection)
            if any(key not in metadata for key in REQUIRED_METADATA_KEYS):
                raise sqlite3.DatabaseError("prepared CodeSearchNet cache is missing required metadata")

            queries = _load_queries(connection)
            if len(queries) != max_queries:
                queries = _refresh_queries(
                    connection,
                    max_queries=max_queries,
                    top_repos=top_repos,
                    min_repo_size=min_repo_size,
                )
                metadata = _load_metadata(connection)

            row_count = int(metadata["row_count"])
            split_counts = json.loads(metadata["split_counts"])
            return CodeSearchNetPythonDataset(
                db_path=db_path,
                cache_dir=cache_dir,
                manifest_path=manifest_path,
                source_urls=source_urls,
                row_count=row_count,
                query_count=len(queries),
                dimension=dimension,
                queries=queries,
                downloaded_bytes_this_run=manifest_downloaded_bytes + parquet_downloaded_bytes,
                cached_dataset_bytes=cached_dataset_bytes,
                max_rows=max_rows,
                split_counts=split_counts,
            )
        except sqlite3.DatabaseError:
            connection.close()
            if attempt == 0:
                ensure_prepared_db()
                continue
            raise
        finally:
            if connection:
                connection.close()

    raise RuntimeError("unreachable CodeSearchNet dataset state")


def iter_document_batches(db_path: Path, *, batch_size: int = DEFAULT_BATCH_SIZE) -> Iterator[list[dict[str, Any]]]:
    connection = sqlite3.connect(db_path)
    connection.row_factory = sqlite3.Row
    try:
        cursor = connection.execute(
            """
            SELECT id, repo, path, partition, func_name, vector, payload
            FROM docs
            ORDER BY id ASC
            """
        )
        while True:
            rows = cursor.fetchmany(batch_size)
            if not rows:
                break
            batch = []
            for row in rows:
                batch.append(
                    {
                        "id": row["id"],
                        "vector": blob_to_array(row["vector"]),
                        "metadata": {
                            "repo": row["repo"],
                            "path": row["path"],
                            "partition": row["partition"],
                            "func_name": row["func_name"],
                        },
                        "payload": row["payload"],
                    }
                )
            yield batch
    finally:
        connection.close()


def load_repo_documents(db_path: Path, repo: str) -> list[dict[str, Any]]:
    connection = sqlite3.connect(db_path)
    connection.row_factory = sqlite3.Row
    try:
        rows = connection.execute(
            """
            SELECT id, repo, path, partition, func_name, vector, payload
            FROM docs
            WHERE repo = ?
            ORDER BY id ASC
            """,
            (repo,),
        ).fetchall()
        return [
            {
                "id": row["id"],
                "vector": blob_to_array(row["vector"]),
                "metadata": {
                    "repo": row["repo"],
                    "path": row["path"],
                    "partition": row["partition"],
                    "func_name": row["func_name"],
                },
                "payload": row["payload"],
            }
            for row in rows
        ]
    finally:
        connection.close()
