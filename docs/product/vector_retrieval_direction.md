# Vector Retrieval Direction

## Product Thesis

Balarama should aim to be a simple, local, filter-first vector retrieval engine for Python.

The important part of that sentence is not just “vector retrieval”. It is:

- simple
- local
- filter-first
- Python-oriented

That gives the project a believable wedge in a crowded market.

## What We Want to Be Good At

The product should be strong where real applications often feel pain:

- exact vector search with predictable behavior
- equality and range filters over typed metadata
- in-process deployment with no server to operate
- small APIs that map directly to application code
- fast local ingest and repeated query performance

## What We Should Not Try to Be Yet

- a general hosted vector database
- a distributed retrieval platform
- an ANN-heavy benchmarking project
- a broad SQL database with joins and large analytical scope
- a full RAG platform with built-in embedding generation, reranking, and orchestration

## Why Filter-First Matters

Many practical retrieval tasks are not just “nearest neighbors”.

They are closer to:

- find similar code, but only in Python and only in this repo
- find relevant docs, but only for product `sdk` and version `v2`
- find similar tickets, but only from the payments team and only from the last 90 days
- find relevant product policies, but only for the EU and only after a certain effective date

If filters are wrong, users quickly lose trust even when the embedding model is good.

## V1 Operation Set

The initial surface should stay intentionally small.

The concrete proposed API and record contract are defined in [v1_collection_api.md](v1_collection_api.md).

### Collection Management

- create a collection with a fixed vector dimension and metric
- declare a typed metadata schema
- inspect basic collection stats

### Data Operations

- bulk insert or upsert records
- fetch records by id
- delete records by id
- optionally update metadata or payload fields in a controlled way

### Retrieval Operations

- exact `top_k` search
- exact `top_k` search with metadata filters
- batch search

### Export and Debugging

- export results as Python-native rows
- basic stats and introspection
- optional lightweight SQL for metadata-oriented inspection and debugging

## Likely Primary Use Cases

### Local Code Search

- semantic search over code chunks
- filters like `language`, `repo`, `path`, or `module`

### Versioned Docs Retrieval

- support/RAG retrieval over help-center or SDK docs
- filters like `product`, `version`, `doc_type`, and `updated_at`

### Private Agent Memory

- local email, notes, tickets, or event memory
- filters like `thread`, `sender`, `tag`, and time windows

### Catalog or Policy Retrieval

- semantic retrieval with strong business constraints
- filters like `brand`, `region`, `price`, and `effective_date`

## Product Principles

### 1. Local First

The engine should be easy to use inside a single Python process.

### 2. Correctness Before Cleverness

Exact filtered search should be trustworthy before we chase ANN complexity.

### 3. Simple Operations, Strong Performance

We should support a narrow set of operations well instead of a wide set poorly.

### 4. Python-Native Ergonomics

The public API should feel natural in Python instead of exposing C-centric mechanics.

### 5. Honest Benchmarking

Claims should emphasize:

- exactness
- filter correctness
- latency
- memory
- local simplicity

If we keep embeddings fixed, the right claim is usually:

- same retrieval quality as an exact baseline, with a simpler local engine and strong filtered-query behavior

## Immediate Next Product Questions

1. What metadata types are required in v1?
2. Which distance metrics are required in v1?
3. Do we support update-in-place in v1, or only upsert and delete?
4. Is SQL in v1 only for metadata/debugging, or part of the public core story?
5. Which Python result materializations are required at launch?
