CC ?= cc
CFLAGS ?= -std=c99 -Wall -Wextra -Wpedantic -O2

all: basic-digraph

basic-digraph: basic_digraph.c
	$(CC) -o $@ $< $(CFLAGS)

.PHONY: clean
clean:
	rm -f basic-digraph
