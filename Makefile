CC ?= cc
CFLAGS ?= -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic -g
RELEASE_CFLAGS ?= -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wpedantic -O3 -DNDEBUG

OBJS = table.o sql.o test_table.o
BENCH_OBJS = benchmark_table.o table_bench.o

all: test_table

test_table: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS)

benchmark_table: $(BENCH_OBJS)
	$(CC) $(RELEASE_CFLAGS) -o $@ $(BENCH_OBJS)

table.o: table.c table.h
	$(CC) $(CFLAGS) -c table.c

table_bench.o: table.c table.h
	$(CC) $(RELEASE_CFLAGS) -c table.c -o table_bench.o

sql.o: sql.c sql.h table.h
	$(CC) $(CFLAGS) -c sql.c

test_table.o: test_table.c sql.h table.h
	$(CC) $(CFLAGS) -c test_table.c

benchmark_table.o: benchmark_table.c table.h
	$(CC) $(RELEASE_CFLAGS) -c benchmark_table.c

test: test_table
	./test_table

benchmark: benchmark_table
	./benchmark_table

clean:
	rm -f test_table benchmark_table $(OBJS) $(BENCH_OBJS)

.PHONY: all test benchmark clean
