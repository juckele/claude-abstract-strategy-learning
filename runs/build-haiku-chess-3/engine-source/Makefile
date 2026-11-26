CC ?= cc
CFLAGS = -std=c17 -O2 -Wall -Wextra

all: engine

engine: engine.c
	$(CC) $(CFLAGS) -o engine engine.c

clean:
	rm -f engine

.PHONY: all clean
