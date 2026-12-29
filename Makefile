# Wynland top-level Makefile

PYTHON     ?= python3
CC         ?= gcc
AR         ?= ar

PKGS       := cairo sdl3
PKG_CFLAGS := $(shell pkg-config --cflags $(PKGS))
PKG_LIBS   := $(shell pkg-config --libs $(PKGS)) -lm

BUILD_DIR     := build
EXTRACTED_DIR := $(BUILD_DIR)/extracted
WORK_DIR      := $(BUILD_DIR)/work
GEN_DIR       := $(BUILD_DIR)/gen
OBJ_DIR       := $(BUILD_DIR)/obj
BIN_DIR       := $(BUILD_DIR)/bin

LIBWYN_CFLAGS := -std=gnu99 -Wall -Wextra -O2 -Iinclude $(PKG_CFLAGS)
LIBWYN_SRCS   := \
	src/libwyn31/wyn_handles.c \
	src/libwyn31/wyn_kernel.c \
	src/libwyn31/wyn_gdi.c \
	src/libwyn31/wyn_user.c \
	src/libwyn31/backend_sdl3.c
LIBWYN_OBJS   := $(patsubst src/libwyn31/%.c,$(OBJ_DIR)/libwyn_%.o,$(LIBWYN_SRCS))
LIBWYN_A      := $(BUILD_DIR)/libwyn31.a

WIN16_CFLAGS  := -std=gnu89 -fcommon -O2 -include include/wyn_compat.h -Iinclude \
	-Wno-int-conversion -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast \
	-Wno-incompatible-pointer-types -Wno-deprecated-non-prototype \
	-Wno-implicit-function-declaration

.PHONY: all extract libwyn31 winmine clean

all: winmine

extract:
	$(PYTHON) scripts/extract_payload.py

$(OBJ_DIR)/libwyn_%.o: src/libwyn31/%.c include/windows.h include/wyn_compat.h include/wyn_resources.h include/wyn_backend.h src/libwyn31/wyn_internal.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(LIBWYN_CFLAGS) -c $< -o $@

$(LIBWYN_A): $(LIBWYN_OBJS)
	@rm -f $@
	$(AR) rcs $@ $^

libwyn31: $(LIBWYN_A)

# --- Win3.1 Minesweeper (original source from build/extracted/) ---
WINMINE_SRC_DIR  := $(EXTRACTED_DIR)/win31/apps/games/winmine
WINMINE_WORK_DIR := $(WORK_DIR)/winmine
WINMINE_SRCS     := main.c grafix.c rtns.c pref.c sound.c util.c
WINMINE_OBJS     := $(patsubst %.c,$(OBJ_DIR)/winmine_%.o,$(WINMINE_SRCS))
WINMINE_RES_C    := $(GEN_DIR)/winmine_res.c
WINMINE_RES_O    := $(OBJ_DIR)/winmine_res.o
WINMINE_BIN      := $(BIN_DIR)/winmine

$(WINMINE_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/winmine/*.patch)
	@rm -rf $(WINMINE_WORK_DIR)
	@mkdir -p $(WINMINE_WORK_DIR)
	@cp -r $(WINMINE_SRC_DIR)/* $(WINMINE_WORK_DIR)/
	@for p in patches/winmine/*.patch; do \
		if [ -f "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(WINMINE_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(EXTRACTED_DIR)/manifest_report.json:
	$(PYTHON) scripts/extract_payload.py

$(WINMINE_RES_C): $(WINMINE_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(WINMINE_WORK_DIR)/messages/usa/winmine.rc \
		-I include -I $(WINMINE_WORK_DIR) -A $(WINMINE_WORK_DIR) -o $@

$(WINMINE_RES_O): $(WINMINE_RES_C)
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(WINMINE_OBJS): $(OBJ_DIR)/winmine_%.o: $(WINMINE_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(WINMINE_WORK_DIR) -c $(WINMINE_WORK_DIR)/$*.c -o $@

$(WINMINE_BIN): $(WINMINE_OBJS) $(WINMINE_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 -Wl,--defsym=hWndMain=hwndMain $^ -o $@ $(PKG_LIBS)

winmine: $(WINMINE_BIN)

clean:
	rm -rf $(BUILD_DIR)
