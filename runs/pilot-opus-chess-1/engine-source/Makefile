CC ?= cc
CFLAGS = -std=c17 -O2 -Wall -Wextra

engine: engine.c
	$(CC) $(CFLAGS) -o engine engine.c -lm

clean:
	rm -f engine
