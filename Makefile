CC ?= cc
COMMON_CFLAGS ?= -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic
DEBUG_CFLAGS ?= $(COMMON_CFLAGS) -g
RELEASE_CFLAGS ?= $(COMMON_CFLAGS) -O3 -DNDEBUG
CPPFLAGS ?= -Iinclude
LDLIBS ?= -lm
PYTHON ?= python3
DIST_VENV ?= $(BUILD_DIR)/venv-dist
DIST_PYTHON := $(DIST_VENV)/bin/python

UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
SHARED_EXT := dylib
SHARED_LDFLAGS := -dynamiclib
else
SHARED_EXT := so
SHARED_LDFLAGS := -shared
endif

BUILD_DIR ?= build
DEBUG_DIR := $(BUILD_DIR)/debug
RELEASE_DIR := $(BUILD_DIR)/release
BENCHMARK_VENV ?= $(BUILD_DIR)/venv-bench
BENCHMARK_PYTHON := $(BENCHMARK_VENV)/bin/python
WHEEL_VENV ?= $(BUILD_DIR)/venv-wheel-smoke
WHEEL_SMOKE_PYTHON := $(WHEEL_VENV)/bin/python

CORE_DEBUG_OBJS := $(DEBUG_DIR)/table.o $(DEBUG_DIR)/sql.o
CORE_RELEASE_OBJS := $(RELEASE_DIR)/table.o $(RELEASE_DIR)/sql.o
VECTOR_DEBUG_OBJ := $(DEBUG_DIR)/vector.o
VECTOR_PYTHON_OBJ := $(DEBUG_DIR)/vector_python.o
VECTOR_PYTHON_RELEASE_OBJ := $(RELEASE_DIR)/vector_python.o
TABLE_PYTHON_OBJ := $(DEBUG_DIR)/table_python.o
TABLE_PYTHON_RELEASE_OBJ := $(RELEASE_DIR)/table_python.o
TEST_TABLE_OBJ := $(DEBUG_DIR)/test_table.o
TEST_VECTOR_OBJ := $(DEBUG_DIR)/test_vector.o
BENCH_OBJ := $(RELEASE_DIR)/benchmark_table.o
PYTHON_LIB := $(DEBUG_DIR)/libbalarama_vector.$(SHARED_EXT)
PYTHON_LIB_RELEASE := $(RELEASE_DIR)/libbalarama_vector.$(SHARED_EXT)
PYTHON_TABLE_LIB := $(DEBUG_DIR)/libbalarama_table.$(SHARED_EXT)
PYTHON_TABLE_LIB_RELEASE := $(RELEASE_DIR)/libbalarama_table.$(SHARED_EXT)

TEST_TABLE_BIN := $(DEBUG_DIR)/test_table
TEST_VECTOR_BIN := $(DEBUG_DIR)/test_vector
BENCH_BIN := $(RELEASE_DIR)/benchmark_table

all: $(TEST_TABLE_BIN)

$(DEBUG_DIR) $(RELEASE_DIR):
	mkdir -p $@

$(DEBUG_DIR)/table.o: src/core/table.c include/balarama/table.h | $(DEBUG_DIR)
	$(CC) $(CPPFLAGS) $(DEBUG_CFLAGS) -c $< -o $@

$(RELEASE_DIR)/table.o: src/core/table.c include/balarama/table.h | $(RELEASE_DIR)
	$(CC) $(CPPFLAGS) $(RELEASE_CFLAGS) -c $< -o $@

$(DEBUG_DIR)/sql.o: src/sql/sql.c include/balarama/sql.h include/balarama/table.h | $(DEBUG_DIR)
	$(CC) $(CPPFLAGS) $(DEBUG_CFLAGS) -c $< -o $@

$(RELEASE_DIR)/sql.o: src/sql/sql.c include/balarama/sql.h include/balarama/table.h | $(RELEASE_DIR)
	$(CC) $(CPPFLAGS) $(RELEASE_CFLAGS) -c $< -o $@

$(DEBUG_DIR)/vector.o: src/vector/vector.c include/balarama/vector.h | $(DEBUG_DIR)
	$(CC) $(CPPFLAGS) $(DEBUG_CFLAGS) -c $< -o $@

$(DEBUG_DIR)/vector_python.o: src/vector/vector.c include/balarama/vector.h | $(DEBUG_DIR)
	$(CC) $(CPPFLAGS) $(DEBUG_CFLAGS) -fPIC -c $< -o $@

$(RELEASE_DIR)/vector_python.o: src/vector/vector.c include/balarama/vector.h | $(RELEASE_DIR)
	$(CC) $(CPPFLAGS) $(RELEASE_CFLAGS) -fPIC -c $< -o $@

$(DEBUG_DIR)/table_python.o: src/core/table.c include/balarama/table.h | $(DEBUG_DIR)
	$(CC) $(CPPFLAGS) $(DEBUG_CFLAGS) -fPIC -c $< -o $@

$(RELEASE_DIR)/table_python.o: src/core/table.c include/balarama/table.h | $(RELEASE_DIR)
	$(CC) $(CPPFLAGS) $(RELEASE_CFLAGS) -fPIC -c $< -o $@

$(PYTHON_LIB): $(VECTOR_PYTHON_OBJ) | $(DEBUG_DIR)
	$(CC) $(SHARED_LDFLAGS) -o $@ $(VECTOR_PYTHON_OBJ) $(LDLIBS)

$(PYTHON_LIB_RELEASE): $(VECTOR_PYTHON_RELEASE_OBJ) | $(RELEASE_DIR)
	$(CC) $(SHARED_LDFLAGS) -o $@ $(VECTOR_PYTHON_RELEASE_OBJ) $(LDLIBS)

$(PYTHON_TABLE_LIB): $(TABLE_PYTHON_OBJ) | $(DEBUG_DIR)
	$(CC) $(SHARED_LDFLAGS) -o $@ $(TABLE_PYTHON_OBJ) $(LDLIBS)

$(PYTHON_TABLE_LIB_RELEASE): $(TABLE_PYTHON_RELEASE_OBJ) | $(RELEASE_DIR)
	$(CC) $(SHARED_LDFLAGS) -o $@ $(TABLE_PYTHON_RELEASE_OBJ) $(LDLIBS)

$(DEBUG_DIR)/test_table.o: tests/c/test_table.c include/balarama/sql.h include/balarama/table.h | $(DEBUG_DIR)
	$(CC) $(CPPFLAGS) $(DEBUG_CFLAGS) -c $< -o $@

$(DEBUG_DIR)/test_vector.o: tests/c/test_vector.c include/balarama/vector.h | $(DEBUG_DIR)
	$(CC) $(CPPFLAGS) $(DEBUG_CFLAGS) -c $< -o $@

$(RELEASE_DIR)/benchmark_table.o: benchmarks/c/benchmark_table.c include/balarama/table.h | $(RELEASE_DIR)
	$(CC) $(CPPFLAGS) $(RELEASE_CFLAGS) -c $< -o $@

$(TEST_TABLE_BIN): $(CORE_DEBUG_OBJS) $(TEST_TABLE_OBJ) | $(DEBUG_DIR)
	$(CC) $(CPPFLAGS) $(DEBUG_CFLAGS) -o $@ $(CORE_DEBUG_OBJS) $(TEST_TABLE_OBJ) $(LDLIBS)

$(TEST_VECTOR_BIN): $(VECTOR_DEBUG_OBJ) $(TEST_VECTOR_OBJ) | $(DEBUG_DIR)
	$(CC) $(CPPFLAGS) $(DEBUG_CFLAGS) -o $@ $(VECTOR_DEBUG_OBJ) $(TEST_VECTOR_OBJ) $(LDLIBS)

$(BENCH_BIN): $(CORE_RELEASE_OBJS) $(BENCH_OBJ) | $(RELEASE_DIR)
	$(CC) $(CPPFLAGS) $(RELEASE_CFLAGS) -o $@ $(CORE_RELEASE_OBJS) $(BENCH_OBJ) $(LDLIBS)

c-test: $(TEST_TABLE_BIN) $(TEST_VECTOR_BIN)
	$(TEST_TABLE_BIN)
	$(TEST_VECTOR_BIN)

python-lib: $(PYTHON_LIB) $(PYTHON_TABLE_LIB)

python-lib-release: $(PYTHON_LIB_RELEASE) $(PYTHON_TABLE_LIB_RELEASE)

python-test: $(PYTHON_LIB) $(PYTHON_TABLE_LIB)
	BALARAMA_NATIVE_LIB=$(PYTHON_LIB) BALARAMA_TABLE_LIB=$(PYTHON_TABLE_LIB) PYTHONPATH=python $(PYTHON) -m unittest discover -s tests/python -p 'test_*.py'

demo-python: $(PYTHON_LIB) $(PYTHON_TABLE_LIB)
	BALARAMA_NATIVE_LIB=$(PYTHON_LIB) BALARAMA_TABLE_LIB=$(PYTHON_TABLE_LIB) PYTHONPATH=python $(PYTHON) examples/python/versioned_docs_assistant.py

demo-python-smoke: $(PYTHON_LIB) $(PYTHON_TABLE_LIB)
	BALARAMA_NATIVE_LIB=$(PYTHON_LIB) BALARAMA_TABLE_LIB=$(PYTHON_TABLE_LIB) PYTHONPATH=python $(PYTHON) examples/python/docs_demo.py

demo-code-corpus: $(PYTHON_LIB) $(PYTHON_TABLE_LIB)
	BALARAMA_NATIVE_LIB=$(PYTHON_LIB) BALARAMA_TABLE_LIB=$(PYTHON_TABLE_LIB) PYTHONPATH=python $(PYTHON) examples/python/code_corpus_slice_explorer.py

benchmark-python-docs: $(PYTHON_LIB_RELEASE) $(PYTHON_TABLE_LIB_RELEASE)
	BALARAMA_NATIVE_LIB=$(PYTHON_LIB_RELEASE) BALARAMA_TABLE_LIB=$(PYTHON_TABLE_LIB_RELEASE) PYTHONPATH=python $(PYTHON) benchmarks/python/benchmark_python_docs.py

benchmark-env:
	$(PYTHON) -m venv $(BENCHMARK_VENV)
	. $(BENCHMARK_VENV)/bin/activate && python -m pip install --upgrade pip setuptools wheel
	. $(BENCHMARK_VENV)/bin/activate && python -m pip install -e ".[benchmark]"

wheel:
	rm -rf dist
	$(PYTHON) -m pip wheel . -w dist

dist-env:
	$(PYTHON) -m venv $(DIST_VENV)
	. $(DIST_VENV)/bin/activate && python -m pip install --upgrade pip setuptools wheel build twine

dist-build: dist-env
	rm -rf dist
	. $(DIST_VENV)/bin/activate && python -m build

dist-check: dist-build
	. $(DIST_VENV)/bin/activate && python -m twine check dist/*

wheel-smoke: wheel
	rm -rf $(WHEEL_VENV)
	$(PYTHON) -m venv $(WHEEL_VENV)
	. $(WHEEL_VENV)/bin/activate && python -m pip install --upgrade pip setuptools wheel
	. $(WHEEL_VENV)/bin/activate && python -m pip install dist/*.whl
	. $(WHEEL_VENV)/bin/activate && python -c 'from pathlib import Path; import tempfile; import balarama as br; db = br.connect(); docs = db.create_collection("docs", dimension=3, metric="cosine", metadata_schema={"product": br.string, "version": br.string}); docs.upsert([{"id": "doc1", "vector": [1.0, 0.0, 0.0], "metadata": {"product": "sdk", "version": "v2"}, "payload": "Streaming docs"}]); hits = docs.search(query_vector=[1.0, 0.0, 0.0], top_k=1, where={"product": "sdk"}); assert hits[0]["id"] == "doc1"; fd, path = tempfile.mkstemp(suffix=".csv"); Path(path).write_text("language,repo,split,path,func_name,code_len_chars,doc_len_chars,code_line_count,has_docstring,path_depth\npython,openai/sdk-python,test,sdk/tests/test_stream.py,test_stream,120,34,12,1,3\n", encoding="utf-8"); explorer = br.CodeCorpusExplorer.from_csv(path); assert explorer.count(language="python", split="test") == 1; assert explorer.examples(language="python", split="test", limit=1)[0]["func_name"] == "test_stream"; explorer.close(); print("wheel_smoke_ok", hits[0]["id"])'

benchmark-python-docs-lancedb: $(PYTHON_LIB_RELEASE) $(PYTHON_TABLE_LIB_RELEASE) benchmark-env
	BALARAMA_NATIVE_LIB=$(PYTHON_LIB_RELEASE) BALARAMA_TABLE_LIB=$(PYTHON_TABLE_LIB_RELEASE) PYTHONPATH=python $(BENCHMARK_PYTHON) benchmarks/python/benchmark_python_docs.py --with-lancedb

benchmark-python-docs-duckdb: $(PYTHON_LIB_RELEASE) $(PYTHON_TABLE_LIB_RELEASE) benchmark-env
	BALARAMA_NATIVE_LIB=$(PYTHON_LIB_RELEASE) BALARAMA_TABLE_LIB=$(PYTHON_TABLE_LIB_RELEASE) PYTHONPATH=python $(BENCHMARK_PYTHON) benchmarks/python/benchmark_python_docs.py --with-duckdb

benchmark-python-docs-all: $(PYTHON_LIB_RELEASE) $(PYTHON_TABLE_LIB_RELEASE) benchmark-env
	BALARAMA_NATIVE_LIB=$(PYTHON_LIB_RELEASE) BALARAMA_TABLE_LIB=$(PYTHON_TABLE_LIB_RELEASE) PYTHONPATH=python $(BENCHMARK_PYTHON) benchmarks/python/benchmark_python_docs.py --with-lancedb --with-duckdb

benchmark-codesearchnet-python: $(PYTHON_LIB_RELEASE) $(PYTHON_TABLE_LIB_RELEASE) benchmark-env
	BALARAMA_NATIVE_LIB=$(PYTHON_LIB_RELEASE) BALARAMA_TABLE_LIB=$(PYTHON_TABLE_LIB_RELEASE) PYTHONPATH=python $(BENCHMARK_PYTHON) benchmarks/python/benchmark_codesearchnet_python.py --max-queries 10 --skip-batch

benchmark-codesearchnet-python-small: $(PYTHON_LIB_RELEASE) $(PYTHON_TABLE_LIB_RELEASE) benchmark-env
	BALARAMA_NATIVE_LIB=$(PYTHON_LIB_RELEASE) BALARAMA_TABLE_LIB=$(PYTHON_TABLE_LIB_RELEASE) PYTHONPATH=python $(BENCHMARK_PYTHON) benchmarks/python/benchmark_codesearchnet_python.py --rebuild-cache --max-rows 20000 --max-queries 20 --output artifacts/benchmarks/codesearchnet_python_small_benchmark.json

benchmark-codesearchnet-hybrid: $(PYTHON_LIB_RELEASE) $(PYTHON_TABLE_LIB_RELEASE) benchmark-env
	BALARAMA_NATIVE_LIB=$(PYTHON_LIB_RELEASE) BALARAMA_TABLE_LIB=$(PYTHON_TABLE_LIB_RELEASE) PYTHONPATH=python $(BENCHMARK_PYTHON) benchmarks/python/benchmark_codesearchnet_hybrid.py

benchmark-vector: benchmark-python-docs

test: c-test python-test

benchmark: $(BENCH_BIN)
	$(BENCH_BIN)

clean:
	rm -rf $(BUILD_DIR)

.PHONY: all c-test python-lib python-lib-release python-test demo-python demo-python-smoke demo-code-corpus benchmark-env wheel dist-env dist-build dist-check wheel-smoke benchmark-python-docs benchmark-python-docs-lancedb benchmark-python-docs-duckdb benchmark-python-docs-all benchmark-codesearchnet-python benchmark-codesearchnet-python-small benchmark-codesearchnet-hybrid benchmark-vector test benchmark clean
