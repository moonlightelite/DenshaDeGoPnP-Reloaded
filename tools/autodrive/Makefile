CC ?= cc
CFLAGS ?= -O2 -Wall

xdotool: xdotool.c
	$(CC) $(CFLAGS) -o $@ $< -lX11

clean:
	rm -f xdotool

.PHONY: clean
