CC ?= cc
AR ?= ar
NM ?= nm
CC_GCC ?= gcc
CC_CLANG ?= clang
CXX_GXX ?= g++
CXX_CLANGXX ?= clang++
PYTHON ?= python3
PKG_CONFIG ?= pkg-config
NODE ?= $(firstword $(wildcard $(HOME)/.ghc-wasm/nodejs/bin/node) $(shell command -v node 2>/dev/null))
WASM_CC ?= $(CC_CLANG) --target=wasm32
WASM_AR ?= llvm-ar
FUZZ_SECONDS ?= 60

FOLD_DATA_PROFILE ?= full
ifneq ($(filter $(FOLD_DATA_PROFILE),full unlicense-core),$(FOLD_DATA_PROFILE))
$(error FOLD_DATA_PROFILE must be 'full' or 'unlicense-core' (got '$(FOLD_DATA_PROFILE)'))
endif

BUILD_DIR := build
VERSION := $(shell cat VERSION)
# Before 1.0 a minor version can change the interface, so it is part of the name programs link to.
VERSION_PARTS := $(subst ., ,$(VERSION))
SOVERSION := $(firstword $(VERSION_PARTS))$(if $(filter 0,$(firstword $(VERSION_PARTS))),.$(word 2,$(VERSION_PARTS)))
SONAME := libfold.so.$(SOVERSION)

PREFIX ?= $(HOME)/.local
LIBDIR ?= $(PREFIX)/lib
INCLUDEDIR ?= $(PREFIX)/include
PKGCONFIGDIR ?= $(LIBDIR)/pkgconfig
LICENSEDIR ?= $(PREFIX)/share/licenses/libfold
LINKSDIR ?= $(PREFIX)/share/libfold

IS_CLANG := $(findstring clang,$(shell $(CC) --version 2>/dev/null | head -n 1))

# GCC accepts -Wmissing-variable-declarations for C from version 14 on.
supported_flag = $(shell $(1) -Werror $(2) -x c -fsyntax-only /dev/null 2>/dev/null && echo $(2))

# User builds warn; only the check targets treat warnings as errors.
c11_warn_flags = -std=c11 \
	-Wall -Wextra -Wpedantic -Wshadow -Wconversion \
	-Wstrict-prototypes -Wmissing-prototypes $(call supported_flag,$(1),-Wmissing-variable-declarations) \
	-Wvla -Wundef -Wcast-qual -Wwrite-strings -Wformat=2 -Wimplicit-fallthrough
C11_WARN_FLAGS := $(call c11_warn_flags,$(CC))
C11_CLANG_WARN_FLAGS := $(call c11_warn_flags,$(CC_CLANG))
C11_GCC_FLAGS := $(call c11_warn_flags,$(CC_GCC)) -Werror
C11_CLANG_FLAGS := $(C11_CLANG_WARN_FLAGS) -Werror -Wcomma
CPP26_FLAGS := -std=c++26 -Wall -Wextra -Wpedantic -Werror

INC_FLAGS := -Iinclude -Isrc
ifeq ($(FOLD_DATA_PROFILE),unlicense-core)
PROFILE_DEFINE := -DFOLD_USE_CORE_TABLES
TABLE_INC := src/fold_tables_core.inc src/fold_tables_core_view.inc
else
PROFILE_DEFINE :=
TABLE_INC := src/fold_tables_full.inc src/fold_tables_full_view.inc
endif

LIB_CFLAGS := $(strip $(CFLAGS) $(C11_WARN_FLAGS) $(if $(IS_CLANG),-Wcomma) -O2 -fvisibility=hidden $(INC_FLAGS) $(PROFILE_DEFINE))
CLI_CFLAGS := $(strip $(CFLAGS) $(C11_WARN_FLAGS) $(if $(IS_CLANG),-Wcomma) -O2 -Iinclude)

LIB_SRCS := $(sort $(wildcard src/*.c))
LIB_HEADERS := include/fold.h $(sort $(wildcard src/*.h))
LIB_OBJ_DIR := $(BUILD_DIR)/obj/$(FOLD_DATA_PROFILE)
PIC_OBJ_DIR := $(BUILD_DIR)/pic/$(FOLD_DATA_PROFILE)
LIB_OBJS := $(patsubst src/%.c,$(LIB_OBJ_DIR)/%.o,$(LIB_SRCS))
PIC_OBJS := $(patsubst src/%.c,$(PIC_OBJ_DIR)/%.o,$(LIB_SRCS))
WASM_OBJ_DIR := $(BUILD_DIR)/wasm32/$(FOLD_DATA_PROFILE)
WASM_OBJS := $(patsubst src/%.c,$(WASM_OBJ_DIR)/%.o,$(LIB_SRCS))

LINKS_FILES := data/links/links.full data/links/links.small
LINKS_OBJS := $(LINKS_FILES:data/links/%=$(BUILD_DIR)/%.o)
WASM_LINKS_OBJS := $(LINKS_FILES:data/links/%=$(BUILD_DIR)/wasm32/%.o)

TEST_FOLD := -DNFC_CASES_PATH='"$(wildcard data/ucd/*/NormalizationTest.txt)"' tests/test_fold.c tests/test_tokens.c \
	tests/test_match.c tests/test_links.c

FORMAT_FILES := $(sort $(wildcard include/*.h src/*.h src/*.c src/*/*.c tools/*.c tests/*.h tests/*.c tests/*.cpp examples/*/*.c))

.PHONY: FORCE all lib wasm links wasm-links search-example tables install check check-style check-tables tables-full tables-core fresh-full fresh-core check-install clean fuzz bench \
	test-c11-gcc test-c11-clang test-cpp26-gxx test-cpp26-clangxx \
	test-asan test-stress stress test-wasm32 test-python

all: $(BUILD_DIR)/libfold.a $(BUILD_DIR)/libfold.so $(BUILD_DIR)/fold.pc $(BUILD_DIR)/fold-cli

lib: $(BUILD_DIR)/libfold.a $(BUILD_DIR)/libfold.so $(BUILD_DIR)/fold.pc

$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/profile.stamp: FORCE | $(BUILD_DIR)
	@printf '%s\n' '$(FOLD_DATA_PROFILE)' > $@.tmp
	@if ! cmp -s $@.tmp $@ 2>/dev/null; then mv $@.tmp $@; else rm -f $@.tmp; fi

# The committed arrays are build inputs. Regenerating them is explicit, so building needs only a C compiler.
tables: tables-full tables-core

tables-full:
	$(PYTHON) tools/foldgen.py data/tables --profile full --c-array src/fold_tables_full.inc \
		--rule-names src/fold_rule_names.h

tables-core:
	$(PYTHON) tools/foldgen.py data/tables --profile unlicense-core --c-array src/fold_tables_core.inc

fresh-full: | $(BUILD_DIR)
	$(PYTHON) tools/foldgen.py data/tables --profile full --c-array $(BUILD_DIR)/fresh_full.inc \
		--rule-names $(BUILD_DIR)/fresh_rule_names.h

fresh-core: | $(BUILD_DIR)
	$(PYTHON) tools/foldgen.py data/tables --profile unlicense-core --c-array $(BUILD_DIR)/fresh_core.inc

check-tables: fresh-full fresh-core
	@cmp $(BUILD_DIR)/fresh_rule_names.h src/fold_rule_names.h || \
		{ echo "FAIL: src/fold_rule_names.h does not match data/; run 'make tables'" >&2; exit 1; }
	@for name in full full_view core core_view; do \
		cmp $(BUILD_DIR)/fresh_$$name.inc src/fold_tables_$$name.inc || \
			{ echo "FAIL: committed tables do not match data/; run 'make tables'" >&2; exit 1; }; \
	done

$(LIB_OBJ_DIR)/%.o: src/%.c $(LIB_HEADERS) $(TABLE_INC)
	@mkdir -p $(dir $@)
	$(CC) $(LIB_CFLAGS) -c $< -o $@

$(PIC_OBJ_DIR)/%.o: src/%.c $(LIB_HEADERS) $(TABLE_INC)
	@mkdir -p $(dir $@)
	$(CC) $(LIB_CFLAGS) -fPIC -c $< -o $@

$(BUILD_DIR)/libfold.a: $(LIB_OBJS) $(BUILD_DIR)/profile.stamp | $(BUILD_DIR)
	rm -f $@
	$(AR) rcs $@ $(LIB_OBJS)

$(BUILD_DIR)/$(SONAME): $(PIC_OBJS) $(BUILD_DIR)/profile.stamp | $(BUILD_DIR)
	$(CC) -shared $(LDFLAGS) -Wl,-soname,$(SONAME) $(PIC_OBJS) -o $@

$(BUILD_DIR)/libfold.so: $(BUILD_DIR)/$(SONAME)
	ln -sf $(SONAME) $@

$(WASM_OBJ_DIR)/%.o: src/%.c $(LIB_HEADERS) $(TABLE_INC)
	@mkdir -p $(dir $@)
	$(WASM_CC) $(C11_CLANG_WARN_FLAGS) -O2 -msimd128 -ffreestanding -DFOLD_FREESTANDING $(INC_FLAGS) $(PROFILE_DEFINE) -c $< -o $@

wasm: $(WASM_OBJ_DIR)/libfold.a

$(WASM_OBJ_DIR)/libfold.a: $(WASM_OBJS)
	rm -f $@
	$(WASM_AR) rcs $@ $(WASM_OBJS)

# Each links file as an object with fold_links_data(), for programs that cannot open a file. Link one of them.
links: $(LINKS_OBJS)

wasm-links: $(WASM_LINKS_OBJS)

$(BUILD_DIR)/embed/%/links.inc: data/links/%
	@mkdir -p $(dir $@)
	od -An -v -tu1 $< | sed 's/[0-9][0-9]*/&,/g' > $@.tmp
	mv $@.tmp $@

$(LINKS_OBJS): $(BUILD_DIR)/%.o: src/embed/fold_links_data.c $(BUILD_DIR)/embed/%/links.inc include/fold.h
	$(CC) $(LIB_CFLAGS) -fPIC -I$(BUILD_DIR)/embed/$* -c $< -o $@

$(WASM_LINKS_OBJS): $(BUILD_DIR)/wasm32/%.o: src/embed/fold_links_data.c $(BUILD_DIR)/embed/%/links.inc include/fold.h
	@mkdir -p $(dir $@)
	$(WASM_CC) $(C11_CLANG_WARN_FLAGS) -O2 -ffreestanding -Iinclude -I$(BUILD_DIR)/embed/$* -c $< -o $@

# What examples/search needs: the shared library for SQLite and a WebAssembly module for a page.
search-example: $(BUILD_DIR)/libfold.so $(BUILD_DIR)/fold_search.wasm

$(BUILD_DIR)/fold_search.wasm: examples/search/fold_wasm.c $(WASM_OBJ_DIR)/libfold.a $(BUILD_DIR)/profile.stamp
	$(WASM_CC) $(C11_CLANG_WARN_FLAGS) -Wcomma -Werror -O2 -msimd128 -ffreestanding -nostdlib -Iinclude \
		-Wl,--no-entry -Wl,--export=search_input -Wl,--export=search_tokens -Wl,--export=search_convention \
		-Wl,--export=search_links -Wl,--export=search_scores \
		$< $(WASM_OBJ_DIR)/libfold.a -o $@

$(BUILD_DIR)/fold-cli: tools/fold_cli.c $(BUILD_DIR)/links.full.o $(BUILD_DIR)/libfold.a include/fold.h | $(BUILD_DIR)
	$(CC) $(CLI_CFLAGS) tools/fold_cli.c $(BUILD_DIR)/links.full.o $(BUILD_DIR)/libfold.a -o $@

# Install paths may change between build and install invocations.
PC_LIBDIR = $(patsubst $(PREFIX)/%,$${prefix}/%,$(LIBDIR))
PC_INCLUDEDIR = $(patsubst $(PREFIX)/%,$${prefix}/%,$(INCLUDEDIR))
PC_LINKSDIR = $(patsubst $(PREFIX)/%,$${prefix}/%,$(LINKSDIR))
# A path as sed takes it on the right side, in single quotes. In the file, a # without a backslash begins a comment.
HASH := \#
pc_path = $(subst ','\'',$(subst |,\|,$(subst &,\&,$(subst \,\\,$(subst $(HASH),\$(HASH),$(1))))))
$(BUILD_DIR)/fold.pc: fold.pc.in VERSION FORCE | $(BUILD_DIR)
	sed -e 's|@PREFIX@|$(call pc_path,$(PREFIX))|g' \
	    -e 's|@LIBDIR@|$(call pc_path,$(PC_LIBDIR))|g' \
	    -e 's|@INCLUDEDIR@|$(call pc_path,$(PC_INCLUDEDIR))|g' \
	    -e 's|@LINKSDIR@|$(call pc_path,$(PC_LINKSDIR))|g' \
	    -e 's|@VERSION@|$(VERSION)|g' "$<" > "$@"

install: $(BUILD_DIR)/libfold.a $(BUILD_DIR)/libfold.so $(BUILD_DIR)/fold.pc
	install -d "$(DESTDIR)$(INCLUDEDIR)" "$(DESTDIR)$(LIBDIR)" "$(DESTDIR)$(PKGCONFIGDIR)" "$(DESTDIR)$(LICENSEDIR)" \
		"$(DESTDIR)$(LINKSDIR)"
	install -m 644 include/fold.h "$(DESTDIR)$(INCLUDEDIR)/fold.h"
	install -m 644 $(BUILD_DIR)/libfold.a "$(DESTDIR)$(LIBDIR)/libfold.a"
	install -m 755 $(BUILD_DIR)/$(SONAME) "$(DESTDIR)$(LIBDIR)/$(SONAME)"
	ln -sf $(SONAME) "$(DESTDIR)$(LIBDIR)/libfold.so"
	install -m 644 $(BUILD_DIR)/fold.pc "$(DESTDIR)$(PKGCONFIGDIR)/fold.pc"
	install -m 644 $(LINKS_FILES) "$(DESTDIR)$(LINKSDIR)"
ifeq ($(FOLD_DATA_PROFILE),full)
	install -d "$(DESTDIR)$(LICENSEDIR)/licenses"
	install -m 644 UNLICENSE "$(DESTDIR)$(LICENSEDIR)/UNLICENSE"
	install -m 644 data/tables/han/NOTICE "$(DESTDIR)$(LICENSEDIR)/NOTICE"
	install -m 644 data/tables/han/licenses/* "$(DESTDIR)$(LICENSEDIR)/licenses/"
	install -m 644 data/unihan/UNICODE-LICENSE.txt "$(DESTDIR)$(LICENSEDIR)/UNICODE-LICENSE.txt"
else
	install -m 644 UNLICENSE "$(DESTDIR)$(LICENSEDIR)/UNLICENSE"
	install -m 644 data/unihan/UNICODE-LICENSE.txt "$(DESTDIR)$(LICENSEDIR)/UNICODE-LICENSE.txt"
endif

check-style:
	$(PYTHON) tools/check_style.py
	@if command -v clang-format >/dev/null 2>&1; then \
		clang-format --dry-run -Werror $(FORMAT_FILES); \
	else \
		echo "NOTE: clang-format not found; skipped formatter dry-run"; \
	fi

test-c11-gcc: $(BUILD_DIR)/embed/links.full/links.inc | $(BUILD_DIR)
	$(CC_GCC) $(C11_GCC_FLAGS) -O0 $(INC_FLAGS) $(LIB_SRCS) $(TEST_FOLD) \
		-o $(BUILD_DIR)/test_fold_gcc_full_o0
	$(BUILD_DIR)/test_fold_gcc_full_o0
	$(CC_GCC) $(C11_GCC_FLAGS) -O2 $(INC_FLAGS) $(LIB_SRCS) $(TEST_FOLD) \
		-o $(BUILD_DIR)/test_fold_gcc_full_o2
	$(BUILD_DIR)/test_fold_gcc_full_o2
	$(CC_GCC) $(C11_GCC_FLAGS) -O0 $(INC_FLAGS) -DFOLD_USE_CORE_TABLES $(LIB_SRCS) $(TEST_FOLD) \
		-o $(BUILD_DIR)/test_fold_gcc_core_o0
	$(BUILD_DIR)/test_fold_gcc_core_o0
	$(CC_GCC) $(C11_GCC_FLAGS) -O2 $(INC_FLAGS) -DFOLD_USE_CORE_TABLES $(LIB_SRCS) $(TEST_FOLD) \
		-o $(BUILD_DIR)/test_fold_gcc_core_o2
	$(BUILD_DIR)/test_fold_gcc_core_o2
	$(CC_GCC) $(C11_GCC_FLAGS) -O2 $(INC_FLAGS) $(LIB_SRCS) tools/fold_cli.c \
		src/embed/fold_links_data.c -I$(BUILD_DIR)/embed/links.full -o $(BUILD_DIR)/fold_cli_gcc
	$(BUILD_DIR)/fold_cli_gcc --profile >/dev/null
	$(BUILD_DIR)/fold_cli_gcc --signature >/dev/null

test-c11-clang: $(BUILD_DIR)/embed/links.full/links.inc | $(BUILD_DIR)
	$(CC_CLANG) $(C11_CLANG_FLAGS) -O0 $(INC_FLAGS) $(LIB_SRCS) $(TEST_FOLD) \
		-o $(BUILD_DIR)/test_fold_clang_full_o0
	$(BUILD_DIR)/test_fold_clang_full_o0
	$(CC_CLANG) $(C11_CLANG_FLAGS) -O2 $(INC_FLAGS) $(LIB_SRCS) $(TEST_FOLD) \
		-o $(BUILD_DIR)/test_fold_clang_full_o2
	$(BUILD_DIR)/test_fold_clang_full_o2
	$(CC_CLANG) $(C11_CLANG_FLAGS) -O0 $(INC_FLAGS) -DFOLD_USE_CORE_TABLES $(LIB_SRCS) $(TEST_FOLD) \
		-o $(BUILD_DIR)/test_fold_clang_core_o0
	$(BUILD_DIR)/test_fold_clang_core_o0
	$(CC_CLANG) $(C11_CLANG_FLAGS) -O2 $(INC_FLAGS) -DFOLD_USE_CORE_TABLES $(LIB_SRCS) $(TEST_FOLD) \
		-o $(BUILD_DIR)/test_fold_clang_core_o2
	$(BUILD_DIR)/test_fold_clang_core_o2
	$(CC_CLANG) $(C11_CLANG_FLAGS) -O2 $(INC_FLAGS) $(LIB_SRCS) tools/fold_cli.c \
		src/embed/fold_links_data.c -I$(BUILD_DIR)/embed/links.full -o $(BUILD_DIR)/fold_cli_clang

test-cpp26-gxx: $(BUILD_DIR)/libfold.a | $(BUILD_DIR)
	$(CXX_GXX) $(CPP26_FLAGS) -O2 -Iinclude tests/test_cpp26.cpp $(BUILD_DIR)/libfold.a \
		-o $(BUILD_DIR)/test_cpp26_gxx
	$(BUILD_DIR)/test_cpp26_gxx

test-cpp26-clangxx: $(BUILD_DIR)/libfold.a | $(BUILD_DIR)
	$(CXX_CLANGXX) $(CPP26_FLAGS) -O2 -Iinclude tests/test_cpp26.cpp $(BUILD_DIR)/libfold.a \
		-o $(BUILD_DIR)/test_cpp26_clangxx
	$(BUILD_DIR)/test_cpp26_clangxx

# An error the sanitizers find ends the test.
ASAN_FLAGS := -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer

test-asan: | $(BUILD_DIR)
	$(CC_CLANG) $(C11_CLANG_FLAGS) -O1 -g $(ASAN_FLAGS) \
		$(INC_FLAGS) $(LIB_SRCS) $(TEST_FOLD) -o $(BUILD_DIR)/test_fold_asan
	$(BUILD_DIR)/test_fold_asan
	$(CC_CLANG) $(C11_CLANG_FLAGS) -O1 -g $(ASAN_FLAGS) \
		$(INC_FLAGS) -DFOLD_USE_CORE_TABLES $(LIB_SRCS) $(TEST_FOLD) -o $(BUILD_DIR)/test_fold_core_asan
	$(BUILD_DIR)/test_fold_core_asan
	@mkdir -p $(BUILD_DIR)/asan_obj
	@for f in $(LIB_SRCS); do \
		obj="$(BUILD_DIR)/asan_obj/$$(basename "$$f" .c).o"; \
		$(CC_CLANG) $(C11_CLANG_FLAGS) -O1 -g $(ASAN_FLAGS) \
			$(INC_FLAGS) -c "$$f" -o "$$obj" || exit 1; \
	done
	$(CXX_CLANGXX) $(CPP26_FLAGS) -O1 -g $(ASAN_FLAGS) \
		-Iinclude -c tests/test_cpp26.cpp -o $(BUILD_DIR)/test_cpp26_asan.o
	$(CXX_CLANGXX) -fsanitize=address,undefined $(BUILD_DIR)/asan_obj/*.o $(BUILD_DIR)/test_cpp26_asan.o \
		-o $(BUILD_DIR)/test_cpp26_asan
	$(BUILD_DIR)/test_cpp26_asan

# Failing allocations, damaged tables, hostile text and time against length, under the sanitizers.
STRESS_OBJ_DIR := $(BUILD_DIR)/stress/$(FOLD_DATA_PROFILE)
STRESS := $(BUILD_DIR)/stress_$(FOLD_DATA_PROFILE)
STRESS_CC := $(CC_CLANG) $(C11_CLANG_FLAGS) -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
	-fno-omit-frame-pointer $(INC_FLAGS) $(PROFILE_DEFINE)
STRESS_OBJS := $(patsubst %.c,$(STRESS_OBJ_DIR)/%.o,$(notdir $(LIB_SRCS) $(wildcard tests/stress*.c)))

$(STRESS_OBJ_DIR)/%.o: src/%.c $(LIB_HEADERS) $(TABLE_INC)
	@mkdir -p $(dir $@)
	$(STRESS_CC) -c $< -o $@

$(STRESS_OBJ_DIR)/%.o: tests/%.c tests/stress.h tests/check.h $(LIB_HEADERS) $(TABLE_INC)
	@mkdir -p $(dir $@)
	$(STRESS_CC) -c $< -o $@

$(STRESS): $(STRESS_OBJS)
	$(STRESS_CC) $(STRESS_OBJS) -o $@

test-stress: $(STRESS)
	$(STRESS)

# The long form, about a minute for each part. STRESS_SEED picks other damaged tables.
STRESS_SEED ?= 1000
STRESS_PARTS := 0 1 2
STRESS_JOBS := $(STRESS_PARTS:%=stress-allocations-%) $(STRESS_PARTS:%=stress-tables-%) stress-growth
.PHONY: $(STRESS_JOBS)

stress: $(STRESS_JOBS)

$(filter stress-allocations-%,$(STRESS_JOBS)): stress-allocations-%: $(STRESS)
	$(STRESS) allocations $* $(words $(STRESS_PARTS))

$(filter stress-tables-%,$(STRESS_JOBS)): stress-tables-%: $(STRESS)
	$(STRESS) tables $(STRESS_SEED)$*0000 4000

stress-growth: $(STRESS)
	$(STRESS) growth 4000

test-wasm32: $(WASM_OBJ_DIR)/libfold.a $(BUILD_DIR)/wasm32/links.full.o | $(BUILD_DIR)
	$(CC_CLANG) --target=wasm32 -std=c11 -ffreestanding -DFOLD_FREESTANDING -msimd128 -O2 \
		-nostdlib -Wl,--no-entry -Wl,--export-all \
		$(C11_CLANG_FLAGS) $(INC_FLAGS) $(LIB_SRCS) tests/test_wasm32.c \
		-o $(BUILD_DIR)/fold_full_test.wasm
	$(PYTHON) tools/check_wasm.py $(BUILD_DIR)/fold_full_test.wasm
	$(CC_CLANG) --target=wasm32 -std=c11 -ffreestanding -DFOLD_FREESTANDING -DFOLD_USE_CORE_TABLES \
		-msimd128 -O2 -nostdlib -Wl,--no-entry -Wl,--export-all \
		$(C11_CLANG_FLAGS) $(INC_FLAGS) $(LIB_SRCS) tests/test_wasm32.c \
		-o $(BUILD_DIR)/fold_core_test.wasm
	$(PYTHON) tools/check_wasm.py $(BUILD_DIR)/fold_core_test.wasm
	$(CC_CLANG) --target=wasm32 -std=c11 -ffreestanding -O2 -nostdlib -Iinclude -Wl,--no-entry \
		-Wl,--export=consumer_smoke tests/test_wasm32_runtime.c $(WASM_OBJ_DIR)/libfold.a \
		-o $(BUILD_DIR)/fold_runtime_test.wasm
	$(CC_CLANG) --target=wasm32 -ffreestanding -O2 -nostdlib $(C11_CLANG_FLAGS) -Iinclude -Wl,--no-entry \
		-Wl,--export=wasm_run_smoke tests/test_wasm32_links.c $(BUILD_DIR)/wasm32/links.full.o \
		$(WASM_OBJ_DIR)/libfold.a -o $(BUILD_DIR)/fold_links_test.wasm
	$(PYTHON) tools/check_wasm.py $(BUILD_DIR)/fold_links_test.wasm
	@if [ -n "$(NODE)" ]; then \
		"$(NODE)" -e 'const fs=require("fs");for(const p of ["$(BUILD_DIR)/fold_full_test.wasm","$(BUILD_DIR)/fold_core_test.wasm","$(BUILD_DIR)/fold_links_test.wasm"]){const m=new WebAssembly.Module(fs.readFileSync(p));const i=new WebAssembly.Instance(m,{});const rc=i.exports.wasm_run_smoke();console.log("wasm32 smoke "+p+": rc="+rc);if(rc!==0)process.exit(1);}const r=new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync("$(BUILD_DIR)/fold_runtime_test.wasm")),{}).exports.consumer_smoke();console.log("wasm32 smoke with the program\x27s own memcpy: rc="+r);if(r!==0)process.exit(1);'; \
	else \
		echo "FAIL: node runtime not found for wasm32 smoke test" >&2; \
		exit 1; \
	fi

# The staged installs build both data profiles in their own directory, because other checks read $(BUILD_DIR).
check-install: $(BUILD_DIR)/libfold.a $(BUILD_DIR)/libfold.so | $(BUILD_DIR)
	NM="$(NM)" $(PYTHON) tools/check_symbols.py $(BUILD_DIR)/libfold.a $(BUILD_DIR)/libfold.so
	@set -e; \
	rm -rf "$(BUILD_DIR)/stage-destdir" "$(BUILD_DIR)/stage-install" "$(BUILD_DIR)/stage-core" "$(BUILD_DIR)/stage-check"; \
	mkdir -p "$(BUILD_DIR)/stage-check"; \
	$(MAKE) --no-print-directory BUILD_DIR="$(BUILD_DIR)/stage-build" \
		FOLD_DATA_PROFILE=full \
		PREFIX="/fold-destdir" \
		LIBDIR="/fold-destdir/lib64" \
		LINKSDIR="/fold-destdir/O'Neil#1&more" \
		INCLUDEDIR="/fold-destdir/headers" \
		PKGCONFIGDIR="/fold-destdir/lib64/pkgconfig" \
		DESTDIR="$(CURDIR)/$(BUILD_DIR)/stage-destdir" \
		install; \
	test -f "$(BUILD_DIR)/stage-destdir/fold-destdir/headers/fold.h"; \
	test -f "$(BUILD_DIR)/stage-destdir/fold-destdir/lib64/libfold.a"; \
	test -f "$(BUILD_DIR)/stage-destdir/fold-destdir/lib64/libfold.so"; \
	test -f "$(BUILD_DIR)/stage-destdir/fold-destdir/lib64/$(SONAME)"; \
	test -f "$(BUILD_DIR)/stage-destdir/fold-destdir/lib64/pkgconfig/fold.pc"; \
	test -f "$(BUILD_DIR)/stage-destdir/fold-destdir/share/licenses/libfold/NOTICE"; \
	test -f "$(BUILD_DIR)/stage-destdir/fold-destdir/share/licenses/libfold/UNICODE-LICENSE.txt"; \
	test -f "$(BUILD_DIR)/stage-destdir/fold-destdir/share/licenses/libfold/licenses/APACHE-2.0.txt"; \
	destdir_pcdir="$(CURDIR)/$(BUILD_DIR)/stage-destdir/fold-destdir/lib64/pkgconfig"; \
	test "$$(PKG_CONFIG_PATH="$$destdir_pcdir" $(PKG_CONFIG) --variable=prefix fold)" = "/fold-destdir"; \
	test "$$(PKG_CONFIG_PATH="$$destdir_pcdir" $(PKG_CONFIG) --variable=libdir fold)" = "/fold-destdir/lib64"; \
	test "$$(PKG_CONFIG_PATH="$$destdir_pcdir" $(PKG_CONFIG) --variable=includedir fold)" = "/fold-destdir/headers"; \
	test "$$(PKG_CONFIG_PATH="$$destdir_pcdir" $(PKG_CONFIG) --variable=linksdir fold)" = "/fold-destdir/O'Neil#1&more"; \
	test -f "$(BUILD_DIR)/stage-destdir/fold-destdir/O'Neil#1&more/links.full"; \
	rm -rf "$(BUILD_DIR)/stage-destdir"; \
	core_prefix="$(CURDIR)/$(BUILD_DIR)/stage-core"; \
	$(MAKE) --no-print-directory BUILD_DIR="$(BUILD_DIR)/stage-build" \
		FOLD_DATA_PROFILE=unlicense-core \
		DESTDIR="" \
		PREFIX="$$core_prefix" \
		LIBDIR="$$core_prefix/lib" \
		INCLUDEDIR="$$core_prefix/include" \
		PKGCONFIGDIR="$$core_prefix/lib/pkgconfig" \
		install; \
	core_licenses="$$(find "$$core_prefix/share/licenses/libfold" -type f | sort)"; \
	expected_core_licenses="$$(printf '%s\n%s\n' "$$core_prefix/share/licenses/libfold/UNICODE-LICENSE.txt" "$$core_prefix/share/licenses/libfold/UNLICENSE")"; \
	test "$$core_licenses" = "$$expected_core_licenses"; \
	test -f "$$core_prefix/share/libfold/links.full"; \
	rm -rf "$(BUILD_DIR)/stage-core"; \
	stage_prefix="$(CURDIR)/$(BUILD_DIR)/stage-install"; \
	stage_pcdir="$$stage_prefix/lib/pkgconfig"; \
	$(MAKE) --no-print-directory BUILD_DIR="$(BUILD_DIR)/stage-build" \
		FOLD_DATA_PROFILE=full \
		DESTDIR="" \
		PREFIX="$$stage_prefix" \
		LIBDIR="$$stage_prefix/lib" \
		INCLUDEDIR="$$stage_prefix/include" \
		PKGCONFIGDIR="$$stage_pcdir" \
		install; \
	test -f "$$stage_prefix/include/fold.h"; \
	test -f "$$stage_prefix/lib/libfold.a"; \
	test -f "$$stage_prefix/lib/libfold.so"; \
	test -f "$$stage_pcdir/fold.pc"; \
	stage_links="$$(PKG_CONFIG_PATH="$$stage_pcdir" $(PKG_CONFIG) --variable=linksdir fold)"; \
	for links in $(notdir $(LINKS_FILES)); do cmp "data/links/$$links" "$$stage_links/$$links"; done; \
	if [ "$$(find "$$stage_prefix/include" -type f | sort)" != "$$stage_prefix/include/fold.h" ]; then \
		echo "FAIL: unexpected headers installed under $$stage_prefix/include" >&2; \
		exit 1; \
	fi; \
	if grep -q -- '-Werror' "$$stage_pcdir/fold.pc"; then \
		echo "FAIL: fold.pc must not contain -Werror" >&2; \
		exit 1; \
	fi; \
	test "$$(PKG_CONFIG_PATH="$$stage_pcdir" $(PKG_CONFIG) --modversion fold)" = "$(VERSION)"; \
	pc_flags="$$(PKG_CONFIG_PATH="$$stage_pcdir" $(PKG_CONFIG) --static --cflags --libs fold)"; \
	case " $$pc_flags " in *-Werror*) \
		echo "FAIL: pkg-config flags contain -Werror: $$pc_flags" >&2; \
		exit 1;; \
	esac; \
	printf '%s\n' \
		'#include <fold.h>' \
		'#include <string.h>' \
		'int main(void) {' \
		'    fold_result r = {0};' \
		'    if (fold_text(NULL, NULL, "Caf\xC3\xA9", 5, &r) != FOLD_OK) return 1;' \
		'    int ok = (r.text_len == 4 && memcmp(r.text, "cafe", 4) == 0);' \
		'    fold_result_free(NULL, &r);' \
		'    return ok ? 0 : 1;' \
		'}' > "$(BUILD_DIR)/stage-check/consumer_c11.c"; \
	$(CC) -std=c11 -Wall -Wextra -Wpedantic -Werror "$(BUILD_DIR)/stage-check/consumer_c11.c" $$pc_flags \
		-Wl,-rpath,"$$stage_prefix/lib" -o "$(BUILD_DIR)/stage-check/consumer_c11"; \
	"$(BUILD_DIR)/stage-check/consumer_c11"; \
	$(CXX_GXX) -std=c++26 -Wall -Wextra -Wpedantic -Werror tests/test_cpp26.cpp $$pc_flags \
		-Wl,-rpath,"$$stage_prefix/lib" -o "$(BUILD_DIR)/stage-check/consumer_cpp26_gxx"; \
	"$(BUILD_DIR)/stage-check/consumer_cpp26_gxx"; \
	$(CXX_CLANGXX) -std=c++26 -Wall -Wextra -Wpedantic -Werror tests/test_cpp26.cpp $$pc_flags \
		-Wl,-rpath,"$$stage_prefix/lib" -o "$(BUILD_DIR)/stage-check/consumer_cpp26_clangxx"; \
	"$(BUILD_DIR)/stage-check/consumer_cpp26_clangxx"; \
	echo "OK: check-install passed ($$pc_flags)"

PYTHON_TESTS := $(patsubst tests/%.py,%,$(wildcard tests/test_fold_*.py))

test-python: check-data $(PYTHON_TESTS)

check-data:
	$(PYTHON) tools/fold-han-notice.py check
	$(PYTHON) tools/fold-ja-data.py check --offline

$(PYTHON_TESTS): test_%: $(BUILD_DIR)/fold-cli
	$(PYTHON) -m unittest discover -s tests -p 'test_$*.py'

test_fold_search_example: search-example

fuzz: | $(BUILD_DIR)
	$(CC_CLANG) $(C11_CLANG_WARN_FLAGS) -g -O1 -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined \
		$(INC_FLAGS) $(LIB_SRCS) tests/fuzz_api.c -o $(BUILD_DIR)/fuzz_api
	$(CC_CLANG) $(C11_CLANG_WARN_FLAGS) -g -O1 -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=undefined \
		$(INC_FLAGS) $(LIB_SRCS) tests/fuzz_tables.c -o $(BUILD_DIR)/fuzz_tables
	$(BUILD_DIR)/fuzz_api -max_total_time=$(FUZZ_SECONDS) -timeout=20 -max_len=400 \
		-artifact_prefix=$(BUILD_DIR)/fuzz_api_
	$(BUILD_DIR)/fuzz_tables -max_total_time=$(FUZZ_SECONDS) -timeout=20 -max_len=128 -len_control=0 \
		-artifact_prefix=$(BUILD_DIR)/fuzz_tables_

# Time folding. AGAINST=<revision> builds that revision too and fails when this tree is clearly slower.
bench:
	$(PYTHON) tools/bench.py $(if $(AGAINST),--against $(AGAINST))

# How well names match across languages, beside other systems. tools/matchbench/README.md says what it needs.
.PHONY: match-test
match-test: $(BUILD_DIR)/fold-cli
	$(PYTHON) tools/matchbench/run.py $(MATCH_ARGS)

FORMAT_FILES += $(wildcard tools/matchbench/*.c)

check: check-style check-tables test-python test-c11-gcc test-c11-clang test-cpp26-gxx test-cpp26-clangxx test-asan test-stress test-wasm32 check-install
	@echo "ALL CHECKS PASSED"

# Build links files from learned weights and compare every cost and score with the reference results beside them. The
# reference is not part of this repository: REFERENCE names its folder, after its own check.sh has run there.
.PHONY: match-reference
match-reference: $(BUILD_DIR)/match_reference
	@test -n "$(REFERENCE)" || { echo "FAIL: set REFERENCE to the folder of the reference" >&2; exit 1; }
	@mkdir -p $(BUILD_DIR)/match
	$(BUILD_DIR)/match_reference "$(REFERENCE)" $(BUILD_DIR)/match

# Learn links from names and turn them into a file. learn_links sums floats, so it has to be built without fused operations
# and without wider vectors, or its last digits change.
.PHONY: links-tools
links-tools: $(BUILD_DIR)/learn_links $(BUILD_DIR)/make_links $(BUILD_DIR)/fold-cli

$(BUILD_DIR)/match_reference $(BUILD_DIR)/make_links $(BUILD_DIR)/learn_links: $(BUILD_DIR)/%: tools/%.c tools/links_model.c tools/links_model.h $(BUILD_DIR)/libfold.a $(LIB_HEADERS)
	$(CC) $(CLI_CFLAGS) -ffp-contract=off $(if $(findstring learn,$@),-fopenmp) -Isrc $< tools/links_model.c $(BUILD_DIR)/libfold.a -lm -o $@

clean:
	rm -rf $(BUILD_DIR)

FORCE:
