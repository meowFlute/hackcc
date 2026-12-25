all:
	$(MAKE) -C compiler
	$(MAKE) -C binutils

# HACK_EMULATOR names the directory of hackemu, which is not in this repository.
test: all
	scripts/run-tests

clean:
	$(MAKE) -C compiler clean
	$(MAKE) -C binutils clean

.PHONY: all test clean
