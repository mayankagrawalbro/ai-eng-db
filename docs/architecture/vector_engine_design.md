# Vector Engine Design

## Objective

Build a small in-process vector retrieval engine for Python that is:

- exact by default
- fast on filtered queries
- simple to reason about
- straightforward to benchmark

## Design Principles

### 1. Filter First, Score Second

When a query includes selective metadata filters, we should narrow the candidate set before distance scoring whenever that is cheaper and preserves correctness.

### 2. Exact Search First

The first engine should prioritize correctness, trust, and predictable behavior. Approximate search can come later as an optional layer.

### 3. Typed Metadata

Metadata should not be an untyped JSON blob internally. We should support a small typed schema that enables efficient equality and range filtering.

### 4. Bulk Load as a First-Class Path

Large inserts should have a dedicated bulk path so that index construction can happen once instead of row-by-row.

### 5. Python-First Public API

The implementation may be in C, but the product should feel like a clean Python library.

## High-Level Architecture

The natural shape is a collection engine made of five cooperating layers.

### 1. Collection Metadata

Each collection should define:

- name
- vector dimension
- distance metric
- metadata schema
- primary id type

This metadata becomes the contract for all inserts and searches.

### 2. Vector Store

The vector store should own:

- contiguous vector memory
- row-to-vector position mapping
- optional normalized vectors for cosine search

For the first phase, a row-major `float32` layout is the simplest credible choice.

### 3. Metadata Store and Indexes

The metadata layer should own:

- typed field storage
- equality-friendly indexes
- range-friendly indexes for numeric/time fields
- record liveness

This is the part of the current hybrid-table prototype that is most reusable conceptually.

### 4. Filter Planner

Given a `where` clause, the planner should decide:

- whether to use an indexed filtered candidate set
- whether to scan all rows
- which metadata predicate should drive the first candidate collection

The first planner can be rule-based and still be useful.

### 5. Exact Search Kernel

The exact kernel should:

- score candidate vectors against a query vector
- maintain a top-k heap
- return ids, scores, and selected payload/metadata

The first metrics to support should likely be:

- cosine
- dot product
- L2 distance

## Query Flow

### Exact Search Without Filters

1. validate query vector shape
2. scan all live vectors
3. compute distance or similarity
4. maintain top-k
5. materialize results

### Exact Search With Filters

1. validate query vector and filter
2. use metadata indexes to build candidate row ids when selective
3. score only candidate vectors
4. maintain top-k
5. materialize results

### Batch Search

1. validate all query vectors
2. reuse collection metadata and filter plan
3. execute repeated exact searches efficiently
4. return one result set per query

## Proposed Module Boundaries

### Existing Foundation

- `src/core/table.c`: current typed row/index prototype
- `src/sql/sql.c`: current lightweight SQL prototype

### New Vector Modules

- `src/vector/collection.c`
- `src/vector/distance.c`
- `src/vector/search.c`
- `src/vector/filter_plan.c`
- `src/vector/storage.c`

### Future Public Headers

- `include/balarama/vector.h`
- `include/balarama/search.h`
- `include/balarama/collection.h`

## Supported Operations for the First Engine

- create collection
- bulk upsert
- delete by id
- get by id
- exact search
- exact filtered search
- batch search
- collection stats

## Operations to Defer

- ANN indexes
- hybrid dense+sparse retrieval
- reranking
- distributed execution
- persistence-first guarantees
- rich SQL over vectors
- joins across collections

## Python API Sketch

```python
import balarama as br

db = br.connect()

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

docs.upsert(
    ids=["a", "b"],
    vectors=[vec_a, vec_b],
    metadata=[
        {"product": "sdk", "version": "v2", "doc_type": "guide", "updated_at": 20260403},
        {"product": "sdk", "version": "v1", "doc_type": "api", "updated_at": 20250318},
    ],
    payload=["...", "..."],
)

results = docs.search(
    query_vector=query_vec,
    top_k=5,
    where={"product": "sdk", "version": "v2"},
)
```

## Relationship to the Current Prototype

The current hybrid table and SQL prototype should be treated as:

- a useful foundation for typed metadata indexing
- a source of lessons about contiguous layout and explicit ownership
- not yet the final public product shape

The vector engine will need dedicated vector storage and distance-scoring modules rather than just extending the current SQL table API.

## First Implementation Slice

The first implementation slice should optimize for correctness and API fit rather than indexed metadata performance.

That means the initial engine can be:

- exact by full vector scan
- filter-correct by metadata scan
- deterministic in result ordering
- strict about schema validation

This is enough to validate the public contract before we add metadata indexes and a smarter filter planner.
