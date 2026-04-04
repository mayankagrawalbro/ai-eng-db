# Balarama Vision Reset: Hybrid Load-Once Analytics

Snapshot date: 2026-04-03

## Why This Reset Exists

Balarama’s original differentiator was not “another vector database”.

It was a much more specific idea:

- keep a row-oriented in-memory source of truth
- keep a per-column sorted index view for fast filtering
- bridge both views through stable `rowid`
- load data once
- run many repeated queries and analytics very quickly

That remains the core product idea worth building.

The recent vector-retrieval work taught us something useful, but it also made the product drift away from the original architecture. The scan-based vector path is still valuable as an experiment, but it should not define the main product direction.

## Product Identity

Balarama should become a local in-memory analytical helper for load-once, query-many workloads.

In simple terms:

- you ingest a large tabular dataset once
- it lives in memory
- you repeatedly slice, filter, count, and summarize it
- you do this without running a server
- you do this on top of a hybrid row store plus column-index design

## Core Promise

Balarama is for datasets that are:

- large enough that repeated scans feel wasteful
- structured enough that equality and range filters matter
- stable enough that you can load them once and query them many times
- local enough that an embedded in-memory engine is an advantage

The promise is not “full SQL database”.

The promise is:

- fast local filtering
- stable row reconstruction
- simple repeated analytics
- predictable in-memory behavior

## Architectural Foundation

The foundation should return to the original hybrid structure documented in [../architecture/design_and_principles.md](../architecture/design_and_principles.md) and [../architecture/detailed_design.md](../architecture/detailed_design.md):

- one row store as the source of truth
- one sorted index array per column
- stable `rowid` bridging rows and column indexes
- fixed or explicitly managed in-memory capacity

This is not a full compressed columnar engine.

It is more precise to describe it as:

- row-oriented storage
- column-oriented sorted indexes
- in-memory analytical lookup

That is the real USP.

## Workload Model

The intended workload is intentionally narrow:

- load once
- query many times
- no update-heavy mutation model
- no transactional story
- no background compaction
- no server process

For the main product story, we should explicitly de-emphasize:

- `UPDATE`
- `UPSERT`
- `DELETE`
- multi-user concurrency
- persistence as a primary value proposition

Those features can exist later if needed, but they should not drive vNext.

## Query Shapes We Should Optimize For

The product should be designed around a small set of repeated, high-value query patterns:

- equality lookup on indexed columns
- range lookup on indexed numeric columns
- two- or few-predicate `AND` filtering
- fast row reconstruction from matching `rowid`s
- row counts on filtered subsets
- numeric sums on filtered subsets

That means Balarama should feel strongest when users ask questions like:

- “show me rows where `repo = X` and `split = test`”
- “find rows where `duration_ms` is between `50` and `200`”
- “count rows where `language = python` and `doc_len > 40`”
- “sum `token_count` for rows matching this slice”

## Target User Story

The best user story is not “operate a database”.

It is:

- build or download a dataset
- derive a few useful metadata columns
- load it into Balarama
- ask many structured questions while iterating on an engineering or AI workflow

This makes Balarama much closer to:

- a local analytical index
- a developer-side data slicer
- a repeated-query accelerator

than to:

- a general SQL engine
- an OLTP database
- a hosted data platform

## Product Non-Goals

For this direction, these should remain out of scope:

- vector search as the main product
- general-purpose database positioning
- broad SQL compatibility
- joins as the headline feature
- mutable operational data
- multi-writer concurrency
- durable storage as the primary promise

The vector branch can remain in the repo as an experiment, but it should not define the main product narrative.

## Proposed vNext Story

The clearest story is:

“Balarama is a hybrid in-memory row-plus-column analytical index for repeated local queries over large structured datasets.”

That story is strongest when the data:

- is already known ahead of time
- can be loaded in bulk
- benefits from fast repeated filters
- needs full-row access after fast filtering

## Practical Implications For Engineering

The next implementation path should favor:

- restoring the original row-store plus sorted-index architecture as the primary engine
- bulk loading over row-by-row mutation
- explicit support for million-row datasets
- a narrow analytics API over indexed filtering
- a use case that naturally fits immutable or mostly immutable data

The next implementation path should not favor:

- more scan-based search features
- more mutation features
- more benchmark work on architectures that do not match the intended USP

## Success Criteria

We should consider this reset successful when Balarama can:

- load at least one million rows into memory in a controlled way
- answer equality and range filters through column indexes rather than scans
- reconstruct full matching rows quickly through stable `rowid`
- support a story that feels authentic to modern software and AI tooling work
- show a real public use case where “load once, query many” is obviously the right model

## Current Direction After This Reset

The main product direction is now:

- original hybrid design first
- load-once analytics first
- use-case-driven dataset story first

The next documents to consult with this reset are:

- [../research/hybrid_use_case_research.md](../research/hybrid_use_case_research.md)
- [../architecture/design_and_principles.md](../architecture/design_and_principles.md)
- [../architecture/detailed_design.md](../architecture/detailed_design.md)
