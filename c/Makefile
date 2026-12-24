CC ?= cc
CFLAGS ?= -O3 -ffast-math -std=c99 -Wall -Wextra
.PHONY: all check clean
all: mondrian test_mondrian latency_test lock_test rekey_test
mondrian: mondrian_cli.c mondrian.c rx.inc mondrian.h
	$(CC) $(CFLAGS) -o $@ mondrian_cli.c mondrian.c -lm
test_mondrian: test_mondrian.c mondrian.c rx.inc mondrian.h
	$(CC) $(CFLAGS) -o $@ test_mondrian.c mondrian.c -lm
latency_test: latency_test.c mondrian.c rx.inc mondrian.h
	$(CC) $(CFLAGS) -o $@ latency_test.c mondrian.c -lm
lock_test: lock_test.c mondrian.c chansim.c rx.inc mondrian.h chansim.h
	$(CC) $(CFLAGS) -o $@ lock_test.c mondrian.c chansim.c -lm
rekey_test: rekey_test.c mondrian.c chansim.c rx.inc mondrian.h chansim.h
	$(CC) $(CFLAGS) -o $@ rekey_test.c mondrian.c chansim.c -lm
check: test_mondrian
	./test_mondrian ../weights/mondrian.bin testdata
	./test_mondrian ../weights/mondrian_lite.bin testdata_lite
clean:
	rm -f mondrian test_mondrian latency_test lock_test rekey_test
