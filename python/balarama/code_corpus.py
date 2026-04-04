from __future__ import annotations

import csv
from pathlib import Path
from typing import Any, Mapping, Sequence

from .hybrid import HybridSlice, HybridTable, create_hybrid_table, int32, text


CODE_CORPUS_SCHEMA = {
    "language": text,
    "repo": text,
    "split": text,
    "path": text,
    "func_name": text,
    "code_len_chars": int32,
    "doc_len_chars": int32,
    "code_line_count": int32,
    "has_docstring": int32,
    "path_depth": int32,
}

DEFAULT_EXAMPLE_COLUMNS = (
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
)


def _csv_row_count(path: Path, *, header: bool) -> int:
    row_count = 0
    with path.open("r", encoding="utf-8", newline="") as handle:
        reader = csv.reader(handle)
        if header:
            next(reader, None)
        for row in reader:
            if row:
                row_count += 1
    return row_count


def _range_filter(
    lower: int | None,
    upper: int | None,
) -> dict[str, int] | None:
    condition: dict[str, int] = {}
    if lower is not None:
        condition["gte"] = lower
    if upper is not None:
        condition["lte"] = upper
    return condition or None


class CodeCorpusExplorer:
    def __init__(self, table: HybridTable) -> None:
        self._table = table

    @classmethod
    def from_csv(
        cls,
        path: str | Path,
        *,
        name: str = "code_corpus",
        capacity: int | None = None,
        header: bool = True,
    ) -> "CodeCorpusExplorer":
        csv_path = Path(path)
        table = create_hybrid_table(
            name,
            schema=CODE_CORPUS_SCHEMA,
            capacity=capacity or _csv_row_count(csv_path, header=header),
        )
        table.load_csv(csv_path, header=header)
        return cls(table)

    @classmethod
    def from_rows(
        cls,
        rows: Sequence[Mapping[str, Any]],
        *,
        name: str = "code_corpus",
        capacity: int | None = None,
    ) -> "CodeCorpusExplorer":
        table = create_hybrid_table(
            name,
            schema=CODE_CORPUS_SCHEMA,
            capacity=capacity or len(rows),
        )
        table.load_rows(rows)
        return cls(table)

    def close(self) -> None:
        self._table.close()

    def stats(self) -> dict[str, Any]:
        return self._table.stats()

    def slice(
        self,
        *,
        language: str | None = None,
        repo: str | None = None,
        split: str | None = None,
        has_docstring: bool | int | None = None,
        min_doc_len: int | None = None,
        max_doc_len: int | None = None,
        min_code_len: int | None = None,
        max_code_len: int | None = None,
        min_code_lines: int | None = None,
        max_code_lines: int | None = None,
        min_path_depth: int | None = None,
        max_path_depth: int | None = None,
    ) -> HybridSlice:
        filters: dict[str, Any] = {}
        if language is not None:
            filters["language"] = language
        if repo is not None:
            filters["repo"] = repo
        if split is not None:
            filters["split"] = split
        if has_docstring is not None:
            filters["has_docstring"] = 1 if has_docstring else 0

        doc_range = _range_filter(min_doc_len, max_doc_len)
        if doc_range is not None:
            filters["doc_len_chars"] = doc_range

        code_range = _range_filter(min_code_len, max_code_len)
        if code_range is not None:
            filters["code_len_chars"] = code_range

        line_range = _range_filter(min_code_lines, max_code_lines)
        if line_range is not None:
            filters["code_line_count"] = line_range

        path_depth_range = _range_filter(min_path_depth, max_path_depth)
        if path_depth_range is not None:
            filters["path_depth"] = path_depth_range

        return self._table.where(filters or None)

    def count(self, **filters: Any) -> int:
        return self.slice(**filters).count()

    def sum_code_length(self, **filters: Any) -> int:
        return self.slice(**filters).sum("code_len_chars")

    def top_repos(self, *, top_n: int = 10, **filters: Any) -> list[dict[str, Any]]:
        return self.slice(**filters).value_counts("repo", top_n=top_n)

    def top_languages(self, *, top_n: int = 10, **filters: Any) -> list[dict[str, Any]]:
        return self.slice(**filters).value_counts("language", top_n=top_n)

    def examples(
        self,
        *,
        limit: int = 5,
        columns: Sequence[str] = DEFAULT_EXAMPLE_COLUMNS,
        **filters: Any,
    ) -> list[dict[str, Any]]:
        return self.slice(**filters).rows(limit=limit, columns=columns)

    @property
    def table(self) -> HybridTable:
        return self._table
