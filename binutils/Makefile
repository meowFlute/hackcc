CC      ?= gcc
CFLAGS  ?= -O2 -g -std=c11 -Wall -Wextra
CPPFLAGS += -Ilib -D_POSIX_C_SOURCE=200809L

TOOLS   = hack-readelf hack-objdump hack-objcopy hack-strip hack-nm hack-size hack-addr2line
LIB     = tool.o hack.o hackelf.o hackmap.o hackvar.o

all: $(TOOLS)

hack-readelf: readelf.o $(LIB)
hack-objdump: objdump.o $(LIB)
hack-objcopy: objcopy.o $(LIB)
hack-nm: nm.o $(LIB)
hack-readelf hack-objdump hack-objcopy hack-nm:
	$(CC) $(CFLAGS) -o $@ $^ -lm

# the same programs under other names
hack-strip: hack-objcopy
	ln -sf $< $@
hack-size hack-addr2line: hack-nm
	ln -sf $< $@

vpath %.c lib
%.o: %.c tool.h lib/hack.h lib/hackelf.h lib/hackmap.h lib/hackvar.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

test: all
	python3 tests/test_binutils.py

clean:
	rm -f $(TOOLS) *.o

.PHONY: all test clean
