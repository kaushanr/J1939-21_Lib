SHELL        := /bin/bash
CC           ?= gcc
CLANG        ?= clang
STRICT_TOOLS ?= 0

UNITY_DIR    := unity
UNITY_SRC    := $(UNITY_DIR)/unity.c
MOCK_SRC     := mocks/MockPlatform.c
SRC_DIR      ?= ../src
INC_DIR      ?= $(SRC_DIR)
LIB_SRCS     := $(sort $(wildcard $(SRC_DIR)/*.c))
LIB_HDRS     := $(sort $(wildcard $(SRC_DIR)/*.h))
LIB          ?= ../build/libj1939dl.a

CFLAGS       := -std=c11 -Wall -Wextra -O0 -g3 -I$(INC_DIR) -Imocks -I$(UNITY_DIR)
LIB_CFLAGS   := -std=c11 -Wall -Wextra -I$(INC_DIR) -DJ1939DL_INTERNAL_BUILD

ASAN_FLAGS    := -O1 -g3 -fno-omit-frame-pointer -fsanitize=address,undefined
TSAN_FLAGS    := -O1 -g3 -fno-omit-frame-pointer -fsanitize=thread
ANALYZE_FLAGS := -O1 -Werror -Wpedantic -Wshadow -Wconversion -Wsign-conversion \
                 -Wstrict-prototypes -Wmissing-prototypes -Wundef -Wcast-qual \
                 -fanalyzer
COV_FLAGS     := -O0 -g3 --coverage -fprofile-update=atomic

BUILD_DIR   := build
REPORTS_DIR := $(BUILD_DIR)/reports
COV_RPT_DIR := $(REPORTS_DIR)/coverage

TEST_SRCS := $(sort $(wildcard Test*.c))
TEST_BINS := $(patsubst %.c,$(BUILD_DIR)/%,$(TEST_SRCS))

.PHONY: all run asan tsan analyze coverage clang lint verify clean \
        check-unity dirs

all: check-unity $(TEST_BINS)

dirs:
	@mkdir -p $(BUILD_DIR) $(REPORTS_DIR) $(COV_RPT_DIR)

check-unity:
	@if [ ! -f "$(UNITY_SRC)" ] || [ ! -f "$(UNITY_DIR)/unity.h" ]; then \
		echo "Unity not found in tests/$(UNITY_DIR)/. See tests/$(UNITY_DIR)/README.md for setup."; \
		exit 1; \
	fi

$(BUILD_DIR)/TestConcurrency: TestConcurrency.c $(UNITY_SRC) $(LIB) | check-unity dirs
	$(CC) $(CFLAGS) $< $(UNITY_SRC) $(LIB) -pthread -o $@

$(BUILD_DIR)/%: %.c $(MOCK_SRC) $(UNITY_SRC) $(LIB) | check-unity dirs
	$(CC) $(CFLAGS) $< $(MOCK_SRC) $(UNITY_SRC) $(LIB) -o $@

run: all | dirs
	@set -o pipefail; \
	( for bin in $(TEST_BINS); do \
		echo "Running $$bin..."; \
		./$$bin || exit 1; \
	done ) 2>&1 | tee $(REPORTS_DIR)/unit.log

# ----------------------------------------------------------------------------
# Isolated AddressSanitizer + UndefinedBehaviorSanitizer run
# ----------------------------------------------------------------------------
ASAN_DIR  := $(BUILD_DIR)/asan
ASAN_OBJS := $(patsubst $(SRC_DIR)/%.c,$(ASAN_DIR)/obj/%.o,$(LIB_SRCS))
ASAN_BINS := $(patsubst %.c,$(ASAN_DIR)/%,$(TEST_SRCS))

$(ASAN_DIR)/obj/%.o: $(SRC_DIR)/%.c $(LIB_HDRS)
	@mkdir -p $(ASAN_DIR)/obj
	$(CC) $(LIB_CFLAGS) $(ASAN_FLAGS) -c $< -o $@

$(ASAN_DIR)/TestConcurrency: TestConcurrency.c $(UNITY_SRC) $(ASAN_OBJS) | check-unity dirs
	@mkdir -p $(ASAN_DIR)
	$(CC) -std=c11 -Wall -Wextra -I$(INC_DIR) -Imocks -I$(UNITY_DIR) $(ASAN_FLAGS) \
		$< $(UNITY_SRC) $(ASAN_OBJS) -pthread -o $@

$(ASAN_DIR)/%: %.c $(MOCK_SRC) $(UNITY_SRC) $(ASAN_OBJS) | check-unity dirs
	@mkdir -p $(ASAN_DIR)
	$(CC) -std=c11 -Wall -Wextra -I$(INC_DIR) -Imocks -I$(UNITY_DIR) $(ASAN_FLAGS) \
		$< $(MOCK_SRC) $(UNITY_SRC) $(ASAN_OBJS) -o $@

asan: dirs $(ASAN_BINS)
	@set -o pipefail; \
	( for bin in $(ASAN_BINS); do \
		echo "Running [ASan+UBSan] $$bin..."; \
		ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
			./$$bin || exit 1; \
	done ) 2>&1 | tee $(REPORTS_DIR)/asan.log

# ----------------------------------------------------------------------------
# Isolated ThreadSanitizer run (TestConcurrency)
# ----------------------------------------------------------------------------
TSAN_DIR  := $(BUILD_DIR)/tsan
TSAN_OBJS := $(patsubst $(SRC_DIR)/%.c,$(TSAN_DIR)/obj/%.o,$(LIB_SRCS))

$(TSAN_DIR)/obj/%.o: $(SRC_DIR)/%.c $(LIB_HDRS)
	@mkdir -p $(TSAN_DIR)/obj
	$(CC) $(LIB_CFLAGS) $(TSAN_FLAGS) -c $< -o $@

$(TSAN_DIR)/TestConcurrency: TestConcurrency.c $(UNITY_SRC) $(TSAN_OBJS) | check-unity dirs
	@mkdir -p $(TSAN_DIR)
	$(CC) -std=c11 -Wall -Wextra -I$(INC_DIR) -Imocks -I$(UNITY_DIR) $(TSAN_FLAGS) \
		$< $(UNITY_SRC) $(TSAN_OBJS) -pthread -o $@

tsan: dirs $(TSAN_DIR)/TestConcurrency
	@set -o pipefail; \
	( echo "Running [TSan] $(TSAN_DIR)/TestConcurrency..."; \
	  TSAN_OPTIONS=halt_on_error=1 ./$(TSAN_DIR)/TestConcurrency ) 2>&1 | tee $(REPORTS_DIR)/tsan.log

# ----------------------------------------------------------------------------
# GCC Static Analyzer (-fanalyzer) + strict MISRA-aligned warnings
# ----------------------------------------------------------------------------
ANALYZE_DIR := $(BUILD_DIR)/analyze

analyze: dirs
	@mkdir -p $(ANALYZE_DIR)/obj
	@set -o pipefail; \
	( status=0; \
	  for src in $(LIB_SRCS); do \
		obj="$(ANALYZE_DIR)/obj/$$(basename $${src%.c}).o"; \
		echo "Analyzing $$src..."; \
		$(CC) $(LIB_CFLAGS) $(ANALYZE_FLAGS) -c "$$src" -o "$$obj" || status=1; \
	  done; \
	  exit $$status ) 2>&1 | tee $(REPORTS_DIR)/analyze.log

# ----------------------------------------------------------------------------
# Code coverage (gcov + optional gcovr + optional lcov/genhtml)
# ----------------------------------------------------------------------------
COV_DIR  := $(BUILD_DIR)/coverage
COV_OBJS := $(patsubst $(SRC_DIR)/%.c,$(COV_DIR)/obj/%.o,$(LIB_SRCS))
COV_BINS := $(patsubst %.c,$(COV_DIR)/%,$(TEST_SRCS))

$(COV_DIR)/obj/%.o: $(SRC_DIR)/%.c $(LIB_HDRS)
	@mkdir -p $(COV_DIR)/obj
	$(CC) $(LIB_CFLAGS) $(COV_FLAGS) -c $< -o $@

$(COV_DIR)/TestConcurrency: TestConcurrency.c $(UNITY_SRC) $(COV_OBJS) | check-unity dirs
	@mkdir -p $(COV_DIR)
	$(CC) -std=c11 -Wall -Wextra $(COV_FLAGS) -I$(INC_DIR) -Imocks -I$(UNITY_DIR) \
		$< $(UNITY_SRC) $(COV_OBJS) -pthread -o $@

$(COV_DIR)/%: %.c $(MOCK_SRC) $(UNITY_SRC) $(COV_OBJS) | check-unity dirs
	@mkdir -p $(COV_DIR)
	$(CC) -std=c11 -Wall -Wextra -O0 -g3 -I$(INC_DIR) -Imocks -I$(UNITY_DIR) \
		$< $(MOCK_SRC) $(UNITY_SRC) $(COV_OBJS) --coverage -o $@

coverage: dirs $(COV_BINS)
	@rm -f $(COV_DIR)/obj/*.gcda
	@mkdir -p $(COV_RPT_DIR)/gcov
	@set -o pipefail; \
	( for bin in $(COV_BINS); do \
		echo "Running [coverage] $$bin..."; \
		./$$bin || exit 1; \
	  done; \
	  echo ""; \
	  echo "=== gcov summary ==="; \
	  rm -f $(COV_RPT_DIR)/gcov/*.gcov; \
	  gcov -b -o $(COV_DIR)/obj $(LIB_SRCS); \
	  mv -f *.gcov $(COV_RPT_DIR)/gcov/ 2>/dev/null || true ) 2>&1 | tee $(COV_RPT_DIR)/gcov.log
	@if command -v gcovr >/dev/null 2>&1; then \
		echo "Running gcovr..."; \
		gcovr -r $(SRC_DIR) --object-directory $(COV_DIR)/obj --branches \
			--txt $(COV_RPT_DIR)/gcovr.txt \
			--html-details $(COV_RPT_DIR)/gcovr.html; \
		cat $(COV_RPT_DIR)/gcovr.txt; \
	else \
		echo "SKIP: gcovr not installed (install with: sudo apt install gcovr)"; \
		if [ "$(STRICT_TOOLS)" = "1" ]; then exit 1; fi; \
	fi
	@if command -v lcov >/dev/null 2>&1; then \
		echo "Running lcov..."; \
		lcov --capture --directory $(COV_DIR)/obj --output-file $(COV_RPT_DIR)/lcov.raw.info; \
		lcov --extract $(COV_RPT_DIR)/lcov.raw.info '$(abspath $(SRC_DIR))/*' --output-file $(COV_RPT_DIR)/lcov.info; \
		rm -f $(COV_RPT_DIR)/lcov.raw.info; \
		if command -v genhtml >/dev/null 2>&1; then \
			genhtml $(COV_RPT_DIR)/lcov.info --output-directory $(COV_RPT_DIR)/lcov_html; \
		fi; \
	else \
		echo "SKIP: lcov not installed (install with: sudo apt install lcov)"; \
		if [ "$(STRICT_TOOLS)" = "1" ]; then exit 1; fi; \
	fi

# ----------------------------------------------------------------------------
# Alternate compiler build & test: Clang
# ----------------------------------------------------------------------------
CLANG_DIR := $(BUILD_DIR)/clang

clang: dirs check-unity
	@if command -v $(CLANG) >/dev/null 2>&1; then \
		mkdir -p $(CLANG_DIR)/obj; \
		set -o pipefail; \
		( set -e; \
		  for src in $(LIB_SRCS); do \
			$(CLANG) $(LIB_CFLAGS) -O0 -g3 -c "$$src" -o "$(CLANG_DIR)/obj/$$(basename $${src%.c}).o"; \
		  done; \
		  for src in $(TEST_SRCS); do \
			bin="$(CLANG_DIR)/$${src%.c}"; \
			if [ "$$src" = "TestConcurrency.c" ]; then \
				$(CLANG) -std=c11 -Wall -Wextra -O0 -g3 -I$(INC_DIR) -Imocks -I$(UNITY_DIR) \
					"$$src" $(UNITY_SRC) $(CLANG_DIR)/obj/*.o -pthread -o "$$bin"; \
			else \
				$(CLANG) -std=c11 -Wall -Wextra -O0 -g3 -I$(INC_DIR) -Imocks -I$(UNITY_DIR) \
					"$$src" $(MOCK_SRC) $(UNITY_SRC) $(CLANG_DIR)/obj/*.o -o "$$bin"; \
			fi; \
			echo "Running [clang] $$bin..."; \
			"./$$bin"; \
		  done ) 2>&1 | tee $(REPORTS_DIR)/clang.log; \
	else \
		echo "SKIP: $(CLANG) not installed (install with: sudo apt install clang)" | tee $(REPORTS_DIR)/clang.log; \
		if [ "$(STRICT_TOOLS)" = "1" ]; then exit 1; fi; \
	fi

# ----------------------------------------------------------------------------
# External lint / static analysis (cppcheck, clang-tidy)
# ----------------------------------------------------------------------------
lint: dirs
	@set -o pipefail; \
	( status=0; \
	  if command -v cppcheck >/dev/null 2>&1; then \
		echo "Running cppcheck..."; \
		cppcheck --enable=all --std=c11 -DJ1939DL_INTERNAL_BUILD -DNDEBUG \
			--suppress=missingIncludeSystem --suppress=unusedFunction \
			--suppress=staticFunction --suppress=normalCheckLevelMaxBranches \
			--error-exitcode=1 -I$(INC_DIR) $(SRC_DIR) || status=1; \
	  else \
		echo "SKIP: cppcheck not installed (install with: sudo apt install cppcheck)"; \
		if [ "$(STRICT_TOOLS)" = "1" ]; then status=1; fi; \
	  fi; \
	  if command -v clang-tidy >/dev/null 2>&1; then \
		echo "Running clang-tidy..."; \
		clang-tidy --checks='-clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling' \
			--warnings-as-errors='*' $(LIB_SRCS) -- \
			-std=c11 -I$(INC_DIR) -DJ1939DL_INTERNAL_BUILD -DNDEBUG || status=1; \
	  else \
		echo "SKIP: clang-tidy not installed (install with: sudo apt install clang-tidy)"; \
		if [ "$(STRICT_TOOLS)" = "1" ]; then status=1; fi; \
	  fi; \
	  exit $$status ) 2>&1 | tee $(REPORTS_DIR)/lint.log

# ----------------------------------------------------------------------------
# Run all verification stages independently and emit a summary table
# ----------------------------------------------------------------------------
verify: dirs
	@overall=0; \
	summary="$(REPORTS_DIR)/summary.txt"; \
	printf "%-12s %s\n" "STAGE" "RESULT" > "$$summary"; \
	printf "%-12s %s\n" "-----" "------" >> "$$summary"; \
	for stage in run asan tsan analyze coverage clang lint; do \
		echo ""; \
		echo "=========================================="; \
		echo "STAGE: $$stage"; \
		echo "=========================================="; \
		if $(MAKE) --no-print-directory "$$stage" STRICT_TOOLS=$(STRICT_TOOLS) SRC_DIR="$(SRC_DIR)" INC_DIR="$(INC_DIR)" LIB="$(LIB)"; then \
			log="$(REPORTS_DIR)/$$stage.log"; \
			if [ "$$stage" = "run" ]; then log="$(REPORTS_DIR)/unit.log"; fi; \
			if [ "$$stage" = "coverage" ]; then log="$(COV_RPT_DIR)/gcov.log"; fi; \
			if [ -f "$$log" ] && grep -q '^SKIP:' "$$log" && [ "$$stage" != "coverage" ] && [ "$(STRICT_TOOLS)" != "1" ]; then \
				res="SKIP"; \
			else \
				res="PASS"; \
			fi; \
		else \
			res="FAIL"; \
			overall=1; \
		fi; \
		printf "%-12s %s\n" "$$stage" "$$res" >> "$$summary"; \
	done; \
	echo ""; \
	echo "=========================================="; \
	echo "VERIFICATION SUMMARY"; \
	echo "=========================================="; \
	cat "$$summary"; \
	exit $$overall

clean:
	rm -rf $(BUILD_DIR)
