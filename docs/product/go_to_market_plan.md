# Go-To-Market Plan

Snapshot date: 2026-04-04

This plan assumes the core hybrid engine is feature-frozen for now.

The goal is not to keep expanding the engine.

The goal is to take the current Balarama library to market with:

- a stable Python story
- a clear use case
- working examples
- honest benchmark evidence
- an installable Codex integration path

## Product Position

Balarama should go to market as:

- a local in-memory hybrid analytical index for Python
- built for load-once, query-many workflows
- strongest for structured dataset slicing, not broad SQL or vector retrieval

The primary launch story should remain:

- code corpus slice explorer for AI-assisted software development

## Launch Principles

- keep the architecture stable
- avoid new engine complexity unless it blocks launch
- make the installation path boring and reliable
- make the first-use experience obvious
- make claims that are narrow, honest, and benchmark-backed

## Sequential Plan

### Phase 1: Release Readiness Verification

Before any public release push, rerun the full release checklist:

- `make test`
- `make wheel-smoke`
- `make demo-code-corpus`
- `make benchmark-codesearchnet-hybrid`

Release gating criteria:

- tests pass
- built wheel installs cleanly in a fresh virtualenv
- sample explorer demo works from the installed package path
- benchmark artifact is regenerated and linked from the docs

### Phase 2: Python Packaging Polish

Turn the current working package into a publishable Python package:

- move package metadata into a clear release configuration
- verify package metadata fields: name, version, description, license, author, homepage, repository
- confirm source distribution plus wheel build locally
- add a short PyPI-facing description derived from the current README
- decide the first public version tag
- prepare release notes for the first public release

Recommended scope for the first release:

- editable install supported
- wheel install supported
- local macOS release path verified

Later, but not required for the first announcement:

- Linux wheels
- Windows wheels
- PyPI publication automation

### Phase 3: Example Program Layer

We already have a repo demo in [code_corpus_slice_explorer.py](/Users/mayankagrawal/Documents/Balarama/examples/python/code_corpus_slice_explorer.py).

For launch, we should present examples at three levels:

- minimal example: 15-20 lines showing `from_csv`, `count`, `sum`, and `examples`
- user-style script: a practical reporting or prompt-prep script
- benchmark-scale example: how to run the CodeSearchNet workflow

The launch-ready example set should answer:

- “How do I use this in a normal Python script?”
- “What real question does this solve?”
- “How do I try it on my own data?”

### Phase 4: Documentation Ladder

The documentation should be organized as a funnel:

1. landing page:
   - what Balarama is
   - what it is for
   - how to install it

2. quick start:
   - one copy-paste example
   - one demo command

3. user guide:
   - common query patterns
   - schema expectations
   - load-once workflow

4. API reference:
   - exact Python surface

5. benchmark/result docs:
   - benchmark scope
   - artifact link
   - honest comparison framing

6. launch story docs:
   - short marketing copy
   - social post draft
   - use-case walkthrough

### Phase 5: Storytelling And Market Narrative

The launch narrative should stay focused:

- not a general-purpose database
- not a vector database
- not a hosted product

Instead:

- structured data loaded once
- local in-memory slicing
- row store plus sorted per-column access paths
- useful for AI engineering workflows like corpus prep and example selection

Claims we should make:

- local
- in-memory
- hybrid row-plus-column analytical index
- simple Python API
- public CodeSearchNet benchmark path with DuckDB comparator

Claims we should avoid:

- “beats DuckDB”
- “general SQL engine”
- “drop-in database replacement”
- “production distributed analytics system”

### Phase 6: Codex Productization

The Codex-facing product should be treated as a second packaging surface, not as a replacement for the Python package.

Recommended launch order:

1. release the Python library story
2. release a Codex integration for codebase exploration on top of it

The Codex strategy is documented in [codex_productization_strategy.md](/Users/mayankagrawal/Documents/Balarama/docs/research/codex_productization_strategy.md).

### Phase 7: Launch Assets

Before launch, we should have:

- clean README
- quick start
- sample Python program
- benchmark artifact
- benchmark summary doc
- one screenshot or terminal capture of the example program
- one short announcement post
- one slightly longer technical post or repo note

## Recommended Immediate Order

The best order from here is:

1. final verification pass
2. packaging metadata polish
3. launch-ready sample program review
4. README and quick-start tightening
5. Codex integration design and packaging
6. launch asset preparation
7. first public release

## Exit Criteria For “Ready To Launch”

Balarama is launch-ready when all of the following are true:

- a new user can install it and run the sample successfully
- the primary use case is obvious from the README
- the benchmark results are reproducible from a documented command
- the example program looks like something a real user would write
- the Codex integration direction is specified clearly enough to implement next without rethinking the product story
