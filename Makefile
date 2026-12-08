CC ?= cc
CFLAGS ?= -O2 -g -std=c11 -Wall -Wextra -Wpedantic -Werror
.PHONY: all users module test smoke clean
all: users module
users: build/netrxctl build/udp_load build/check_kernel
module:
	$(MAKE) -C kernel
build:
	mkdir -p build
build/netrxctl: tools/netrxctl.c | build
	$(CC) $(CFLAGS) $< -o $@
build/udp_load: tools/udp_load.c | build
	$(CC) $(CFLAGS) $< -o $@
build/check_kernel: tests/check_kernel.c | build
	$(CC) $(CFLAGS) $< -o $@
build/test_account: tests/test_account.c include/rx_account.h | build
	$(CC) $(CFLAGS) -Iinclude $< -o $@
test: users build/test_account
	./build/test_account
	sh tests/test_tools.sh
smoke: users
	sh tests/network_smoke.sh
clean:
	$(MAKE) -C kernel clean
	$(RM) build/netrxctl build/udp_load build/check_kernel build/test_account
