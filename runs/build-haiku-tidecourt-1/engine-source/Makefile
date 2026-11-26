CC ?= cc
CFLAGS ?= -std=c17 -O2 -Wall -Wextra -Wpedantic

engine: engine.c
	$(CC) $(CFLAGS) -o engine engine.c

clean:
	rm -f engine

.PHONY: clean
