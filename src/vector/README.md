# Vector Module Plan

This directory is the landing zone for vector-search-specific engine code.

This directory now contains the first collection-level vector foundation module:

- `vector.c`: exact dense-vector scoring, `VectorCollection`, typed metadata, and filtered search
- `../include/balarama/vector.h`: public C header for the first vector foundation

Expected next modules:

- `distance.c`
- `search.c`
- `storage.c`
- `filter_plan.c`

The first implementation target remains an exact local vector engine with typed metadata filters.
