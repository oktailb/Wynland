#!/usr/bin/env python3
"""Generate authentic Windows 3.1 PMCC .grp group files and progman.ini for Wynland.

Creates:
  - Classic Windows 3.1 groups: Main (incl. File Manager), Accessories, Games.
  - Classic Linux desktop category groups from ALL .desktop entries in
    /usr/share/applications and ~/.local/share/applications (minimized along
    the bottom of Program Manager, just like authentic Windows 3.1 groups).
    Default icon planes are shared within each .grp so groups stay compact
    and well within Win16's 64 KB GROUPDEF segment limit.
"""

from __future__ import annotations

import glob
import os
import struct
from collections import defaultdict
from pathlib import Path

SW_SHOWNORMAL = 1
SW_SHOWMINIMIZED = 7

# Ordered classic desktop categories matching XFCE / MATE / GNOME / KDE menus.
CATEGORY_ORDER = [
    "Internet",
    "Office",
    "Graphics",
    "Multimedia",
    "Development",
    "Games (Linux)",
    "System",
    "Utilities",
    "Other",
]

CATEGORY_MAP = {
    "Network": "Internet",
    "WebBrowser": "Internet",
    "Email": "Internet",
    "InstantMessaging": "Internet",
    "FileTransfer": "Internet",
    "RemoteAccess": "Internet",
    "Office": "Office",
    "WordProcessor": "Office",
    "Spreadsheet": "Office",
    "Presentation": "Office",
    "Publishing": "Office",
    "Calendar": "Office",
    "ContactManagement": "Office",
    "Graphics": "Graphics",
    "2DGraphics": "Graphics",
    "3DGraphics": "Graphics",
    "RasterGraphics": "Graphics",
    "VectorGraphics": "Graphics",
    "Photography": "Graphics",
    "Viewer": "Graphics",
    "AudioVideo": "Multimedia",
    "Audio": "Multimedia",
    "Video": "Multimedia",
    "Music": "Multimedia",
    "Player": "Multimedia",
    "Recorder": "Multimedia",
    "Development": "Development",
    "IDE": "Development",
    "Debugger": "Development",
    "Building": "Development",
    "Game": "Games (Linux)",
    "Emulator": "Games (Linux)",
    "System": "System",
    "Settings": "System",
    "HardwareSettings": "System",
    "DesktopSettings": "System",
    "Monitor": "System",
    "PackageManager": "System",
    "TerminalEmulator": "System",
    "Utility": "Utilities",
    "Archiving": "Utilities",
    "Compression": "Utilities",
    "FileManager": "Utilities",
    "TextEditor": "Utilities",
    "Calculator": "Utilities",
}


def make_default_icon_planes() -> tuple[bytes, bytes, bytes]:
    """Build a crisp 32x32 Win3.1 window icon as CURSORSHAPE (planes=1, bpp=32)."""
    cx, cy = 32, 32
    hdr = struct.pack("<HHHHHBB", 0, 0, cx, cy, cx * 4, 1, 32)
    and_plane = bytearray(128)
    xor_plane = bytearray(cx * cy * 4)
    for y in range(cy):
        for x in range(cx):
            inside = 3 <= x <= 28 and 4 <= y <= 27
            if not inside:
                and_plane[y * 4 + (x >> 3)] |= 0x80 >> (x & 7)
                continue
            if x == 3 or x == 28 or y == 4 or y == 27:
                b, g, r = 0, 0, 0
            elif 5 <= y <= 10:
                b, g, r = 128, 0, 0  # Win3.1 navy caption
            elif x == 4 or y == 11:
                b, g, r = 255, 255, 255
            elif x == 27 or y == 26:
                b, g, r = 128, 128, 128
            else:
                b, g, r = 224, 224, 224
            off = (y * cx + x) * 4
            xor_plane[off : off + 4] = bytes((b, g, r, 255))
    return hdr, bytes(and_plane), bytes(xor_plane)


def load_ico_planes(icon_path: str) -> tuple[bytes, bytes, bytes]:
    """Decode a real Windows 3.1 .ico (1/4/8-bpp) into 32-bpp CURSORSHAPE planes."""
    if not icon_path or not os.path.isfile(icon_path):
        return make_default_icon_planes()
    try:
        data = Path(icon_path).read_bytes()
        if len(data) < 22:
            return make_default_icon_planes()
        _res, typ, count = struct.unpack_from("<HHH", data, 0)
        if typ != 1 or count < 1:
            return make_default_icon_planes()
        best_off = 6
        best_score = -1
        for i in range(count):
            eo = 6 + i * 16
            if eo + 16 > len(data):
                break
            w, h, cc, _r, _pl, bpp, _sz, img_off = struct.unpack_from("<BBBBHHII", data, eo)
            w = w or 256
            h = h or 256
            if img_off + 40 > len(data):
                continue
            _bs, _bw, _bh, _bpl, bi_bpp, _bc = struct.unpack_from("<IiiHHI", data, img_off)
            score = (1000 if (w == 32 and h == 32) else 0) + max(bpp, bi_bpp) * 10 + (1 if cc == 16 else 0)
            if score > best_score:
                best_score = score
                best_off = eo
        _w, _h, _cc, _r, _pl, _bpp, _sz, img_off = struct.unpack_from("<BBBBHHII", data, best_off)
        bi_sz, bw, bh_dbl, _bpl, bpp, comp = struct.unpack_from("<IiiHHI", data, img_off)
        if bi_sz < 40 or comp != 0 or bw <= 0 or bh_dbl <= 0:
            return make_default_icon_planes()
        bh = bh_dbl // 2
        if bw != 32 or bh != 32 or bpp not in (1, 4, 8):
            return make_default_icon_planes()
        ncolors = 1 << bpp
        pal_off = img_off + bi_sz
        pal = [struct.unpack_from("<BBBB", data, pal_off + i * 4)[:3] for i in range(ncolors)]
        xor_src = pal_off + ncolors * 4
        row_bytes = ((bw * bpp + 31) // 32) * 4
        and_src = xor_src + row_bytes * bh
        and_row = ((bw + 31) // 32) * 4
        hdr = struct.pack("<HHHHHBB", 0, 0, 32, 32, 128, 1, 32)
        and_out = bytearray(128)
        xor_out = bytearray(32 * 32 * 4)
        for y in range(32):
            sy = 31 - y
            for x in range(32):
                mask_bit = (data[and_src + sy * and_row + (x >> 3)] >> (7 - (x & 7))) & 1
                if mask_bit:
                    and_out[y * 4 + (x >> 3)] |= 0x80 >> (x & 7)
                if bpp == 4:
                    byte = data[xor_src + sy * row_bytes + (x >> 1)]
                    idx = (byte >> 4) if (x & 1) == 0 else (byte & 0x0F)
                elif bpp == 1:
                    idx = (data[xor_src + sy * row_bytes + (x >> 3)] >> (7 - (x & 7))) & 1
                else:
                    idx = data[xor_src + sy * row_bytes + x]
                b, g, r = pal[idx]
                off = (y * 32 + x) * 4
                xor_out[off : off + 4] = bytes((b, g, r, 0 if mask_bit else 255))
        return hdr, bytes(and_out), bytes(xor_out)
    except Exception:
        return make_default_icon_planes()


def build_pmcc_group(
    group_name: str,
    items: list[tuple[str, str, str]],
    rc_rect: tuple[int, int, int, int],
    n_cmd_show: int = SW_SHOWNORMAL,
    cols: int = 5,
    share_default_icon: bool = False,
) -> bytes:
    """Build a PMCC .grp matching x86_64 LP64 GROUPDEF (52B) & ITEMDEF (28B)."""
    buf = bytearray()
    c_items = len(items)
    gd_size = 48 + max(1, c_items) * 2
    buf.extend(bytes(gd_size))

    name_off = len(buf)
    buf.extend(group_name.encode("latin-1", errors="replace") + b"\x00")

    shared_planes: tuple[int, int, int, int, int, int] | None = None
    if share_default_icon:
        hdr_b, and_b, xor_b = make_default_icon_planes()
        p_hdr = len(buf); buf.extend(hdr_b)
        p_and = len(buf); buf.extend(and_b)
        p_xor = len(buf); buf.extend(xor_b)
        shared_planes = (len(hdr_b), len(and_b), len(xor_b), p_hdr, p_and, p_xor)

    item_offsets: list[int] = []
    for idx, (label, cmd, icon_path) in enumerate(items):
        if len(buf) % 4:
            buf.extend(bytes(4 - (len(buf) % 4)))
        item_off = len(buf)
        item_offsets.append(item_off)
        buf.extend(bytes(28))

        p_name = len(buf)
        clean_label = label.replace("\xa0", " ").replace("™", "").replace("®", "").strip()
        buf.extend(clean_label.encode("latin-1", errors="replace")[:31] + b"\x00")
        p_cmd = len(buf)
        buf.extend(cmd.encode("latin-1", errors="replace")[:200] + b"\x00")
        p_icon = len(buf)
        buf.extend(icon_path.encode("latin-1", errors="replace")[:200] + b"\x00")

        if shared_planes and not icon_path:
            cb_h, cb_a, cb_x, p_hdr, p_and, p_xor = shared_planes
        else:
            hdr_b, and_b, xor_b = load_ico_planes(icon_path)
            cb_h, cb_a, cb_x = len(hdr_b), len(and_b), len(xor_b)
            p_hdr = len(buf); buf.extend(hdr_b)
            p_and = len(buf); buf.extend(and_b)
            p_xor = len(buf); buf.extend(xor_b)

        ix = 22 + (idx % cols) * 86
        iy = 14 + (idx // cols) * 68
        struct.pack_into(
            "<iiHHHHHHHHHH",
            buf,
            item_off,
            ix, iy,
            0,
            cb_h, cb_a, cb_x,
            p_hdr, p_and, p_xor,
            p_name, p_cmd, p_icon,
        )

    if len(buf) % 2:
        buf.append(0)
    cb_group = len(buf)
    if cb_group > 65530:
        raise ValueError(f"Group {group_name!r} exceeded 64KB Win16 GROUPDEF limit ({cb_group} bytes)")
    l, t, r, b = rc_rect
    struct.pack_into(
        "<4sHHHxxiiiiiiHHHHHH",
        buf,
        0,
        b"PMCC",
        0,
        cb_group & 0xFFFF,
        n_cmd_show,
        l, t, r, b,
        0, 0,
        name_off,
        32, 32,
        0x0120,  # BITSPIXEL(32) | PLANES(1)*256
        0,
        c_items,
    )
    for i, off in enumerate(item_offsets):
        struct.pack_into("<H", buf, 48 + i * 2, off & 0xFFFF)

    total = sum(struct.unpack_from("<H", buf, off)[0] for off in range(0, len(buf), 2)) & 0xFFFF
    struct.pack_into("<H", buf, 4, (-total) & 0xFFFF)
    return bytes(buf)


def classify_desktop(cats: list[str]) -> str:
    for c in cats:
        mapped = CATEGORY_MAP.get(c)
        if mapped:
            return mapped
    return "Other"


def scan_desktop_categories() -> dict[str, list[tuple[str, str, str]]]:
    buckets: dict[str, list[tuple[str, str, str]]] = defaultdict(list)
    seen: set[str] = set()
    dirs = ["/usr/share/applications", str(Path.home() / ".local/share/applications")]
    for d in dirs:
        for path in sorted(glob.glob(os.path.join(d, "*.desktop"))):
            name = ""
            exec_cmd = ""
            cats_raw = ""
            no_display = False
            hidden = False
            terminal = False
            in_main = False
            try:
                with open(path, "r", encoding="utf-8", errors="replace") as fp:
                    for raw in fp:
                        line = raw.strip()
                        if line.startswith("["):
                            in_main = line == "[Desktop Entry]"
                            continue
                        if not in_main or "=" not in line:
                            continue
                        k, v = line.split("=", 1)
                        if k == "Name" and not name:
                            name = v.strip()
                        elif k == "Exec" and not exec_cmd:
                            exec_cmd = " ".join(tok for tok in v.split() if not tok.startswith("%"))
                        elif k == "Categories" and not cats_raw:
                            cats_raw = v.strip()
                        elif k == "NoDisplay" and v.strip().lower() == "true":
                            no_display = True
                        elif k == "Hidden" and v.strip().lower() == "true":
                            hidden = True
                        elif k == "Terminal" and v.strip().lower() == "true":
                            terminal = True
            except OSError:
                continue
            if no_display or hidden or terminal or not name or not exec_cmd:
                continue
            key = name.lower()
            if key in seen:
                continue
            seen.add(key)
            cats = [c.strip() for c in cats_raw.split(";") if c.strip()]
            group = classify_desktop(cats)
            buckets[group].append((name, exec_cmd, ""))
    return buckets


def slugify(name: str) -> str:
    return "".join(ch.lower() if ch.isalnum() else "_" for ch in name).strip("_")


def main() -> int:
    repo = Path(__file__).resolve().parent.parent
    cfg_dir = Path.home() / ".config" / "wynland"
    cfg_dir.mkdir(parents=True, exist_ok=True)
    # Remove stale legacy groups from earlier prototypes.
    for old in ("wynland.grp", "linux.grp"):
        p = cfg_dir / old
        if p.exists():
            p.unlink()

    bin_dir = repo / "build" / "bin"
    ico_dir = repo / "build" / "extracted" / "win31"

    win31_groups = [
        (
            "Main",
            [
                ("File Manager", str(bin_dir / "winfile"), str(ico_dir / "core/shell/winfile/winfile.ico")),
                ("Control Panel", str(bin_dir / "control"), str(ico_dir / "core/shell/cpl/cpl.ico")),
                ("Print Manager", str(bin_dir / "printman"), str(ico_dir / "core/shell/printman/printman.ico")),
                ("Clipboard", str(bin_dir / "clipbrd"), str(ico_dir / "apps/clipbrd/clipbrd.ico")),
                ("Task List", str(bin_dir / "taskman"), str(ico_dir / "core/shell/progman/pmitem.ico")),
                ("System Editor", str(bin_dir / "sysedit"), str(ico_dir / "apps/sysedit/mp300.ico")),
            ],
            (10, 10, 540, 148),
            SW_SHOWNORMAL,
            6,
        ),
        (
            "Accessories",
            [
                ("Write", str(bin_dir / "write"), str(ico_dir / "apps/write/write.ico")),
                ("Paintbrush", str(bin_dir / "pbrush"), str(ico_dir / "apps/pbrush/pbrush.ico")),
                ("Terminal", str(bin_dir / "terminal"), str(ico_dir / "apps/terminal/terminal.ico")),
                ("Notepad", str(bin_dir / "notepad"), str(ico_dir / "apps/notepad/notepad.ico")),
                ("Calculator", str(bin_dir / "calc"), str(ico_dir / "apps/calc/calc.ico")),
                ("Calendar", str(bin_dir / "calendar"), str(ico_dir / "apps/calendar/calendar.ico")),
                ("Cardfile", str(bin_dir / "cardfile"), str(ico_dir / "apps/cardfile/cardfile.ico")),
                ("Clock", str(bin_dir / "clock"), str(ico_dir / "apps/clock/clock.ico")),
                ("Character Map", str(bin_dir / "charmap"), str(ico_dir / "apps/charmap/charmap.ico")),
            ],
            (10, 160, 466, 344),
            SW_SHOWNORMAL,
            5,
        ),
        (
            "Screen Savers",
            [
                ("Starfield", f"{bin_dir / 'ssstars'} /s", str(ico_dir / "core/shell/scrnsave/stars/stars.ico")),
                ("Flying Win", f"{bin_dir / 'ssflywin'} /s", str(ico_dir / "core/shell/scrnsave/flywin/flywin.ico")),
                ("Mystify", f"{bin_dir / 'ssmystify'} /s", str(ico_dir / "core/shell/scrnsave/mystify/mystify.ico")),
                ("Marquee", f"{bin_dir / 'ssmarquee'} /s", str(ico_dir / "core/shell/scrnsave/marquee/marquee.ico")),
            ],
            (478, 160, 676, 344),
            SW_SHOWNORMAL,
            2,
        ),
        (
            "Games",
            [
                ("Minesweeper", str(bin_dir / "winmine"), str(ico_dir / "apps/games/winmine/bmp/winmine.ico")),
                ("Solitaire", str(bin_dir / "sol"), str(ico_dir / "apps/games/sol/sol.ico")),
            ],
            (552, 10, 748, 148),
            SW_SHOWNORMAL,
            2,
        ),
    ]

    groups: list[tuple[str, Path]] = []
    idx = 1
    for gname, items, rect, show, cols in win31_groups:
        gp = cfg_dir / f"{slugify(gname)}.grp"
        gp.write_bytes(build_pmcc_group(gname, items, rect, n_cmd_show=show, cols=cols, share_default_icon=False))
        groups.append((f"Group{idx}", gp))
        idx += 1

    buckets = scan_desktop_categories()
    total_linux = 0
    for cat in CATEGORY_ORDER:
        items = sorted(buckets.get(cat, []), key=lambda t: t[0].lower())
        if not items:
            continue
        total_linux += len(items)
        # Split cleanly into chunks of <= 60 items so each .grp stays well below 64 KB.
        chunk_size = 60
        for ci in range(0, len(items), chunk_size):
            chunk = items[ci : ci + chunk_size]
            gname = cat if len(items) <= chunk_size else f"{cat} {ci // chunk_size + 1}"
            gp = cfg_dir / f"linux_{slugify(gname)}.grp"
            gp.write_bytes(
                build_pmcc_group(
                    gname,
                    chunk,
                    (24, 24, 520, 320),
                    n_cmd_show=SW_SHOWMINIMIZED,
                    cols=5,
                    share_default_icon=True,
                )
            )
            groups.append((f"Group{idx}", gp))
            idx += 1

    # Put Main active on top (last in Order=).
    order_ids = list(range(len(groups), 1, -1)) + [1]
    ini_lines = [
        "[Settings]",
        "Window=24 24 880 490 1",
        "AutoArrange=0",
        "SaveSettings=0",
        "Order=" + " ".join(str(i) for i in order_ids),
        "",
        "[Groups]",
    ]
    for key, path in groups:
        ini_lines.append(f"{key}={path}")
    (cfg_dir / "progman.ini").write_text("\n".join(ini_lines) + "\n", encoding="utf-8")
    print(f"[gen_progman_groups] wrote {len(groups)} groups ({len(win31_groups)} Win3.1 + {len(groups)-len(win31_groups)} Linux categories, {total_linux} Linux apps) to {cfg_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
