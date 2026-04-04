# Codex Productization Strategy

Snapshot date: 2026-04-04

## Question

What is the right Codex packaging surface for Balarama:

- a skill
- a plugin
- or something else

## Recommendation

The best Codex productization path is:

- **plugin** as the installable unit
- **skill** inside the plugin for workflow guidance
- **MCP server** inside the plugin for actual Balarama-powered operations

In short:

- a skill alone is not enough
- a plugin alone is only packaging
- a plugin that bundles a skill and an MCP server is the right shape

## Why

### What A Skill Is Good For

A skill is best for:

- teaching Codex when Balarama should be used
- describing the intended workflow
- explaining what the tools mean
- keeping prompts and behavior consistent

That makes a skill very valuable, but it does not by itself give Codex a structured tool API for querying an index.

### What A Plugin Is Good For

Based on the local Codex plugin manifest spec in [plugin-json-spec.md](/Users/mayankagrawal/.codex/skills/.system/plugin-creator/references/plugin-json-spec.md), a plugin is the installable distribution unit that can bundle:

- `skills`
- `mcpServers`
- optional hooks
- optional apps

That makes the plugin the correct packaging surface if we want “anyone can install this in Codex.”

### Why MCP Matters

From the official Codex MCP docs, Codex supports MCP servers in both the CLI and IDE extension, and the configuration is shared between both clients. The docs describe MCP as the way to give Codex access to third-party tools and context. Source:

- [Model Context Protocol – Codex](https://developers.openai.com/codex/mcp)

That means if we want Codex to do more than read instructions, the proper runtime mechanism is an MCP server.

## Product Conclusion

For Balarama, the Codex product should be:

- a plugin users install
- containing a skill that explains the codebase-explorer workflow
- containing an MCP server that exposes Balarama-backed tools

This is the cleanest way to align:

- installability
- good UX
- structured tool use
- reuse of the existing Python library

## Recommended Plugin Shape

```text
balarama-codex/
  .codex-plugin/plugin.json
  skills/
    balarama-code-explorer/
      SKILL.md
  scripts/
    balarama_mcp_server.py
    index_codebase.py
  .mcp.json
  assets/
    icon.png
```

## Recommended Responsibilities

### Python Library

The Python package remains the core engine/API product:

- table creation
- CSV ingestion
- filtering
- counts
- sums
- examples
- value counts

### Codex Skill

The skill should teach Codex:

- when Balarama is useful
- what the indexed codebase schema means
- when to index first versus query an existing index
- how to interpret repo/path/function-level filters

### MCP Server

The MCP server should expose a small tool surface, for example:

- `index_codebase`
- `refresh_index`
- `index_stats`
- `count_rows`
- `sum_column`
- `fetch_examples`
- `top_values`

These tools should be narrow and predictable.

The first version should not try to expose every internal feature.

## Recommended First Codex Use Case

The first Codex use case should not be “index every possible semantic feature of a repo.”

It should be:

- scan the current codebase into a structured metadata table
- keep that table in memory or in a local temporary cache for the Codex session
- let Codex ask structural questions quickly

Examples:

- “Show Python test files with short functions and docstrings.”
- “Count files under this package with more than 300 lines.”
- “Give me five small functions in this repo that are good prompt examples.”
- “Show the top directories by number of indexed functions.”

That matches Balarama’s current strengths far better than trying to force semantic retrieval into the first Codex release.

## Ingestion Recommendation

The first Codex-facing indexer should build a **codebase metadata table**, not a semantic embedding table.

Recommended first schema:

- `language`
- `repo`
- `path`
- `directory`
- `symbol_name`
- `symbol_kind`
- `line_count`
- `doc_len_chars`
- `has_docstring`
- `path_depth`

This can be derived from repository contents without changing the Balarama core story.

## Scope Control

To keep the Codex plugin tractable, phase 1 should avoid:

- background syncing
- auto-reindex on every file change
- remote indexing services
- semantic search
- complex auth flows

The first version should be:

- local
- explicit
- single-workspace oriented
- index-on-demand

## Packaging Recommendation

For the Codex side, build in this order:

1. plugin scaffold
2. skill text
3. MCP server wrapper over the current Python API
4. codebase metadata indexer
5. local install/test flow
6. example prompts and screenshots

## Final Recommendation

If the question is “plugin or skill?”, the answer is:

- **plugin** for distribution
- **skill** inside the plugin for usage guidance
- **MCP server** inside the plugin for actual functionality

That is the most productizable and most technically honest Codex path for Balarama.
