CFLAGS ?= -O2 -Wall -Wextra

ifeq ($(shell uname),Darwin)
LDLIBS = -framework IOKit -framework CoreFoundation
endif

monswitch: monswitch.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

clean:
	rm -f monswitch

.PHONY: clean
