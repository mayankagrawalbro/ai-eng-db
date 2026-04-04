# V1 Collection API and Record Schema

Snapshot date: 2026-04-03

## Purpose

This document defines the proposed v1 public contract for Balarama as a local, filter-first vector retrieval library for Python.

It answers four questions:

1. what objects exist in the public API
2. what operations they support
3. what a stored record looks like
4. what result and error shapes users should expect

The goal is to keep v1:

- small
- predictable
- easy to implement correctly
- directly useful for real filtered-retrieval tasks

## Design Defaults for V1

These defaults are deliberate and should be treated as part of the v1 scope:

- local and in-memory only
- one dense vector per record
- fixed vector dimension per collection
- fixed distance metric per collection
- exact search only
- `str` ids only
- typed metadata schema with a small type set
- filter language limited to equality, range predicates, and implicit `AND`
- `upsert`, `get`, `delete`, `search`, `batch_search`, and `stats` as the core operations

## Public Object Model

The Python-facing object model should be:

- `connect(...) -> Database`
- `Database.create_collection(...) -> Collection`
- `Database.get_collection(name) -> Collection`
- `Database.drop_collection(name) -> None`
- `Collection` methods for data and search operations

The `Database` object is a lightweight local owner for collections. It is not a server connection and does not imply persistence.

## Top-Level API

### `connect()`

```python
import balarama as br

db = br.connect()
```

Behavior:

- creates an in-memory local database object
- owns zero or more named collections
- does not require a path, URL, or service configuration in v1

## Collection Definition

### `Database.create_collection(...)`

```python
docs = db.create_collection(
    "docs",
    dimension=768,
    metric="cosine",
    metadata_schema={
        "product": br.string,
        "version": br.string,
        "doc_type": br.string,
        "updated_at": br.int64,
    },
)
```

Proposed signature:

```python
create_collection(
    name: str,
    *,
    dimension: int,
    metric: str = "cosine",
    metadata_schema: dict[str, MetadataType] | None = None,
    capacity: int | None = None,
) -> Collection
```

Rules:

- `name` must be non-empty and unique within the `Database`
- `dimension` must be positive
- `metric` must be one of:
  - `"cosine"`
  - `"dot"`
  - `"l2"`
- `metadata_schema` is optional
- `capacity` is optional in the public API; if present, it is only a hint for initial sizing

V1 behavior:

- collection schema is fixed after creation
- metadata fields and their types cannot be altered in v1
- one collection stores one vector dimension and one metric only

### `Database.get_collection(name)`

```python
docs = db.get_collection("docs")
```

Proposed signature:

```python
get_collection(name: str) -> Collection
```

Behavior:

- returns an existing collection
- raises `CollectionNotFoundError` if the name is unknown

### `Database.drop_collection(name)`

```python
db.drop_collection("docs")
```

Proposed signature:

```python
drop_collection(name: str) -> None
```

Behavior:

- removes the collection from the local database object
- raises `CollectionNotFoundError` if the name is unknown

## Collection Schema

Each collection has a fixed schema:

- `name: str`
- `dimension: int`
- `metric: Literal["cosine", "dot", "l2"]`
- `id_type: str`, fixed to `"string"` in v1
- `metadata_schema: dict[str, MetadataType]`

## Supported Metadata Types

The recommended v1 metadata types are:

- `br.string`
- `br.int64`
- `br.float64`
- `br.bool`

Notes:

- timestamps should be represented as `int64` in v1
- categorical tags should be represented as `string`
- no nested metadata objects in v1
- no array/list metadata values in v1

## Record Schema

Each stored record conceptually has four parts:

- `id`
- `vector`
- `metadata`
- `payload`

### Canonical Record Shape

```python
{
    "id": "doc_123",
    "vector": [0.12, -0.44, 0.91, ...],
    "metadata": {
        "product": "sdk",
        "version": "v2",
        "doc_type": "guide",
        "updated_at": 20260403,
    },
    "payload": "How to rotate API keys safely...",
}
```

### Record Rules

- `id` is required
- `vector` is required
- `metadata` is required
- `payload` is optional

More specifically:

- `id` must be a `str`
- `vector` must have exactly `collection.dimension` numeric elements
- vector values are accepted as Python numbers and stored internally as `float32`
- `metadata` must be present in every record in v1
- `metadata` must contain exactly the declared schema fields in v1
- every metadata value must match the declared field type
- `payload` is optional text attached to the record

### Payload Rules

In v1, the public API should accept:

- `str`
- `None`

## Insert and Upsert API

### `Collection.upsert(records)`

```python
docs.upsert([
    {
        "id": "doc_1",
        "vector": vec1,
        "metadata": {"product": "sdk", "version": "v2", "doc_type": "guide", "updated_at": 20260403},
        "payload": "How to rotate API keys",
    },
    {
        "id": "doc_2",
        "vector": vec2,
        "metadata": {"product": "sdk", "version": "v2", "doc_type": "api", "updated_at": 20260301},
        "payload": "Streaming responses in Python",
    },
])
```

Proposed signature:

```python
upsert(records: Sequence[RecordLike]) -> int
```

Where `RecordLike` is a dict-like object matching the record schema.

V1 behavior:

- if `id` does not exist, insert a new record
- if `id` already exists, replace the existing record contents with the new record
- replacement is whole-record replacement in v1, not field-level patching

Return value:

- number of processed records

## Fetch API

### `Collection.get(ids)`

```python
records = docs.get(["doc_1", "doc_2"])
```

Proposed signature:

```python
get(ids: Sequence[str]) -> list[Record | None]
```

Behavior:

- returns one entry per requested id
- result order matches input order
- missing ids are returned as `None`

## Delete API

### `Collection.delete(ids)`

```python
result = docs.delete(["doc_3", "doc_4"])
```

Proposed signature:

```python
delete(ids: Sequence[str]) -> int
```

Behavior:

- deleting a missing id is a no-op
- the method returns how many existing records were deleted

## Search API

### `Collection.search(...)`

```python
results = docs.search(
    query_vector=query_vec,
    top_k=5,
    where={"product": "sdk", "version": "v2"},
)
```

Proposed signature:

```python
search(
    *,
    query_vector: Sequence[float],
    top_k: int = 10,
    where: FilterLike | None = None,
    include_payload: bool = True,
) -> list[SearchHit]
```

Rules:

- `query_vector` must match collection dimension
- `top_k` must be positive
- `where` is optional
- result count may be less than `top_k` if fewer live records match

### Search Result Shape

Each hit should expose:

- `id`
- `score`
- `metadata`
- optional `payload`

Recommended shape:

```python
{
    "id": "doc_1",
    "score": 0.9123,
    "metadata": {"product": "sdk", "version": "v2"},
    "payload": "How to rotate API keys",
}
```

Score semantics:

- for `"cosine"` and `"dot"`, higher is better
- for `"l2"`, lower distance is better internally, but the result API should still be explicit about the metric

For v1, the simplest path is:

- return a numeric `score`
- document that result ordering depends on the collection metric
- keep ordering deterministic for ties using `id`

## Batch Search API

### `Collection.batch_search(...)`

```python
results = docs.batch_search(
    query_vectors=[query_a, query_b],
    top_k=5,
    where={"product": "sdk"},
)
```

Proposed signature:

```python
batch_search(
    *,
    query_vectors: Sequence[Sequence[float]],
    top_k: int = 10,
    where: FilterLike | None = None,
    include_payload: bool = True,
) -> list[list[SearchHit]]
```

Behavior:

- applies the same filter to every query in v1
- returns one hit list per query vector

This is enough for:

- benchmark workloads
- repeated query evaluation
- batched application use

## Stats API

### `Collection.stats()`

```python
stats = docs.stats()
```

Proposed signature:

```python
stats() -> CollectionStats
```

Suggested fields:

- `name`
- `dimension`
- `metric`
- `record_count`
- `live_count`
- `deleted_count`
- `metadata_schema`

Optional later additions:

- allocated capacity
- memory estimates
- field-level index stats

## Filter Language

The filter language should be intentionally small in v1.

### Supported Operators

- equality
- `<`
- `<=`
- `>`
- `>=`
- implicit `AND`

### Recommended Python Filter Shape

Equality-only shorthand:

```python
where={"product": "sdk", "version": "v2"}
```

Explicit operator form:

```python
where={
    "product": {"eq": "sdk"},
    "updated_at": {"gte": 20260101},
}
```

Mixed example:

```python
where={
    "product": "sdk",
    "updated_at": {"gte": 20260101},
    "score": {"lt": 0.95},
}
```

### Filter Rules

- top-level fields are implicitly combined with `AND`
- every field referenced in `where` must exist in the collection metadata schema
- operator sets must be valid for the field type
- range operators are only supported for `int64` and `float64` in v1

### Explicitly Out of Scope for V1

- `OR`
- nested boolean groups
- `IN`
- prefix or substring matching
- regex matching
- array membership filters
- arbitrary user-defined predicates

These can be revisited later, but they should not complicate the first engine.

## Error Model

The Python API should raise exceptions, not expose status codes.

Recommended v1 exception family:

- `BalaramaError`
- `SchemaError`
- `CollectionExistsError`
- `CollectionNotFoundError`
- `RecordValidationError`
- `DimensionMismatchError`
- `FilterValidationError`

Examples:

- creating an existing collection raises `CollectionExistsError`
- searching with the wrong vector length raises `DimensionMismatchError`
- inserting bad metadata raises `RecordValidationError`
- filtering on an unknown field raises `FilterValidationError`

## Determinism Rules

V1 should be explicit about deterministic behavior:

- `get(ids)` preserves input order for found ids
- `search()` returns results sorted by metric-specific score and then by `id`
- `upsert(records)` processes records in input order

These rules make testing and benchmarking much easier.

## Minimal End-to-End Example

```python
import balarama as br

db = br.connect()

docs = db.create_collection(
    "docs",
    dimension=4,
    metric="cosine",
    metadata_schema={
        "product": br.string,
        "version": br.string,
        "updated_at": br.int64,
    },
)

docs.upsert([
    {
        "id": "a",
        "vector": [0.9, 0.1, 0.0, 0.0],
        "metadata": {"product": "sdk", "version": "v2", "updated_at": 20260403},
        "payload": "Rotate API keys",
    },
    {
        "id": "b",
        "vector": [0.8, 0.2, 0.0, 0.0],
        "metadata": {"product": "sdk", "version": "v1", "updated_at": 20250318},
        "payload": "Legacy auth guide",
    },
])

result = docs.search(
    query_vector=[1.0, 0.0, 0.0, 0.0],
    top_k=3,
    where={"product": "sdk", "version": "v2"},
)
```

## What This Means for the First Engine Slice

The first implementation slice should aim to support:

- collection creation
- schema validation
- whole-record upsert
- get by id
- delete by id
- exact search
- exact search with equality and numeric range filters
- batch search

It does not need to support:

- persistence
- ANN
- SQL over vectors
- complex boolean filter trees
- partial record patch updates

## Likely V2 Additions

If v1 works well, likely follow-on additions are:

- `IN` filters
- partial metadata updates
- optional persistence
- vector export/import helpers
- Arrow or NumPy interop
- ANN indexes
- richer batch APIs
