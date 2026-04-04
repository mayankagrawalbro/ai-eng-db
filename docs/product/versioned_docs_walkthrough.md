# Walkthrough: Versioned Docs Retrieval With Metadata Filters

Versioned docs retrieval is the clearest current use case for Balarama.

The problem is simple: similarity alone can return the wrong version of a document. If a user asks how to stream responses in Python, you may find something semantically close from `v1`, even though only `v2` is valid for the current application.

Balarama fits this case well because it keeps the retrieval path local, exposes a small collection API, and lets you require typed metadata filters alongside vector search.

## What The Example Does

The sample app:

- creates one in-memory collection
- stores a small help-center style corpus
- tags every record with `product`, `version`, `doc_type`, `language`, and `updated_at`
- searches with a query vector plus metadata filters
- prints the top hits in rank order

The example lives in:

- `examples/python/versioned_docs_assistant.py`

## Run The Example

```sh
make python-lib
PYTHONPATH=python python examples/python/versioned_docs_assistant.py \
  --query "How do I stream responses in Python?" \
  --product sdk \
  --version v2
```

## Why This Example Is Credible

The corpus intentionally mixes:

- `sdk/v2` documents that should match
- `sdk/v1` documents that should be excluded by the version filter
- unrelated `billing/v2` and `realtime/v2` documents that should be excluded by the product filter

That means the filters are doing real work, not just dressing up an already-separated dataset.

## Expected Result Shape

With the default query and filters, the top hits should look like:

1. `streaming_python_v2`
2. `rotate_keys_v2`

The older `legacy_auth_v1` document should be excluded by `version="v2"`, and billing-related documents should be excluded by `product="sdk"`.

## Example: Batch Search

The sample program also supports a batch mode:

```sh
PYTHONPATH=python python examples/python/versioned_docs_assistant.py --batch-demo
```

That runs two queries through `batch_search()` and prints the top ids for each.

## Why The Example Uses A Tiny Embedder

The sample app includes a tiny deterministic embedder so the example stays runnable without any external model or API. It is there to make the retrieval flow concrete, not to claim state-of-the-art embedding quality.

In a real application, you would replace that embedder with your own embedding pipeline and keep the collection and filter logic the same.

## Current Takeaway

This is the kind of problem Balarama should be judged on:

- local retrieval inside a Python program
- filter correctness
- a small and understandable API
- predictable exact behavior
