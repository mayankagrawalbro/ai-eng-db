from __future__ import annotations

import builtins
import ctypes
import os
import sys
import threading
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Iterable, Mapping, Sequence


VECTOR_MAX_FIELDS = 16
VECTOR_MAX_NAME_LEN = 64

VECTOR_FIELD_STRING = 0
VECTOR_FIELD_INT64 = 1
VECTOR_FIELD_FLOAT64 = 2
VECTOR_FIELD_BOOL = 3

VECTOR_METRIC_COSINE = 0
VECTOR_METRIC_DOT = 1
VECTOR_METRIC_L2 = 2

VECTOR_FILTER_EQ = 0
VECTOR_FILTER_LT = 1
VECTOR_FILTER_LE = 2
VECTOR_FILTER_GT = 3
VECTOR_FILTER_GE = 4

VECTOR_OK = 0
VECTOR_ERR_ARGUMENT = 1
VECTOR_ERR_CAPACITY = 2
VECTOR_ERR_TYPE = 3
VECTOR_ERR_DIMENSION = 4
VECTOR_ERR_NOT_FOUND = 5
VECTOR_ERR_ALLOC = 6
VECTOR_ERR_STATE = 7

_OPERATOR_MAP = {
    "eq": VECTOR_FILTER_EQ,
    "lt": VECTOR_FILTER_LT,
    "lte": VECTOR_FILTER_LE,
    "gt": VECTOR_FILTER_GT,
    "gte": VECTOR_FILTER_GE,
}

_METRIC_MAP = {
    "cosine": VECTOR_METRIC_COSINE,
    "dot": VECTOR_METRIC_DOT,
    "l2": VECTOR_METRIC_L2,
}

_METRIC_NAMES = {value: key for key, value in _METRIC_MAP.items()}


class BalaramaError(Exception):
    pass


class SchemaError(BalaramaError):
    pass


class CollectionExistsError(BalaramaError):
    pass


class CollectionNotFoundError(BalaramaError):
    pass


class RecordValidationError(BalaramaError):
    pass


class DimensionMismatchError(BalaramaError):
    pass


class FilterValidationError(BalaramaError):
    pass


@dataclass(frozen=True)
class MetadataType:
    name: str
    c_value: int


string = MetadataType("string", VECTOR_FIELD_STRING)
int64 = MetadataType("int64", VECTOR_FIELD_INT64)
float64 = MetadataType("float64", VECTOR_FIELD_FLOAT64)
bool = MetadataType("bool", VECTOR_FIELD_BOOL)


class _VectorValueRefUnion(ctypes.Union):
    _fields_ = [
        ("string_value", ctypes.c_char_p),
        ("int64_value", ctypes.c_longlong),
        ("float64_value", ctypes.c_double),
        ("bool_value", ctypes.c_int),
    ]


class _VectorValueRef(ctypes.Structure):
    _fields_ = [
        ("type", ctypes.c_int),
        ("value", _VectorValueRefUnion),
    ]


class _VectorCellValueUnion(ctypes.Union):
    _fields_ = [
        ("string_value", ctypes.c_char_p),
        ("int64_value", ctypes.c_longlong),
        ("float64_value", ctypes.c_double),
        ("bool_value", ctypes.c_int),
    ]


class _VectorCellValue(ctypes.Structure):
    _fields_ = [
        ("type", ctypes.c_int),
        ("value", _VectorCellValueUnion),
    ]


class _VectorFieldDef(ctypes.Structure):
    _fields_ = [
        ("name", ctypes.c_char * VECTOR_MAX_NAME_LEN),
        ("type", ctypes.c_int),
    ]


class _VectorRecordSlot(ctypes.Structure):
    _fields_ = [
        ("id", ctypes.c_char_p),
        ("vector", ctypes.POINTER(ctypes.c_float)),
        ("fields", _VectorCellValue * VECTOR_MAX_FIELDS),
        ("payload", ctypes.c_char_p),
        ("alive", ctypes.c_uint),
    ]


class _VectorFilterClause(ctypes.Structure):
    _fields_ = [
        ("field_index", ctypes.c_uint),
        ("op", ctypes.c_int),
        ("value", _VectorValueRef),
    ]


class _VectorSearchHit(ctypes.Structure):
    _fields_ = [
        ("id", ctypes.c_char_p),
        ("score", ctypes.c_float),
        ("row_index", ctypes.c_size_t),
    ]


class _VectorSearchResult(ctypes.Structure):
    _fields_ = [
        ("hits", ctypes.POINTER(_VectorSearchHit)),
        ("hit_count", ctypes.c_size_t),
        ("metric", ctypes.c_int),
    ]


class _VectorCollection(ctypes.Structure):
    _fields_ = [
        ("name", ctypes.c_char * VECTOR_MAX_NAME_LEN),
        ("dimension", ctypes.c_size_t),
        ("metric", ctypes.c_int),
        ("field_count", ctypes.c_uint),
        ("fields", _VectorFieldDef * VECTOR_MAX_FIELDS),
        ("records", ctypes.POINTER(_VectorRecordSlot)),
        ("row_count", ctypes.c_size_t),
        ("live_count", ctypes.c_size_t),
        ("row_capacity", ctypes.c_size_t),
    ]


def _shared_library_filename() -> str:
    if sys.platform == "darwin":
        return "libbalarama_vector.dylib"
    if sys.platform == "win32":
        return "libbalarama_vector.dll"
    return "libbalarama_vector.so"


def _shared_library_candidates() -> list[Path]:
    filename = _shared_library_filename()
    here = Path(__file__).resolve().parent
    root = here.parents[1]

    candidates: list[Path] = []
    env_override = os.environ.get("BALARAMA_NATIVE_LIB")
    if env_override:
        candidates.append(Path(env_override).expanduser().resolve())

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
        "missing native library. Build it with `make python-lib` or install the package with `pip install -e .`. "
        f"Searched: {searched}"
    )


def _load_library() -> ctypes.CDLL:
    path = _shared_library_path()
    lib = ctypes.CDLL(str(path))

    lib.vector_collection_init_empty.argtypes = [ctypes.POINTER(_VectorCollection)]
    lib.vector_collection_init_empty.restype = None

    lib.vector_collection_create.argtypes = [
        ctypes.POINTER(_VectorCollection),
        ctypes.c_char_p,
        ctypes.c_size_t,
        ctypes.c_int,
        ctypes.POINTER(_VectorFieldDef),
        ctypes.c_uint,
        ctypes.c_size_t,
    ]
    lib.vector_collection_create.restype = ctypes.c_int

    lib.vector_collection_destroy.argtypes = [ctypes.POINTER(_VectorCollection)]
    lib.vector_collection_destroy.restype = None

    lib.vector_field_index.argtypes = [ctypes.POINTER(_VectorCollection), ctypes.c_char_p]
    lib.vector_field_index.restype = ctypes.c_int

    lib.vector_collection_count_live.argtypes = [ctypes.POINTER(_VectorCollection)]
    lib.vector_collection_count_live.restype = ctypes.c_size_t

    lib.vector_collection_row_count.argtypes = [ctypes.POINTER(_VectorCollection)]
    lib.vector_collection_row_count.restype = ctypes.c_size_t

    lib.vector_collection_upsert.argtypes = [
        ctypes.POINTER(_VectorCollection),
        ctypes.c_char_p,
        ctypes.POINTER(ctypes.c_float),
        ctypes.c_size_t,
        ctypes.POINTER(_VectorValueRef),
        ctypes.c_char_p,
        ctypes.POINTER(ctypes.c_size_t),
    ]
    lib.vector_collection_upsert.restype = ctypes.c_int

    lib.vector_collection_get.argtypes = [ctypes.POINTER(_VectorCollection), ctypes.c_char_p]
    lib.vector_collection_get.restype = ctypes.POINTER(_VectorRecordSlot)

    lib.vector_collection_delete.argtypes = [ctypes.POINTER(_VectorCollection), ctypes.c_char_p]
    lib.vector_collection_delete.restype = ctypes.c_int

    lib.vector_search_result_init.argtypes = [ctypes.POINTER(_VectorSearchResult)]
    lib.vector_search_result_init.restype = None

    lib.vector_search_result_destroy.argtypes = [ctypes.POINTER(_VectorSearchResult)]
    lib.vector_search_result_destroy.restype = None

    lib.vector_collection_search.argtypes = [
        ctypes.POINTER(_VectorCollection),
        ctypes.POINTER(ctypes.c_float),
        ctypes.c_size_t,
        ctypes.POINTER(_VectorFilterClause),
        ctypes.c_size_t,
        ctypes.c_size_t,
        ctypes.POINTER(_VectorSearchResult),
    ]
    lib.vector_collection_search.restype = ctypes.c_int

    lib.vector_status_str.argtypes = [ctypes.c_int]
    lib.vector_status_str.restype = ctypes.c_char_p
    return lib


_LIB = _load_library()


def _status_to_error(status: int, message: str) -> Exception:
    status_name = _LIB.vector_status_str(status).decode()
    if status == VECTOR_ERR_DIMENSION:
        return DimensionMismatchError(f"{message}: {status_name}")
    if status == VECTOR_ERR_TYPE:
        return SchemaError(f"{message}: {status_name}")
    if status == VECTOR_ERR_NOT_FOUND:
        return CollectionNotFoundError(f"{message}: {status_name}")
    if status in (VECTOR_ERR_ARGUMENT, VECTOR_ERR_STATE):
        return BalaramaError(f"{message}: {status_name}")
    if status == VECTOR_ERR_CAPACITY:
        return BalaramaError(f"{message}: {status_name}")
    if status == VECTOR_ERR_ALLOC:
        return MemoryError(f"{message}: {status_name}")
    return BalaramaError(f"{message}: {status_name}")


def _ensure_status(status: int, message: str) -> None:
    if status != VECTOR_OK:
        raise _status_to_error(status, message)


def _encode_text(text: str | None) -> bytes | None:
    if text is None:
        return None
    if not isinstance(text, builtins.str):
        raise RecordValidationError("expected text payload to be str or None")
    return text.encode("utf-8")


def _normalize_vector(vector: Sequence[float], dimension: int, *, what: str) -> ctypes.Array[ctypes.c_float]:
    if len(vector) != dimension:
        raise DimensionMismatchError(f"{what} length {len(vector)} does not match collection dimension {dimension}")
    values = [float(item) for item in vector]
    return (ctypes.c_float * dimension)(*values)


def _validate_metadata_value(field_name: str, field_type: MetadataType, value: Any) -> Any:
    if field_type is string:
        if not isinstance(value, builtins.str):
            raise RecordValidationError(f"metadata field `{field_name}` must be str")
        return value
    if field_type is int64:
        if isinstance(value, builtins.bool) or not isinstance(value, builtins.int):
            raise RecordValidationError(f"metadata field `{field_name}` must be int")
        return builtins.int(value)
    if field_type is float64:
        if isinstance(value, builtins.bool) or not isinstance(value, (builtins.int, builtins.float)):
            raise RecordValidationError(f"metadata field `{field_name}` must be float")
        return builtins.float(value)
    if field_type is bool:
        if not isinstance(value, builtins.bool):
            raise RecordValidationError(f"metadata field `{field_name}` must be bool")
        return builtins.bool(value)
    raise SchemaError(f"unsupported metadata type for `{field_name}`")


def _decode_cell(cell: _VectorCellValue, field_type: MetadataType) -> Any:
    if field_type is string:
        return None if cell.value.string_value is None else cell.value.string_value.decode("utf-8")
    if field_type is int64:
        return builtins.int(cell.value.int64_value)
    if field_type is float64:
        return builtins.float(cell.value.float64_value)
    if field_type is bool:
        return builtins.bool(cell.value.bool_value)
    raise SchemaError("unsupported metadata type")


class Database:
    def __init__(self) -> None:
        self._collections: dict[str, Collection] = {}

    def create_collection(
        self,
        name: str,
        *,
        dimension: int,
        metric: str = "cosine",
        metadata_schema: Mapping[str, MetadataType] | None = None,
        capacity: int | None = None,
    ) -> "Collection":
        if name in self._collections:
            raise CollectionExistsError(f"collection `{name}` already exists")
        collection = Collection(
            name=name,
            dimension=dimension,
            metric=metric,
            metadata_schema=metadata_schema or {},
            capacity=capacity,
        )
        self._collections[name] = collection
        return collection

    def get_collection(self, name: str) -> "Collection":
        try:
            return self._collections[name]
        except KeyError as exc:
            raise CollectionNotFoundError(f"unknown collection `{name}`") from exc

    def drop_collection(self, name: str) -> None:
        collection = self.get_collection(name)
        collection.close()
        del self._collections[name]

    def close(self) -> None:
        for collection in list(self._collections.values()):
            collection.close()
        self._collections.clear()


class Collection:
    def __init__(
        self,
        *,
        name: str,
        dimension: int,
        metric: str,
        metadata_schema: Mapping[str, MetadataType],
        capacity: int | None,
    ) -> None:
        if not name:
            raise SchemaError("collection name must be non-empty")
        if dimension <= 0:
            raise SchemaError("dimension must be positive")
        if metric not in _METRIC_MAP:
            raise SchemaError(f"unsupported metric `{metric}`")
        if len(metadata_schema) > VECTOR_MAX_FIELDS:
            raise SchemaError(f"metadata schema exceeds VECTOR_MAX_FIELDS={VECTOR_MAX_FIELDS}")

        self.name = name
        self.dimension = dimension
        self.metric = metric
        self.metadata_schema = dict(metadata_schema)
        self._field_names = list(self.metadata_schema.keys())
        self._lock = threading.RLock()
        self._closed = False
        self._collection = _VectorCollection()
        _LIB.vector_collection_init_empty(ctypes.byref(self._collection))

        field_defs = (_VectorFieldDef * len(self._field_names))()
        for index, field_name in enumerate(self._field_names):
            field_type = self.metadata_schema[field_name]
            if not isinstance(field_type, MetadataType):
                raise SchemaError(f"metadata field `{field_name}` must use balarama type objects")
            encoded = field_name.encode("utf-8")
            if len(encoded) >= VECTOR_MAX_NAME_LEN:
                raise SchemaError(f"metadata field `{field_name}` is too long")
            field_defs[index].name = encoded
            field_defs[index].type = field_type.c_value

        encoded_name = name.encode("utf-8")
        create_status = _LIB.vector_collection_create(
            ctypes.byref(self._collection),
            encoded_name,
            dimension,
            _METRIC_MAP[metric],
            field_defs if self._field_names else None,
            len(self._field_names),
            capacity or 0,
        )
        _ensure_status(create_status, "failed to create collection")

    def __del__(self) -> None:
        try:
            self.close()
        except Exception:
            pass

    def close(self) -> None:
        with self._lock:
            if self._closed:
                return
            _LIB.vector_collection_destroy(ctypes.byref(self._collection))
            self._closed = True

    def _ensure_open(self) -> None:
        if self._closed:
            raise BalaramaError(f"collection `{self.name}` is closed")

    def _copy_record_by_id(self, record_id: str) -> dict[str, Any] | None:
        ptr = _LIB.vector_collection_get(ctypes.byref(self._collection), record_id.encode("utf-8"))
        if not ptr:
            return None
        return self._record_from_slot(ptr.contents)

    def _metadata_refs(self, metadata: Mapping[str, Any]) -> tuple[ctypes.Array[_VectorValueRef], list[bytes]]:
        if set(metadata.keys()) != set(self._field_names):
            raise RecordValidationError("metadata keys must exactly match the declared schema")
        refs = (_VectorValueRef * len(self._field_names))()
        keepalive: list[bytes] = []
        for index, field_name in enumerate(self._field_names):
            field_type = self.metadata_schema[field_name]
            value = _validate_metadata_value(field_name, field_type, metadata[field_name])
            refs[index].type = field_type.c_value
            if field_type is string:
                encoded = value.encode("utf-8")
                keepalive.append(encoded)
                refs[index].value.string_value = encoded
            elif field_type is int64:
                refs[index].value.int64_value = value
            elif field_type is float64:
                refs[index].value.float64_value = value
            elif field_type is bool:
                refs[index].value.bool_value = 1 if value else 0
        return refs, keepalive

    def _record_from_slot(self, slot: _VectorRecordSlot) -> dict[str, Any]:
        metadata: dict[str, Any] = {}
        for index, field_name in enumerate(self._field_names):
            metadata[field_name] = _decode_cell(slot.fields[index], self.metadata_schema[field_name])
        vector = [float(slot.vector[index]) for index in range(self.dimension)]
        payload = None if slot.payload is None else slot.payload.decode("utf-8")
        return {
            "id": slot.id.decode("utf-8"),
            "vector": vector,
            "metadata": metadata,
            "payload": payload,
        }

    def upsert(self, records: Sequence[Mapping[str, Any]]) -> int:
        with self._lock:
            self._ensure_open()
            count = 0
            for record in records:
                if not isinstance(record, Mapping):
                    raise RecordValidationError("records must be mapping objects")
                if "id" not in record or "vector" not in record or "metadata" not in record:
                    raise RecordValidationError("each record must contain `id`, `vector`, and `metadata`")
                record_id = record["id"]
                if not isinstance(record_id, builtins.str) or not record_id:
                    raise RecordValidationError("record `id` must be a non-empty str")
                if not isinstance(record["metadata"], Mapping):
                    raise RecordValidationError("record `metadata` must be a mapping")

                vector = _normalize_vector(record["vector"], self.dimension, what=f"record `{record_id}` vector")
                metadata_refs, keepalive = self._metadata_refs(record["metadata"])
                encoded_id = record_id.encode("utf-8")
                payload = _encode_text(record.get("payload"))
                row_index = ctypes.c_size_t()
                status = _LIB.vector_collection_upsert(
                    ctypes.byref(self._collection),
                    encoded_id,
                    vector,
                    self.dimension,
                    metadata_refs if self._field_names else None,
                    payload,
                    ctypes.byref(row_index),
                )
                _ensure_status(status, f"failed to upsert record `{record_id}`")
                count += 1
                _ = keepalive
            return count

    def get(self, ids: Sequence[str]) -> list[dict[str, Any] | None]:
        with self._lock:
            self._ensure_open()
            result: list[dict[str, Any] | None] = []
            for record_id in ids:
                if not isinstance(record_id, builtins.str):
                    raise RecordValidationError("ids must be strings")
                result.append(self._copy_record_by_id(record_id))
            return result

    def delete(self, ids: Sequence[str]) -> int:
        with self._lock:
            self._ensure_open()
            deleted = 0
            for record_id in ids:
                if not isinstance(record_id, builtins.str):
                    raise RecordValidationError("ids must be strings")
                exists = _LIB.vector_collection_get(ctypes.byref(self._collection), record_id.encode("utf-8"))
                status = _LIB.vector_collection_delete(ctypes.byref(self._collection), record_id.encode("utf-8"))
                _ensure_status(status, f"failed to delete record `{record_id}`")
                if exists:
                    deleted += 1
            return deleted

    def _compile_filters(self, where: Mapping[str, Any] | None) -> tuple[Any, int, list[bytes]]:
        if where is None:
            return None, 0, []
        if not isinstance(where, Mapping):
            raise FilterValidationError("where must be a mapping")

        clauses: list[_VectorFilterClause] = []
        keepalive: list[bytes] = []
        for field_name, condition in where.items():
            if field_name not in self.metadata_schema:
                raise FilterValidationError(f"unknown filter field `{field_name}`")
            field_index = self._field_names.index(field_name)
            field_type = self.metadata_schema[field_name]

            if isinstance(condition, Mapping):
                items = list(condition.items())
            else:
                items = [("eq", condition)]

            for op_name, raw_value in items:
                if op_name not in _OPERATOR_MAP:
                    raise FilterValidationError(f"unsupported filter operator `{op_name}`")
                value = _validate_metadata_value(field_name, field_type, raw_value)
                clause = _VectorFilterClause()
                clause.field_index = field_index
                clause.op = _OPERATOR_MAP[op_name]
                clause.value.type = field_type.c_value
                if field_type is string:
                    encoded = value.encode("utf-8")
                    keepalive.append(encoded)
                    clause.value.value.string_value = encoded
                elif field_type is int64:
                    clause.value.value.int64_value = value
                elif field_type is float64:
                    clause.value.value.float64_value = value
                elif field_type is bool:
                    clause.value.value.bool_value = 1 if value else 0
                clauses.append(clause)

        if not clauses:
            return None, 0, keepalive
        clause_array = (_VectorFilterClause * len(clauses))(*clauses)
        return clause_array, len(clauses), keepalive

    def search(
        self,
        *,
        query_vector: Sequence[float],
        top_k: int = 10,
        where: Mapping[str, Any] | None = None,
        include_payload: bool = True,
    ) -> list[dict[str, Any]]:
        with self._lock:
            self._ensure_open()
            if top_k <= 0:
                raise FilterValidationError("top_k must be positive")

            query = _normalize_vector(query_vector, self.dimension, what="query vector")
            filters, filter_count, keepalive = self._compile_filters(where)
            result = _VectorSearchResult()
            _LIB.vector_search_result_init(ctypes.byref(result))
            try:
                status = _LIB.vector_collection_search(
                    ctypes.byref(self._collection),
                    query,
                    self.dimension,
                    filters,
                    filter_count,
                    top_k,
                    ctypes.byref(result),
                )
                _ensure_status(status, "search failed")
                hits: list[dict[str, Any]] = []
                for index in range(result.hit_count):
                    hit = result.hits[index]
                    record_id = hit.id.decode("utf-8")
                    record = self._copy_record_by_id(record_id)
                    if record is None:
                        raise BalaramaError(f"search returned missing record `{record_id}`")
                    hits.append(
                        {
                            "id": record_id,
                            "score": float(hit.score),
                            "metadata": record["metadata"],
                            "payload": record["payload"] if include_payload else None,
                        }
                    )
                _ = keepalive
                return hits
            finally:
                _LIB.vector_search_result_destroy(ctypes.byref(result))

    def batch_search(
        self,
        *,
        query_vectors: Sequence[Sequence[float]],
        top_k: int = 10,
        where: Mapping[str, Any] | None = None,
        include_payload: bool = True,
    ) -> list[list[dict[str, Any]]]:
        return [
            self.search(query_vector=query_vector, top_k=top_k, where=where, include_payload=include_payload)
            for query_vector in query_vectors
        ]

    def stats(self) -> dict[str, Any]:
        with self._lock:
            self._ensure_open()
            live_count = int(_LIB.vector_collection_count_live(ctypes.byref(self._collection)))
            row_count = int(_LIB.vector_collection_row_count(ctypes.byref(self._collection)))
            return {
                "name": self.name,
                "dimension": self.dimension,
                "metric": self.metric,
                "record_count": row_count,
                "live_count": live_count,
                "deleted_count": row_count - live_count,
                "metadata_schema": dict(self.metadata_schema),
            }


def connect() -> Database:
    return Database()


def batch_search(collection: Collection, *, query_vectors: Sequence[Sequence[float]], top_k: int = 10, where: Mapping[str, Any] | None = None, include_payload: bool = True) -> list[list[dict[str, Any]]]:
    return collection.batch_search(
        query_vectors=query_vectors,
        top_k=top_k,
        where=where,
        include_payload=include_payload,
    )
