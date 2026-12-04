CC = gcc
CFLAGS = -Wall -Wextra -g

ifdef READLINE
CFLAGS += -DUSE_READLINE
LDLIBS = -lreadline
endif

ocsh: ocsh.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

clean:
	rm -f ocsh

.PHONY: clean
