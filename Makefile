# FyxJn Engine - cross-platform build (Linux, macOS, Windows/MinGW, WebAssembly)
#
#   make                 library, CLI, server, plugin example and examples
#   make core            libfyxjn_core.a: the engine alone, no network code and no Mongoose
#   make test            build and run the test suite (and the core-only link check)
#   make SAN=1 test      same with AddressSanitizer + UBSan (+ LeakSanitizer on Linux)
#   make valgrind        run the test suite under Valgrind (Linux)
#   make fuzz            libFuzzer harnesses in build/fuzz (requires clang)
#   make fuzz-run        run every fuzzer for FUZZ_TIME seconds (default 30)
#   make fuzz-replay     replay the fuzz corpus with any compiler
#   make bench-data      download the standard benchmark datasets (pinned)
#   make bench           benchmark twitter.json, canada.json and citm_catalog.json
#   make wasm            WebAssembly build of the core (requires emcc)
#   make dist PLATFORM=linux-x64   stage a release package in dist/
#   make CC=aarch64-linux-gnu-gcc AR=aarch64-linux-gnu-ar   cross-compile

ifeq ($(origin CC),default)
CC = gcc
endif
AR ?= ar
EMCC ?= emcc
PREFIX ?= /usr/local

VERSION := $(shell sed -n 's/^\#define FYXJN_VERSION "\(.*\)"/\1/p' include/fyxjn.h)

ifeq ($(OS),Windows_NT)
  EXE = .exe
  SO = .dll
  LIBS = -lws2_32 -lpsapi
  LDFLAGS += -static
  PIC =
  PLATFORM ?= windows-x64
else
  EXE =
  SO = .so
  PIC = -fPIC
  UNAME_S := $(shell uname -s)
  ifeq ($(UNAME_S),Darwin)
    LIBS = -lpthread -lm
    PLATFORM ?= macos-$(shell uname -m)
  else
    LIBS = -lpthread -lm -ldl -lrt
    PLATFORM ?= linux-$(shell uname -m)
  endif
endif

DEFS = -DMG_TLS=MG_TLS_BUILTIN -DMG_ENABLE_CHACHA20=0 -DMG_MAX_RECV_SIZE=67108864UL -DFYXJN_WITH_NET
OPT ?= -O2
WARN = -Wall -Wextra
CFLAGS_BASE = -std=gnu11 $(OPT) $(PIC) -Iinclude -Ivendor/mongoose $(DEFS)

# Sanitizers: UBSan covers FyxJn sources; the vendored Mongoose code only gets ASan.
SAN_FLAGS =
VENDOR_SAN_FLAGS =
ifeq ($(SAN),1)
  OPT = -O1 -g -fno-omit-frame-pointer
  SAN_FLAGS = -fsanitize=address,undefined -fno-sanitize-recover=undefined
  VENDOR_SAN_FLAGS = -fsanitize=address
  LDFLAGS += -fsanitize=address,undefined
endif

CFLAGS ?=
ALL_CFLAGS = $(CFLAGS_BASE) $(SAN_FLAGS) $(WARN) $(CFLAGS)

BUILD = build
OBJ = $(BUILD)/obj

CORE_SRC = $(wildcard src/common/*.c) $(wildcard src/core/*.c) $(wildcard src/modules/*.c)
RUNTIME_SRC = $(wildcard src/runtime/*.c)
NET_SRC = $(wildcard src/net/*.c)
VENDOR_SRC = vendor/mongoose/mongoose.c
LIB_SRC = $(CORE_SRC) $(RUNTIME_SRC) $(NET_SRC)
LIB_OBJ = $(patsubst %.c,$(OBJ)/%.o,$(LIB_SRC)) $(OBJ)/vendor/mongoose/mongoose.o
CORE_OBJ = $(patsubst %.c,$(BUILD)/obj-core/%.o,$(CORE_SRC))
TEST_SRC = $(wildcard tests/*.c)
TEST_OBJ = $(patsubst %.c,$(OBJ)/%.o,$(TEST_SRC))
HEADERS = $(wildcard include/*.h) $(wildcard src/*/*.h)

LIB = $(BUILD)/libfyxjn.a
CORE_LIB = $(BUILD)/libfyxjn_core.a
CORE_CHECK = $(BUILD)/fyxjn_core_check$(EXE)
CLI = $(BUILD)/fyxjn$(EXE)
SERVER = $(BUILD)/fyxjn-server$(EXE)
TESTS = $(BUILD)/fyxjn_tests$(EXE)
PLUGIN = $(BUILD)/plugins/hello_plugin$(SO)
EXAMPLES = $(BUILD)/examples/api_example$(EXE) $(BUILD)/examples/client_test$(EXE) \
           $(BUILD)/examples/struct_mapping$(EXE) $(BUILD)/examples/streaming$(EXE)

.PHONY: all lib core cli server test examples plugin wasm dist install clean re version \
        valgrind fuzz fuzz-run fuzz-replay bench-data bench

all: lib core cli server plugin examples

lib: $(LIB)
core: $(CORE_LIB)
cli: $(CLI)
server: $(SERVER)
plugin: $(PLUGIN)
examples: $(EXAMPLES)

version:
	@echo $(VERSION)

$(OBJ)/vendor/mongoose/mongoose.o: $(VENDOR_SRC) vendor/mongoose/mongoose.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_BASE) $(VENDOR_SAN_FLAGS) -w $(CFLAGS) -c $< -o $@

$(OBJ)/%.o: %.c $(HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(ALL_CFLAGS) -c $< -o $@

$(LIB): $(LIB_OBJ)
	@mkdir -p $(dir $@)
	@rm -f $@
	$(AR) rcs $@ $^

# Core library: compiled on its own, without FYXJN_WITH_NET and without the Mongoose include path,
# so that any accidental dependency on the network or runtime layers fails the build.
CORE_CFLAGS = -std=gnu11 $(OPT) $(PIC) -Iinclude $(SAN_FLAGS) $(WARN) $(CFLAGS)

$(BUILD)/obj-core/%.o: %.c $(HEADERS)
	@mkdir -p $(dir $@)
	$(CC) $(CORE_CFLAGS) -c $< -o $@

$(CORE_LIB): $(CORE_OBJ)
	@mkdir -p $(dir $@)
	@rm -f $@
	$(AR) rcs $@ $^

$(CORE_CHECK): tests/core/core_check.c $(CORE_LIB)
	$(CC) $(CORE_CFLAGS) $^ -o $@ $(LDFLAGS) -lm

$(CLI): $(OBJ)/src/cli/main.o $(LIB)
	$(CC) $^ -o $@ $(LDFLAGS) $(LIBS)

$(SERVER): $(OBJ)/src/server/main.o $(LIB)
	$(CC) $^ -o $@ $(LDFLAGS) $(LIBS)

$(TESTS): $(TEST_OBJ) $(LIB)
	$(CC) $^ -o $@ $(LDFLAGS) $(LIBS)

$(BUILD)/examples/%$(EXE): $(OBJ)/examples/%/main.o $(LIB)
	@mkdir -p $(dir $@)
	$(CC) $^ -o $@ $(LDFLAGS) $(LIBS)

$(BUILD)/examples/api_example$(EXE): $(OBJ)/examples/api_example/api_example.o $(LIB)
	@mkdir -p $(dir $@)
	$(CC) $^ -o $@ $(LDFLAGS) $(LIBS)

$(BUILD)/examples/client_test$(EXE): $(OBJ)/examples/client_test/client_test.o $(LIB)
	@mkdir -p $(dir $@)
	$(CC) $^ -o $@ $(LDFLAGS) $(LIBS)

# Plugins only talk to the host through the fyxjn_host_api table: no link step against FyxJn.
$(PLUGIN): examples/plugin_hello/hello_plugin.c include/fyxjn_plugin.h
	@mkdir -p $(dir $@)
	$(CC) -std=gnu11 $(OPT) -fPIC -shared -Iinclude $(WARN) $(CFLAGS) $< -o $@

test: $(TESTS) $(PLUGIN) $(CORE_CHECK)
	./$(TESTS)
	./$(CORE_CHECK)

# --- Valgrind (Linux): memory errors and definite leaks fail the run ---

VALGRIND ?= valgrind
valgrind: $(TESTS) $(PLUGIN)
	$(VALGRIND) --error-exitcode=1 --leak-check=full --errors-for-leak-kinds=definite \
		--track-origins=yes --suppressions=tests/valgrind.supp ./$(TESTS)

# --- Fuzzing (core only: no network code, no Mongoose) ---

FUZZ_TARGETS = parse repair sax query patch schema msgpack utf8
FUZZ_CC ?= clang
FUZZ_TIME ?= 30
FUZZ_DIR = $(BUILD)/fuzz
FUZZ_FLAGS = -std=gnu11 -g -O1 -Iinclude -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined

fuzz:
	@mkdir -p $(FUZZ_DIR)
	@for t in $(FUZZ_TARGETS); do \
		T=$$(echo $$t | tr a-z A-Z); \
		echo "  FUZZ $$t"; \
		$(FUZZ_CC) $(FUZZ_FLAGS) -DFYXJN_FUZZ_$$T tests/fuzz/fuzz.c $(CORE_SRC) -o $(FUZZ_DIR)/fuzz_$$t -lm || exit 1; \
	done

fuzz-run: fuzz
	@for t in $(FUZZ_TARGETS); do \
		echo "=== fuzz_$$t ($(FUZZ_TIME)s) ==="; \
		mkdir -p $(FUZZ_DIR)/corpus_$$t; \
		$(FUZZ_DIR)/fuzz_$$t -max_total_time=$(FUZZ_TIME) -max_len=65536 -timeout=10 -rss_limit_mb=2048 \
			-artifact_prefix=$(FUZZ_DIR)/crash_$$t- $(FUZZ_DIR)/corpus_$$t tests/fuzz/corpus/$$t || exit 1; \
	done

fuzz-replay:
	@mkdir -p $(FUZZ_DIR)
	@for t in $(FUZZ_TARGETS); do \
		T=$$(echo $$t | tr a-z A-Z); \
		$(CC) -std=gnu11 $(OPT) -Iinclude $(SAN_FLAGS) $(WARN) -DFYXJN_FUZZ_$$T tests/fuzz/fuzz.c tests/fuzz/replay.c \
			$(CORE_SRC) -o $(FUZZ_DIR)/replay_$$t$(EXE) $(LDFLAGS) -lm || exit 1; \
		printf "  %-8s " $$t; ./$(FUZZ_DIR)/replay_$$t$(EXE) tests/fuzz/corpus/$$t/* || exit 1; \
	done

# --- Reproducible benchmarks on the standard JSON datasets ---
# Pinned to one commit of miloyip/nativejson-benchmark and checked by SHA-256.

BENCH_DATA = bench/data
BENCH_ITER ?= 20

bench-data:
	@sh bench/fetch.sh $(BENCH_DATA)

bench: cli bench-data
	@for f in twitter canada citm_catalog; do \
		./$(CLI) bench $(BENCH_DATA)/$$f.json --iterations $(BENCH_ITER) || exit 1; \
	done

WASM_EXPORTS = _malloc,_free,_fyxjn_wasm_version,_fyxjn_wasm_free,_fyxjn_wasm_format,_fyxjn_wasm_minify,_fyxjn_wasm_validate,_fyxjn_wasm_query,_fyxjn_wasm_repair,_fyxjn_wasm_schema,_fyxjn_wasm_diff,_fyxjn_wasm_msgpack_size

wasm:
	@mkdir -p $(BUILD)/wasm
	$(EMCC) -std=gnu11 -O2 -DFYXJN_NO_THREADS -Iinclude $(CORE_SRC) src/wasm/fyxjn_wasm.c \
		-s MODULARIZE=1 -s EXPORT_NAME=FyxJn -s ALLOW_MEMORY_GROWTH=1 \
		-s EXPORTED_FUNCTIONS=$(WASM_EXPORTS) \
		-s EXPORTED_RUNTIME_METHODS=ccall,cwrap,UTF8ToString,stringToNewUTF8 \
		-o $(BUILD)/wasm/fyxjn.js
	cp src/wasm/fyxjn.d.ts $(BUILD)/wasm/fyxjn.d.ts
	@echo "WebAssembly build: $(BUILD)/wasm/fyxjn.js + fyxjn.wasm + fyxjn.d.ts"

DIST_DIR = dist/fyxjn-$(VERSION)-$(PLATFORM)

dist: all
	@rm -rf $(DIST_DIR)
	@mkdir -p $(DIST_DIR)/bin $(DIST_DIR)/lib $(DIST_DIR)/include $(DIST_DIR)/plugins $(DIST_DIR)/examples
	cp $(CLI) $(SERVER) $(DIST_DIR)/bin/
	cp $(EXAMPLES) $(DIST_DIR)/examples/
	cp $(LIB) $(CORE_LIB) $(DIST_DIR)/lib/
	cp include/*.h $(DIST_DIR)/include/
	cp $(PLUGIN) $(DIST_DIR)/plugins/
	cp README.md DOCUMENTATION.md LICENSE CHANGELOG.md $(DIST_DIR)/
	@echo "Staged $(DIST_DIR)"

install: lib core cli server
	mkdir -p $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(PREFIX)/lib $(DESTDIR)$(PREFIX)/include/fyxjn
	cp $(CLI) $(SERVER) $(DESTDIR)$(PREFIX)/bin/
	cp $(LIB) $(CORE_LIB) $(DESTDIR)$(PREFIX)/lib/
	cp include/*.h $(DESTDIR)$(PREFIX)/include/fyxjn/

clean:
	rm -rf $(BUILD) dist

re: clean all
