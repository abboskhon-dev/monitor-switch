CFLAGS ?= -O2 -Wall -Wextra
WINCC ?= x86_64-w64-mingw32-gcc

ifeq ($(shell uname),Darwin)
LDLIBS = -framework IOKit -framework CoreFoundation
endif

monswitch: monswitch.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

# The Windows program, built from Linux or the Mac.
monswitch.exe: monswitch.c
	$(WINCC) $(CFLAGS) -o $@ $< -ldxva2

clean:
	rm -f monswitch monswitch.exe

.PHONY: clean
