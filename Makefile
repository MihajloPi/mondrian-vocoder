# Builds the command-line tool and the test programs into build/, without CMake.
# The library is src/mondrian.c (it includes rx.inc next to it), with include/ on
# the include path. `make check` runs the reference test.
CC ?= cc
CFLAGS ?= -O3 -ffast-math -std=c99 -Wall -Wextra
B = build
LIB = src/mondrian.c src/rx.inc include/mondrian.h
SIM = src/chansim.c include/chansim.h
.PHONY: all check clean
all: $(B)/mondrian $(B)/test_mondrian $(B)/latency_test $(B)/lock_test $(B)/rekey_test
$(B)/mondrian: src/mondrian_cli.c $(LIB)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -Iinclude -o $@ src/mondrian_cli.c src/mondrian.c -lm
$(B)/test_mondrian: tests/test_mondrian.c $(LIB)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -Iinclude -o $@ tests/test_mondrian.c src/mondrian.c -lm
$(B)/latency_test: tests/latency_test.c $(LIB)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -Iinclude -o $@ tests/latency_test.c src/mondrian.c -lm
$(B)/lock_test: tests/lock_test.c $(LIB) $(SIM)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -Iinclude -o $@ tests/lock_test.c src/mondrian.c src/chansim.c -lm
$(B)/rekey_test: tests/rekey_test.c $(LIB) $(SIM)
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -Iinclude -o $@ tests/rekey_test.c src/mondrian.c src/chansim.c -lm
check: $(B)/test_mondrian
	$(B)/test_mondrian weights/mondrian.bin tests/testdata
	$(B)/test_mondrian weights/mondrian_lite.bin tests/testdata_lite
clean:
	rm -f $(B)/mondrian $(B)/test_mondrian $(B)/latency_test $(B)/lock_test $(B)/rekey_test
