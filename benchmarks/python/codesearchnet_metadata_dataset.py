from __future__ import annotations

import csv
from dataclasses import dataclass
import json
import re
import urllib.parse
import urllib.request
from pathlib import Path
from typing import Any, Iterator

try:
    import pyarrow.parquet as pq
except ImportError as exc:  # pragma: no cover
    raise RuntimeError(
        "pyarrow is required for the CodeSearchNet metadata benchmark; install with `pip install -e '.[benchmark]'`"
    ) from exc


OFFICIAL_SOURCE_URL = "https://github.com/github/CodeSearchNet"
DATASET_NAME = "claudios/code_search_net"
DATASET_MANIFEST_URL = "https://datasets-server.huggingface.co/parquet"
USER_AGENT = "balarama-hybrid-benchmark/0.1"

LANGUAGE_CONFIGS = ("python", "java", "javascript", "ruby", "go", "php")
DEFAULT_SPLITS = ("train", "validation", "test")
DEFAULT_MAX_ROWS = 1_000_000

_WHITESPACE_RE = re.compile(r"\s+")


@dataclass(frozen=True)
class CodeSearchNetMetadataDataset:
    csv_path: Path
    metadata_path: Path
    manifest_paths: dict[str, Path]
    source_urls: dict[str, Any]
    row_count: int
    max_rows: int
    language_counts: dict[str, int]
    split_counts: dict[str, int]
    downloaded_bytes_this_run: int
    cached_dataset_bytes: int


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


def _load_manifest(
    cache_dir: Path,
    *,
    language: str,
    refresh: bool = False,
) -> tuple[dict[str, Any], Path, int]:
    language_dir = cache_dir / language
    language_dir.mkdir(parents=True, exist_ok=True)
    manifest_path = language_dir / "parquet_manifest.json"
    manifest_query = urllib.parse.urlencode({"dataset": DATASET_NAME, "config": language})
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


def _download_parquet_files(
    cache_dir: Path,
    *,
    language: str,
    manifest_data: dict[str, Any],
    refresh: bool = False,
) -> tuple[list[dict[str, Any]], int, int]:
    parquet_root = cache_dir / language / "parquet"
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
                "language": language,
                "split": split,
                "url": entry["url"],
                "filename": entry["filename"],
                "local_path": str(local_path),
            }
        )

    cached_dataset_bytes = sum(Path(entry["local_path"]).stat().st_size for entry in entries)
    return entries, downloaded_bytes, cached_dataset_bytes


def _compact_text(text: str | None) -> str:
    if not text:
        return ""
    return _WHITESPACE_RE.sub(" ", text).strip()


def _code_text(row: dict[str, Any]) -> str:
    return row.get("func_code_string") or row.get("whole_func_string") or ""


def _code_line_count(code: str) -> int:
    stripped = code.strip()
    if not stripped:
        return 0
    return stripped.count("\n") + 1


def _path_depth(path: str) -> int:
    if not path:
        return 0
    return sum(1 for part in path.split("/") if part)


def _iter_parquet_rows(parquet_entries: list[dict[str, Any]]) -> Iterator[tuple[str, dict[str, Any]]]:
    columns = [
        "repository_name",
        "func_path_in_repository",
        "func_name",
        "func_code_string",
        "whole_func_string",
        "func_documentation_string",
    ]
    split_order = {"test": 0, "validation": 1, "train": 2}
    ordered = sorted(parquet_entries, key=lambda entry: (split_order[entry["split"]], entry["filename"]))
    for entry in ordered:
        parquet = pq.ParquetFile(entry["local_path"])
        for batch in parquet.iter_batches(batch_size=1024, columns=columns):
            for row in batch.to_pylist():
                yield entry["split"], row


def _prepared_csv_path(cache_dir: Path, *, max_rows: int) -> Path:
    return cache_dir / f"codesearchnet_metadata_m{max_rows}.csv"


def _prepared_metadata_path(cache_dir: Path, *, max_rows: int) -> Path:
    return cache_dir / f"codesearchnet_metadata_m{max_rows}.json"


def prepare_codesearchnet_metadata_dataset(
    cache_dir: Path,
    *,
    refresh: bool = False,
    rebuild: bool = False,
    max_rows: int = DEFAULT_MAX_ROWS,
) -> CodeSearchNetMetadataDataset:
    cache_dir.mkdir(parents=True, exist_ok=True)
    csv_path = _prepared_csv_path(cache_dir, max_rows=max_rows)
    metadata_path = _prepared_metadata_path(cache_dir, max_rows=max_rows)

    if csv_path.exists() and metadata_path.exists() and not rebuild and not refresh:
        metadata = json.loads(metadata_path.read_text(encoding="utf-8"))
        return CodeSearchNetMetadataDataset(
            csv_path=csv_path,
            metadata_path=metadata_path,
            manifest_paths={language: Path(path) for language, path in metadata["manifest_paths"].items()},
            source_urls=metadata["source_urls"],
            row_count=int(metadata["row_count"]),
            max_rows=int(metadata["max_rows"]),
            language_counts={key: int(value) for key, value in metadata["language_counts"].items()},
            split_counts={key: int(value) for key, value in metadata["split_counts"].items()},
            downloaded_bytes_this_run=0,
            cached_dataset_bytes=int(metadata["cached_dataset_bytes"]),
        )

    manifest_paths: dict[str, Path] = {}
    source_urls: dict[str, Any] = {"official": OFFICIAL_SOURCE_URL, "languages": {}}
    all_entries: dict[str, list[dict[str, Any]]] = {}
    downloaded_bytes_this_run = 0
    cached_dataset_bytes = 0

    for language in LANGUAGE_CONFIGS:
        manifest_data, manifest_path, manifest_bytes = _load_manifest(cache_dir, language=language, refresh=refresh)
        entries, parquet_bytes, language_cached_bytes = _download_parquet_files(
            cache_dir,
            language=language,
            manifest_data=manifest_data,
            refresh=refresh,
        )
        manifest_paths[language] = manifest_path
        all_entries[language] = entries
        source_urls["languages"][language] = {
            "manifest_url": manifest_data["_manifest_url"],
            "parquet_files": [entry["url"] for entry in entries],
        }
        downloaded_bytes_this_run += manifest_bytes + parquet_bytes
        cached_dataset_bytes += language_cached_bytes

    iterators = {language: _iter_parquet_rows(entries) for language, entries in all_entries.items()}
    active_languages = list(LANGUAGE_CONFIGS)
    row_count = 0
    split_counts = {split: 0 for split in DEFAULT_SPLITS}
    language_counts = {language: 0 for language in LANGUAGE_CONFIGS}

    with csv_path.open("w", encoding="utf-8", newline="") as handle:
        writer = csv.writer(handle)
        writer.writerow(
            [
                "language",
                "repo",
                "split",
                "path",
                "func_name",
                "code_len_chars",
                "doc_len_chars",
                "code_line_count",
                "has_docstring",
                "path_depth",
            ]
        )

        while active_languages and row_count < max_rows:
            for language in list(active_languages):
                iterator = iterators[language]
                try:
                    split, row = next(iterator)
                except StopIteration:
                    active_languages.remove(language)
                    continue

                repo = _compact_text(row.get("repository_name"))
                path = _compact_text(row.get("func_path_in_repository"))
                func_name = _compact_text(row.get("func_name"))
                doc = _compact_text(row.get("func_documentation_string"))
                code = _code_text(row)
                if not repo or not path or not func_name:
                    continue

                writer.writerow(
                    [
                        language,
                        repo,
                        split,
                        path,
                        func_name,
                        len(code),
                        len(doc),
                        _code_line_count(code),
                        1 if doc else 0,
                        _path_depth(path),
                    ]
                )
                row_count += 1
                split_counts[split] += 1
                language_counts[language] += 1
                if row_count >= max_rows:
                    break

    metadata_path.write_text(
        json.dumps(
            {
                "official_source_url": OFFICIAL_SOURCE_URL,
                "dataset_name": DATASET_NAME,
                "row_count": row_count,
                "max_rows": max_rows,
                "language_counts": language_counts,
                "split_counts": split_counts,
                "manifest_paths": {language: str(path) for language, path in manifest_paths.items()},
                "source_urls": source_urls,
                "cached_dataset_bytes": cached_dataset_bytes,
            },
            indent=2,
            sort_keys=True,
        ),
        encoding="utf-8",
    )

    return CodeSearchNetMetadataDataset(
        csv_path=csv_path,
        metadata_path=metadata_path,
        manifest_paths=manifest_paths,
        source_urls=source_urls,
        row_count=row_count,
        max_rows=max_rows,
        language_counts=language_counts,
        split_counts=split_counts,
        downloaded_bytes_this_run=downloaded_bytes_this_run,
        cached_dataset_bytes=cached_dataset_bytes,
    )
