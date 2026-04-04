from __future__ import annotations

import builtins
from collections import OrderedDict
import ctypes
import os
import sys
import threading
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Mapping, Sequence


TABLE_MAX_COLUMNS = 16
TABLE_MAX_NAME_LEN = 64

COL_TYPE_INT = 0
COL_TYPE_STRING = 1

CSV_NO_HEADER = 0
CSV_WITH_HEADER = 1

TABLE_OK = 0
TABLE_ERR_ARGUMENT = 1
TABLE_ERR_CAPACITY = 2
TABLE_ERR_TYPE = 3
TABLE_ERR_NOT_FOUND = 4
TABLE_ERR_ALLOC = 5
TABLE_ERR_PARSE = 6
TABLE_ERR_STATE = 7

TABLE_FILTER_EQ = 0
TABLE_FILTER_LT = 1
TABLE_FILTER_LE = 2
TABLE_FILTER_GT = 3
TABLE_FILTER_GE = 4

INT32_MIN = -(2**31)
INT32_MAX = (2**31) - 1
PLAN_CACHE_CAPACITY = 128


class HybridError(Exception):
    pass


class HybridSchemaError(HybridError):
    pass


class HybridLoadError(HybridError):
    pass


class HybridQueryError(HybridError):
    pass


@dataclass(frozen=True)
class HybridColumnType:
    name: str
    c_value: int


text = HybridColumnType("text", COL_TYPE_STRING)
int32 = HybridColumnType("int32", COL_TYPE_INT)


class _TableValueRefUnion(ctypes.Union):
    _fields_ = [
        ("int_value", ctypes.c_int),
        ("string_value", ctypes.c_char_p),
    ]


class _TableValueRef(ctypes.Structure):
    _fields_ = [
        ("type", ctypes.c_int),
        ("as_", _TableValueRefUnion),
    ]


class _TableCellValueUnion(ctypes.Union):
    _fields_ = [
        ("int_value", ctypes.c_int),
        ("string_value", ctypes.c_char_p),
    ]


class _TableCellValue(ctypes.Structure):
    _fields_ = [
        ("type", ctypes.c_int),
        ("as_", _TableCellValueUnion),
    ]


class _TableColumnDef(ctypes.Structure):
    _fields_ = [
        ("name", ctypes.c_char * TABLE_MAX_NAME_LEN),
        ("type", ctypes.c_int),
    ]


class _TableRowSlot(ctypes.Structure):
    _fields_ = [
        ("values", _TableCellValue * TABLE_MAX_COLUMNS),
        ("alive", ctypes.c_uint),
    ]


class _TableIndexUnion(ctypes.Union):
    _fields_ = [
        ("int_value", ctypes.c_int),
        ("string_value", ctypes.c_char_p),
    ]


class _TableIndexEntry(ctypes.Structure):
    _fields_ = [
        ("rowid", ctypes.c_uint),
        ("as_", _TableIndexUnion),
    ]


class _Table(ctypes.Structure):
    _fields_ = [
        ("name", ctypes.c_char * TABLE_MAX_NAME_LEN),
        ("column_count", ctypes.c_uint),
        ("columns", _TableColumnDef * TABLE_MAX_COLUMNS),
        ("rows", ctypes.POINTER(_TableRowSlot)),
        ("row_count", ctypes.c_size_t),
        ("live_count", ctypes.c_size_t),
        ("row_capacity", ctypes.c_size_t),
        ("indexes_ready", ctypes.c_uint),
        ("indexes", ctypes.POINTER(_TableIndexEntry) * TABLE_MAX_COLUMNS),
        ("int_columns", ctypes.POINTER(ctypes.c_int) * TABLE_MAX_COLUMNS),
        ("string_codes", ctypes.POINTER(ctypes.c_uint) * TABLE_MAX_COLUMNS),
        ("string_dictionary_values", ctypes.POINTER(ctypes.c_char_p) * TABLE_MAX_COLUMNS),
        ("string_dictionary_counts", ctypes.c_size_t * TABLE_MAX_COLUMNS),
    ]


@dataclass(frozen=True)
class _CompiledPredicate:
    field_name: str
    field_index: int
    field_type: HybridColumnType
    eq: Any | None = None
    lower: int | None = None
    lower_inclusive: bool = True
    upper: int | None = None
    upper_inclusive: bool = True


class _TablePredicate(ctypes.Structure):
    _fields_ = [
        ("column_index", ctypes.c_uint),
        ("op", ctypes.c_int),
        ("value", _TableValueRef),
    ]


class _TableValueCountUnion(ctypes.Union):
    _fields_ = [
        ("int_value", ctypes.c_int),
        ("string_value", ctypes.c_char_p),
    ]


class _TableValueCountEntry(ctypes.Structure):
    _fields_ = [
        ("type", ctypes.c_int),
        ("count", ctypes.c_size_t),
        ("as_", _TableValueCountUnion),
    ]


class _TableValueCounts(ctypes.Structure):
    _fields_ = [
        ("entries", ctypes.POINTER(_TableValueCountEntry)),
        ("entry_count", ctypes.c_size_t),
    ]


class _TableProjection(ctypes.Structure):
    _fields_ = [
        ("rowids", ctypes.POINTER(ctypes.c_uint)),
        ("cells", ctypes.POINTER(_TableCellValue)),
        ("row_count", ctypes.c_size_t),
        ("column_count", ctypes.c_uint),
        ("column_indexes", ctypes.c_uint * TABLE_MAX_COLUMNS),
    ]


def _shared_library_filename() -> str:
    if sys.platform == "darwin":
        return "libbalarama_table.dylib"
    if sys.platform == "win32":
        return "libbalarama_table.dll"
    return "libbalarama_table.so"


def _shared_library_candidates() -> list[Path]:
    filename = _shared_library_filename()
    here = Path(__file__).resolve().parent
    root = here.parents[1]

    candidates: list[Path] = []
    env_override = os.environ.get("BALARAMA_TABLE_LIB")
    if env_override:
        candidates.append(Path(env_override).expanduser().resolve())
    env_legacy = os.environ.get("BALARAMA_NATIVE_TABLE_LIB")
    if env_legacy:
        candidates.append(Path(env_legacy).expanduser().resolve())

    candidates.extend(
        [
            here / "_native" / filename,
            here / filename,
            root / "build" / "release" / filename,
            root / "build" / "debug" / filename,
        ]
    )
    return candidates


def _shared_library_path() -> Path:
    for candidate in _shared_library_candidates():
        if candidate.exists():
            return candidate
    searched = ", ".join(str(path) for path in _shared_library_candidates())
    raise ImportError(
        "missing hybrid native library. Build it with `make python-lib` or install the package with `pip install -e .`. "
        f"Searched: {searched}"
    )


def _load_library() -> ctypes.CDLL:
    lib = ctypes.CDLL(str(_shared_library_path()))

    lib.table_init_empty.argtypes = [ctypes.POINTER(_Table)]
    lib.table_init_empty.restype = None

    lib.table_create.argtypes = [
        ctypes.POINTER(_Table),
        ctypes.c_char_p,
        ctypes.POINTER(_TableColumnDef),
        ctypes.c_uint,
        ctypes.c_size_t,
    ]
    lib.table_create.restype = ctypes.c_int

    lib.table_destroy.argtypes = [ctypes.POINTER(_Table)]
    lib.table_destroy.restype = None

    lib.table_get_row.argtypes = [ctypes.POINTER(_Table), ctypes.c_uint]
    lib.table_get_row.restype = ctypes.POINTER(_TableRowSlot)

    lib.table_append.argtypes = [ctypes.POINTER(_Table), ctypes.POINTER(_TableValueRef), ctypes.POINTER(ctypes.c_uint)]
    lib.table_append.restype = ctypes.c_int

    lib.table_load_rows.argtypes = [
        ctypes.POINTER(_Table),
        ctypes.POINTER(_TableValueRef),
        ctypes.c_size_t,
        ctypes.POINTER(ctypes.c_size_t),
    ]
    lib.table_load_rows.restype = ctypes.c_int

    lib.table_build_indexes.argtypes = [ctypes.POINTER(_Table)]
    lib.table_build_indexes.restype = ctypes.c_int

    lib.table_import_csv.argtypes = [
        ctypes.POINTER(_Table),
        ctypes.c_char_p,
        ctypes.c_int,
        ctypes.POINTER(ctypes.c_size_t),
    ]
    lib.table_import_csv.restype = ctypes.c_int

    lib.table_find_eq.argtypes = [
        ctypes.POINTER(_Table),
        ctypes.c_uint,
        _TableValueRef,
        ctypes.POINTER(ctypes.c_uint),
        ctypes.c_size_t,
    ]
    lib.table_find_eq.restype = ctypes.c_size_t

    lib.table_find_range.argtypes = [
        ctypes.POINTER(_Table),
        ctypes.c_uint,
        _TableValueRef,
        _TableValueRef,
        ctypes.POINTER(ctypes.c_uint),
        ctypes.c_size_t,
    ]
    lib.table_find_range.restype = ctypes.c_size_t

    lib.table_filter.argtypes = [
        ctypes.POINTER(_Table),
        ctypes.POINTER(_TablePredicate),
        ctypes.c_size_t,
        ctypes.POINTER(ctypes.c_uint),
        ctypes.c_size_t,
        ctypes.c_size_t,
    ]
    lib.table_filter.restype = ctypes.c_size_t

    lib.table_sum_live.argtypes = [ctypes.POINTER(_Table), ctypes.c_uint, ctypes.POINTER(ctypes.c_longlong)]
    lib.table_sum_live.restype = ctypes.c_int

    lib.table_sum_filtered.argtypes = [
        ctypes.POINTER(_Table),
        ctypes.c_uint,
        ctypes.POINTER(_TablePredicate),
        ctypes.c_size_t,
        ctypes.POINTER(ctypes.c_longlong),
    ]
    lib.table_sum_filtered.restype = ctypes.c_int

    lib.table_value_counts_init.argtypes = [ctypes.POINTER(_TableValueCounts)]
    lib.table_value_counts_init.restype = None

    lib.table_value_counts_destroy.argtypes = [ctypes.POINTER(_TableValueCounts)]
    lib.table_value_counts_destroy.restype = None

    lib.table_value_counts.argtypes = [
        ctypes.POINTER(_Table),
        ctypes.c_uint,
        ctypes.POINTER(_TablePredicate),
        ctypes.c_size_t,
        ctypes.c_size_t,
        ctypes.POINTER(_TableValueCounts),
    ]
    lib.table_value_counts.restype = ctypes.c_int

    lib.table_projection_init.argtypes = [ctypes.POINTER(_TableProjection)]
    lib.table_projection_init.restype = None

    lib.table_projection_destroy.argtypes = [ctypes.POINTER(_TableProjection)]
    lib.table_projection_destroy.restype = None

    lib.table_project.argtypes = [
        ctypes.POINTER(_Table),
        ctypes.POINTER(ctypes.c_uint),
        ctypes.c_size_t,
        ctypes.POINTER(_TablePredicate),
        ctypes.c_size_t,
        ctypes.c_size_t,
        ctypes.POINTER(_TableProjection),
    ]
    lib.table_project.restype = ctypes.c_int

    lib.table_count_live.argtypes = [ctypes.POINTER(_Table)]
    lib.table_count_live.restype = ctypes.c_size_t

    lib.table_column_index.argtypes = [ctypes.POINTER(_Table), ctypes.c_char_p]
    lib.table_column_index.restype = ctypes.c_int

    lib.table_indexes_ready.argtypes = [ctypes.POINTER(_Table)]
    lib.table_indexes_ready.restype = ctypes.c_int

    lib.table_status_str.argtypes = [ctypes.c_int]
    lib.table_status_str.restype = ctypes.c_char_p
    return lib


_LIB = _load_library()


def _status_name(status: int) -> str:
    return _LIB.table_status_str(status).decode("utf-8")


def _ensure_status(status: int, message: str) -> None:
    if status == TABLE_OK:
        return
    detail = f"{message}: {_status_name(status)}"
    if status == TABLE_ERR_CAPACITY:
        raise HybridLoadError(detail)
    if status == TABLE_ERR_TYPE:
        raise HybridSchemaError(detail)
    if status in (TABLE_ERR_ARGUMENT, TABLE_ERR_PARSE, TABLE_ERR_NOT_FOUND, TABLE_ERR_STATE):
        raise HybridError(detail)
    if status == TABLE_ERR_ALLOC:
        raise MemoryError(detail)
    raise HybridError(detail)


def _normalize_schema(schema: Mapping[str, HybridColumnType]) -> dict[str, HybridColumnType]:
    if not schema:
        raise HybridSchemaError("schema must be non-empty")
    if len(schema) > TABLE_MAX_COLUMNS:
        raise HybridSchemaError(f"schema exceeds TABLE_MAX_COLUMNS={TABLE_MAX_COLUMNS}")

    normalized: dict[str, HybridColumnType] = {}
    for column_name, column_type in schema.items():
        if not isinstance(column_name, builtins.str) or not column_name:
            raise HybridSchemaError("column names must be non-empty strings")
        if len(column_name.encode("utf-8")) >= TABLE_MAX_NAME_LEN:
            raise HybridSchemaError(f"column name `{column_name}` is too long")
        if not isinstance(column_type, HybridColumnType):
            raise HybridSchemaError(f"column `{column_name}` must use balarama hybrid type objects")
        normalized[column_name] = column_type
    return normalized


def _encode_text(value: str, *, what: str) -> bytes:
    if not isinstance(value, builtins.str) or not value:
        raise HybridSchemaError(f"{what} must be a non-empty str")
    return value.encode("utf-8")


def _normalize_int(value: Any, *, what: str) -> int:
    if isinstance(value, builtins.bool) or not isinstance(value, builtins.int):
        raise HybridQueryError(f"{what} must be an int")
    normalized = builtins.int(value)
    if normalized < INT32_MIN or normalized > INT32_MAX:
        raise HybridQueryError(f"{what} is out of int32 range")
    return normalized


def _decode_cell(cell: _TableCellValue, column_type: HybridColumnType) -> Any:
    if column_type is text:
        return None if cell.as_.string_value is None else cell.as_.string_value.decode("utf-8")
    return builtins.int(cell.as_.int_value)


def _copy_filters(filters: Mapping[str, Any] | None) -> dict[str, Any] | None:
    if not filters:
        return None

    copied: dict[str, Any] = {}
    for key, value in filters.items():
        if isinstance(value, Mapping):
            copied[key] = dict(value)
        else:
            copied[key] = value
    return copied


def _filter_cache_key(filters: Mapping[str, Any] | None) -> tuple[Any, ...]:
    if not filters:
        return ()

    key_parts: list[Any] = []
    for field_name in sorted(filters):
        condition = filters[field_name]
        if isinstance(condition, Mapping):
            for op_name in sorted(condition):
                key_parts.append((field_name, op_name, condition[op_name]))
        else:
            key_parts.append((field_name, "eq", condition))
    return tuple(key_parts)


class HybridSlice:
    def __init__(self, table: "HybridTable", filters: Mapping[str, Any] | None) -> None:
        self._table = table
        self._filters = _copy_filters(filters)

    def count(self) -> int:
        return self._table.count(self._filters)

    def sum(self, column: str) -> int:
        return self._table.sum(column, self._filters)

    def rows(self, *, limit: int | None = None, columns: Sequence[str] | None = None) -> list[dict[str, Any]]:
        return self._table.rows(filters=self._filters, limit=limit, columns=columns)

    def value_counts(self, column: str, *, top_n: int = 10) -> list[dict[str, Any]]:
        return self._table.value_counts(column, filters=self._filters, top_n=top_n)


class HybridTable:
    def __init__(
        self,
        *,
        name: str,
        schema: Mapping[str, HybridColumnType],
        capacity: int,
    ) -> None:
        if capacity <= 0:
            raise HybridSchemaError("capacity must be positive")

        self.name = name
        self.schema = _normalize_schema(schema)
        self.capacity = builtins.int(capacity)
        self._column_names = list(self.schema.keys())
        self._column_index = {name: index for index, name in enumerate(self._column_names)}
        self._lock = threading.RLock()
        self._plan_cache: OrderedDict[tuple[Any, ...], tuple[ctypes.Array[_TablePredicate] | None, int, list[bytes]]] = OrderedDict()
        self._closed = False
        self._table = _Table()
        _LIB.table_init_empty(ctypes.byref(self._table))

        defs = (_TableColumnDef * len(self._column_names))()
        for index, column_name in enumerate(self._column_names):
            defs[index].name = column_name.encode("utf-8")
            defs[index].type = self.schema[column_name].c_value

        status = _LIB.table_create(
            ctypes.byref(self._table),
            _encode_text(name, what="table name"),
            defs,
            len(self._column_names),
            self.capacity,
        )
        _ensure_status(status, f"failed to create table `{name}`")

    def __del__(self) -> None:
        try:
            self.close()
        except Exception:
            pass

    def close(self) -> None:
        with self._lock:
            if self._closed:
                return
            self._plan_cache.clear()
            _LIB.table_destroy(ctypes.byref(self._table))
            self._closed = True

    def _ensure_open(self) -> None:
        if self._closed:
            raise HybridError(f"table `{self.name}` is closed")

    def _ensure_ready(self) -> None:
        if not self.indexes_ready:
            raise HybridStateError(
                f"table `{self.name}` indexes are not built yet; finish loading first"
            )

    @property
    def indexes_ready(self) -> bool:
        return bool(_LIB.table_indexes_ready(ctypes.byref(self._table)))

    def stats(self) -> dict[str, Any]:
        return {
            "name": self.name,
            "row_count": builtins.int(self._table.row_count),
            "live_count": builtins.int(_LIB.table_count_live(ctypes.byref(self._table))),
            "capacity": builtins.int(self._table.row_capacity),
            "column_count": builtins.int(self._table.column_count),
            "schema": dict(self.schema),
            "indexes_ready": self.indexes_ready,
        }

    def load_csv(self, path: str | os.PathLike[str], *, header: bool = True) -> int:
        with self._lock:
            self._ensure_open()
            self._plan_cache.clear()
            csv_path = Path(path)
            inserted = ctypes.c_size_t()
            status = _LIB.table_import_csv(
                ctypes.byref(self._table),
                str(csv_path).encode("utf-8"),
                CSV_WITH_HEADER if header else CSV_NO_HEADER,
                ctypes.byref(inserted),
            )
            _ensure_status(status, f"failed to import csv `{csv_path}`")
            return builtins.int(inserted.value)

    def load_rows(self, rows: Sequence[Mapping[str, Any]]) -> int:
        with self._lock:
            self._ensure_open()
            self._plan_cache.clear()
            if not rows:
                self._ensure_ready()
                return 0

            refs = (_TableValueRef * (len(rows) * len(self._column_names)))()
            keepalive: list[bytes] = []
            value_index = 0

            for row_index, row in enumerate(rows):
                if set(row.keys()) != set(self._column_names):
                    raise HybridLoadError("rows must exactly match the declared schema")
                for column_name in self._column_names:
                    column_type = self.schema[column_name]
                    refs[value_index].type = column_type.c_value
                    if column_type is text:
                        value = row[column_name]
                        if not isinstance(value, builtins.str):
                            raise HybridLoadError(f"column `{column_name}` must be a str")
                        encoded = value.encode("utf-8")
                        keepalive.append(encoded)
                        refs[value_index].as_.string_value = encoded
                    else:
                        refs[value_index].as_.int_value = _normalize_int(
                            row[column_name],
                            what=f"row {row_index} column `{column_name}`",
                        )
                    value_index += 1

            loaded = ctypes.c_size_t()
            _ = keepalive
            _ensure_status(
                _LIB.table_load_rows(
                    ctypes.byref(self._table),
                    refs,
                    len(rows),
                    ctypes.byref(loaded),
                ),
                "failed to bulk load rows",
            )
            return builtins.int(loaded.value)

    def where(self, filters: Mapping[str, Any] | None = None) -> HybridSlice:
        with self._lock:
            self._ensure_open()
            self._ensure_ready()
            if filters:
                self._cached_native_predicates(filters)
            return HybridSlice(self, filters)

    def count(self, filters: Mapping[str, Any] | None = None) -> int:
        with self._lock:
            self._ensure_open()
            if not filters:
                self._ensure_ready()
                return builtins.int(_LIB.table_count_live(ctypes.byref(self._table)))
            self._ensure_ready()
            native_predicates, predicate_count, keepalive = self._cached_native_predicates(filters)
            _ = keepalive
            return builtins.int(
                _LIB.table_filter(
                    ctypes.byref(self._table),
                    native_predicates,
                    predicate_count,
                    None,
                    0,
                    0,
                )
            )

    def sum(self, column: str, filters: Mapping[str, Any] | None = None) -> int:
        with self._lock:
            self._ensure_open()
            if not filters:
                return self._sum_from_rowids(column, None)
            self._ensure_ready()
            index = self._column_number(column)
            if self.schema[column] is not int32:
                raise HybridQueryError(f"column `{column}` is not numeric")
            native_predicates, predicate_count, keepalive = self._cached_native_predicates(filters)
            _ = keepalive
            total = ctypes.c_longlong()
            _ensure_status(
                _LIB.table_sum_filtered(
                    ctypes.byref(self._table),
                    index,
                    native_predicates,
                    predicate_count,
                    ctypes.byref(total),
                ),
                f"failed to sum filtered column `{column}`",
            )
            return builtins.int(total.value)

    def rows(
        self,
        *,
        filters: Mapping[str, Any] | None = None,
        limit: int | None = None,
        columns: Sequence[str] | None = None,
    ) -> list[dict[str, Any]]:
        with self._lock:
            self._ensure_open()
            self._ensure_ready()
            if limit is not None and limit < 0:
                raise HybridQueryError("limit must be non-negative")

            selected_columns = self._column_names if columns is None else list(columns)
            for column in selected_columns:
                self._column_number(column)

            native_predicates, predicate_count, keepalive = self._cached_native_predicates(filters)
            _ = keepalive

            column_indexes = (ctypes.c_uint * len(selected_columns))(
                *[self._column_number(column) for column in selected_columns]
            )
            projection = _TableProjection()
            _LIB.table_projection_init(ctypes.byref(projection))
            try:
                _ensure_status(
                    _LIB.table_project(
                        ctypes.byref(self._table),
                        column_indexes,
                        len(selected_columns),
                        native_predicates,
                        predicate_count,
                        0 if limit is None else limit,
                        ctypes.byref(projection),
                    ),
                    "failed to project rows",
                )
                results: list[dict[str, Any]] = []
                for row_index in range(projection.row_count):
                    record: dict[str, Any] = {}
                    for column_pos, column_name in enumerate(selected_columns):
                        cell = projection.cells[(row_index * len(selected_columns)) + column_pos]
                        record[column_name] = _decode_cell(cell, self.schema[column_name])
                    results.append(record)
                return results
            finally:
                _LIB.table_projection_destroy(ctypes.byref(projection))

    def value_counts(
        self,
        column: str,
        *,
        filters: Mapping[str, Any] | None = None,
        top_n: int = 10,
    ) -> list[dict[str, Any]]:
        with self._lock:
            self._ensure_open()
            if top_n <= 0:
                raise HybridQueryError("top_n must be positive")
            self._ensure_ready()
            column_index = self._column_number(column)
            native_predicates, predicate_count, keepalive = self._cached_native_predicates(filters)
            _ = keepalive

            counts = _TableValueCounts()
            _LIB.table_value_counts_init(ctypes.byref(counts))
            try:
                _ensure_status(
                    _LIB.table_value_counts(
                        ctypes.byref(self._table),
                        column_index,
                        native_predicates,
                        predicate_count,
                        top_n,
                        ctypes.byref(counts),
                    ),
                    f"failed to compute value counts for column `{column}`",
                )
                results: list[dict[str, Any]] = []
                column_type = self.schema[column]
                for index in range(counts.entry_count):
                    entry = counts.entries[index]
                    if column_type is text:
                        value = None if entry.as_.string_value is None else entry.as_.string_value.decode("utf-8")
                    else:
                        value = builtins.int(entry.as_.int_value)
                    results.append(
                        {
                            "value": value,
                            "count": builtins.int(entry.count),
                        }
                    )
                return results
            finally:
                _LIB.table_value_counts_destroy(ctypes.byref(counts))

    def _row_to_value_refs(
        self,
        row: Mapping[str, Any],
    ) -> tuple[ctypes.Array[_TableValueRef], list[bytes]]:
        if set(row.keys()) != set(self._column_names):
            raise HybridLoadError("rows must exactly match the declared schema")

        refs = (_TableValueRef * len(self._column_names))()
        keepalive: list[bytes] = []
        for index, column_name in enumerate(self._column_names):
            column_type = self.schema[column_name]
            refs[index].type = column_type.c_value
            if column_type is text:
                value = row[column_name]
                if not isinstance(value, builtins.str):
                    raise HybridLoadError(f"column `{column_name}` must be a str")
                encoded = value.encode("utf-8")
                keepalive.append(encoded)
                refs[index].as_.string_value = encoded
            else:
                refs[index].as_.int_value = _normalize_int(row[column_name], what=f"column `{column_name}`")
        return refs, keepalive

    def _column_number(self, column: str) -> int:
        if column not in self._column_index:
            raise HybridQueryError(f"unknown column `{column}`")
        return self._column_index[column]

    def _row_slot(self, rowid: int) -> _TableRowSlot:
        ptr = _LIB.table_get_row(ctypes.byref(self._table), ctypes.c_uint(rowid))
        if not ptr:
            raise HybridQueryError(f"row `{rowid}` does not exist")
        return ptr.contents

    def _decode_row(self, rowid: int, *, columns: Sequence[str] | None = None) -> dict[str, Any]:
        slot = self._row_slot(rowid)
        if slot.alive == 0:
            raise HybridQueryError(f"row `{rowid}` is deleted")

        column_names = self._column_names if columns is None else list(columns)
        record: dict[str, Any] = {}
        for column_name in column_names:
            index = self._column_number(column_name)
            record[column_name] = _decode_cell(slot.values[index], self.schema[column_name])
        return record

    def _compile_predicates(self, filters: Mapping[str, Any]) -> list[_CompiledPredicate]:
        predicates: list[_CompiledPredicate] = []
        for field_name, condition in filters.items():
            if field_name not in self.schema:
                raise HybridQueryError(f"unknown filter column `{field_name}`")
            field_type = self.schema[field_name]
            field_index = self._column_index[field_name]

            if not isinstance(condition, Mapping):
                condition = {"eq": condition}

            eq = None
            lower = None
            upper = None
            lower_inclusive = True
            upper_inclusive = True
            for op_name, raw_value in condition.items():
                if op_name == "eq":
                    if field_type is text:
                        if not isinstance(raw_value, builtins.str):
                            raise HybridQueryError(f"column `{field_name}` requires a string equality filter")
                        eq = raw_value
                    else:
                        eq = _normalize_int(raw_value, what=f"filter `{field_name}`")
                elif field_type is text:
                    raise HybridQueryError(f"column `{field_name}` only supports equality filters")
                elif op_name == "gte":
                    lower = _normalize_int(raw_value, what=f"filter `{field_name}`")
                    lower_inclusive = True
                elif op_name == "gt":
                    lower = _normalize_int(raw_value, what=f"filter `{field_name}`")
                    lower_inclusive = False
                elif op_name == "lte":
                    upper = _normalize_int(raw_value, what=f"filter `{field_name}`")
                    upper_inclusive = True
                elif op_name == "lt":
                    upper = _normalize_int(raw_value, what=f"filter `{field_name}`")
                    upper_inclusive = False
                else:
                    raise HybridQueryError(f"unsupported operator `{op_name}`")

            predicates.append(
                _CompiledPredicate(
                    field_name=field_name,
                    field_index=field_index,
                    field_type=field_type,
                    eq=eq,
                    lower=lower,
                    lower_inclusive=lower_inclusive,
                    upper=upper,
                    upper_inclusive=upper_inclusive,
                )
            )
        return predicates

    def _value_ref(self, column_type: HybridColumnType, value: Any) -> _TableValueRef:
        ref = _TableValueRef()
        ref.type = column_type.c_value
        if column_type is text:
            ref.as_.string_value = value.encode("utf-8")
        else:
            ref.as_.int_value = _normalize_int(value, what="range filter")
        return ref

    def _native_predicates(
        self,
        predicates: Sequence[_CompiledPredicate],
    ) -> tuple[ctypes.Array[_TablePredicate] | None, int, list[bytes]]:
        if not predicates:
            return None, 0, []

        keepalive: list[bytes] = []

        expanded: list[_TablePredicate] = []
        for predicate in predicates:
            if predicate.field_type is text:
                native_predicate = _TablePredicate()
                native_predicate.column_index = predicate.field_index
                native_predicate.op = TABLE_FILTER_EQ
                native_predicate.value = self._value_ref(predicate.field_type, predicate.eq)
                keepalive.append(native_predicate.value.as_.string_value)
                expanded.append(native_predicate)
                continue

            if predicate.eq is not None:
                native_predicate = _TablePredicate()
                native_predicate.column_index = predicate.field_index
                native_predicate.op = TABLE_FILTER_EQ
                native_predicate.value = self._value_ref(predicate.field_type, predicate.eq)
                expanded.append(native_predicate)
                continue

            if predicate.lower is not None:
                native_predicate = _TablePredicate()
                native_predicate.column_index = predicate.field_index
                native_predicate.op = TABLE_FILTER_GE if predicate.lower_inclusive else TABLE_FILTER_GT
                native_predicate.value = self._value_ref(predicate.field_type, predicate.lower)
                expanded.append(native_predicate)
            if predicate.upper is not None:
                native_predicate = _TablePredicate()
                native_predicate.column_index = predicate.field_index
                native_predicate.op = TABLE_FILTER_LE if predicate.upper_inclusive else TABLE_FILTER_LT
                native_predicate.value = self._value_ref(predicate.field_type, predicate.upper)
                expanded.append(native_predicate)

        native_array = (_TablePredicate * len(expanded))(*expanded)
        return native_array, len(expanded), keepalive

    def _cached_native_predicates(
        self,
        filters: Mapping[str, Any] | None,
    ) -> tuple[ctypes.Array[_TablePredicate] | None, int, list[bytes]]:
        cache_key = _filter_cache_key(filters)
        cached = self._plan_cache.get(cache_key)
        if cached is not None:
            self._plan_cache.move_to_end(cache_key)
            return cached

        predicates = self._compile_predicates(filters or {})
        native = self._native_predicates(predicates)
        self._plan_cache[cache_key] = native
        while len(self._plan_cache) > PLAN_CACHE_CAPACITY:
            self._plan_cache.popitem(last=False)
        return native

    def _resolve_rowids(self, filters: Mapping[str, Any], *, limit: int | None = None) -> list[int]:
        self._ensure_ready()
        native_predicates, predicate_count, keepalive = self._cached_native_predicates(filters)
        _ = keepalive

        if limit is not None:
            if limit <= 0:
                return []
            rowids = (ctypes.c_uint * limit)()
            matched = _LIB.table_filter(
                ctypes.byref(self._table),
                native_predicates,
                predicate_count,
                rowids,
                limit,
                limit,
            )
            return [builtins.int(rowids[index]) for index in range(matched)]

        count = _LIB.table_filter(
            ctypes.byref(self._table),
            native_predicates,
            predicate_count,
            None,
            0,
            0,
        )
        if count == 0:
            return []
        rowids = (ctypes.c_uint * count)()
        matched = _LIB.table_filter(
            ctypes.byref(self._table),
            native_predicates,
            predicate_count,
            rowids,
            count,
            0,
        )
        return [builtins.int(rowids[index]) for index in range(matched)]

    def _sum_from_rowids(self, column: str, rowids: list[int] | None) -> int:
        index = self._column_number(column)
        column_type = self.schema[column]
        if column_type is not int32:
            raise HybridQueryError(f"column `{column}` is not numeric")

        if rowids is None:
            self._ensure_ready()
            total = ctypes.c_longlong()
            _ensure_status(
                _LIB.table_sum_live(ctypes.byref(self._table), index, ctypes.byref(total)),
                f"failed to sum column `{column}`",
            )
            return builtins.int(total.value)

        total_value = 0
        for rowid in rowids:
            slot = self._row_slot(rowid)
            if slot.alive != 0:
                total_value += builtins.int(slot.values[index].as_.int_value)
        return total_value

    def _rows_from_rowids(
        self,
        rowids: list[int] | None,
        *,
        limit: int | None,
        columns: Sequence[str] | None,
    ) -> list[dict[str, Any]]:
        if limit is not None and limit < 0:
            raise HybridQueryError("limit must be non-negative")

        if columns is not None:
            for column in columns:
                self._column_number(column)

        results: list[dict[str, Any]] = []
        if rowids is None:
            self._ensure_ready()
            for rowid in range(self._table.row_count):
                if self._table.rows[rowid].alive == 0:
                    continue
                results.append(self._decode_row(rowid, columns=columns))
                if limit is not None and len(results) >= limit:
                    break
            return results

        for rowid in rowids:
            results.append(self._decode_row(rowid, columns=columns))
            if limit is not None and len(results) >= limit:
                break
        return results

class HybridStateError(HybridError):
    pass


def create_hybrid_table(
    name: str,
    *,
    schema: Mapping[str, HybridColumnType],
    capacity: int,
) -> HybridTable:
    return HybridTable(name=name, schema=schema, capacity=capacity)
