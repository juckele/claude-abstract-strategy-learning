CC ?= cc
CFLAGS ?= -std=c17 -O2 -Wall

engine: engine.c weights.h book.h
	$(CC) $(CFLAGS) -o engine engine.c -lm

clean:
	rm -f engine
