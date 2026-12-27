PREFIX ?= $(CURDIR)/install

.PHONY: all debug release install test test-asan test-tsan test-analyze \
        test-coverage test-clang test-lint verify clean

all: release

debug:
	$(MAKE) -C src debug

release:
	$(MAKE) -C src release

install: release
	$(MAKE) -C src install PREFIX="$(PREFIX)"

test: debug
	$(MAKE) -C tests run

test-asan:
	$(MAKE) -C tests asan

test-tsan:
	$(MAKE) -C tests tsan

test-analyze:
	$(MAKE) -C tests analyze

test-coverage:
	$(MAKE) -C tests coverage

test-clang:
	$(MAKE) -C tests clang

test-lint:
	$(MAKE) -C tests lint

verify: debug
	$(MAKE) -C tests verify

clean:
	$(MAKE) -C src clean
	$(MAKE) -C tests clean
