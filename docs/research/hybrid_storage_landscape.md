# Hybrid Storage Landscape Research

Snapshot date: 2026-04-03

## Question

Is there anything else out there that is genuinely similar to Balarama’s intended design?

The intended design here means:

- one row-oriented source of truth
- one column-oriented access path per column
- sorted column-side structures for fast equality and range filtering
- stable row identity for reconstruction
- in-memory or memory-first execution
- load once, query many

## Short Answer

Yes, there is a real lineage of related ideas.

But the exact combination is still uncommon.

Most similar systems fall into one of five buckets:

1. systems that keep both row and column formats
2. systems that mix row-like and column-like layouts inside memory pages or partitions
3. systems that store columns in sorted order and reconstruct rows later
4. systems that choose row store or column store per table or partition
5. systems that are hybrid in spirit, but much larger and more general than Balarama should be

That means Balarama is not inventing the underlying concept from nothing, but it also is not just copying an obvious mainstream embedded design.

## Closest Conceptual Ancestors

### 1. Fractured Mirrors

Primary source:

- [A Case for Fractured Mirrors (VLDB 2002)](https://www.vldb.org/conf/2002/S12P03.pdf)

Why it matters:

- This is the closest conceptual ancestor.
- The paper explicitly proposes keeping both NSM (row-oriented) and DSM (column-oriented) copies and answering each query from the representation that fits best.

What is especially relevant:

- DSM is vertically partitioned by attribute.
- DSM keeps attribute-value-oriented access structures.
- NSM keeps full tuples together.
- The paper argues that neither format is best for all queries, so both should coexist.

Where it differs from Balarama:

- It is a mirrored-storage architecture, not a small embedded in-memory library.
- It is much more ambitious on storage-management questions than Balarama needs to be.

Bottom line:

- If someone asks whether the idea of combining row and column representations is legitimate, Fractured Mirrors is the strongest historical “yes”.

### 2. PAX

Primary source:

- [Weaving Relations for Cache Performance / PAX abstract](https://www.cs.cmu.edu/~natassa/aapubs/conference/abstract-pax.html)

Why it matters:

- PAX is an important page-layout hybrid.
- It keeps row grouping at the page level while grouping attribute values together within a page.

What is especially relevant:

- It is explicitly designed to improve cache behavior.
- It is a hybrid between pure row layout and pure decomposition by column.

Where it differs from Balarama:

- PAX is an in-page layout strategy, not “row store plus per-column global sorted indexes”.
- It improves locality but does not directly provide the same kind of per-column sorted lookup story.

Bottom line:

- PAX is a strong intellectual cousin, especially for the cache-conscious, in-memory part of the story.

### 3. HYRISE

Primary source:

- [HYRISE—A Main Memory Hybrid Storage Engine](https://awoc.wolski.fi/dlib/columnar/Grund10-HYRISE.pdf)

Why it matters:

- HYRISE is a main-memory hybrid database system.
- It partitions tables into vertical partitions of different widths depending on workload.

What is especially relevant:

- It is memory-first.
- It is explicitly cache-conscious.
- It argues that some columns should be stored in narrower column-like partitions and others in wider row-like partitions.

Where it differs from Balarama:

- HYRISE is workload-driven hybrid partitioning, not a simple fixed “rows plus sorted indexes for every column” design.
- It is intended for mixed OLTP/OLAP settings, while Balarama’s reset is deliberately narrower: load once, query many.

Bottom line:

- HYRISE is the closest research-system example for “main-memory hybrid design is a serious systems idea”.

## Closest Product-Line Relatives

### 4. SAP HANA

Primary sources:

- [Choosing the Appropriate Table Type (SAP Help)](https://help.sap.com/docs/SAP_HANA_PLATFORM/9de0171a6027400bb3b9bee385222eff/331a036f534841bba55fec0ad4c35019.html)
- [A Storage Advisor for Hybrid-Store Databases](https://arxiv.org/abs/1208.4169)

Why it matters:

- SAP HANA is a real hybrid-store database product line.
- The storage-advisor paper explicitly describes HANA as a hybrid-store database supporting row- and column-oriented data management.

What is especially relevant:

- HANA recognizes that some data or partitions fit row storage better, while others fit column storage better.
- The storage-advisor paper even considers horizontal and vertical partitioning across stores.

Where it differs from Balarama:

- HANA is a full enterprise database, not an embedded in-memory library.
- Its public product model is not “one row store plus one sorted per-column array”.
- The complexity level is far beyond Balarama’s target.

Bottom line:

- HANA validates the broad hybrid-store idea commercially, but it is not the exact structural template for Balarama.

### 5. Oracle Database In-Memory

Primary source:

- [Oracle Database In-Memory Guide](https://docs.oracle.com/cd/E96517_01/inmem/database-memory-guide.pdf)

Why it matters:

- Oracle explicitly describes a dual-format architecture where data can exist simultaneously in row and column forms.

What is especially relevant:

- The buffer cache holds the traditional row format.
- the IM column store keeps a columnar format optimized for scans.
- Oracle documents that queries can read from both memory areas.

Where it differs from Balarama:

- This is a very large enterprise database architecture.
- The column side is not exposed as simple sorted per-column arrays in the way Balarama is aiming to be understood.

Bottom line:

- Oracle is strong evidence that “row and column together” is a serious production design, not a toy idea.

### 6. SingleStore

Primary sources:

- [Storage in SingleStore](https://support.singlestore.com/hc/en-us/articles/4409180992916-Storage-in-SingleStore)

Why it matters:

- SingleStore supports both rowstore and columnstore tables in one system.

Where it differs from Balarama:

- It is mainly “same database, different table types”, not the same thing as one hybrid local structure with a row store plus sorted column-side access paths.

Bottom line:

- It validates market demand for row/column hybrid capability, but it is less structurally similar than Fractured Mirrors, PAX, or HYRISE.

## Closest “Sorted Columns” Relatives

### 7. C-Store and Vertica

Primary sources:

- [C-Store: A Column-oriented DBMS](https://web.eecs.umich.edu/~mozafari/fall2018/eecs584/papers/c-store.pdf)
- [Vertica auto-projections](https://docs.vertica.com/24.4.x/en/admin/projections/auto-projections/)

Why they matter:

- C-Store stores columns in projections and sorts them on projection sort keys.
- Vertica continues this lineage with sorted projections and superprojections.

What is especially relevant:

- C-Store’s projections are sorted.
- It supports reconstructing full rows from projections.
- Vertica documents sorted projections and automatic superprojections on load.

Where they differ from Balarama:

- They are fundamentally column-store-first systems.
- Their row reconstruction model is much heavier than Balarama’s intended simple `rowid` bridge.
- They are not “row store plus one sorted index per column”.

Bottom line:

- These are the strongest relatives for the “sorted columns” part of the design.
- They are less close on the “row store remains the source of truth” part.

## What Seems Most Similar To Balarama

If we rank similarity to the intended Balarama design:

1. Fractured Mirrors
2. HYRISE
3. PAX
4. Oracle dual-format
5. SAP HANA hybrid-store
6. C-Store / Vertica
7. SingleStore

That ranking is not about product success or sophistication.

It is about structural similarity to:

- row-plus-column together
- row reconstruction through stable identity
- selective use of the column side for filtering
- in-memory or memory-first behavior

## Important Conclusion

There is no obvious mainstream embedded Python-facing library whose public identity is:

- load once
- keep rows
- keep sorted per-column indexes
- run repeated local equality/range analytics

That gap is important.

It means Balarama can tell an honest story that is both:

- grounded in established database design ideas
- still differentiated in product shape

## Product Implication

This research supports a specific positioning:

Balarama should not claim to have invented hybrid storage.

Instead, it should say:

- the product draws from a real lineage of hybrid row/column ideas
- but it applies those ideas in a much smaller, simpler, local, in-memory form
- optimized for load-once, query-many developer workflows

## Recommended Language

Good phrasing:

- “hybrid row-plus-column in-memory analytical index”
- “row store with sorted per-column access paths”
- “load-once local analytics over structured datasets”

Avoid:

- “novel database architecture” without qualification
- “first hybrid row/column system”
- “vector database”

## Recommendation

The research is strong enough to justify returning fully to the original architecture.

It says:

- the foundation is real
- the idea has serious ancestors
- the exact small embedded form is still not crowded

That is a good place to build from.
