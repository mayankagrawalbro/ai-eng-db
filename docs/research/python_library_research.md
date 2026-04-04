# Python Library Research for Balarama

Snapshot date: 2026-04-03

## Objective

This note surveys Python-accessible libraries that are genuinely relevant to Balarama’s next stage:

- in-process
- in-memory or happily used in-memory
- useful from Python, not just from C
- capable of real work, not just demos
- informative for API design

The goal is not to find a perfect match. The goal is to identify:

- the closest product shapes already proven in practice
- the real tasks users reach for them to solve
- the public APIs that make those libraries feel usable
- the parts we should copy, avoid, or delay

## What Balarama Is Today

Based on the current repo docs, Balarama is a small hybrid in-memory table engine with:

- full row storage plus sorted per-column indexes
- stable `rowid` bridging row and index views
- fast equality and range lookup
- logical delete
- fixed creation-time capacity
- simple SQL for `CREATE TABLE`, `INSERT`, and `SELECT`
- CSV import

Current strengths and limits are documented in [../../README.md](../../README.md), [../product/user_guide.md](../product/user_guide.md), [../architecture/design_and_principles.md](../architecture/design_and_principles.md), and [../benchmarking/performance_report.md](../benchmarking/performance_report.md).

The important product implication is this:

- Balarama is currently much closer to an embedded lookup-oriented analytical helper than to a general-purpose database.

That distinction matters because it changes which libraries are worth copying.

## Shortlist of Relevant Comparators

### 1. SQLite via Python `sqlite3`

Official docs:

- [Python `sqlite3` docs](https://docs.python.org/3/library/sqlite3.html)
- [SQLite in-memory databases](https://www.sqlite.org/inmemorydb.html)
- [PEP 249 DB-API 2.0](https://peps.python.org/pep-0249/)

Why it matters:

- It is the default embedded SQL baseline in Python.
- It already solves the “small database inside one Python process” story.
- Its API is familiar to almost every Python developer who has touched SQL.

Important API patterns:

- `sqlite3.connect(":memory:")`
- `execute`, `executemany`, `executescript`
- DB-API cursor methods like `fetchone`, `fetchmany`, `fetchall`
- parameter binding instead of string formatting
- `row_factory` and `sqlite3.Row` for named-column access

Real-world use cases it proves:

- ephemeral relational state inside an application
- tests that need a real SQL engine without infrastructure
- small local workflow tools
- lightweight ETL or data cleanup jobs
- internal tools where “stdlib + SQL” is a major adoption advantage

Why it is not Balarama’s full target:

- SQLite is row-store and transactional first.
- Balarama’s strongest current story is repeated point and range lookup on indexed in-memory data, not durability or broad SQL coverage.

Lesson for us:

- If Balarama offers SQL in Python, it should strongly consider a DB-API-compatible surface because that is the default Python mental model for embedded SQL.

### 2. DuckDB

Official docs:

- [DuckDB Python overview](https://duckdb.org/docs/stable/clients/python/overview)
- [DuckDB Python DB-API](https://duckdb.org/docs/stable/clients/python/dbapi.html)
- [DuckDB import from Pandas](https://duckdb.org/docs/stable/guides/python/import_pandas.html)
- [DuckDB relational API on Pandas](https://duckdb.org/docs/stable/guides/python/relational_api_pandas)
- [DuckDB `UPDATE` statement](https://duckdb.org/docs/current/sql/statements/update)

Why it matters:

- This is the strongest current benchmark for “embedded analytical database that feels great in Python”.
- It supports in-memory use, SQL, a relational API, and tight interop with Pandas, Polars, and Arrow.
- It is widely used for real notebook, local analytics, and ETL workloads.

Important API patterns:

- `duckdb.connect()` or `duckdb.connect(":memory:")`
- `duckdb.sql(...)` for simple global-query usage
- `con.sql(...)` and DB-API fetch methods
- result conversion to Python tuples, Pandas, Polars, Arrow, and NumPy
- querying Python variables directly by name
- `CREATE TABLE ... AS SELECT * FROM my_df`
- `INSERT INTO ... SELECT * FROM my_df`
- relation objects that are lazily evaluated until materialized

Real-world use cases it proves:

- notebook analytics on local data
- CSV/Parquet/Pandas/Arrow staging and joins
- in-process OLAP-style transformations without running a server
- temporary or semi-persistent data marts inside Python jobs

Why it is not Balarama’s exact target:

- DuckDB is already excellent for general analytical SQL.
- Trying to out-DuckDB DuckDB on joins, aggregates, files, and broad SQL would be the wrong battle.

Lesson for us:

- Balarama should copy DuckDB’s ingestion and result-conversion ergonomics, not its entire ambition.
- Bulk ingest from Python objects must be first-class.
- Result conversion must be easy and cheap.

### 3. Polars

Official docs:

- [Polars SQL introduction](https://docs.pola.rs/user-guide/sql/intro/)
- [Polars SQL Python API](https://docs.pola.rs/api/python/dev/reference/sql/python_api.html)
- [`DataFrame.with_columns`](https://docs.pola.rs/api/python/stable/reference/dataframe/api/polars.DataFrame.with_columns.html)
- [Polars lazy usage](https://docs.pola.rs/user-guide/lazy/using/)

Why it matters:

- Polars is a major example of a Python library that is not “a database” but is absolutely used for real high-performance in-memory tabular work.
- Its SQL support exists, but the primary API is an expression/dataframe API.

Important API patterns:

- `pl.DataFrame(...)`
- `pl.SQLContext(...)`
- `ctx.register(...)`
- `ctx.execute(...)`
- `with_columns`, `filter`, `group_by`, `join`
- eager and lazy execution modes

Real-world use cases it proves:

- high-speed in-memory transformations
- feature engineering
- dataframe-heavy ETL pipelines
- mixed SQL + dataframe workflows

What is especially instructive for Balarama:

- SQL can be a convenience layer rather than the whole product.
- Users often want both:
  - SQL for quick ad hoc queries
  - a Python-native API for common operations

Important mismatch:

- Polars does not aim to be a mutable row-by-row in-memory database.
- Its mutation model is expression-centric, not “update rows in place”.

Lesson for us:

- Balarama should expose Python-native lookup and mutation helpers, not only SQL strings.
- If we ever add a richer expression layer, it should be later, not phase one.

### 4. DataFusion Python

Official docs:

- [DataFusion in Python](https://datafusion.apache.org/python/)
- [DataFusion SQL guide](https://datafusion.apache.org/python/user-guide/sql.html)
- [DataFusion DataFrame guide](https://datafusion.apache.org/python/user-guide/dataframe/index.html)
- [Custom table provider](https://datafusion.apache.org/python/user-guide/io/table_provider.html)

Why it matters:

- DataFusion is a useful comparison for “Arrow-native query engine exposed in Python”.
- It offers both SQL and DataFrame-style APIs.
- It is especially interesting because it supports custom table providers, which suggests future interoperability options if Balarama ever wants to participate in a larger query ecosystem.

Important API patterns:

- `ctx = SessionContext()`
- `ctx.sql(...)`
- `ctx.table(...)`
- `register_csv`, `read_parquet`, `from_arrow`
- lazy `DataFrame` plans with `collect`, `show`, `to_pandas`
- parameterized SQL in modern releases

Real-world use cases it proves:

- embedded query execution over Arrow-friendly data
- programmatic query construction in Python
- custom data source integration

Why it is secondary for us:

- Today Balarama is not Arrow-native and not expression-plan-driven.
- DataFusion is more useful as an interoperability and API-shape reference than as a direct product match.

Lesson for us:

- If we want long-term ecosystem relevance, Arrow export and maybe later Arrow import are valuable.
- A future integration path could be “Balarama table as a registered query source”, but that should be a later phase.

### 5. Ibis

Official docs:

- [Ibis connection APIs](https://ibis-project.org/reference/connection)
- [Ibis DuckDB backend](https://ibis-project.org/backends/duckdb)
- [Ibis SQLite backend](https://ibis-project.org/backends/sqlite)
- [Does Ibis understand SQL?](https://ibis-project.org/posts/does-ibis-understand-sql/index.html)

Why it matters:

- Ibis is not a storage engine, but it is a strong precedent for Python relational API design.
- It shows how users value a backend-agnostic table-expression layer.

Important API patterns:

- `ibis.connect(...)`
- `ibis.memtable(...)`
- `create_table`, `insert`, `table`, `sql`, `execute`
- expressions like `filter`, `select`, `mutate`, `aggregate`

Real-world use cases it proves:

- backend-independent analytical code
- SQL-adjacent workflows without raw SQL everywhere
- portable tabular pipelines

Why it is secondary for us:

- Balarama first needs a good engine-facing Python API before it needs a backend-agnostic abstraction layer.

Lesson for us:

- Table objects should feel composable and Pythonic.
- It may be worth planning for an eventual Ibis adapter, but not building an Ibis-like expression system as phase one.

## Comparator Summary

| Library | Closest fit to Balarama | Strongest lesson |
| --- | --- | --- |
| SQLite | Embedded in-process SQL baseline | Ship a familiar DB-API-like SQL surface |
| DuckDB | Best benchmark for embedded analytics in Python | Make ingest and result conversion excellent |
| Polars | Best benchmark for dataframe-first ergonomics | Offer Python-native operations, not only SQL |
| DataFusion | Future ecosystem interoperability reference | Arrow-compatible export/import will matter |
| Ibis | API design reference | Keep table objects composable and pleasant |

## Real Use Cases Where Balarama Could Be Legitimately Useful

The use cases in this section are product inferences drawn from:

- Balarama’s current design and benchmarked strengths
- the kinds of workflows the comparator libraries make easy

They are not claims about an existing Balarama user base.

Balarama should not start by aiming at “general embedded database for everything”.

A more credible first positioning is:

- a very fast in-process indexed table for repeated lookup-heavy workloads from Python

The best real use cases for that positioning are below.

### 1. Repeated Enrichment Against Reference Data

Example:

- load a product, user, geo, fraud-rule, or pricing reference table once
- repeatedly look up rows by exact key or by numeric range
- reconstruct matching records cheaply

Why Balarama fits:

- current design already has sorted per-column indexes
- point lookup and range lookup are the strongest benchmarked paths

Why this is a real Python task:

- feature engineering
- request-time enrichment
- batch scoring and rules pipelines
- local analytics and data-cleaning scripts

### 2. Rules Engines and Threshold Matching

Example:

- “find all rules where country = US and score between 500 and 650”
- “find all tax bands or discount ranges matching this amount”
- “find all intervals or categories that apply to this event”

Why Balarama fits:

- range scans are a first-class primitive
- simple multi-predicate filters are already aligned with the current SQL scope

### 3. Simulation and Backtesting Workloads

Example:

- load a snapshot of market, experiment, or gameplay state
- run many repeated filters and lookups against the same table
- compute repeated projections or summary metrics

Why Balarama fits:

- data is loaded once, queried many times
- in-memory speed matters more than persistence

### 4. Ephemeral SQL Scratchpad Inside Python Programs

Example:

- tests, internal tools, notebooks, or one-off utilities
- user wants something lighter than running Postgres and more specialized than a plain list of dicts

Why Balarama fits:

- if the Python API is simple enough, this becomes a very usable niche

### 5. CSV-to-Indexed-Table Utility Layer

Example:

- read a CSV file
- index one or more important columns
- run repeated lookup or range-filter tasks over it from Python

Why Balarama fits:

- CSV import already exists
- this can become a compelling “fast local reference table” story

## Where Balarama Should Not Compete First

The research strongly suggests avoiding these goals in phase one:

- not a full SQL replacement for SQLite
- not a full analytical warehouse replacement for DuckDB
- not a full dataframe replacement for Polars
- not a general multi-backend relational abstraction like Ibis

That means the first Python product pitch should probably be something like:

- “an indexed in-memory table for fast lookup, range filtering, and lightweight SQL inside Python”

That pitch matches the current implementation much better than:

- “a new general-purpose database”

## API Patterns Worth Copying

### 1. A Connection or Database Object

Users expect some top-level object that owns tables and query execution.

Precedent:

- `sqlite3.connect(...)`
- `duckdb.connect(...)`
- `SessionContext()`
- `ibis.connect(...)`

Implication for Balarama:

- start with a top-level `connect()` or `Database()` API, even if everything is still single-process and in-memory

### 2. Table Objects With Direct Methods

Users do not want every operation to go through raw SQL.

Precedent:

- DuckDB relation methods
- Polars dataframe methods
- Ibis table methods

Implication for Balarama:

- table objects should directly support the operations Balarama is genuinely good at
- especially equality lookup, range lookup, bulk insert, row count, and export

### 3. First-Class Bulk Ingest

This is the biggest practical lesson from DuckDB and DataFrame libraries.

Users need:

- `insert_many(...)`
- `from_records(...)`
- `read_csv(...)`
- later `from_pandas(...)` and `from_arrow(...)`

Why this matters especially for Balarama:

- the current eager sorted-index insertion path is the main scaling bottleneck for unordered loads
- a Python library without a good bulk-load story will feel toy-like very quickly

### 4. Parameterized SQL

If SQL is present, parameters should be present.

Precedent:

- DB-API 2.0
- `sqlite3`
- DuckDB DB-API
- DataFusion parameterized SQL

Implication for Balarama:

- avoid making users interpolate values into SQL strings
- a small prepared-statement or DB-API-style parameter story will matter a lot for usability

### 5. Result Objects That Can Be Consumed Several Ways

Users want different materialization targets depending on task.

Good options:

- tuples
- dict-like rows
- iterators
- list of dicts
- later Pandas and Arrow

Precedent:

- `fetchone`, `fetchmany`, `fetchall`
- `sqlite3.Row`
- DuckDB `.df()`, `.arrow()`, `.pl()`, `.fetchall()`

Implication for Balarama:

- even if the engine core stays minimal, the Python result API should feel flexible

### 6. Explicitness About Laziness

If an API is lazy, users need that to be obvious.

Precedent:

- DuckDB relations
- Polars lazy frames
- DataFusion dataframes

Implication for Balarama:

- phase one should probably stay eager for direct lookup APIs
- if SQL returns a result object, materialization rules should be simple and obvious

### 7. Schema Definition Should Feel Natural in Python

Users should not need to think in C structs.

Good patterns to consider:

- dict schema: `{"id": int, "name": str, "age": int}`
- explicit type objects: `{"id": br.int64, "name": br.string()}`
- tuple list for ordered schema when needed

### 8. Named Access Beats Positional-Only Access

The current C API naturally exposes row and cell access through indexes.

Python users will usually prefer:

- `row["name"]`
- `row.name`
- `result.columns`

This is a very important usability upgrade.

## Candidate API Direction for Balarama

This is not the final design. It is a research-backed starting point for the next phase.

### Top-Level Shape

```python
import balarama as br

db = br.connect()
people = db.create_table(
    "people",
    schema=[
        ("id", br.int64),
        ("name", br.string),
        ("age", br.int64),
        ("city", br.string),
    ],
    indexes=["id", "age", "city"],
    capacity=100_000,
)
```

Why this shape:

- familiar to SQLite and DuckDB users
- gives us a place to put multiple tables later
- makes SQL execution and direct table methods both natural

### Direct Table Methods

```python
people.insert_one({"id": 1, "name": "Ada", "age": 35, "city": "London"})

people.insert_many([
    {"id": 2, "name": "Bob", "age": 28, "city": "Paris"},
    {"id": 3, "name": "Cleo", "age": 41, "city": "Rome"},
])

people.find_eq("city", "London")
people.find_range("age", 30, 40)
people.count()
people.sum("age")
```

Why this shape:

- directly exposes Balarama’s strongest primitives
- avoids forcing users through SQL for simple lookup tasks

### SQL Surface

```python
rows = db.sql(
    "SELECT name, age FROM people WHERE city = ? AND age >= ?",
    ["London", 30],
).fetchall()
```

Why this shape:

- familiar to DB-API users
- easy to document
- does not require expression-API complexity

### Bulk Load Helpers

```python
people.load_csv("people.csv", header=True)
people.extend(records)
```

Later:

```python
people.from_pandas(df)
people.to_pandas()
people.to_arrow()
```

Why this shape:

- bulk ingest is mandatory for credibility
- Pandas and Arrow interop matters for real adoption

### Result Materialization

```python
result = db.sql("SELECT * FROM people")
result.columns
result.fetchone()
result.fetchmany(1000)
result.fetchall()
result.to_dicts()
```

Why this shape:

- proven mental model
- easy bridge from SQL to Python-native use

## Things We Should Probably Not Copy in Phase One

- no full lazy expression DSL
- no attempt to mirror the entire Polars or Ibis operator surface
- no broad SQL engine ambitions like joins, windows, rich DDL, or file-format federation
- no persistence-first product framing
- no Python API that exposes raw `rowid` arrays as the main user experience

`rowid` can remain an internal power tool, but it should not be the primary public abstraction.

## Gap Between This Direction and the Current Core

The current engine is already good enough to justify a Python library experiment, but there are important gaps.

### Engine Gaps

- bulk load with deferred index build
- auto-growing capacity or a better growth story
- real update support, not just insert and logical delete
- more than one table managed under a database object
- SQL parameters
- SQL aggregate coverage beyond the direct C helper

### Python Binding Gaps

- exception mapping instead of status-code handling
- Python-friendly schema specification
- Python-friendly row/result objects
- memory-safe conversion between Python strings and C-owned string storage
- iterable result sets
- packaging and wheels
- GIL strategy for long scans or bulk load operations

### Ergonomic Gaps

- better import story than row-by-row insertion
- direct named-column access
- documentation that starts from Python, not from the C test harness

## Recommended Product Position for Phase One

The most credible first version is:

- an in-memory indexed table library for Python
- optimized for repeated equality and range lookups
- with optional lightweight SQL for familiar querying
- focused on local workflows, reference data, rules, simulation, and ETL scratchpads

That is niche, but it is a real niche.

It also matches the current implementation far better than a “new embedded SQL database” story.

## Recommended Next-Step Design Questions

These should drive the next phase:

1. Do we want the primary public object to be `Database`, `Connection`, or both?
2. Which operations should be first-class table methods in phase one?
3. Do we commit to DB-API-like SQL from day one?
4. Which bulk ingest paths are mandatory for launch?
5. What is the result object contract?
6. Do we promise Pandas or Arrow export in phase one, or phase two?
7. Is update support mandatory for the first Python release, or can we start with insert + select + delete + lookup?

## Bottom Line

The research suggests a clear strategy:

- copy SQLite’s familiarity
- copy DuckDB’s ingestion and conversion ergonomics
- copy Polars’s willingness to expose Python-native table operations
- keep DataFusion and Ibis in mind for future interoperability
- do not try to compete with all of them at once

If we keep the scope centered on “fast indexed in-memory lookup tables for Python”, Balarama has a believable and useful product direction.
