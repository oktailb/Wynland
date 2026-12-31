# Wynland

**A Bring-Your-Own-Source (BYOS) native Linux Wayland compositor and desktop environment built by actually recompiling original 1992 Windows 3.1 C sources and assets.**

![Wynland desktop running Program Manager, Paintbrush, and Write inside the native Wayland compositor with Win3.1 server-side decorations](docs/screenshots/desktop-showcase.png)

> [!IMPORTANT]
> **BYOS Notice — No Microsoft source code or assets are hosted in this repository.**
> Wynland contains only original build scripts, compatibility headers, resource tooling, minimal patches/stubs, a native Win16-to-Linux runtime (`libwyn31`), and a Wayland compositor (`wlroots-0.20`). You must legally supply your own Windows 3.1 source media under `payload/`. This repository cannot build a working desktop without it.
> Both `/payload/` and `/build/` are strictly gitignored, and files inside `payload/` are never modified.

---

## What Is This?

Instead of writing a clone or skin inspired by Windows 3.1, Wynland takes the **real Windows 3.1 source tree and original resources** (`.c`, `.h`, `.rc`, `.dlg`, `.ico`, `.bmp`, `.wav`, `.cur`) and **recompiles them natively to x86_64 Linux binaries**:

- **No emulator, no Wine, no UI rewrites.** Every application runs the original Microsoft C source code compiled with `gcc` (`-std=gnu89 -fcommon`) and linked against a native compatibility library (`libwyn31.a`).
- **Real native Wayland desktop.** A custom `wlroots-0.20` compositor renders authentic Windows 3.1 server-side decorations (beveled borders, navy title bar, system/min/max buttons), supports tiled/centered `.bmp` wallpapers from `win.ini`, runs XWayland for legacy Linux apps, and integrates with Program Manager and Task List over a Unix domain socket IPC protocol.
- **Linux apps live alongside Win3.1 apps.** `scripts/gen_progman_groups.py` scans `/usr/share/applications` and `~/.local/share/applications` to populate classic minimized Program Manager groups (`Internet`, `Office`, `Graphics`, `Multimedia`, `Development`, `Games (Linux)`, `System`, `Utilities`, `Other`) right next to `Main`, `Accessories`, `Games`, and `Screen Savers`.
- **Real common dialogs & audio.** Microsoft's original `sdk/commdlg` (`Open`/`Save`, `Print`/`Print Setup`, `Find`, `Replace`, `Font`, `Color`) is compiled into a DLL-scoped object inside `libwyn31.a`, including floating non-modal `Find`/`Replace` windows, and `mmsystem` audio (`sndPlaySound`, `MessageBeep`, MCI `waveaudio`, `mmio*`, `waveOut*`/`waveIn*`) is backed by SDL3.
- **Linux desktop integration.** File Manager (`winfile`) exposes real Linux mounts from `/proc/mounts` (with label and removable/CD-ROM detection), Print Manager (`printman`) talks to CUPS (`lpstat`/`lp`/`cancel`), Control Panel persists colors/patterns/screen savers/keyboard settings in `win.ini` with live compositor updates, and `wynland` automatically launches the configured `SCRNSAVE.EXE` on idle.

---

## How It Works

```mermaid
flowchart LR
    A["payload/ (User Media)\n.iso / .bin+.cue / dir"] --> B["scripts/extract_payload.py\n(payload_manifest.json)"]
    B --> C["build/extracted/\n(lowercase paths, CRLF->LF)"]
    C --> D["Makefile + patches/<app>/*.patch\n+ build/work/<app>/"]
    C --> E["tools/win16rc.py\n(.rc/.dlg/.ico/.bmp -> C tables)"]
    D --> F["Native x86_64 compilation\n(-std=gnu89 + include/wyn_compat.h)"]
    E --> F
    G["src/libwyn31/ + commdlg\n(Kernel/GDI/User/Shell/Audio/SDL3)"] --> F
    F --> H["build/bin/*\n(25 native Win3.1 apps & savers)"]
    I["src/compositor/\n(wlroots-0.20 + Win3.1 SSD + IPC)"] --> J["build/bin/wynland"]
    H <-->|"Unix IPC socket\n(WYNLAND_SOCK)"| J
    K["Native Linux Wayland / X11 Apps"] --> J
```

### Pipeline Stages

1. **Selective extraction** ([scripts/extract_payload.py](scripts/extract_payload.py), [payload_manifest.json](payload_manifest.json))
   - Accepts `.iso` (via `xorriso`, `7z`, or `bsdtar`), `.bin`/`.cue` (via `bchunk`), or an already-extracted directory containing `win31/`.
   - Skips obsolete binaries, DOS/16-bit drivers, ROM/debug trees, and source-control clutter.
   - Copies selected files into `build/extracted/` with **lowercased relative paths** (fixing DOS case-insensitive `#include`s on Linux), normalizes CRLF → LF on text files, and writes `manifest_report.json` with hashes so re-runs are skipped unless inputs change.
2. **Resource compiler** ([tools/win16rc.py](tools/win16rc.py))
   - Parses original Win16 `.rc` and `.dlg` files (strings, menus, accelerators, dialogs, raw resources, icons, bitmaps, cursors) into static C tables (`build/gen/<app>_res.c`).
   - Supports per-module `HINSTANCE` registration (`--hinstance`, `--prefix`) so libraries like `SND.CPL` and `commdlg` keep isolated resource tables.
3. **Minimal compat layer & patches** ([include/](include/), [patches/](patches/), [stubs/](stubs/))
   - `include/wyn_compat.h` and `include/windows.h` neutralize 16-bit keywords (`FAR`, `NEAR`, `PASCAL`, `HUGE`, `_based`, etc.) and provide Win16 type definitions on LP64 Linux.
   - `patches/<app>/*.patch` holds only minimal diffs needed for 64-bit pointer safety (`LPARAM`/`LRESULT` instead of truncated 32-bit `LONG`), removing 16-bit segment math, and direct POSIX/Win31 integration.
   - `stubs/<app>_*.c` provides minimal POSIX replacements for small `.asm` routines and legacy DOS/Net/Printer calls.
4. **Native Win3.1 runtime (`libwyn31.a`)** ([src/libwyn31/](src/libwyn31/))
   - `wyn_handles.c` / `wyn_kernel.c` — handle table, 32-bit-addressable `GMEM_FIXED`/`LMEM_FIXED` arena (preserving Win16 pointer-in-`HANDLE` assumptions), INI & unified `reg.ini` Registry persistence under `~/.config/wynland/`, DOS DTA directory enumeration (`wyn_dos_find_first`/`next`), `GetFreeSpace`, `OpenFile` / `wsprintf` / `wvsprintf`, per-module resources.
   - `wyn_gdi.c` — Cairo + FreeType2 rendering (pens, hatch brushes, `cairo_region_t` clipping & polygon regions, brush org, mapping transforms, ROP2, `StretchDIBits`/DIBs, bitmap bits/dimensions, palettes, `ENUMLOGFONT` enumeration, fonts).
   - `wyn_user.c` — windows, MDI frames & child scrollbars/resizing, menus & popup menus (`CreatePopupMenu`/`TrackPopupMenu`/`WM_INITMENUPOPUP`), accelerators, caret overlay, built-in controls (`button`, `edit`, `static`, `listbox` with hscroll/multicolumn/tabstops/`LBS_SORT`/`WM_COMPAREITEM`/keyboard nav, `combobox` with real dropdown popups & `CBS_SIMPLE`, `scrollbar`), modal & floating **non-modal dialogs**, `RegisterWindowMessage` deduplication, window properties (`SetProp`/`GetProp`/`RemoveProp`), unified local atoms, `EnumWindows`, `GetKeyboardState`/`GetKeyNameText`/`FlashWindow`, `ShowScrollBar`, drag-and-drop/clipboard.
   - `wyn_shell.c` — `ShellExecute` with DOS-to-POSIX path resolution, seeded Win3.1 `[extensions]` associations (e.g., `.txt` → `notepad`), Linux executable & `.desktop` launching, `/proc/mounts` drive enumeration & labels, `GetNumTasks` & `ExitWindows` session shutdown via IPC, `ShellAbout`, `GrayString`.
   - `wyn_comm.c` — POSIX `termios` serial port implementation for Win16 Comm APIs.
   - `wyn_audio.c` — SDL3 audio backend implementing original `mmsystem.h` APIs: `sndPlaySound`, `MessageBeep`, MCI `waveaudio`, `mmio*`, `waveOut*`, `waveIn*`.
   - `wyn_commdlg_init.c` + compiled `win31/sdk/commdlg` (`data.c`, `dlgs.c`, `find.c`, `font.c`, `color.c`, `color2.c`, `parse.c`, `filedlg.c`, `fileopen.c`, `prnsetup.c`) — merged with `ld -r` and localized with `objcopy --keep-global-symbol` so internal Win3.1 symbols (`WantArrows`, `InitColor`, `szNull`, `LoadBitmaps`, `HourGlass`, etc.) behave like an isolated `COMMDLG.DLL` and never collide with apps.
   - `backend_sdl3.c` — SDL3 video/input/clipboard backend supporting the main window, modal dialog windows, and up to 8 floating non-modal dialog windows (`SDL_SetWindowParent` + `SDL_SetWindowModal(..., false)`).
5. **Wayland compositor (`wynland`)** ([src/compositor/](src/compositor/))
   - Built on `wlroots-0.20`, `wayland-server`, `xkbcommon`, `cairo`, `pixman-1`, and `libdrm`.
   - Enforces authentic Windows 3.1 server-side decorations (`wyn_deco.c`), loads `win.ini` `[colors]` and `[Desktop]` settings (tiled/centered `.bmp` wallpaper, live Desktop Pattern, tinted backdrop), automatically launches `SCRNSAVE.EXE` on idle, provides lazy XWayland support, and exposes `WYNLAND_SOCK` (`wyn_ipc.c`) for live `COLORS`/`DESKTOP` updates, Task List window enumeration/switching/cascade/tile, `GetNumTasks()`, and clean session termination from Program Manager's `Exit Windows` dialog.

---

## Built Binaries (26 Native Targets)

| Category | Binaries (`build/bin/`) | Original Source |
| :--- | :--- | :--- |
| **Compositor** | `wynland` | `src/compositor/` (`wlroots-0.20`) |
| **Shell & System** | `progman`, `winfile`, `control` (+ `SND.CPL`), `taskman`, `printman`, `clipbrd`, `sysedit` | `win31/core/shell/*`, `win31/apps/{clipbrd,sysedit}`, `sonic/cpl/sound` |
| **Accessories** | `write`, `pbrush`, `notepad`, `calc`, `clock`, `charmap`, `calendar`, `cardfile`, `terminal` | `win31/apps/*` |
| **Multimedia** | `mplayer`, `soundrec` | `sonic/mplayer`, `sonic/soundrec` |
| **Games** | `winmine`, `sol` | `win31/apps/games/*` |
| **Screen Savers** | `ssdefault`, `ssstars`, `ssflywin`, `ssmystify`, `ssmarquee` | `win31/core/shell/scrnsave/*` |
| **Common Dialogs** *(in `libwyn31.a`)* | `GetOpenFileName`, `GetSaveFileName`, `PrintDlg`, `FindText`, `ReplaceText`, `ChooseFont`, `ChooseColor`, `CommDlgExtendedError` | `win31/sdk/commdlg/{data,dlgs,find,font,color,color2,parse,filedlg,fileopen,prnsetup}.c` |

---

## Screenshots

### Desktop & Shell

| File Manager (Linux mounts + drives) | Exit Windows Confirmation (ends session) |
| :---: | :---: |
| ![File Manager](docs/screenshots/file-manager.png) | ![Exit Windows](docs/screenshots/exit-windows.png) |

| Program Manager (Win3.1 + Linux groups) | Task List |
| :---: | :---: |
| ![Program Manager](docs/screenshots/program-manager.png) | ![Task List](docs/screenshots/task-list.png) |

| Control Panel | Control Panel (with `SND.CPL` Sound applet) |
| :---: | :---: |
| ![Control Panel](docs/screenshots/control-panel.png) | ![Control Panel Sound](docs/screenshots/control-panel-sound.png) |

| Control Panel — Color Schemes (`cpcolor.c`) | Control Panel — Desktop & Screen Savers (`cpother.c`) |
| :---: | :---: |
| ![Control Panel Color](docs/screenshots/control-panel-color.png) | ![Control Panel Desktop](docs/screenshots/control-panel-desktop.png) |

| Control Panel — International (`cpintl.c`) | Control Panel — Keyboard (`cpkbd.c`) |
| :---: | :---: |
| ![Control Panel International](docs/screenshots/control-panel-international.png) | ![Control Panel Keyboard](docs/screenshots/control-panel-keyboard.png) |

| Print Manager (CUPS-backed) |
| :---: |
| ![Print Manager](docs/screenshots/print-manager.png) |

### Accessories & Multimedia

| Write | Paintbrush |
| :---: | :---: |
| ![Write](docs/screenshots/write.png) | ![Paintbrush](docs/screenshots/paintbrush.png) |

| Notepad | Calculator |
| :---: | :---: |
| ![Notepad](docs/screenshots/notepad.png) | ![Calculator](docs/screenshots/calculator.png) |

| Clock | Character Map |
| :---: | :---: |
| ![Clock](docs/screenshots/clock.png) | ![Character Map](docs/screenshots/character-map.png) |

| Calendar | Cardfile |
| :---: | :---: |
| ![Calendar](docs/screenshots/calendar.png) | ![Cardfile](docs/screenshots/cardfile.png) |

| Terminal | Media Player & Sound Recorder |
| :---: | :---: |
| ![Terminal](docs/screenshots/terminal.png) | ![Media Player](docs/screenshots/media-player.png)<br><br>![Sound Recorder](docs/screenshots/sound-recorder.png) |

### Original Common Dialogs (`win31/sdk/commdlg`)

| GetOpenFileName (`fileopen.c`) | PrintDlg (`prnsetup.c`) |
| :---: | :---: |
| ![GetOpenFileName](docs/screenshots/commdlg-open.png) | ![PrintDlg](docs/screenshots/commdlg-print.png) |

| ChooseFont (`font.c`) | ChooseColor (`color.c` / `color2.c`) |
| :---: | :---: |
| ![ChooseFont](docs/screenshots/commdlg-font.png) | ![ChooseColor](docs/screenshots/commdlg-color.png) |

| FindText — modeless (`find.c`) | ReplaceText — modeless (`find.c`) |
| :---: | :---: |
| ![FindText](docs/screenshots/commdlg-find.png) | ![ReplaceText](docs/screenshots/commdlg-replace.png) |

### Games & Screen Savers

| Minesweeper | Solitaire |
| :---: | :---: |
| ![Minesweeper](docs/screenshots/minesweeper.png) | ![Solitaire](docs/screenshots/solitaire.png) |

| Flying Windows | Mystify | Marquee |
| :---: | :---: | :---: |
| ![Flying Windows](docs/screenshots/ss-flying-windows.png) | ![Mystify](docs/screenshots/ss-mystify.png) | ![Marquee](docs/screenshots/ss-marquee.png) |

---

## Prerequisites

### Build Dependencies

- `gcc`, `make`, `binutils` (`ar`, `ld`, `objcopy`), `patch`, `pkg-config`, `python3`
- `wayland-scanner`, `wayland-protocols`
- `wlroots-0.20`
- `wayland-server`
- `xkbcommon`
- `cairo` & `cairo-ft`
- `pixman-1`
- `libdrm`
- `freetype2`
- `sdl3` *(with video and audio support)*

### Media Extraction Tools

Depending on the format of your Windows 3.1 source media in `payload/`:

- **`.iso` images**: one of `xorriso`, `7z`, or `bsdtar`
- **`.bin` / `.cue` images**: `bchunk` *(plus one of the ISO tools above)*
- **Already-extracted directory**: no extra archive tools required

### Optional Runtime Tools

- `xwayland` (for X11 Linux apps launched from Program Manager / File Manager)
- `wine` (optional if you want `.exe`/`.com` handling)
- `fluidsynth` + a General MIDI `.sf2`/`.sf3` SoundFont (if you later wire MIDI playback for `canyon.mid`/`passport.mid`)

---

## Building

### 1. Provide Your Windows 3.1 Source Media

Place your media inside `payload/` (this directory is gitignored and never modified):

- A `.iso` image, **or**
- A `.bin` + `.cue` pair, **or**
- An extracted directory containing `win31/`.

### 2. Extract the Required Subset

```sh
make extract
```

Or invoke [scripts/extract_payload.py](scripts/extract_payload.py) directly for custom options:

```sh
python3 scripts/extract_payload.py --dry-run          # preview extraction without writing
python3 scripts/extract_payload.py --input path.iso   # specify a custom media path
python3 scripts/extract_payload.py --all-groups       # also extract reference_core/
python3 scripts/extract_payload.py --force            # re-extract ignoring cached report
```

### 3. Compile All 26 Native Targets

```sh
make -j$(nproc)
```

Outputs are written to `build/bin/`:

```text
calc      calendar  cardfile  charmap   clipbrd   clock     control   mplayer
notepad   pbrush    printman  progman   sol       soundrec  ssdefault ssflywin
ssmarquee ssmystify ssstars   sysedit   taskman   terminal  winfile   winmine
write     wynland
```

To build a single target (e.g. `winmine`, `progman`, `compositor`):

```sh
make winmine
make compositor
```

To remove all extracted and compiled build artifacts (`payload/` is untouched):

```sh
make clean
```

---

## Running Wynland

### Populate Program Manager Groups (First Run)

Generate classic Windows 3.1 `.grp` files (`Main`, `Accessories`, `Games`, `Screen Savers`) plus Linux desktop category groups under `~/.config/wynland/`:

```sh
python3 scripts/gen_progman_groups.py
```

### Option 1: Nested Inside an Existing Wayland / X11 Desktop

Launch Wynland in a window with Program Manager as the session shell:

```sh
WYN_WALLPAPER=winlogo.bmp ./build/bin/wynland -s "SDL_VIDEODRIVER=wayland ./build/bin/progman"
```

Or use the session launcher script directly (it reads `Wallpaper=` from `~/.config/wynland/win.ini`, defaulting to `winlogo.bmp`):

```sh
./scripts/wynland-session
```

You can also start any other app as the shell command, or launch apps standalone under your regular desktop:

```sh
SDL_VIDEODRIVER=wayland ./build/bin/winmine
SDL_VIDEODRIVER=wayland ./build/bin/sol
SDL_VIDEODRIVER=wayland ./build/bin/pbrush
SDL_VIDEODRIVER=wayland ./build/bin/write
```

### Option 2: Full Login Session (GDM / SDDM / LightDM / TTY)

Install all binaries, `wynland-session`, and [packaging/wynland.desktop](packaging/wynland.desktop) into `/usr/local/bin` and `/usr/share/wayland-sessions/`:

```sh
sudo make install-session
```

Then select **Wynland (Windows 3.1)** on your display manager login screen, or run `wynland-session` from a TTY.

---

## Configuration & Environment Variables

User state and INI files are stored under `${XDG_CONFIG_HOME:-$HOME/.config}/wynland/` (`win.ini`, `system.ini`, `progman.ini`, `*.grp`, and symlinks to extracted `.wav` system sounds).

| Variable | Purpose |
| :--- | :--- |
| `WYN_WALLPAPER` | Wallpaper `.bmp` filename (e.g., `winlogo.bmp`, `arcade.bmp`, `argyle.bmp`). Defaults to `[Desktop] Wallpaper=` in `win.ini`, then `winlogo.bmp`. |
| `WYN_NO_SOUND` | Set to any value (e.g., `WYN_NO_SOUND=1`) to disable SDL3 audio playback. |
| `WYNLAND_SOCK` | Unix domain socket path created by `wynland` and used by `progman` / `taskman` / `ExitWindows`. |
| `SDL_VIDEODRIVER` | Set to `wayland` by `wynland-session` and `ShellExecute` so Win3.1 and SDL apps connect inside Wynland. |
| `QT_WAYLAND_DISABLE_WINDOWDECORATION` | Set to `1` so Qt apps use Wynland's Win3.1 server-side decorations instead of CSD. |
| `GTK_CSD` | Set to `0` so GTK apps prefer server-side decorations. |
| `WYN_DUMP_FRAME` | Debug/headless helper: dump a presented app frame to a 24-bit `.ppm` file. |
| `WYN_DUMP_LAST` | Keep overwriting `WYN_DUMP_FRAME` on subsequent frames instead of stopping after the first frame. |
| `WYN_EXIT_AFTER_DUMP` | Exit immediately after `WYN_DUMP_FRAME` writes its image. |
| `WYN_DUMP_COMPOSITOR` | Debug helper: dump the compositor output to a `.ppm` file after `WYN_DUMP_DELAY_MS`. |
| `WYN_DUMP_DELAY_MS` | Delay in milliseconds before `WYN_DUMP_COMPOSITOR` captures a frame. |

---

## Repository Layout

```text
Wynland/
├── Makefile                  # Top-level build for libwyn31, 25 Win3.1 targets, compositor, install-session
├── payload_manifest.json     # Selective extraction manifest for Windows 3.1 media
├── payload/                  # (gitignored) User-supplied ISO / BIN+CUE / extracted tree
├── build/                    # (gitignored) Extracted sources, patched work trees, objects, bin/
├── include/                  # Win16-on-LP64 compatibility headers (windows.h, commdlg.h, wyn_*.h)
├── src/
│   ├── compositor/           # wlroots-0.20 Wayland compositor, Win3.1 SSD, IPC server
│   └── libwyn31/             # Native Win16 runtime (kernel, GDI, user, shell, audio, commdlg init, SDL3)
├── patches/                  # Minimal per-app diffs applied onto build/work/<app>/
├── stubs/                    # Minimal POSIX replacements for .asm / DOS / hardware calls
├── tools/win16rc.py          # Win16 .rc / .dlg / .ico / .bmp / .cur -> C resource table compiler
├── scripts/
│   ├── extract_payload.py    # Selective media extractor (ISO / BIN+CUE / dir)
│   ├── gen_progman_groups.py # Generates Win3.1 + Linux category .grp files & progman.ini
│   └── wynland-session       # Login session launcher
├── packaging/wynland.desktop # Wayland session entry for display managers
└── docs/screenshots/         # Screenshots shown in this README
```

---

## Known Limitations

- **Text selection highlight in `edit` controls**: `EM_SETSEL` (used by `notepad` `Search -> Find`) moves the caret accurately, but range highlighting is not yet rendered visually.
- **Clock bitmap font (`digital.fnt`)**: `digital.fnt` is a 382-byte Windows 2.0 raster font covering only `0x2c..0x3a` (no letters such as `AM`/`PM`) whose FreeType2 charmap returns glyph index `0` as-is; it is not wired yet (Clock defaults to `arial`).
- **MIDI playback (`canyon.mid`, `passport.mid`)**: not yet wired; requires an installed `.sf2`/`.sf3` SoundFont for `fluidsynth`.
- **Not yet compiled (optional)**: `win31/apps/packager` (OLE 1.0), `win31/apps/recorder` (global hooks), `sonic/cpl/{midi,drivers}`, `win31/core/shell/control/{cpfont*,cpprn*,cpsetup.c}`, `win31/core/shell/library/dragdrop.c`, `win31/sdk/ver`.
- **8.3 / short names in File Manager**: `winfile` displays Unix files through DOS-style drive mapping (`C:\`); some long filenames are truncated by the original Win3.1 `winfile` code.

---

## Packaging & Distributables (RPM / DEB)

Because Wynland follows a strict BYOS model, what can be redistributed differs sharply between **Wynland's own code** and **build outputs generated from `payload/`**:

- **Safe to package and redistribute**:
  - The **`wynland` Wayland compositor** binary (`src/compositor/`), which contains only original Apache-2.0 code and reads wallpapers/settings from disk at runtime without embedding Microsoft assets.
  - A **BYOS source/builder package** (`Makefile`, `payload_manifest.json`, `include/`, `src/compositor/`, `src/libwyn31/` *sources only*, `tools/win16rc.py`, `scripts/`, `stubs/`, `patches/`, `packaging/wynland.desktop`) so users build locally from their own legally obtained media.
- **Do NOT redistribute** in `.rpm`, `.deb`, Flatpak, or binary tarballs:
  - Any compiled Win3.1 application or screen saver binary under `build/bin/` (they compile original Microsoft C code and embed `.ico`/`.bmp`/`.rc` resource tables).
  - `build/libwyn31.a`, because it currently bundles `commdlg_dll.o` compiled from `win31/sdk/commdlg/*`.
  - Any extracted asset from `build/extracted/` (`.bmp`, `.ico`, `.cur`, `.wav`, `.fnt`, etc.).
- Note that `make install-session` is strictly for **local installation** after building from your own media under `payload/`.

---

## License

Wynland's own code (build scripts, compatibility headers, `libwyn31`, resource compiler, compositor, patches, and stubs) is licensed under the **Apache License 2.0** — see [LICENSE](LICENSE).

Windows 3.1 source code, resources, icons, fonts, bitmaps, and sounds remain the intellectual property of their respective owner and are **not** included in this repository.
