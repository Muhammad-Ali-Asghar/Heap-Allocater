# Antigravity Allocator Makefile
# Use this if cmake is not available

CC = gcc
CFLAGS = -Wall -Wextra -g -fPIC -I./include -I./src
LDFLAGS = -shared
LIBS = -ldl -lpthread -lm

# Source files
SRCS = src/alloc/interposer.c \
       src/alloc/regions.c \
       src/alloc/page_manager.c \
       src/policy/policy.c \
       src/policy/heuristic.c \
       src/policy/bandit.c \
       src/telemetry/stats.c

OBJS = $(SRCS:.c=.o)

# Targets
all: libantigravity_alloc.so test_basic bench_frag

libantigravity_alloc.so: $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $^ $(LIBS)

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

test_basic: tests/test_basic.c libantigravity_alloc.so
	$(CC) $(CFLAGS) -o $@ $< -L. -lantigravity_alloc -Wl,-rpath,.

bench_frag: src/tools/bench_frag.c libantigravity_alloc.so
	$(CC) $(CFLAGS) -o $@ $< -L. -lantigravity_alloc -Wl,-rpath,.

clean:
	rm -f $(OBJS) libantigravity_alloc.so test_basic bench_frag

test: test_basic
	./test_basic

bench: bench_frag
	./bench_frag all

.PHONY: all clean test bench
