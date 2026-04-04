# Repo Launch Surface

Snapshot date: 2026-04-04

## Recommendation

Do **not** split Balarama into a new repository right now.

The current repo already contains the launch-ready product surface. Creating a second repository now would add avoidable overhead:

- duplicated release work
- duplicated docs work
- duplicated packaging work
- unclear history between the experimental and launch code paths

The better move is:

- keep this repo
- make the launch surface explicit
- clearly mark experimental and non-launch surfaces
- keep the rest available, but outside the main story

## Why A New Repo Is Not Worth It Yet

The product-facing path is already coherent in this repo:

- native C hybrid table engine
- Python package
- examples
- tests
- benchmark path
- launch docs

The main clutter is not architectural confusion. It is mostly:

- experimental vector-path code
- older prototype-oriented docs
- generated local build output

That is easier to manage with clear boundaries than with a new repository.

## Launch-Facing Surface

These should be treated as the core launch product:

### Packaging And Build

- [pyproject.toml](/Users/mayankagrawal/Documents/Balarama/pyproject.toml)
- [setup.py](/Users/mayankagrawal/Documents/Balarama/setup.py)
- [MANIFEST.in](/Users/mayankagrawal/Documents/Balarama/MANIFEST.in)
- [Makefile](/Users/mayankagrawal/Documents/Balarama/Makefile)
- [.github/workflows/ci.yml](/Users/mayankagrawal/Documents/Balarama/.github/workflows/ci.yml)

### Native Engine

- [include/balarama/table.h](/Users/mayankagrawal/Documents/Balarama/include/balarama/table.h)
- [src/core/table.c](/Users/mayankagrawal/Documents/Balarama/src/core/table.c)

### Python Product Surface

- [python/balarama/hybrid.py](/Users/mayankagrawal/Documents/Balarama/python/balarama/hybrid.py)
- [python/balarama/code_corpus.py](/Users/mayankagrawal/Documents/Balarama/python/balarama/code_corpus.py)
- [python/balarama/__init__.py](/Users/mayankagrawal/Documents/Balarama/python/balarama/__init__.py)

### Examples

- [examples/python/code_corpus_slice_explorer.py](/Users/mayankagrawal/Documents/Balarama/examples/python/code_corpus_slice_explorer.py)
- [examples/python/prepare_prompt_examples.py](/Users/mayankagrawal/Documents/Balarama/examples/python/prepare_prompt_examples.py)
- [examples/data/code_corpus_sample.csv](/Users/mayankagrawal/Documents/Balarama/examples/data/code_corpus_sample.csv)

### Tests

- [tests/c/test_table.c](/Users/mayankagrawal/Documents/Balarama/tests/c/test_table.c)
- [tests/python/test_hybrid.py](/Users/mayankagrawal/Documents/Balarama/tests/python/test_hybrid.py)

### Benchmark Path

- [benchmarks/python/benchmark_codesearchnet_hybrid.py](/Users/mayankagrawal/Documents/Balarama/benchmarks/python/benchmark_codesearchnet_hybrid.py)
- [benchmarks/python/codesearchnet_metadata_dataset.py](/Users/mayankagrawal/Documents/Balarama/benchmarks/python/codesearchnet_metadata_dataset.py)
- [artifacts/benchmarks/codesearchnet_hybrid_benchmark.json](/Users/mayankagrawal/Documents/Balarama/artifacts/benchmarks/codesearchnet_hybrid_benchmark.json)

### Launch Docs

- [README.md](/Users/mayankagrawal/Documents/Balarama/README.md)
- [docs/product/quickstart.md](/Users/mayankagrawal/Documents/Balarama/docs/product/quickstart.md)
- [docs/product/user_guide.md](/Users/mayankagrawal/Documents/Balarama/docs/product/user_guide.md)
- [docs/product/python_api_reference.md](/Users/mayankagrawal/Documents/Balarama/docs/product/python_api_reference.md)
- [docs/product/code_corpus_slice_explorer.md](/Users/mayankagrawal/Documents/Balarama/docs/product/code_corpus_slice_explorer.md)
- [docs/product/go_to_market_plan.md](/Users/mayankagrawal/Documents/Balarama/docs/product/go_to_market_plan.md)
- [docs/benchmarking/codesearchnet_hybrid_results.md](/Users/mayankagrawal/Documents/Balarama/docs/benchmarking/codesearchnet_hybrid_results.md)

## Experimental Or Secondary Surface

These can stay in the repo, but should not be treated as the launch story:

### Vector Path

- [python/balarama/api.py](/Users/mayankagrawal/Documents/Balarama/python/balarama/api.py)
- [include/balarama/vector.h](/Users/mayankagrawal/Documents/Balarama/include/balarama/vector.h)
- [src/vector/vector.c](/Users/mayankagrawal/Documents/Balarama/src/vector/vector.c)
- [docs/product/vector_retrieval_direction.md](/Users/mayankagrawal/Documents/Balarama/docs/product/vector_retrieval_direction.md)
- [docs/product/v1_collection_api.md](/Users/mayankagrawal/Documents/Balarama/docs/product/v1_collection_api.md)
- [docs/architecture/vector_engine_design.md](/Users/mayankagrawal/Documents/Balarama/docs/architecture/vector_engine_design.md)

### Legacy / Prototype Context

- [internal/AGENTS.md](/Users/mayankagrawal/Documents/Balarama/internal/AGENTS.md)
- [docs/benchmarking/demo_plan.md](/Users/mayankagrawal/Documents/Balarama/docs/benchmarking/demo_plan.md)
- [docs/benchmarking/performance_report.md](/Users/mayankagrawal/Documents/Balarama/docs/benchmarking/performance_report.md)
- [docs/benchmarking/test_plan.md](/Users/mayankagrawal/Documents/Balarama/docs/benchmarking/test_plan.md)
- [docs/product/versioned_docs_walkthrough.md](/Users/mayankagrawal/Documents/Balarama/docs/product/versioned_docs_walkthrough.md)
- [docs/research/python_library_research.md](/Users/mayankagrawal/Documents/Balarama/docs/research/python_library_research.md)

## Generated Or Local-Only Surface

These should not be part of the launch narrative and should stay out of versioned product decisions:

- `build/`
- `dist/`
- `dist-test-wheel/`
- `python/balarama/_native/`
- `python/balarama.egg-info/`
- `__pycache__/`

## Recommended Repo Policy

For launch, the repo should communicate a simple rule:

- hybrid code-corpus workflow is the main product
- vector path remains experimental
- generated files are not product surface

## Suggested Near-Term Cleanup

Without changing the engine further, the most valuable cleanup is:

1. keep README and quick start focused on the hybrid path
2. add this launch-surface note to the repo guide
3. avoid featuring vector examples in the main landing flow
4. keep build artifacts ignored
5. treat the Codex plugin as a new product surface built on top of this repo

## Final Recommendation

For this phase:

- do not create a new repo
- do not split history
- keep the current repo as the canonical source
- make the launch boundary explicit and disciplined
