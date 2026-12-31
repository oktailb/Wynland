# Wynland top-level Makefile

PYTHON     ?= python3
CC         ?= gcc
AR         ?= ar

PKGS       := cairo cairo-ft freetype2 sdl3
PKG_CFLAGS := $(shell pkg-config --cflags $(PKGS))
PKG_LIBS   := $(shell pkg-config --libs $(PKGS)) -lm

BUILD_DIR     := build
EXTRACTED_DIR := $(BUILD_DIR)/extracted
WORK_DIR      := $(BUILD_DIR)/work
GEN_DIR       := $(BUILD_DIR)/gen
OBJ_DIR       := $(BUILD_DIR)/obj
BIN_DIR       := $(BUILD_DIR)/bin

LIBWYN_CFLAGS := -std=gnu99 -Wall -Wextra -O2 -Iinclude -I$(EXTRACTED_DIR)/win31/core/inc $(PKG_CFLAGS)
LIBWYN_SRCS   := \
	src/libwyn31/wyn_handles.c \
	src/libwyn31/wyn_kernel.c \
	src/libwyn31/wyn_gdi.c \
	src/libwyn31/wyn_user.c \
	src/libwyn31/wyn_ipc_client.c \
	src/libwyn31/wyn_shell.c \
	src/libwyn31/wyn_audio.c \
	src/libwyn31/wyn_comm.c \
	src/libwyn31/backend_sdl3.c
LIBWYN_OBJS   := $(patsubst src/libwyn31/%.c,$(OBJ_DIR)/libwyn_%.o,$(LIBWYN_SRCS))
COMMDLG_SRC   := $(EXTRACTED_DIR)/win31/sdk/commdlg
COMMDLG_WORK  := $(WORK_DIR)/commdlg
COMMDLG_SRCS  := data.c dlgs.c find.c font.c color.c color2.c parse.c filedlg.c fileopen.c prnsetup.c
COMMDLG_OBJS  := $(patsubst %.c,$(OBJ_DIR)/commdlg_%.o,$(COMMDLG_SRCS))
COMMDLG_INIT_O := $(OBJ_DIR)/libwyn_wyn_commdlg_init.o
COMMDLG_RES_C := $(GEN_DIR)/commdlg_res.c
COMMDLG_RES_O := $(OBJ_DIR)/commdlg_res.o
COMMDLG_DLL_O := $(OBJ_DIR)/commdlg_dll.o
LIBWYN_A      := $(BUILD_DIR)/libwyn31.a

WIN16_CFLAGS  := -std=gnu89 -fcommon -O2 -include include/wyn_compat.h -Iinclude \
	-Wno-int-conversion -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast \
	-Wno-incompatible-pointer-types -Wno-deprecated-non-prototype \
	-Wno-implicit-function-declaration

.PHONY: all extract libwyn31 winmine taskman calc clock notepad clipbrd progman ssstars ssflywin ssmystify ssmarquee ssdefault winfile control sol charmap sysedit calendar cardfile printman pbrush terminal write mplayer soundrec compositor clean

all: winmine taskman calc clock notepad clipbrd progman ssstars ssflywin ssmystify ssmarquee ssdefault winfile control sol charmap sysedit calendar cardfile printman pbrush terminal write mplayer soundrec compositor

extract:
	$(PYTHON) scripts/extract_payload.py

$(OBJ_DIR)/libwyn_%.o: src/libwyn31/%.c include/windows.h include/wyn_compat.h include/wyn_resources.h include/wyn_backend.h src/libwyn31/wyn_internal.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(LIBWYN_CFLAGS) -c $< -o $@

$(COMMDLG_WORK)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/commdlg/*.patch)
	@rm -rf $(COMMDLG_WORK)
	@mkdir -p $(COMMDLG_WORK)
	@cp -r $(COMMDLG_SRC)/* $(COMMDLG_WORK)/
	@for p in patches/commdlg/*.patch; do \
		if [ -f "$$p" ] && [ -s "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(COMMDLG_WORK) < "$$p"; \
		fi; \
	done
	@touch $@

$(COMMDLG_RES_C): $(COMMDLG_WORK)/.patched tools/win16rc.py
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(COMMDLG_WORK)/messages/usa/commdlg.rc \
		--hinstance 35 --prefix commdlg_ \
		-D DS_NOIDLEMSG=0x100L \
		-I include -I $(COMMDLG_WORK) -I $(EXTRACTED_DIR)/win31/core/inc \
		-A $(COMMDLG_WORK) -o $@

$(COMMDLG_RES_O): $(COMMDLG_RES_C)
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(COMMDLG_OBJS): $(OBJ_DIR)/commdlg_%.o: $(COMMDLG_WORK)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -DWIN31 -DNOCOMM -DNOWH \
		-DLB_DIR=0x040E -DGCL_WNDPROC=-24 \
		-DCB_SETEDITSEL=0x0402 -DCB_SETITEMHEIGHT=0x0413 -DCB_GETITEMHEIGHT=0x0414 \
		-DCB_SETEXTENDEDUI=0x0415 -DCB_GETEXTENDEDUI=0x0416 -DCB_GETDROPPEDSTATE=0x0417 \
		-DCBN_KILLFOCUS=4 -DCBN_EDITUPDATE=6 -DCBN_DROPDOWN=7 -DCBN_CLOSEUP=8 \
		-DENUMPAPERBINS=31 -DGETSETPAPERBINS=29 \
		-D'MAKELPARAM(l,h)=((LPARAM)(DWORD)MAKELONG((l),(h)))' \
		-DLPNEWTEXTMETRIC=LPTEXTMETRIC \
		-I$(COMMDLG_WORK) -I$(EXTRACTED_DIR)/win31/core/inc \
		-c $(COMMDLG_WORK)/$*.c -o $@

# Link original commdlg sources into a single DLL-scoped object so internal
# Win3.1 symbols (WantArrows, InitColor, szNull, LoadBitmaps, HourGlass, etc.)
# do not collide with apps like control, winfile, or sol.
$(COMMDLG_DLL_O): $(COMMDLG_OBJS) $(COMMDLG_RES_O) $(COMMDLG_INIT_O)
	ld -r -o $@ $^
	objcopy \
		--keep-global-symbol=FindText \
		--keep-global-symbol=ReplaceText \
		--keep-global-symbol=ChooseFont \
		--keep-global-symbol=ChooseColor \
		--keep-global-symbol=GetOpenFileName \
		--keep-global-symbol=GetSaveFileName \
		--keep-global-symbol=GetFileTitle \
		--keep-global-symbol=PrintDlg \
		--keep-global-symbol=CommDlgExtendedError \
		--keep-global-symbol=wyn_commdlg_init \
		$@

$(LIBWYN_A): $(LIBWYN_OBJS) $(COMMDLG_DLL_O)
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

# --- Win3.1 Task Manager (original source from build/extracted/) ---
TASKMAN_SRC_DIR  := $(EXTRACTED_DIR)/win31/core/shell/taskman
TASKMAN_WORK_DIR := $(WORK_DIR)/taskman
TASKMAN_RES_C    := $(GEN_DIR)/taskman_res.c
TASKMAN_RES_O    := $(OBJ_DIR)/taskman_res.o
TASKMAN_BIN      := $(BIN_DIR)/taskman

$(TASKMAN_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/taskman/*.patch)
	@rm -rf $(TASKMAN_WORK_DIR)
	@mkdir -p $(TASKMAN_WORK_DIR)
	@cp -r $(TASKMAN_SRC_DIR)/* $(TASKMAN_WORK_DIR)/
	@for p in patches/taskman/*.patch; do \
		if [ -f "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(TASKMAN_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(TASKMAN_RES_C): $(TASKMAN_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(TASKMAN_WORK_DIR)/messages/usa/taskman.rc \
		-I include -I $(TASKMAN_WORK_DIR) -A $(TASKMAN_WORK_DIR) -o $@

$(TASKMAN_RES_O): $(TASKMAN_RES_C)
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(OBJ_DIR)/taskman_taskman.o: $(TASKMAN_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(TASKMAN_WORK_DIR) -c $(TASKMAN_WORK_DIR)/taskman.c -o $@

$(TASKMAN_BIN): $(OBJ_DIR)/taskman_taskman.o $(TASKMAN_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

taskman: $(TASKMAN_BIN)

# --- Win3.1 Calculator (original source from build/extracted/) ---
CALC_SRC_DIR  := $(EXTRACTED_DIR)/win31/apps/calc
CALC_WORK_DIR := $(WORK_DIR)/calc
CALC_SRCS     := scicomm.c scidisp.c scidraw.c sciexp.c scifunc.c scikeys.c scimain.c scimenu.c scioper.c sciproc.c sciset.c scistat.c
CALC_OBJS     := $(patsubst %.c,$(OBJ_DIR)/calc_%.o,$(CALC_SRCS))
CALC_RES_C    := $(GEN_DIR)/calc_res.c
CALC_RES_O    := $(OBJ_DIR)/calc_res.o
CALC_BIN      := $(BIN_DIR)/calc

$(CALC_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/calc/*.patch)
	@rm -rf $(CALC_WORK_DIR)
	@mkdir -p $(CALC_WORK_DIR)
	@cp -r $(CALC_SRC_DIR)/* $(CALC_WORK_DIR)/
	@for p in patches/calc/*.patch; do \
		if [ -f "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(CALC_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(CALC_RES_C): $(CALC_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(CALC_WORK_DIR)/messages/usa/calc.rc \
		-I include -I $(CALC_WORK_DIR) -I $(EXTRACTED_DIR)/win31/core/inc \
		-A $(CALC_WORK_DIR) -o $@

$(CALC_RES_O): $(CALC_RES_C)
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(CALC_OBJS): $(OBJ_DIR)/calc_%.o: $(CALC_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(CALC_WORK_DIR) -c $(CALC_WORK_DIR)/$*.c -o $@

$(CALC_BIN): $(CALC_OBJS) $(CALC_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

calc: $(CALC_BIN)

# --- Win3.1 Clock (original source from build/extracted/) ---
CLOCK_SRC_DIR  := $(EXTRACTED_DIR)/win31/apps/clock
CLOCK_WORK_DIR := $(WORK_DIR)/clock
CLOCK_SRCS     := clkinit.c clock.c
CLOCK_OBJS     := $(patsubst %.c,$(OBJ_DIR)/clock_%.o,$(CLOCK_SRCS))
CLOCK_STUB_O   := $(OBJ_DIR)/clock_stub.o
CLOCK_RES_C    := $(GEN_DIR)/clock_res.c
CLOCK_RES_O    := $(OBJ_DIR)/clock_res.o
CLOCK_BIN      := $(BIN_DIR)/clock

$(CLOCK_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/clock/*.patch)
	@rm -rf $(CLOCK_WORK_DIR)
	@mkdir -p $(CLOCK_WORK_DIR)
	@cp -r $(CLOCK_SRC_DIR)/* $(CLOCK_WORK_DIR)/
	@for p in patches/clock/*.patch; do \
		if [ -f "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(CLOCK_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(CLOCK_RES_C): $(CLOCK_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(CLOCK_WORK_DIR)/messages/usa/clock.rc \
		-I include -I $(CLOCK_WORK_DIR) -I $(EXTRACTED_DIR)/win31/sdk/commdlg \
		-A $(CLOCK_WORK_DIR) -o $@

$(CLOCK_RES_O): $(CLOCK_RES_C)
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(CLOCK_OBJS): $(OBJ_DIR)/clock_%.o: $(CLOCK_WORK_DIR)/.patched include/windows.h include/wyn_compat.h include/commdlg.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(CLOCK_WORK_DIR) -c $(CLOCK_WORK_DIR)/$*.c -o $@

$(CLOCK_STUB_O): stubs/clock_compat.c include/windows.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -Wall -Wextra -O2 -Iinclude -c $< -o $@

$(CLOCK_BIN): $(CLOCK_OBJS) $(CLOCK_STUB_O) $(CLOCK_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

clock: $(CLOCK_BIN)

# --- Win3.1 Notepad (original source from build/extracted/) ---
NOTEPAD_SRC_DIR  := $(EXTRACTED_DIR)/win31/apps/notepad
NOTEPAD_WORK_DIR := $(WORK_DIR)/notepad
NOTEPAD_SRCS     := notepad.c npdate.c npfile.c npinit.c npmisc.c npprint.c
NOTEPAD_OBJS     := $(patsubst %.c,$(OBJ_DIR)/notepad_%.o,$(NOTEPAD_SRCS))
NOTEPAD_STUB_O   := $(OBJ_DIR)/notepad_stub.o
NOTEPAD_RES_C    := $(GEN_DIR)/notepad_res.c
NOTEPAD_RES_O    := $(OBJ_DIR)/notepad_res.o
NOTEPAD_BIN      := $(BIN_DIR)/notepad

$(NOTEPAD_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/notepad/*.patch)
	@rm -rf $(NOTEPAD_WORK_DIR)
	@mkdir -p $(NOTEPAD_WORK_DIR)
	@cp -r $(NOTEPAD_SRC_DIR)/* $(NOTEPAD_WORK_DIR)/
	@for p in patches/notepad/*.patch; do \
		if [ -f "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(NOTEPAD_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(NOTEPAD_RES_C): $(NOTEPAD_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(NOTEPAD_WORK_DIR)/messages/usa/notepad.rc \
		-I include -I $(NOTEPAD_WORK_DIR) -I $(EXTRACTED_DIR)/win31/sdk/commdlg \
		-I $(EXTRACTED_DIR)/win31/core/inc -A $(NOTEPAD_WORK_DIR) -o $@

$(NOTEPAD_RES_O): $(NOTEPAD_RES_C)
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(OBJ_DIR)/notepad_%.o: $(NOTEPAD_WORK_DIR)/.patched include/windows.h include/wyn_compat.h include/commdlg.h include/winexp.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(NOTEPAD_WORK_DIR) -I$(EXTRACTED_DIR)/win31/sdk/commdlg \
		-I$(EXTRACTED_DIR)/win31/core/inc -I$(EXTRACTED_DIR)/win31/apps/common \
		-c $(NOTEPAD_WORK_DIR)/$*.c -o $@

$(NOTEPAD_STUB_O): stubs/notepad_compat.c include/windows.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -Wall -Wextra -O2 -Iinclude -c $< -o $@

$(NOTEPAD_BIN): $(NOTEPAD_OBJS) $(NOTEPAD_STUB_O) $(NOTEPAD_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

notepad: $(NOTEPAD_BIN)

# --- Win3.1 Clipboard Viewer (original source from build/extracted/) ---
CLIPBRD_SRC_DIR  := $(EXTRACTED_DIR)/win31/apps/clipbrd
CLIPBRD_WORK_DIR := $(WORK_DIR)/clipbrd
CLIPBRD_SRCS     := clipbrd.c clipfile.c
CLIPBRD_OBJS     := $(patsubst %.c,$(OBJ_DIR)/clipbrd_%.o,$(CLIPBRD_SRCS))
CLIPBRD_STUB_O   := $(OBJ_DIR)/clipbrd_stub.o
CLIPBRD_RES_C    := $(GEN_DIR)/clipbrd_res.c
CLIPBRD_RES_O    := $(OBJ_DIR)/clipbrd_res.o
CLIPBRD_BIN      := $(BIN_DIR)/clipbrd

$(CLIPBRD_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/clipbrd/*.patch)
	@rm -rf $(CLIPBRD_WORK_DIR)
	@mkdir -p $(CLIPBRD_WORK_DIR)
	@cp -r $(CLIPBRD_SRC_DIR)/* $(CLIPBRD_WORK_DIR)/
	@for p in patches/clipbrd/*.patch; do \
		if [ -f "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(CLIPBRD_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(CLIPBRD_RES_C): $(CLIPBRD_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(CLIPBRD_WORK_DIR)/messages/usa/clipbrd.rc \
		-I include -I $(CLIPBRD_WORK_DIR) -I $(EXTRACTED_DIR)/win31/sdk/commdlg \
		-I $(EXTRACTED_DIR)/win31/core/inc -A $(CLIPBRD_WORK_DIR) -o $@

$(CLIPBRD_RES_O): $(CLIPBRD_RES_C)
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(OBJ_DIR)/clipbrd_%.o: $(CLIPBRD_WORK_DIR)/.patched include/windows.h include/wyn_compat.h include/commdlg.h include/winexp.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(CLIPBRD_WORK_DIR) -I$(EXTRACTED_DIR)/win31/sdk/commdlg \
		-I$(EXTRACTED_DIR)/win31/core/inc \
		-c $(CLIPBRD_WORK_DIR)/$*.c -o $@

$(CLIPBRD_STUB_O): stubs/clipbrd_compat.c include/windows.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -Wall -Wextra -O2 -Iinclude -c $< -o $@

$(CLIPBRD_BIN): $(CLIPBRD_OBJS) $(CLIPBRD_STUB_O) $(CLIPBRD_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

clipbrd: $(CLIPBRD_BIN)

# --- Win3.1 Program Manager (original source from build/extracted/) ---
PROGMAN_SRC_DIR  := $(EXTRACTED_DIR)/win31/core/shell/progman
PROGMAN_WORK_DIR := $(WORK_DIR)/progman
PROGMAN_SRCS     := progman.c pminit.c pmgroup.c pmgseg.c pmcomman.c pmdde.c pmdlgs.c pmwprocs.c hotkey.c
PROGMAN_OBJS     := $(patsubst %.c,$(OBJ_DIR)/pm_%.o,$(PROGMAN_SRCS))
PROGMAN_STUB_O   := $(OBJ_DIR)/pm_stub.o
PROGMAN_RES_C    := $(GEN_DIR)/progman_res.c
PROGMAN_RES_O    := $(OBJ_DIR)/pm_res.o
PROGMAN_BIN      := $(BIN_DIR)/progman

$(PROGMAN_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/progman/*.patch)
	@rm -rf $(PROGMAN_WORK_DIR)
	@mkdir -p $(PROGMAN_WORK_DIR)
	@cp -r $(PROGMAN_SRC_DIR)/* $(PROGMAN_WORK_DIR)/
	@python3 -c "import glob, os; [((d:=open(p,'rb').read()), (b'\x1a' in d and open(p,'wb').write(d.replace(b'\x1a',b'')))) for p in glob.glob('$(PROGMAN_WORK_DIR)/*') if os.path.isfile(p) and not p.endswith('.ico')]"
	@for p in patches/progman/*.patch; do \
		if [ -f "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(PROGMAN_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(PROGMAN_RES_C): $(PROGMAN_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(PROGMAN_WORK_DIR)/messages/usa/progman.rc \
		-I include -I $(PROGMAN_WORK_DIR) -I $(EXTRACTED_DIR)/win31/sdk/commdlg \
		-I $(EXTRACTED_DIR)/win31/core/inc -A $(PROGMAN_WORK_DIR) -o $@

$(PROGMAN_RES_O): $(PROGMAN_RES_C)
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(OBJ_DIR)/pm_%.o: $(PROGMAN_WORK_DIR)/.patched include/windows.h include/wyn_compat.h include/shellapi.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(PROGMAN_WORK_DIR) -I$(EXTRACTED_DIR)/win31/sdk/commdlg \
		-I$(EXTRACTED_DIR)/win31/core/inc -I$(EXTRACTED_DIR)/win31/core/shell \
		-c $(PROGMAN_WORK_DIR)/$*.c -o $@

$(PROGMAN_STUB_O): stubs/progman_compat.c include/windows.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -Wall -Wextra -O2 -Iinclude -c $< -o $@

$(PROGMAN_BIN): $(PROGMAN_OBJS) $(PROGMAN_STUB_O) $(PROGMAN_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

progman: $(PROGMAN_BIN)

# --- Win3.1 Screen Savers (Starfield & Flying Windows from build/extracted/) ---
SS_WORK_DIR := $(WORK_DIR)/scrnsave
SS_COMMON_SRC := $(EXTRACTED_DIR)/win31/core/shell/scrnsave/common
SS_CTRL_INC := $(WORK_DIR)/control

$(SS_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/scrnsave/*.patch)
	@rm -rf $(SS_WORK_DIR)
	@mkdir -p $(SS_WORK_DIR)/common $(SS_WORK_DIR)/stars $(SS_WORK_DIR)/flywin $(SS_WORK_DIR)/mystify $(SS_WORK_DIR)/marquee $(SS_WORK_DIR)/default $(SS_CTRL_INC)
	@cp -r $(SS_COMMON_SRC)/* $(SS_WORK_DIR)/common/
	@cp $(SS_COMMON_SRC)/messages/usa/* $(SS_WORK_DIR)/common/
	@cp -r $(EXTRACTED_DIR)/win31/core/shell/scrnsave/stars/* $(SS_WORK_DIR)/stars/
	@cp -r $(EXTRACTED_DIR)/win31/core/shell/scrnsave/flywin/* $(SS_WORK_DIR)/flywin/
	@cp -r $(EXTRACTED_DIR)/win31/core/shell/scrnsave/mystify/* $(SS_WORK_DIR)/mystify/
	@cp -r $(EXTRACTED_DIR)/win31/core/shell/scrnsave/marquee/* $(SS_WORK_DIR)/marquee/
	@cp -r $(EXTRACTED_DIR)/win31/core/shell/scrnsave/default/* $(SS_WORK_DIR)/default/
	@cp $(EXTRACTED_DIR)/win31/core/shell/control/cphelp.h $(SS_CTRL_INC)/
	@for p in patches/scrnsave/*.patch; do \
		if [ -f "$$p" ] && [ -s "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(SS_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(GEN_DIR)/stars_res.c: $(SS_WORK_DIR)/.patched tools/win16rc.py
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(SS_WORK_DIR)/stars/messages/usa/stars.rc \
		-I include -I $(SS_WORK_DIR)/stars -I $(SS_WORK_DIR)/stars/messages/usa \
		-I $(SS_WORK_DIR)/common -I $(EXTRACTED_DIR)/win31/core/inc -A $(SS_WORK_DIR)/stars -o $@

$(GEN_DIR)/flywin_res.c: $(SS_WORK_DIR)/.patched tools/win16rc.py
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(SS_WORK_DIR)/flywin/messages/usa/flywin.rc \
		-I include -I $(SS_WORK_DIR)/flywin -I $(SS_WORK_DIR)/flywin/messages/usa \
		-I $(SS_WORK_DIR)/common -I $(EXTRACTED_DIR)/win31/core/inc -A $(SS_WORK_DIR)/flywin -o $@

$(GEN_DIR)/mystify_res.c: $(SS_WORK_DIR)/.patched tools/win16rc.py
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(SS_WORK_DIR)/mystify/messages/usa/mystify.rc \
		-I include -I $(SS_WORK_DIR)/mystify -I $(SS_WORK_DIR)/mystify/messages/usa \
		-I $(SS_WORK_DIR)/common -I $(EXTRACTED_DIR)/win31/core/inc -A $(SS_WORK_DIR)/mystify -o $@

$(GEN_DIR)/marquee_res.c: $(SS_WORK_DIR)/.patched tools/win16rc.py
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(SS_WORK_DIR)/marquee/messages/usa/marquee.rc \
		-I include -I $(SS_WORK_DIR)/marquee -I $(SS_WORK_DIR)/marquee/messages/usa \
		-I $(SS_WORK_DIR)/common -I $(EXTRACTED_DIR)/win31/core/inc -A $(SS_WORK_DIR)/marquee -o $@

$(GEN_DIR)/default_res.c: $(SS_WORK_DIR)/.patched tools/win16rc.py
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(SS_WORK_DIR)/default/messages/usa/scrnsave.rc \
		-I include -I $(SS_WORK_DIR)/default -I $(SS_WORK_DIR)/default/messages/usa \
		-I $(EXTRACTED_DIR)/win31/core/inc -A $(SS_WORK_DIR)/default -o $@

SS_CFLAGS := $(WIN16_CFLAGS) -I$(SS_WORK_DIR)/common -I$(EXTRACTED_DIR)/win31/core/inc

$(OBJ_DIR)/ss_common_%.o: $(SS_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(SS_CFLAGS) -c $(SS_WORK_DIR)/common/$*.c -o $@

$(OBJ_DIR)/ss_stars.o: $(SS_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(SS_CFLAGS) -I$(SS_WORK_DIR)/stars -I$(SS_WORK_DIR)/stars/messages/usa -c $(SS_WORK_DIR)/stars/stars.c -o $@

$(OBJ_DIR)/ss_flywin.o: $(SS_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(SS_CFLAGS) -I$(SS_WORK_DIR)/flywin -I$(SS_WORK_DIR)/flywin/messages/usa -c $(SS_WORK_DIR)/flywin/flywin.c -o $@

$(OBJ_DIR)/ss_mystify.o: $(SS_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(SS_CFLAGS) -I$(SS_WORK_DIR)/mystify -I$(SS_WORK_DIR)/mystify/messages/usa -c $(SS_WORK_DIR)/mystify/mystify.c -o $@

$(OBJ_DIR)/ss_marquee.o: $(SS_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(SS_CFLAGS) -I$(EXTRACTED_DIR)/win31/sdk/commdlg -I$(SS_WORK_DIR)/marquee -I$(SS_WORK_DIR)/marquee/messages/usa -c $(SS_WORK_DIR)/marquee/marquee.c -o $@

$(OBJ_DIR)/ss_default.o: $(SS_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(SS_CFLAGS) -I$(SS_WORK_DIR)/default -I$(SS_WORK_DIR)/default/messages/usa -c $(SS_WORK_DIR)/default/scrnsave.c -o $@

$(OBJ_DIR)/ss_%_res.o: $(GEN_DIR)/%_res.c
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(BIN_DIR)/ssstars: $(OBJ_DIR)/ss_stars.o $(OBJ_DIR)/ss_common_skeleton.o $(OBJ_DIR)/ss_common_password.o $(OBJ_DIR)/ss_common_cparrow.o $(OBJ_DIR)/ss_stars_res.o $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

$(BIN_DIR)/ssflywin: $(OBJ_DIR)/ss_flywin.o $(OBJ_DIR)/ss_common_skeleton.o $(OBJ_DIR)/ss_common_password.o $(OBJ_DIR)/ss_common_cparrow.o $(OBJ_DIR)/ss_flywin_res.o $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

$(BIN_DIR)/ssmystify: $(OBJ_DIR)/ss_mystify.o $(OBJ_DIR)/ss_common_skeleton.o $(OBJ_DIR)/ss_common_password.o $(OBJ_DIR)/ss_common_cparrow.o $(OBJ_DIR)/ss_mystify_res.o $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

$(BIN_DIR)/ssmarquee: $(OBJ_DIR)/ss_marquee.o $(OBJ_DIR)/ss_common_skeleton.o $(OBJ_DIR)/ss_common_password.o $(OBJ_DIR)/ss_common_cparrow.o $(OBJ_DIR)/ss_marquee_res.o $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

$(BIN_DIR)/ssdefault: $(OBJ_DIR)/ss_default.o $(OBJ_DIR)/ss_default_res.o $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

ssstars: $(BIN_DIR)/ssstars
ssflywin: $(BIN_DIR)/ssflywin
ssmystify: $(BIN_DIR)/ssmystify
ssmarquee: $(BIN_DIR)/ssmarquee
ssdefault: $(BIN_DIR)/ssdefault

# --- Win3.1 File Manager (original source + POSIX backend) ---
WINFILE_SRC_DIR  := $(EXTRACTED_DIR)/win31/core/shell/winfile
WINFILE_WORK_DIR := $(WORK_DIR)/winfile
WINFILE_SRCS     := lfn.c treectl.c wfcomman.c wfcopy.c wfdcopy.c wfdir.c wfdirsrc.c \
                    wfdlgs.c wfdlgs2.c wfdlgs3.c wfdrives.c wfext.c wfformat.c wfinit.c \
                    wflabel.c wfprint.c wfsearch.c wfsys.c wftree.c wfutil.c winfile.c
WINFILE_OBJS     := $(patsubst %.c,$(OBJ_DIR)/wf_%.o,$(WINFILE_SRCS))
WINFILE_STUB_O   := $(OBJ_DIR)/wf_posix_stub.o
WINFILE_RES_C    := $(GEN_DIR)/winfile_res.c
WINFILE_RES_O    := $(OBJ_DIR)/wf_res.o
WINFILE_BIN      := $(BIN_DIR)/winfile

$(WINFILE_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/winfile/*.patch)
	@rm -rf $(WINFILE_WORK_DIR)
	@mkdir -p $(WINFILE_WORK_DIR)
	@cp -r $(WINFILE_SRC_DIR)/* $(WINFILE_WORK_DIR)/
	@$(PYTHON) -c "from pathlib import Path; [p.write_bytes(d.replace(b'\x1a', b'')) for p in Path('$(WINFILE_WORK_DIR)').rglob('*') if p.is_file() and p.suffix.lower() in ('.c','.h','.rc','.dlg','.rcv','.inc') and b'\x1a' in (d := p.read_bytes())]"
	@for p in patches/winfile/*.patch; do \
		if [ -f "$$p" ] && [ -s "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(WINFILE_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(WINFILE_RES_C): $(WINFILE_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(WINFILE_WORK_DIR)/messages/usa/winfile.rc \
		-I include -I $(WINFILE_WORK_DIR) -I $(EXTRACTED_DIR)/win31/sdk/commdlg \
		-I $(EXTRACTED_DIR)/win31/core/inc -I $(EXTRACTED_DIR)/win31/core/shell -A $(WINFILE_WORK_DIR) -o $@

$(WINFILE_RES_O): $(WINFILE_RES_C)
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -I$(WINFILE_WORK_DIR) -I$(EXTRACTED_DIR)/win31/core/shell -c $< -o $@

$(WINFILE_OBJS): $(OBJ_DIR)/wf_%.o: $(WINFILE_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(WINFILE_WORK_DIR) -I$(EXTRACTED_DIR)/win31/sdk/commdlg \
		-I$(EXTRACTED_DIR)/win31/core/inc -I$(EXTRACTED_DIR)/win31/core/shell \
		-c $(WINFILE_WORK_DIR)/$*.c -o $@

$(WINFILE_STUB_O): stubs/winfile_posix.c include/windows.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -Wall -Wextra -O2 -Iinclude -I$(EXTRACTED_DIR)/win31/core/inc -c $< -o $@

$(WINFILE_BIN): $(WINFILE_OBJS) $(WINFILE_STUB_O) $(WINFILE_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

winfile: $(WINFILE_BIN)

# --- Win3.1 Control Panel (original cpl/ + control/ from build/extracted/) ---
CTRL_SHELL_SRC := $(EXTRACTED_DIR)/win31/core/shell/cpl
CTRL_MAIN_SRC  := $(EXTRACTED_DIR)/win31/core/shell/control
CTRL_WORK_DIR  := $(WORK_DIR)/control_app
CTRL_SRCS      := cpl_shell lb cpl cparrow util utiltext cpdate cpkbd cpmouse cpother cpcolor cpcolor2 cpport cpnet cpintl cpicur cpidate cpinum cpitime
CTRL_OBJS      := $(patsubst %,$(OBJ_DIR)/ctrl_%.o,$(CTRL_SRCS))
CTRL_STUB_O    := $(OBJ_DIR)/ctrl_linux_stub.o
CTRL_RES_C     := $(GEN_DIR)/control_res.c
CTRL_RES_O     := $(OBJ_DIR)/ctrl_res.o
CTRL_BIN       := $(BIN_DIR)/control
SND_CPL_SRC    := $(EXTRACTED_DIR)/sonic/cpl/sound
SND_CPL_WORK   := $(WORK_DIR)/sonic_sound
SND_CPL_RES_C  := $(GEN_DIR)/snd_cpl_res.c
SND_CPL_RES_O  := $(OBJ_DIR)/snd_cpl_res.o
SND_CPL_OBJS   := $(OBJ_DIR)/snd_cpl_init.o $(OBJ_DIR)/snd_cpl_snd.o
SND_CPL_CFLAGS := $(WIN16_CFLAGS) -DLibMain=snd_LibMain -DCPlApplet=snd_CPlApplet \
	-DSoundDlg=snd_SoundDlg -DhInstance=snd_hInstance -DdwContext=snd_dwContext -DuHelpMessage=snd_uHelpMessage \
	-DHFILE_ERROR='((HFILE)-1)' -DLB_DIR=0x040E -DHWND_BROADCAST='((HWND)0xFFFF)' \
	-DMAKELPARAM\(l,h\)='((LPARAM)(((DWORD)(WORD)(uintptr_t)(l))|(((DWORD)(WORD)(uintptr_t)(h))<<16)))' \
	-I$(SND_CPL_WORK) -I$(CTRL_WORK_DIR) -I$(EXTRACTED_DIR)/win31/core/inc -I$(EXTRACTED_DIR)/sonic/inc

$(CTRL_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/control/*.patch)
	@rm -rf $(CTRL_WORK_DIR)
	@mkdir -p $(CTRL_WORK_DIR)
	@cp $(EXTRACTED_DIR)/win31/core/shell/lstrfns.h $(WORK_DIR)/
	@cp $(CTRL_SHELL_SRC)/cpl.c $(CTRL_WORK_DIR)/cpl_shell.c
	@cp $(CTRL_SHELL_SRC)/lb.c $(CTRL_SHELL_SRC)/lb.h $(CTRL_SHELL_SRC)/cpl_defs.h $(CTRL_SHELL_SRC)/dosdir.h $(CTRL_SHELL_SRC)/cpl.ico $(CTRL_WORK_DIR)/
	@cp -r $(CTRL_MAIN_SRC)/* $(CTRL_WORK_DIR)/
	@python3 -c "import glob, os; [((d:=open(p,'rb').read()), (b'\x1a' in d and open(p,'wb').write(d.replace(b'\x1a',b'')))) for p in glob.glob('$(CTRL_WORK_DIR)/*') if os.path.isfile(p) and not p.endswith('.ico')]"
	@for p in patches/control/*.patch; do \
		if [ -f "$$p" ] && [ -s "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(CTRL_WORK_DIR) < "$$p"; \
		fi; \
	done
	@printf '\n#undef INITS\n#define INITS 0x400\n#define CONTROLABOUT 0x410\n#define MMCPL 1001\n#define MENU_SCHHELP 33\n#define MENU_INDHELP 40\n#define MENU_USEHELP 41\n#define MENU_ABOUT 50\n#define MENU_EXIT 51\n#define MENU_F1 52\nMMCPL ICON cpl.ico\nMMCPL ACCELERATORS PRELOAD MOVEABLE DISCARDABLE\nBEGIN\n    VK_F1, MENU_F1, VIRTKEY\nEND\nMMCPL MENU PRELOAD MOVEABLE DISCARDABLE\n{\n    POPUP "&Settings"\n    {\n        MENUITEM SEPARATOR\n        MENUITEM "E&xit", MENU_EXIT\n    }\n    POPUP "&Help"\n    BEGIN\n        MENUITEM "&Contents", MENU_INDHELP\n        MENUITEM "&Search for Help On...", MENU_SCHHELP\n        MENUITEM "&How to Use Help", MENU_USEHELP\n        MENUITEM SEPARATOR\n        MENUITEM "&About Control Panel...", MENU_ABOUT\n    END\n}\nSTRINGTABLE PRELOAD MOVEABLE DISCARDABLE\nBEGIN\n    0x400, "Control Panel"\n    0x401, "Loading "\n    0x402, "Not enough memory available for this task."\n    0x403, "Cannot find the Control Panel components."\n    0x410, "Control Panel"\nEND\n' >> $(CTRL_WORK_DIR)/messages/usa/control.rc
	@touch $@

$(CTRL_RES_C): $(CTRL_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(CTRL_WORK_DIR)/messages/usa/control.rc \
		-I include -I $(CTRL_WORK_DIR) -I $(EXTRACTED_DIR)/win31/sdk/commdlg \
		-I $(EXTRACTED_DIR)/win31/core/inc -A $(CTRL_WORK_DIR) -o $@

$(CTRL_RES_O): $(CTRL_RES_C)
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(OBJ_DIR)/ctrl_cpl_shell.o: $(CTRL_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -DhSetup=cpl_hSetup -DCPHelp=cpl_CPHelp -DErrMemDlg=cpl_ErrMemDlg -I$(CTRL_WORK_DIR) -I$(EXTRACTED_DIR)/win31/sdk/commdlg \
		-I$(EXTRACTED_DIR)/win31/core/inc -I$(EXTRACTED_DIR)/win31/core/shell/control -c $(CTRL_WORK_DIR)/cpl_shell.c -o $@

$(filter-out $(OBJ_DIR)/ctrl_cpl_shell.o,$(CTRL_OBJS)): $(OBJ_DIR)/ctrl_%.o: $(CTRL_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(CTRL_WORK_DIR) -I$(EXTRACTED_DIR)/win31/sdk/commdlg \
		-I$(EXTRACTED_DIR)/win31/core/inc -I$(EXTRACTED_DIR)/win31/core/shell/control -c $(CTRL_WORK_DIR)/$*.c -o $@

$(CTRL_STUB_O): stubs/control_linux.c include/windows.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -Wall -Wextra -O2 -Iinclude -c $< -o $@

$(CTRL_BIN): $(CTRL_OBJS) $(CTRL_STUB_O) $(CTRL_RES_O) $(SND_CPL_OBJS) $(SND_CPL_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

$(SND_CPL_WORK)/.copied: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/sonic_sound/*.patch)
	@rm -rf $(SND_CPL_WORK)
	@mkdir -p $(SND_CPL_WORK)
	@cp -r $(SND_CPL_SRC)/* $(SND_CPL_WORK)/
	@for p in patches/sonic_sound/*.patch; do \
		if [ -f "$$p" ] && [ -s "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(SND_CPL_WORK) < "$$p"; \
		fi; \
	done
	@touch $@

$(SND_CPL_RES_C): $(SND_CPL_WORK)/.copied tools/win16rc.py
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(SND_CPL_WORK)/messages/usa/snd.rc \
		--hinstance 34 --prefix snd_ \
		-D DS_NOIDLEMSG=0x100L \
		-I include -I $(SND_CPL_WORK) -I $(CTRL_WORK_DIR) \
		-I $(EXTRACTED_DIR)/win31/core/inc -I $(EXTRACTED_DIR)/sonic/inc \
		-A $(SND_CPL_WORK) -o $@

$(SND_CPL_RES_O): $(SND_CPL_RES_C)
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(OBJ_DIR)/snd_cpl_%.o: $(SND_CPL_WORK)/.copied $(CTRL_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(SND_CPL_CFLAGS) -c $(SND_CPL_WORK)/$*.c -o $@

control: $(CTRL_BIN)

# --- Win3.1 Solitaire (original source + real card bitmaps from build/extracted/) ---
SOL_SRC_DIR  := $(EXTRACTED_DIR)/win31/apps/games/sol
SOL_WORK_DIR := $(WORK_DIR)/sol
SOL_SRCS     := back.c col.c game.c klond.c marq.c sol.c stat.c undo.c util.c cards.c
SOL_OBJS     := $(patsubst %.c,$(OBJ_DIR)/sol_%.o,$(SOL_SRCS))
SOL_RES_C    := $(GEN_DIR)/sol_res.c
SOL_RES_O    := $(OBJ_DIR)/sol_res.o
SOL_BIN      := $(BIN_DIR)/sol

$(SOL_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/sol/*.patch)
	@rm -rf $(SOL_WORK_DIR)
	@mkdir -p $(SOL_WORK_DIR)
	@cp -r $(SOL_SRC_DIR)/* $(SOL_WORK_DIR)/
	@$(PYTHON) -c "from pathlib import Path; [p.write_bytes(d.replace(b'\x1a', b'')) for p in Path('$(SOL_WORK_DIR)').rglob('*') if p.is_file() and p.suffix.lower() in ('.c','.h','.rc','.dlg','.rcv','.inc') and b'\x1a' in (d := p.read_bytes())]"
	@for p in patches/sol/*.patch; do \
		if [ -f "$$p" ] && [ -s "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(SOL_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(SOL_RES_C): $(SOL_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(SOL_WORK_DIR)/messages/usa/sol.rc \
		-I include -I $(SOL_WORK_DIR) -I $(EXTRACTED_DIR)/win31/core/inc \
		-A $(SOL_WORK_DIR) -o $@

$(SOL_RES_O): $(SOL_RES_C) include/wyn_resources.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(OBJ_DIR)/sol_%.o: $(SOL_WORK_DIR)/%.c $(SOL_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -DWIN -I$(SOL_WORK_DIR) -I$(EXTRACTED_DIR)/win31/core/inc -c $(SOL_WORK_DIR)/$*.c -o $@

$(SOL_BIN): $(SOL_OBJS) $(SOL_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

sol: $(SOL_BIN)

# --- Win3.1 Character Map (original source from build/extracted/) ---
CMAP_SRC_DIR  := $(EXTRACTED_DIR)/win31/apps/charmap
CMAP_WORK_DIR := $(WORK_DIR)/charmap
CMAP_RES_C    := $(GEN_DIR)/charmap_res.c
CMAP_RES_O    := $(OBJ_DIR)/charmap_res.o
CMAP_OBJ      := $(OBJ_DIR)/charmap.o
CMAP_BIN      := $(BIN_DIR)/charmap

$(CMAP_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/charmap/*.patch)
	@rm -rf $(CMAP_WORK_DIR)
	@mkdir -p $(CMAP_WORK_DIR)
	@cp -r $(CMAP_SRC_DIR)/* $(CMAP_WORK_DIR)/
	@$(PYTHON) -c "from pathlib import Path; [p.write_bytes(d.replace(b'\x1a', b'')) for p in Path('$(CMAP_WORK_DIR)').rglob('*') if p.is_file() and p.suffix.lower() in ('.c','.h','.rc','.dlg','.rcv','.inc') and b'\x1a' in (d := p.read_bytes())]"
	@for p in patches/charmap/*.patch; do \
		if [ -f "$$p" ] && [ -s "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(CMAP_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(CMAP_RES_C): $(CMAP_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(CMAP_WORK_DIR)/messages/usa/charmap.rc \
		-I include -I $(CMAP_WORK_DIR) -I $(EXTRACTED_DIR)/win31/core/inc \
		-A $(CMAP_WORK_DIR) -o $@

$(CMAP_RES_O): $(CMAP_RES_C) include/wyn_resources.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(CMAP_OBJ): $(CMAP_WORK_DIR)/charmap.c $(CMAP_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(CMAP_WORK_DIR) -I$(EXTRACTED_DIR)/win31/core/inc -c $(CMAP_WORK_DIR)/charmap.c -o $@

$(CMAP_BIN): $(CMAP_OBJ) $(CMAP_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

charmap: $(CMAP_BIN)

# --- Win3.1 System Configuration Editor (original source from build/extracted/) ---
SYSEDIT_SRC_DIR  := $(EXTRACTED_DIR)/win31/apps/sysedit
SYSEDIT_WORK_DIR := $(WORK_DIR)/sysedit
SYSEDIT_SRCS     := sysedit.c find.c mpfile.c mpinit.c mpopen.c mpprint.c
SYSEDIT_OBJS     := $(patsubst %.c,$(OBJ_DIR)/sysedit_%.o,$(SYSEDIT_SRCS))
SYSEDIT_STUB_O   := $(OBJ_DIR)/sysedit_posix_stub.o
SYSEDIT_LSTR_O   := $(OBJ_DIR)/sysedit_lstrfns.o
SYSEDIT_RES_C    := $(GEN_DIR)/sysedit_res.c
SYSEDIT_RES_O    := $(OBJ_DIR)/sysedit_res.o
SYSEDIT_BIN      := $(BIN_DIR)/sysedit

$(SYSEDIT_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/sysedit/*.patch)
	@rm -rf $(SYSEDIT_WORK_DIR)
	@mkdir -p $(SYSEDIT_WORK_DIR)
	@cp -r $(SYSEDIT_SRC_DIR)/* $(SYSEDIT_WORK_DIR)/
	@$(PYTHON) -c "from pathlib import Path; [p.write_bytes(d.replace(b'\x1a', b'')) for p in Path('$(SYSEDIT_WORK_DIR)').rglob('*') if p.is_file() and p.suffix.lower() in ('.c','.h','.rc','.dlg','.rcv','.inc') and b'\x1a' in (d := p.read_bytes())]"
	@for p in patches/sysedit/*.patch; do \
		if [ -f "$$p" ] && [ -s "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(SYSEDIT_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(SYSEDIT_RES_C): $(SYSEDIT_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(SYSEDIT_WORK_DIR)/messages/usa/sysedit.rc \
		-I include -I $(SYSEDIT_WORK_DIR) -I $(EXTRACTED_DIR)/win31/apps/common \
		-I $(EXTRACTED_DIR)/win31/core/inc -A $(SYSEDIT_WORK_DIR) -o $@

$(SYSEDIT_RES_O): $(SYSEDIT_RES_C) include/wyn_resources.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(OBJ_DIR)/sysedit_%.o: $(SYSEDIT_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(SYSEDIT_WORK_DIR) -I$(EXTRACTED_DIR)/win31/apps/common -I$(EXTRACTED_DIR)/win31/core/inc -c $(SYSEDIT_WORK_DIR)/$*.c -o $@

$(SYSEDIT_LSTR_O): $(EXTRACTED_DIR)/win31/apps/common/lstrfns.c include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(EXTRACTED_DIR)/win31/apps/common -I$(EXTRACTED_DIR)/win31/core/inc -c $< -o $@

$(SYSEDIT_STUB_O): stubs/sysedit_posix.c include/windows.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -Wall -Wextra -O2 -Iinclude -c $< -o $@

$(SYSEDIT_BIN): $(SYSEDIT_OBJS) $(SYSEDIT_LSTR_O) $(SYSEDIT_STUB_O) $(SYSEDIT_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

sysedit: $(SYSEDIT_BIN)

# --- Win3.1 Calendar (original source + apps/common date routines from build/extracted/) ---
CAL_SRC_DIR    := $(EXTRACTED_DIR)/win31/apps/calendar
CAL_COMMON_SRC := $(EXTRACTED_DIR)/win31/apps/common
CAL_WORK_DIR   := $(WORK_DIR)/apps/calendar
CAL_COMMON_DIR := $(WORK_DIR)/apps/common
CAL_SRCS       := cal2.c calalarm.c cal.c calcmd2.c calcmd.c calcolor.c caldata2.c caldata.c \
                  calday2.c calday.c calfile2.c calfile.c calinit.c calmain.c calmark.c \
                  calmon2.c calmonth.c calprint.c calrem.c calspecl.c caltdd.c caltqr.c cdlgopen.c
CAL_OBJS       := $(patsubst %.c,$(OBJ_DIR)/cal_%.o,$(CAL_SRCS))
CAL_COMMON_C   := datein.c dateinit.c datelini.c dateout.c dateoutl.c lstrfns.c resizwin.c
CAL_COMMON_O   := $(patsubst %.c,$(OBJ_DIR)/cal_cmn_%.o,$(CAL_COMMON_C))
CAL_STUB_O     := $(OBJ_DIR)/cal_posix_stub.o
CAL_RES_C      := $(GEN_DIR)/calendar_res.c
CAL_RES_O      := $(OBJ_DIR)/cal_res.o
CAL_BIN        := $(BIN_DIR)/calendar

$(CAL_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/calendar/*.patch)
	@rm -rf $(CAL_WORK_DIR) $(CAL_COMMON_DIR)
	@mkdir -p $(CAL_WORK_DIR) $(CAL_COMMON_DIR)
	@cp -r $(CAL_SRC_DIR)/* $(CAL_WORK_DIR)/
	@cp -r $(CAL_COMMON_SRC)/* $(CAL_COMMON_DIR)/
	@$(PYTHON) -c "from pathlib import Path; [p.write_bytes(d.replace(b'\x1a', b'')) for p in Path('$(WORK_DIR)/apps').rglob('*') if p.is_file() and p.suffix.lower() in ('.c','.h','.rc','.dlg','.rcv','.inc') and b'\x1a' in (d := p.read_bytes())]"
	@for p in patches/calendar/*.patch; do \
		if [ -f "$$p" ] && [ -s "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(CAL_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(CAL_RES_C): $(CAL_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(CAL_WORK_DIR)/messages/usa/calendar.rc \
		-I include -I $(CAL_WORK_DIR) -I $(CAL_COMMON_DIR) \
		-I $(EXTRACTED_DIR)/win31/sdk/commdlg -I $(EXTRACTED_DIR)/win31/core/inc \
		-A $(CAL_WORK_DIR) -o $@

$(CAL_RES_O): $(CAL_RES_C) include/wyn_resources.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(OBJ_DIR)/cal_cmn_%.o: $(CAL_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(CAL_COMMON_DIR) -I$(EXTRACTED_DIR)/win31/core/inc -c $(CAL_COMMON_DIR)/$*.c -o $@

$(OBJ_DIR)/cal_%.o: $(CAL_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(CAL_WORK_DIR) -I$(CAL_COMMON_DIR) \
		-I$(EXTRACTED_DIR)/win31/sdk/commdlg -I$(EXTRACTED_DIR)/win31/core/inc \
		-c $(CAL_WORK_DIR)/$*.c -o $@

$(CAL_STUB_O): stubs/calendar_posix.c include/windows.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -Wall -Wextra -O2 -Iinclude -c $< -o $@

$(CAL_BIN): $(CAL_OBJS) $(CAL_COMMON_O) $(CAL_STUB_O) $(CAL_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

calendar: $(CAL_BIN)

# --- Win3.1 Cardfile (original source + minimal OLE 1.0 header/stubs) ---
CARD_SRC_DIR  := $(EXTRACTED_DIR)/win31/apps/cardfile
CARD_WORK_DIR := $(WORK_DIR)/apps/cardfile
CARD_SRCS     := card.c dial.c dragdrop.c file.c find.c fixmenu.c indb.c index.c \
                 init.c input.c insert.c main.c object.c page.c picture.c print.c \
                 read.c register.c special.c write.c
CARD_OBJS     := $(patsubst %.c,$(OBJ_DIR)/card_%.o,$(CARD_SRCS))
CARD_STUB_O   := $(OBJ_DIR)/card_posix_stub.o
CARD_RES_C    := $(GEN_DIR)/cardfile_res.c
CARD_RES_O    := $(OBJ_DIR)/card_res.o
CARD_BIN      := $(BIN_DIR)/cardfile

$(CARD_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/cardfile/*.patch)
	@rm -rf $(CARD_WORK_DIR)
	@mkdir -p $(CARD_WORK_DIR)
	@cp -r $(CARD_SRC_DIR)/* $(CARD_WORK_DIR)/
	@$(PYTHON) -c "from pathlib import Path; [p.write_bytes(d.replace(b'\x1a', b'')) for p in Path('$(CARD_WORK_DIR)').rglob('*') if p.is_file() and p.suffix.lower() in ('.c','.h','.rc','.dlg','.rcv','.inc') and b'\x1a' in (d := p.read_bytes())]"
	@for p in patches/cardfile/*.patch; do \
		if [ -f "$$p" ] && [ -s "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(CARD_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(CARD_RES_C): $(CARD_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/ole.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(CARD_WORK_DIR)/messages/usa/cardfile.rc \
		-I include -I $(CARD_WORK_DIR) -I $(EXTRACTED_DIR)/win31/sdk/commdlg \
		-I $(EXTRACTED_DIR)/win31/core/inc -A $(CARD_WORK_DIR) -o $@

$(CARD_RES_O): $(CARD_RES_C) include/wyn_resources.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(OBJ_DIR)/card_%.o: $(CARD_WORK_DIR)/.patched include/windows.h include/ole.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(CARD_WORK_DIR) -I$(EXTRACTED_DIR)/win31/sdk/commdlg \
		-I$(EXTRACTED_DIR)/win31/core/inc -c $(CARD_WORK_DIR)/$*.c -o $@

$(CARD_STUB_O): stubs/cardfile_posix.c include/windows.h include/ole.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -Wall -Wextra -O2 -Iinclude -c $< -o $@

$(CARD_BIN): $(CARD_OBJS) $(CARD_STUB_O) $(CARD_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

cardfile: $(CARD_BIN)

# --- Win3.1 Print Manager (original source from build/extracted/) ---
PMAN_SRC_DIR  := $(EXTRACTED_DIR)/win31/core/shell/printman
PMAN_WORK_DIR := $(WORK_DIR)/printman
PMAN_SRCS     := jcb.c spblock.c spinit.c spnet.c spooladm.c spooler.c spoolusr.c spport.c spqp.c spwproc.c
PMAN_OBJS     := $(patsubst %.c,$(OBJ_DIR)/pman_%.o,$(PMAN_SRCS))
PMAN_STUB_O   := $(OBJ_DIR)/pman_posix_stub.o
PMAN_RES_C    := $(GEN_DIR)/printman_res.c
PMAN_RES_O    := $(OBJ_DIR)/pman_res.o
PMAN_BIN      := $(BIN_DIR)/printman

$(PMAN_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/printman/*.patch)
	@rm -rf $(PMAN_WORK_DIR)
	@mkdir -p $(PMAN_WORK_DIR)
	@cp -r $(PMAN_SRC_DIR)/* $(PMAN_WORK_DIR)/
	@$(PYTHON) -c "from pathlib import Path; [p.write_bytes(d.replace(b'\x1a', b'')) for p in Path('$(PMAN_WORK_DIR)').rglob('*') if p.is_file() and p.suffix.lower() in ('.c','.h','.rc','.dlg','.rcv','.inc') and b'\x1a' in (d := p.read_bytes())]"
	@for p in patches/printman/*.patch; do \
		if [ -f "$$p" ] && [ -s "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(PMAN_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(PMAN_RES_C): $(PMAN_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(PMAN_WORK_DIR)/messages/usa/spooler.rc \
		-I include -I $(PMAN_WORK_DIR) -I $(EXTRACTED_DIR)/win31/core/inc -A $(PMAN_WORK_DIR) -o $@

$(PMAN_RES_O): $(PMAN_RES_C) include/wyn_resources.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(OBJ_DIR)/pman_%.o: $(PMAN_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(PMAN_WORK_DIR) -I$(EXTRACTED_DIR)/win31/core/inc -c $(PMAN_WORK_DIR)/$*.c -o $@

$(PMAN_STUB_O): stubs/printman_posix.c include/windows.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -Wall -Wextra -O2 -Iinclude -c $< -o $@

$(PMAN_BIN): $(PMAN_OBJS) $(PMAN_STUB_O) $(PMAN_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

printman: $(PMAN_BIN)

# --- Win3.1 Paintbrush (original 90 C sources from build/extracted/) ---
PBR_SRC_DIR  := $(EXTRACTED_DIR)/win31/apps/pbrush
PBR_WORK_DIR := $(WORK_DIR)/apps/pbrush
PBR_SRCS     := $(filter-out scoolvm.c curve.c curvedp.c polydp.c palwnd.c,$(notdir $(wildcard $(PBR_SRC_DIR)/*.c)))
PBR_OBJS     := $(patsubst %.c,$(OBJ_DIR)/pbr_%.o,$(PBR_SRCS))
PBR_STUB_O   := $(OBJ_DIR)/pbr_posix_stub.o
PBR_RES_C    := $(GEN_DIR)/pbrush_res.c
PBR_RES_O    := $(OBJ_DIR)/pbr_res.o
PBR_BIN      := $(BIN_DIR)/pbrush

$(PBR_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/pbrush/*.patch)
	@rm -rf $(PBR_WORK_DIR)
	@mkdir -p $(PBR_WORK_DIR)
	@cp -r $(PBR_SRC_DIR)/* $(PBR_WORK_DIR)/
	@$(PYTHON) -c "from pathlib import Path; [p.write_bytes(d.replace(b'\x1a', b'')) for p in Path('$(PBR_WORK_DIR)').rglob('*') if p.is_file() and p.suffix.lower() in ('.c','.h','.rc','.dlg','.rcv','.inc') and b'\x1a' in (d := p.read_bytes())]"
	@for p in patches/pbrush/*.patch; do \
		if [ -f "$$p" ] && [ -s "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(PBR_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(PBR_RES_C): $(PBR_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(PBR_WORK_DIR)/messages/usa/pbrush.rc \
		-I include -I $(PBR_WORK_DIR) -I $(EXTRACTED_DIR)/win31/sdk/commdlg \
		-I $(EXTRACTED_DIR)/win31/core/inc -A $(PBR_WORK_DIR) -o $@

$(PBR_RES_O): $(PBR_RES_C) include/wyn_resources.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(OBJ_DIR)/pbr_%.o: $(PBR_WORK_DIR)/.patched include/windows.h include/ole.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(PBR_WORK_DIR) -I$(EXTRACTED_DIR)/win31/sdk/commdlg \
		-I$(EXTRACTED_DIR)/win31/core/inc -c $(PBR_WORK_DIR)/$*.c -o $@

$(PBR_STUB_O): stubs/pbrush_posix.c include/windows.h include/ole.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -Wall -Wextra -O2 -Iinclude -c $< -o $@

$(PBR_BIN): $(PBR_OBJS) $(PBR_STUB_O) $(PBR_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

pbrush: $(PBR_BIN)

# --- Win3.1 Terminal (original 36 C sources from build/extracted/) ---
TERM_SRC_DIR  := $(EXTRACTED_DIR)/win31/apps/terminal
TERM_WORK_DIR := $(WORK_DIR)/apps/terminal
TERM_SRCS     := $(notdir $(wildcard $(TERM_SRC_DIR)/*.c))
TERM_OBJS     := $(patsubst %.c,$(OBJ_DIR)/term_%.o,$(TERM_SRCS))
TERM_STUB_O   := $(OBJ_DIR)/term_posix_stub.o
TERM_RES_C    := $(GEN_DIR)/terminal_res.c
TERM_RES_O    := $(OBJ_DIR)/term_res.o
TERM_BIN      := $(BIN_DIR)/terminal

$(TERM_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/terminal/*.patch)
	@rm -rf $(TERM_WORK_DIR)
	@mkdir -p $(TERM_WORK_DIR)
	@cp -r $(TERM_SRC_DIR)/* $(TERM_WORK_DIR)/
	@$(PYTHON) -c "from pathlib import Path; [p.write_bytes(d.replace(b'\x1a', b'')) for p in Path('$(TERM_WORK_DIR)').rglob('*') if p.is_file() and p.suffix.lower() in ('.c','.h','.rc','.dlg','.rcv','.inc') and b'\x1a' in (d := p.read_bytes())]"
	@for p in patches/terminal/*.patch; do \
		if [ -f "$$p" ] && [ -s "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(TERM_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(TERM_RES_C): $(TERM_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(TERM_WORK_DIR)/messages/usa/dynacomm.rc \
		-I include -I $(TERM_WORK_DIR) -I $(TERM_WORK_DIR)/messages/usa \
		-I $(EXTRACTED_DIR)/win31/sdk/commdlg -I $(EXTRACTED_DIR)/win31/core/inc -A $(TERM_WORK_DIR) -o $@

$(TERM_RES_O): $(TERM_RES_C) include/wyn_resources.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(OBJ_DIR)/term_%.o: $(TERM_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -I$(TERM_WORK_DIR) -I$(TERM_WORK_DIR)/messages/usa -I$(EXTRACTED_DIR)/win31/sdk/commdlg -I$(EXTRACTED_DIR)/win31/core/inc -c $(TERM_WORK_DIR)/$*.c -o $@

$(TERM_STUB_O): stubs/terminal_posix.c include/windows.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -Wall -Wextra -O2 -Iinclude -c $< -o $@

$(TERM_BIN): $(TERM_OBJS) $(TERM_STUB_O) $(TERM_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

terminal: $(TERM_BIN)

# --- Win3.1 Write (original C sources from build/extracted/) ---
WRT_SRC_DIR  := $(EXTRACTED_DIR)/win31/apps/write
WRT_WORK_DIR := $(WORK_DIR)/apps/write
WRT_SRCS     := $(filter-out disp.c form1.c select2.c debug.c aaa.c chlook.c diaprint.c,$(notdir $(wildcard $(WRT_SRC_DIR)/*.c)))
WRT_OBJS     := $(patsubst %.c,$(OBJ_DIR)/wrt_%.o,$(WRT_SRCS))
WRT_STUB_O   := $(OBJ_DIR)/wrt_posix_stub.o
WRT_RES_C    := $(GEN_DIR)/write_res.c
WRT_RES_O    := $(OBJ_DIR)/wrt_res.o
WRT_BIN      := $(BIN_DIR)/write

$(WRT_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/write/*.patch)
	@rm -rf $(WRT_WORK_DIR)
	@mkdir -p $(WRT_WORK_DIR)
	@cp -r $(WRT_SRC_DIR)/* $(WRT_WORK_DIR)/
	@$(PYTHON) -c "from pathlib import Path; [p.write_bytes(d.replace(b'\x1a', b'')) for p in Path('$(WRT_WORK_DIR)').rglob('*') if p.is_file() and p.suffix.lower() in ('.c','.h','.rc','.dlg','.rcv','.inc') and b'\x1a' in (d := p.read_bytes())]"
	@for p in patches/write/*.patch; do \
		if [ -f "$$p" ] && [ -s "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(WRT_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(WRT_RES_C): $(WRT_WORK_DIR)/.patched tools/win16rc.py include/windows.h include/ole.h include/wyn_resources.h
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(WRT_WORK_DIR)/messages/usa/write.rc \
		-I include -I $(WRT_WORK_DIR) -I $(WRT_WORK_DIR)/messages/usa \
		-I $(EXTRACTED_DIR)/win31/sdk/commdlg -I $(EXTRACTED_DIR)/win31/core/inc -A $(WRT_WORK_DIR) -o $@

$(WRT_RES_O): $(WRT_RES_C) include/wyn_resources.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(OBJ_DIR)/wrt_%.o: $(WRT_WORK_DIR)/.patched include/windows.h include/ole.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) -funsigned-char -DWINVER=0x030A -I$(WRT_WORK_DIR) -I$(WRT_WORK_DIR)/messages/usa \
		-I$(EXTRACTED_DIR)/win31/sdk/commdlg -I$(EXTRACTED_DIR)/win31/core/inc -c $(WRT_WORK_DIR)/$*.c -o $@

$(WRT_STUB_O): stubs/write_posix.c include/windows.h include/ole.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -Wall -Wextra -O2 -Iinclude -c $< -o $@

$(WRT_BIN): $(WRT_OBJS) $(WRT_STUB_O) $(WRT_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

write: $(WRT_BIN)

# --- Win3.1 Media Player (original sonic/mplayer sources from build/extracted/) ---
MPLAYER_SRC_DIR  := $(EXTRACTED_DIR)/sonic/mplayer
MPLAYER_WORK_DIR := $(WORK_DIR)/mplayer
MPLAYER_SRCS     := app.c errorbox.c init.c mci.c mplayer.c open.c sbutton.c sscroll.c sscrollt.c trackmap.c
MPLAYER_OBJS     := $(patsubst %.c,$(OBJ_DIR)/mplayer_%.o,$(MPLAYER_SRCS))
MPLAYER_STUB_O   := $(OBJ_DIR)/mplayer_posix_stub.o
MPLAYER_RES_C    := $(GEN_DIR)/mplayer_res.c
MPLAYER_RES_O    := $(OBJ_DIR)/mplayer_res.o
MPLAYER_BIN      := $(BIN_DIR)/mplayer

$(MPLAYER_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/mplayer/*.patch)
	@rm -rf $(MPLAYER_WORK_DIR)
	@mkdir -p $(MPLAYER_WORK_DIR)
	@cp -r $(MPLAYER_SRC_DIR)/* $(MPLAYER_WORK_DIR)/
	@for p in patches/mplayer/*.patch; do \
		if [ -f "$$p" ] && [ -s "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(MPLAYER_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(MPLAYER_RES_C): $(MPLAYER_WORK_DIR)/.patched tools/win16rc.py
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(MPLAYER_WORK_DIR)/messages/usa/mplayer.rc \
		-I include -I $(MPLAYER_WORK_DIR) -I $(EXTRACTED_DIR)/sonic/inc \
		-I $(EXTRACTED_DIR)/win31/core/inc -I $(EXTRACTED_DIR)/win31/sdk/commdlg \
		-A $(MPLAYER_WORK_DIR) -o $@

$(MPLAYER_RES_O): $(MPLAYER_RES_C)
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(MPLAYER_OBJS): $(OBJ_DIR)/mplayer_%.o: $(MPLAYER_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) \
		-DHHOOK=HANDLE -DHFILE_ERROR='((HFILE)-1)' \
		-DOBM_RGARROW=32751 -DOBM_LFARROW=32750 -DOBM_RGARROWD=32741 -DOBM_LFARROWD=32740 \
		-DSM_CXHTHUMB=10 -DESB_ENABLE_BOTH=0x0000 -DESB_DISABLE_BOTH=0x0003 \
		-DDLG_NONE=0 -DDLGC_DEFPUSHBUTTON=0x0010 -DDLGC_UNDEFPUSHBUTTON=0x0020 -DDLGC_BUTTON=0x2000 \
		-DSBS_TOPALIGN=0x0002L -DSBS_LEFTALIGN=0x0002L -DSBS_BOTTOMALIGN=0x0004L \
		-I$(MPLAYER_WORK_DIR) -I$(EXTRACTED_DIR)/sonic/inc \
		-I$(EXTRACTED_DIR)/win31/core/inc -I$(EXTRACTED_DIR)/win31/sdk/commdlg \
		-c $(MPLAYER_WORK_DIR)/$*.c -o $@

$(MPLAYER_STUB_O): stubs/mplayer_posix.c include/windows.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -Wall -Wextra -O2 -Iinclude -c $< -o $@

$(MPLAYER_BIN): $(MPLAYER_OBJS) $(MPLAYER_STUB_O) $(MPLAYER_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

mplayer: $(MPLAYER_BIN)

# --- Win3.1 Sound Recorder (original sonic/soundrec sources from build/extracted/) ---
SOUNDREC_SRC_DIR  := $(EXTRACTED_DIR)/sonic/soundrec
SOUNDREC_WORK_DIR := $(WORK_DIR)/soundrec
SOUNDREC_SRCS     := edit.c errorbox.c file.c init.c nftext.c sbutton.c server.c sframe.c soundrec.c wave.c wavedisp.c
SOUNDREC_OBJS     := $(patsubst %.c,$(OBJ_DIR)/soundrec_%.o,$(SOUNDREC_SRCS))
SOUNDREC_STUB_O   := $(OBJ_DIR)/soundrec_posix_stub.o
SOUNDREC_RES_C    := $(GEN_DIR)/soundrec_res.c
SOUNDREC_RES_O    := $(OBJ_DIR)/soundrec_res.o
SOUNDREC_BIN      := $(BIN_DIR)/soundrec

$(SOUNDREC_WORK_DIR)/.patched: $(EXTRACTED_DIR)/manifest_report.json $(wildcard patches/soundrec/*.patch)
	@rm -rf $(SOUNDREC_WORK_DIR)
	@mkdir -p $(SOUNDREC_WORK_DIR)
	@cp -r $(SOUNDREC_SRC_DIR)/* $(SOUNDREC_WORK_DIR)/
	@for p in patches/soundrec/*.patch; do \
		if [ -f "$$p" ] && [ -s "$$p" ]; then \
			echo "[patch] $$p"; \
			patch -s -p0 -d $(SOUNDREC_WORK_DIR) < "$$p"; \
		fi; \
	done
	@touch $@

$(SOUNDREC_RES_C): $(SOUNDREC_WORK_DIR)/.patched tools/win16rc.py
	@mkdir -p $(GEN_DIR)
	$(PYTHON) tools/win16rc.py $(SOUNDREC_WORK_DIR)/messages/usa/soundrec.rc \
		-I include -I $(SOUNDREC_WORK_DIR) -I $(EXTRACTED_DIR)/sonic/inc \
		-I $(EXTRACTED_DIR)/win31/core/inc -I $(EXTRACTED_DIR)/win31/sdk/commdlg \
		-A $(SOUNDREC_WORK_DIR) -o $@

$(SOUNDREC_RES_O): $(SOUNDREC_RES_C)
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -O2 -Iinclude -c $< -o $@

$(SOUNDREC_OBJS): $(OBJ_DIR)/soundrec_%.o: $(SOUNDREC_WORK_DIR)/.patched include/windows.h include/wyn_compat.h
	@mkdir -p $(OBJ_DIR)
	$(CC) $(WIN16_CFLAGS) \
		-DHFILE_ERROR='((HFILE)-1)' -DHWND_BROADCAST='((HWND)0xFFFF)' \
		-DDLGC_DEFPUSHBUTTON=0x0010 -DDLGC_UNDEFPUSHBUTTON=0x0020 -DDLGC_BUTTON=0x2000 \
		-I$(SOUNDREC_WORK_DIR) -I$(EXTRACTED_DIR)/sonic/inc \
		-I$(EXTRACTED_DIR)/win31/core/inc -I$(EXTRACTED_DIR)/win31/sdk/commdlg \
		-c $(SOUNDREC_WORK_DIR)/$*.c -o $@

$(SOUNDREC_STUB_O): stubs/soundrec_posix.c include/windows.h include/ole.h
	@mkdir -p $(OBJ_DIR)
	$(CC) -std=gnu99 -Wall -Wextra -O2 -Iinclude -c $< -o $@

$(SOUNDREC_BIN): $(SOUNDREC_OBJS) $(SOUNDREC_STUB_O) $(SOUNDREC_RES_O) $(LIBWYN_A)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(PKG_LIBS)

soundrec: $(SOUNDREC_BIN)

# --- Wynland Wayland Compositor (wlroots-0.20 + Win3.1 SSD + XWayland) ---
COMP_PKGS   := wlroots-0.20 wayland-server xkbcommon cairo pixman-1 libdrm
COMP_CFLAGS := -std=gnu99 -Wall -Wextra -O2 -DWLR_USE_UNSTABLE -Isrc/compositor $(shell pkg-config --cflags $(COMP_PKGS))
COMP_LIBS   := $(shell pkg-config --libs $(COMP_PKGS))
XDG_XML     := $(shell pkg-config --variable=pkgdatadir wayland-protocols)/stable/xdg-shell/xdg-shell.xml
XDG_HDR     := $(GEN_DIR)/xdg-shell-protocol.h
COMP_BIN    := $(BIN_DIR)/wynland
COMP_OBJS   := $(OBJ_DIR)/comp_wyn_deco.o $(OBJ_DIR)/comp_wyn_ipc.o $(OBJ_DIR)/comp_wyn_main.o

$(XDG_HDR):
	@mkdir -p $(GEN_DIR)
	wayland-scanner server-header $(XDG_XML) $@

$(OBJ_DIR)/comp_%.o: src/compositor/%.c src/compositor/wyn_compositor.h $(XDG_HDR)
	@mkdir -p $(OBJ_DIR)
	$(CC) $(COMP_CFLAGS) -I$(GEN_DIR) -c $< -o $@

$(COMP_BIN): $(COMP_OBJS)
	@mkdir -p $(BIN_DIR)
	$(CC) -O2 $^ -o $@ $(COMP_LIBS)

compositor: $(COMP_BIN)

PREFIX ?= /usr/local

install-session: all
	install -d $(DESTDIR)$(PREFIX)/bin $(DESTDIR)/usr/share/wayland-sessions
	install -m 755 $(BIN_DIR)/* $(DESTDIR)$(PREFIX)/bin/
	install -m 755 scripts/wynland-session $(DESTDIR)$(PREFIX)/bin/wynland-session
	install -m 644 packaging/wynland.desktop $(DESTDIR)/usr/share/wayland-sessions/wynland.desktop

clean:
	rm -rf $(BUILD_DIR)
