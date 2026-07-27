CC ?= cc
CFLAGS ?= -std=c99 -Wall -Wextra -Wpedantic -O2

basic-digraph: basic_digraph.c
	$(CC) $(CFLAGS) -o $@ $<

.PHONY: clean
clean:
	rm -f basic-digraph
