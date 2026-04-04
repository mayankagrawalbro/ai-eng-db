# Codex Plugin Plan

Snapshot date: 2026-04-04

This document turns the Codex productization idea into an implementation plan we can execute locally on this machine.

## Goal

Package Balarama for Codex so a user can install a plugin and let Codex:

- index a codebase into Balarama
- run fast structural queries over that index
- use those results to explore the codebase more efficiently

## Product Shape

The recommended composition is:

- plugin for distribution
- skill for workflow guidance
- MCP server for actual runtime tools

That recommendation is based on:

- the official Codex MCP documentation: [Model Context Protocol – Codex](https://developers.openai.com/codex/mcp)
- the local Codex plugin manifest conventions in [plugin-json-spec.md](/Users/mayankagrawal/.codex/skills/.system/plugin-creator/references/plugin-json-spec.md)

## Important Product Decision

The first Codex release should **not** promise semantic code search.

The first Codex release should promise:

- fast structural codebase slicing
- local indexing
- explicit user-controlled refresh
- narrow, predictable tools

This keeps the Codex product aligned with Balarama’s current strengths.

## Recommended V1 Codex Use Case

The best initial Codex workflow is:

- index the current workspace
- store file-level or symbol-level metadata in Balarama
- let Codex ask structural questions quickly before reading lots of files manually

Examples:

- “Show Python test files under `sdk/` with fewer than 120 lines.”
- “Count TypeScript files under `web/` with TODOs.”
- “Show small functions with docstrings in this package.”
- “What directories contain the most indexed symbols?”

## Recommended V1 Scope

### Index Scope

Start with a universal file-level metadata index for any codebase.

Recommended file-level schema:

- `repo`
- `path`
- `directory`
- `extension`
- `language`
- `line_count`
- `byte_count`
- `path_depth`
- `is_test`
- `has_readme_style_name`

Optional v1.1 scope:

- Python symbol-level extraction
- function/class name
- symbol kind
- symbol line count
- has docstring

This staged approach is important:

- file-level indexing is broad and reliable
- cross-language symbol extraction is much harder

## Plugin Layout

Recommended repo-local plugin layout:

```text
plugins/
  balarama-codex/
    .codex-plugin/
      plugin.json
    skills/
      balarama-code-explorer/
        SKILL.md
    scripts/
      balarama_mcp_server.py
      index_workspace.py
    assets/
      icon.png
    .mcp.json
```

## MCP Tool Surface

The first MCP server should expose a very small tool set:

- `index_workspace`
- `refresh_workspace_index`
- `index_stats`
- `count_rows`
- `sum_column`
- `fetch_examples`
- `top_values`

Possible later tools:

- `inspect_schema`
- `list_saved_indexes`
- `drop_index`

## Tool Design Principles

- keep inputs explicit
- keep outputs structured
- do not expose raw internal engine details
- keep tool semantics close to the current Python API
- optimize for the codebase explorer story, not generic database usage

## Implementation Plan

### Phase 1: Scaffold The Plugin

Create a plugin scaffold using the Codex plugin conventions.

Deliverables:

- `plugin.json`
- plugin folder layout
- placeholder assets
- plugin metadata

### Phase 2: Write The Skill

The skill should teach Codex:

- when to use Balarama
- when indexing is needed
- what questions fit the structural slice workflow
- how to interpret returned fields

The skill should not duplicate the MCP protocol details.

### Phase 3: Build The Indexer

Implement a local indexer script that:

- walks the current workspace
- derives metadata rows
- loads them into a Balarama table
- saves the prepared metadata CSV or local cache for the session

Recommended starting point:

- file-level indexing only
- extension-based language detection
- line-count and path-depth derivation

### Phase 4: Build The MCP Server

Implement a stdio MCP server wrapper over the current Python package.

The MCP server should:

- start quickly
- keep one active workspace index in memory
- call the current Balarama Python API
- return small structured results

### Phase 5: Local Codex Testing

We should test the runtime in this environment first before worrying about distribution.

Recommended local testing order:

1. run the MCP server directly from the shell
2. add it to Codex with `codex mcp add ...`
3. verify the server appears in `codex mcp list`
4. ask Codex to index this repo
5. ask Codex structural questions against the index
6. iterate on tool names and result shapes

The official MCP docs confirm that Codex supports MCP servers in both CLI and IDE and that configuration is shared between them:

- [Model Context Protocol – Codex](https://developers.openai.com/codex/mcp)

## Local Testing Checklist

The local test should prove:

- the plugin files are discoverable
- the MCP server starts successfully
- indexing works on this repo
- at least one count query works
- at least one example fetch works
- at least one top-values query works
- Codex chooses the right tool when prompted naturally

## User Documentation For The Codex Plugin

The Codex-facing docs should include:

### Install

- how to install the plugin locally
- how to enable the MCP server

### First Run

- how to index a workspace
- what the first useful prompt looks like

### Good Prompts

- “Index this repo and show small Python test files.”
- “Count files under `src/` with more than 300 lines.”
- “Show the top directories by indexed file count.”

### Limits

- local only
- structural metadata only in v1
- no semantic code search in v1
- explicit reindexing

## Distribution Plan

Recommended order:

1. prove local plugin install and testing in this repo
2. write user docs and screenshots
3. finalize plugin metadata
4. decide whether the plugin should ship repo-local first or as a home-local plugin bundle

## Success Criteria

The Codex plugin is ready for first release when:

- a local Codex install can enable it successfully
- indexing this repo works end to end
- Codex can answer at least three natural codebase exploration prompts through the plugin
- the docs are clear enough that another user could repeat the setup

## Final Recommendation

The best next move is:

1. keep the Python library as the core product
2. build a repo-local Codex plugin on top of it
3. test that plugin locally on this machine
4. only then decide how broadly to distribute it
