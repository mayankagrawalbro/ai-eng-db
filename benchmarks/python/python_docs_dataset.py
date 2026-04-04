from __future__ import annotations

import re
import urllib.parse
import urllib.request
import zipfile
from dataclasses import dataclass
from pathlib import Path


DEFAULT_VERSIONS = ("3.11", "3.12", "3.13")
DEFAULT_SECTION = "library"
ARCHIVE_LINK_RE = re.compile(r'href="([^"]*docs-text\.zip)"', re.IGNORECASE)


@dataclass(frozen=True)
class PythonDocRecord:
    id: str
    text: str
    payload: str
    metadata: dict[str, str]


@dataclass(frozen=True)
class PythonDocQuery:
    id: str
    text: str
    where: dict[str, str]
    expected_id: str
    expected_page: str


@dataclass(frozen=True)
class PythonDocsDataset:
    documents: list[PythonDocRecord]
    queries: list[PythonDocQuery]
    source_urls: dict[str, str]
    cache_dir: Path
    downloaded_bytes_this_run: int
    cached_archive_bytes: int


QUERY_TEMPLATES = (
    ("How do I create a virtual environment?", "library/venv.txt"),
    ("How do I parse command-line options and arguments?", "library/argparse.txt"),
    ("How do I work with object-oriented filesystem paths?", "library/pathlib.txt"),
    ("How do I use Python's unittest framework?", "library/unittest.txt"),
    ("How do I encode and decode JSON?", "library/json.txt"),
    ("How do I create ZIP archives?", "library/zipfile.txt"),
    ("How do I use dataclasses?", "library/dataclasses.txt"),
    ("How do I work with decimal arithmetic?", "library/decimal.txt"),
    ("How do I work with fractions?", "library/fractions.txt"),
)


def resolve_text_archive_url(version: str) -> str:
    download_page = f"https://docs.python.org/{version}/download.html"
    with urllib.request.urlopen(download_page) as response:
        html = response.read().decode("utf-8", errors="replace")
    match = ARCHIVE_LINK_RE.search(html)
    if match is None:
        raise RuntimeError(f"could not find docs-text archive link on {download_page}")
    return urllib.parse.urljoin(download_page, match.group(1))


def download_archive(version: str, cache_dir: Path, *, refresh: bool = False) -> tuple[Path, str, int]:
    cache_dir.mkdir(parents=True, exist_ok=True)
    archive_url = resolve_text_archive_url(version)
    archive_name = Path(urllib.parse.urlparse(archive_url).path).name
    archive_path = cache_dir / archive_name
    if refresh or not archive_path.exists():
        with urllib.request.urlopen(archive_url) as response:
            data = response.read()
        archive_path.write_bytes(data)
        return archive_path, archive_url, len(data)
    return archive_path, archive_url, 0


def _document_text(lines: list[str]) -> str:
    title = lines[0]
    intro = " ".join(lines[:12])
    return (title + " ") * 6 + intro


def _document_payload(lines: list[str]) -> str:
    return " ".join(lines[:24])


def _record_id(version: str, relative_path: str) -> str:
    return f"python-docs:{version}:{relative_path}"


def load_python_docs_dataset(
    cache_dir: Path,
    *,
    versions: tuple[str, ...] = DEFAULT_VERSIONS,
    refresh: bool = False,
    max_docs_per_version: int | None = None,
) -> PythonDocsDataset:
    documents: list[PythonDocRecord] = []
    queries: list[PythonDocQuery] = []
    source_urls: dict[str, str] = {}
    downloaded_bytes_this_run = 0
    cached_archive_bytes = 0

    for version in versions:
        archive_path, archive_url, fetched_bytes = download_archive(version, cache_dir, refresh=refresh)
        source_urls[version] = archive_url
        downloaded_bytes_this_run += fetched_bytes
        cached_archive_bytes += archive_path.stat().st_size

        with zipfile.ZipFile(archive_path) as archive:
            names = archive.namelist()
            prefixes = [name for name in names if name.endswith("/")]
            if not prefixes:
                raise RuntimeError(f"archive {archive_path} did not contain a directory prefix")
            prefix = prefixes[0]
            loaded = 0

            for name in names:
                if not name.startswith(prefix + f"{DEFAULT_SECTION}/") or not name.endswith(".txt"):
                    continue
                relative_path = name[len(prefix) :]
                if "/" in relative_path[len(DEFAULT_SECTION) + 1 :]:
                    continue

                raw_text = archive.read(name).decode("utf-8", errors="replace")
                lines = [line.strip() for line in raw_text.splitlines() if line.strip()]
                if not lines:
                    continue

                documents.append(
                    PythonDocRecord(
                        id=_record_id(version, relative_path),
                        text=_document_text(lines),
                        payload=_document_payload(lines),
                        metadata={
                            "product": "python-docs",
                            "version": version,
                            "section": DEFAULT_SECTION,
                            "page": relative_path,
                        },
                    )
                )

                loaded += 1
                if max_docs_per_version is not None and loaded >= max_docs_per_version:
                    break

    documents.sort(key=lambda record: record.id)

    document_ids = {record.id for record in documents}
    for version in versions:
        for index, (query_text, expected_page) in enumerate(QUERY_TEMPLATES, start=1):
            expected_id = _record_id(version, expected_page)
            if expected_id not in document_ids:
                raise RuntimeError(f"expected page {expected_page} was not loaded for version {version}")
            queries.append(
                PythonDocQuery(
                    id=f"{version}:q{index:02d}",
                    text=query_text,
                    where={
                        "product": "python-docs",
                        "version": version,
                        "section": DEFAULT_SECTION,
                    },
                    expected_id=expected_id,
                    expected_page=expected_page,
                )
            )

    return PythonDocsDataset(
        documents=documents,
        queries=queries,
        source_urls=source_urls,
        cache_dir=cache_dir,
        downloaded_bytes_this_run=downloaded_bytes_this_run,
        cached_archive_bytes=cached_archive_bytes,
    )
