# Use Case Research For The Hybrid Reset

Snapshot date: 2026-04-03

## Objective

This note resets the use-case search around Balarama’s original architecture:

- one row store
- one sorted index per column
- stable `rowid`
- load once
- query many

The goal is to identify a real story that:

- is relatable to people building AI-enabled software
- fits equality/range filtering and simple analytics
- works honestly with a one-million-row in-memory benchmark
- does not force Balarama away from its original design

## Decision Criteria

The best use case should have most of these properties:

- strongly structured rows
- repeated filtering on a few important columns
- natural numeric ranges for secondary filters
- repeated counts and sums
- low need for row-by-row mutation after load
- a local workflow where an embedded engine is believable
- a public dataset story we can explain and reproduce

## Shortlist

### 1. Recommended: Code Corpus Slice Explorer

Story:

Load a large table of function-level code metadata into memory and repeatedly carve out subsets for AI-assisted engineering work:

- dataset preparation
- prompt and exemplar selection
- corpus inspection
- eval slice creation
- repository-specific code understanding

Why it fits the architecture:

- rows are stable after ingest
- filters are highly structured
- row reconstruction matters after filtering
- repeated local queries are the whole point

Why it fits the audience:

- people building coding agents and AI development workflows immediately understand code-corpus slicing
- it feels close to real day-to-day work
- it does not require semantic search to be useful

Good filter columns:

- `language`
- `repo`
- `split`
- `path`
- `func_name`
- `code_len_chars`
- `doc_len_chars`
- `code_line_count`
- `path_depth`
- `has_docstring`

Good example questions:

- “Show Python functions in repo `X` from the test split with docstrings longer than `40` chars.”
- “Count JavaScript rows in repo `Y` where code length is under `120` lines.”
- “Sum code length for training examples in language `python`.”
- “Find short, well-documented functions in repo `Z` for prompt exemplars.”

Why it is authentic:

- these are real structural questions people ask when preparing corpora and eval slices for AI workflows
- the data is naturally load-once and query-many
- the story is about fast structured slicing, not pretending to do semantic retrieval

Dataset fit:

- [CodeSearchNet official repository](https://github.com/github/CodeSearchNet)
- current local prepared Python-only slice already exists in this repo at `457,461` rows
- the all-language corpus is comfortably above one million rows and is therefore a strong scale target

Recommended benchmark story:

- use the current Python-only local slice for development
- use all-language CodeSearchNet metadata for the first one-million-plus benchmark

### 2. Backup: GitHub Activity Explorer

Story:

Load a large table of GitHub events and let developers or AI-tool builders repeatedly analyze repository activity locally.

Why it fits:

- naturally append-then-query in offline workflows
- equality/range filters are meaningful
- one day of events already gives large scale

Good filter columns:

- `repo`
- `event_type`
- `actor`
- `hour`
- `is_bot`
- `payload_size`
- `created_at_epoch`

Good example questions:

- “Count pull-request events for repo `X` between two timestamps.”
- “Find push events by bots over a payload threshold.”
- “Sum payload size for CI-related events during a release window.”

Why it is only a backup:

- it requires a new ingestion and normalization workflow
- the nested JSON is less immediately aligned with the current repo assets
- the story is strong, but it is a bigger setup step than the code-corpus path

Dataset fit:

- [GH Archive](https://www.gharchive.org/)

### 3. Later Internal Story: Agent Run Log Explorer

Story:

Load structured agent/eval/tool-call logs into memory and repeatedly inspect failure slices and performance patterns.

Why it fits:

- perfect match for load-once repeated filtering
- highly relatable to AI-enabled development teams

Why it is later:

- we do not yet have a clean public benchmark dataset for this
- it is a better second story after the public benchmark is established

## Recommended Use Case

The best primary use case is:

`Code Corpus Slice Explorer for AI-assisted software development`

This is the best fit because it gives us all of the following at once:

- authentic relevance to AI software work
- a public dataset story
- a million-row path
- alignment with the original hybrid architecture
- no need to pretend Balarama is something it is not

It also gives us a very clear product message:

“Load a large code metadata table once, then slice it instantly by repo, language, split, size, and other structural filters.”

That message fits Balarama much better than a scan-based vector story.

## Recommended One-Million-Row Test Case

The first serious scale test should be:

`All-language CodeSearchNet metadata table`

Recommended shape:

- one row per function
- derived numeric metadata computed at ingest time
- string columns for repo and structural identity
- no updates after load

Suggested schema:

- `language` as `STRING`
- `repo` as `STRING`
- `split` as `STRING`
- `path` as `STRING`
- `func_name` as `STRING`
- `code_url` as `STRING`
- `code_len_chars` as `INT`
- `doc_len_chars` as `INT`
- `code_line_count` as `INT`
- `path_depth` as `INT`
- `has_docstring` as `INT`

Suggested benchmark questions:

- equality-heavy slice by `repo`, `language`, and `split`
- range filters on `code_len_chars`, `doc_len_chars`, and `code_line_count`
- `count_live` over filtered subsets
- `sum_live` for one numeric metric over filtered subsets

## How Current Local Assets Fit

We already have a useful development starting point:

- current local Python-only prepared CodeSearchNet cache: `457,461` rows
- current small verification benchmark: `20,000` rows / `20` queries

That means we do not need to go back to zero.

The sensible path is:

1. keep the current vector work as an experimental branch
2. rebuild the main engine direction on the original hybrid design
3. use the Python-only CodeSearchNet slice for schema and workflow development
4. promote the benchmark to an all-language CodeSearchNet table for the first million-plus run

## Recommendation

The next product step should be:

- treat the hybrid row-store plus sorted-index design as the primary engine again
- define a code-metadata workload around CodeSearchNet
- build a load-once analytical API for that workload
- create the first one-million-plus benchmark around all-language CodeSearchNet

That gives Balarama a story that is:

- honest
- technically aligned with the USP
- relevant to AI-enabled software development
- strong enough to benchmark and share publicly
