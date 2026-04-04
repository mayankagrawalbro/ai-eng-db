# Demo and Benchmark Plan

## Why This Matters

Balarama will not be judged only on internal design quality.

It will be judged on whether it solves a recognizable real retrieval problem with:

- trustworthy results
- correct filters
- strong local latency
- a simple developer experience

## Current Public-Corpus Benchmark

The first implemented public-corpus benchmark in this repo uses the official Python documentation archives across multiple versions.

Why this is the right first benchmark:

- public and easy to reproduce
- versioned by design, which makes filtering meaningful
- close to the versioned-docs retrieval story we already use in examples
- small enough to run locally as part of normal iteration

Current benchmark entry point:

```sh
make benchmark-python-docs
```

Current comparison layers in that benchmark:

- brute-force exact baseline for correctness
- Balarama release-mode Python path
- SQLite `:memory:` as the first similar local-system comparator
- LanceDB local tables as the first local vector-store comparator
- DuckDB `:memory:` as the next non-vector local-system comparator

## Claim Discipline

For the first benchmark wave, keep the embedding model fixed across systems.

That means the honest claims are:

- same exact-search retrieval quality as the reference baseline
- correct filtered results
- simple local deployment
- competitive local latency and memory behavior

We should not claim “better relevance” unless we add reranking, hybrid retrieval, or a stronger embedding model.

## Recommended Public Benchmark

### Filtered Code Search

Use a public code-search dataset such as [CodeSearchNet](https://github.com/github/CodeSearchNet) as the first benchmark.

Why this is the best first benchmark:

- recognizable and public
- close to an actual Python developer workflow
- naturally filterable by fields like `language`, `repo`, and `path`
- well aligned with local AI coding assistants and repo search tools

### Suggested Benchmark Shape

- start with one language, likely Python
- embed queries and code chunks with one fixed embedding model
- store code chunk vectors plus metadata such as:
  - `language`
  - `repo`
  - `path`
  - `module`

### Metrics to Report

- `nDCG@10`
- `Recall@k`
- filter compliance rate
- exact top-k agreement with a brute-force filtered baseline
- ingest/build time
- p50 and p95 query latency
- memory footprint

## Recommended End-to-End Demo

### Versioned Docs or Help-Center Retrieval

Build a small public docs corpus with metadata such as:

- `product`
- `version`
- `doc_type`
- `updated_at`

Why this is a strong demo:

- it is immediately understandable
- filtered retrieval is essential because wrong-version results are harmful
- it maps directly to local RAG or SDK-assistant use cases

### Demo Story

Show queries like:

- “How do I rotate API keys?”
- “How do I stream responses in Python?”

Then apply hard filters such as:

- only `product = sdk`
- only `version = v2`
- only `doc_type in {guide, api}`

### Demo Success Criteria

- correct filter behavior
- useful top-k support passages
- low local query latency
- easy setup inside one Python process

## Secondary Demo Candidates

### Local Semantic Memory

Possible corpus:

- public email or ticket data, such as [EnronData](https://enrondata.org/en/latest/about/)

Useful filters:

- sender
- thread
- date range
- tag or mailbox

### Catalog or Policy Retrieval

Possible filters:

- category
- brand
- region
- price range
- effective date

This is a strong product demo for typed filters, even if it is less standard as a benchmark.

## Evaluation Workflow

1. Choose one fixed embedding model.
2. Build a brute-force exact baseline over the filtered candidate set.
3. Run Balarama with the same vectors and the same filters.
4. Compare:
   - quality metrics
   - exact result agreement where applicable
   - filter correctness
   - latency
   - memory

## First Deliverables to Aim For

- a reproducible public-docs benchmark script
- a reproducible filtered code-search benchmark script
- a small docs-retrieval demo corpus and example queries
- benchmark result tables checked into `artifacts/benchmarks/`
- an example Python program under `examples/python/`
