#!/usr/bin/env python3
"""Compile Windows 3.1 .rc/.dlg/.inc resource scripts into C tables for libwyn31.

Uses the C preprocessor (gcc -E) to resolve #include/#define from the original
Win3.1 headers and resource files, normalizes Win16 asset paths (backslash -> /
and lowercase), strips the 14-byte BITMAPFILEHEADER for RT_BITMAP entries so
LockResource() points directly at a mutable BITMAPINFOHEADER+palette+bits block,
and emits a C source file that auto-registers resources via a constructor.
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
import tempfile
from dataclasses import dataclass, field
from pathlib import Path


MEM_FLAGS = {"LOADONCALL", "PRELOAD", "MOVEABLE", "FIXED", "DISCARDABLE", "PURE", "IMPURE"}
MENU_FLAGS = {
    "GRAYED": 0x0001,
    "INACTIVE": 0x0002,
    "CHECKED": 0x0008,
    "HELP": 0x4000,
    "MENUBARBREAK": 0x0020,
    "MENUBREAK": 0x0040,
}

RT_CURSOR = 1
RT_BITMAP = 2
RT_ICON = 3
RT_RCDATA = 10

TOKEN_RE = re.compile(
    r"""
    (?P<string>"(?:\\.|""|[^"\\])*")
    | (?P<char>'(?:\\.|[^'\\])')
    | (?P<hex>0[xX][0-9a-fA-F]+[lLuU]*)
    | (?P<num>[0-9]+[lLuU]*)
    | (?P<ident>[A-Za-z_][A-Za-z0-9_.\-/\\]*)
    | (?P<punct>[{},|&~()+\-*^])
    """,
    re.VERBOSE,
)

WIN_STYLE_FALLBACKS = {
    "SS_LEFT": 0x0000,
    "SS_CENTER": 0x0001,
    "SS_RIGHT": 0x0002,
    "SS_ICON": 0x0003,
    "SS_BLACKRECT": 0x0004,
    "SS_GRAYRECT": 0x0005,
    "SS_WHITERECT": 0x0006,
    "SS_BLACKFRAME": 0x0007,
    "SS_GRAYFRAME": 0x0008,
    "SS_WHITEFRAME": 0x0009,
    "SS_USERITEM": 0x000A,
    "SS_SIMPLE": 0x000B,
    "SS_NOPREFIX": 0x0080,
    "BS_PUSHBUTTON": 0x0000,
    "BS_DEFPUSHBUTTON": 0x0001,
    "BS_CHECKBOX": 0x0002,
    "BS_AUTOCHECKBOX": 0x0003,
    "BS_RADIOBUTTON": 0x0004,
    "BS_3STATE": 0x0005,
    "BS_AUTO3STATE": 0x0006,
    "BS_GROUPBOX": 0x0007,
    "BS_USERBUTTON": 0x0008,
    "BS_AUTORADIOBUTTON": 0x0009,
    "BS_OWNERDRAW": 0x000B,
    "BS_LEFTTEXT": 0x0020,
    "ES_LEFT": 0x0000,
    "ES_CENTER": 0x0001,
    "ES_RIGHT": 0x0002,
    "ES_MULTILINE": 0x0004,
    "ES_UPPERCASE": 0x0008,
    "ES_LOWERCASE": 0x0010,
    "ES_PASSWORD": 0x0020,
    "ES_AUTOVSCROLL": 0x0040,
    "ES_AUTOHSCROLL": 0x0080,
    "ES_NOHIDESEL": 0x0100,
    "ES_READONLY": 0x0800,
    "WS_OVERLAPPED": 0x00000000,
    "WS_POPUP": 0x80000000,
    "WS_CHILD": 0x40000000,
    "WS_MINIMIZE": 0x20000000,
    "WS_VISIBLE": 0x10000000,
    "WS_DISABLED": 0x08000000,
    "WS_CLIPSIBLINGS": 0x04000000,
    "WS_CLIPCHILDREN": 0x02000000,
    "WS_MAXIMIZE": 0x01000000,
    "WS_CAPTION": 0x00C00000,
    "WS_BORDER": 0x00800000,
    "WS_DLGFRAME": 0x00400000,
    "WS_VSCROLL": 0x00200000,
    "WS_HSCROLL": 0x00100000,
    "WS_SYSMENU": 0x00080000,
    "WS_THICKFRAME": 0x00040000,
    "WS_GROUP": 0x00020000,
    "WS_TABSTOP": 0x00010000,
    "WS_MINIMIZEBOX": 0x00020000,
    "WS_MAXIMIZEBOX": 0x00010000,
    "DS_MODALFRAME": 0x0080,
    "DS_SETFONT": 0x0040,
    "DS_SYSMODAL": 0x0002,
    "DS_ABSALIGN": 0x0001,
    "LBS_NOTIFY": 0x0001,
    "LBS_SORT": 0x0002,
    "LBS_NOREDRAW": 0x0004,
    "LBS_MULTIPLESEL": 0x0008,
    "LBS_OWNERDRAWFIXED": 0x0010,
    "LBS_OWNERDRAWVARIABLE": 0x0020,
    "LBS_HASSTRINGS": 0x0040,
    "LBS_USETABSTOPS": 0x0080,
    "LBS_NOINTEGRALHEIGHT": 0x0100,
    "LBS_MULTICOLUMN": 0x0200,
    "LBS_STANDARD": 0x00A00003,
    "CBS_SIMPLE": 0x0001,
    "CBS_DROPDOWN": 0x0002,
    "CBS_DROPDOWNLIST": 0x0003,
    "CBS_OWNERDRAWFIXED": 0x0010,
    "CBS_OWNERDRAWVARIABLE": 0x0020,
    "CBS_AUTOHSCROLL": 0x0040,
    "CBS_OEMCONVERT": 0x0080,
    "CBS_SORT": 0x0100,
    "CBS_HASSTRINGS": 0x0200,
    "CBS_NOINTEGRALHEIGHT": 0x0400,
    "CBS_DISABLENOSCROLL": 0x0800,
    "SBS_HORZ": 0x0000,
    "SBS_VERT": 0x0001,
    "SBS_TOPALIGN": 0x0002,
    "SBS_LEFTALIGN": 0x0002,
    "SBS_BOTTOMALIGN": 0x0004,
    "SBS_RIGHTALIGN": 0x0004,
    "SBS_SIZEBOXTOPLEFTALIGN": 0x0002,
    "SBS_SIZEBOXBOTTOMRIGHTALIGN": 0x0004,
    "SBS_SIZEBOX": 0x0008,
    "VK_BACK": 0x08,
    "VK_TAB": 0x09,
    "VK_RETURN": 0x0D,
    "VK_ESCAPE": 0x1B,
    "VK_SPACE": 0x20,
    "VK_PRIOR": 0x21,
    "VK_NEXT": 0x22,
    "VK_END": 0x23,
    "VK_HOME": 0x24,
    "VK_LEFT": 0x25,
    "VK_UP": 0x26,
    "VK_RIGHT": 0x27,
    "VK_DOWN": 0x28,
    "VK_INSERT": 0x2D,
    "VK_DELETE": 0x2E,
    "VK_SHIFT": 0x10,
    "VK_CONTROL": 0x11,
    "VK_MENU": 0x12,
    "VK_PAUSE": 0x13,
    "VK_CAPITAL": 0x14,
    "VK_MULTIPLY": 0x6A,
    "VK_ADD": 0x6B,
    "VK_SEPARATOR": 0x6C,
    "VK_SUBTRACT": 0x6D,
    "VK_DECIMAL": 0x6E,
    "VK_DIVIDE": 0x6F,
    "VK_NUMLOCK": 0x90,
    "VK_F1": 0x70,
    "VK_F2": 0x71,
    "VK_F3": 0x72,
    "VK_F4": 0x73,
    "VK_F5": 0x74,
    "VK_F6": 0x75,
    "VK_F7": 0x76,
    "VK_F8": 0x77,
    "VK_F9": 0x78,
    "VK_F10": 0x79,
    "VK_F11": 0x7A,
    "VK_F12": 0x7B,
    "IDOK": 1,
    "IDCANCEL": 2,
    "IDABORT": 3,
    "IDRETRY": 4,
    "IDIGNORE": 5,
    "IDYES": 6,
    "IDNO": 7,
}


@dataclass
class RawRes:
    res_type: int
    res_id: int
    name: str | None
    data: bytes


@dataclass
class MenuItem:
    text: str | None
    item_id: int
    flags: int
    children: list["MenuItem"] = field(default_factory=list)


@dataclass
class MenuRes:
    res_id: int
    name: str | None
    items: list[MenuItem] = field(default_factory=list)


@dataclass
class AccelEntry:
    fvirt: int
    key: int
    cmd: int


@dataclass
class AccelRes:
    res_id: int
    name: str | None
    entries: list[AccelEntry] = field(default_factory=list)


@dataclass
class DialogItem:
    class_name: str
    text: str
    ctrl_id: int
    style: int
    x: int
    y: int
    cx: int
    cy: int


@dataclass
class DialogRes:
    res_id: int
    name: str | None
    caption: str
    style: int
    x: int
    y: int
    cx: int
    cy: int
    class_name: str | None = None
    font_size: int = 0
    font_name: str = ""
    items: list[DialogItem] = field(default_factory=list)
    menu_name: str | None = None


def unquote_rc_string(tok: str) -> str:
    inner = tok[1:-1]
    out: list[str] = []
    i = 0
    while i < len(inner):
        ch = inner[i]
        if ch == "\\" and i + 1 < len(inner):
            nxt = inner[i + 1]
            if nxt == "x" and i + 3 < len(inner) and all(c in "0123456789abcdefABCDEF" for c in inner[i+2:i+4]):
                out.append(chr(int(inner[i+2:i+4], 16)))
                i += 4
            elif nxt in "01234567":
                j = i + 1
                while j < len(inner) and j < i + 4 and inner[j] in "01234567":
                    j += 1
                out.append(chr(int(inner[i+1:j], 8)))
                i = j
            else:
                escapes = {"n": "\n", "r": "\r", "t": "\t", "\\": "\\", '"': '"'}
                out.append(escapes.get(nxt, nxt))
                i += 2
        elif ch == '"' and i + 1 < len(inner) and inner[i + 1] == '"':
            out.append('"')
            i += 2
        else:
            out.append(ch)
            i += 1
    return "".join(out)


def c_escape(text: str) -> str:
    res: list[str] = ['"']
    for ch in text:
        o = ord(ch)
        if ch == "\\":
            res.append("\\\\")
        elif ch == '"':
            res.append('\\"')
        elif ch == "\n":
            res.append("\\n")
        elif ch == "\r":
            res.append("\\r")
        elif ch == "\t":
            res.append("\\t")
        elif 32 <= o < 127:
            res.append(ch)
        else:
            res.append(f"\\x{o:02x}")
    res.append('"')
    return "".join(res)


def normalize_asset_path(raw: str, search_dirs: list[Path]) -> Path:
    rel = raw.replace("\\", "/").lower()
    for base in search_dirs:
        cand = base / rel
        if cand.is_file():
            return cand
        # Fallback: basename match inside base subdirectories if needed.
        cand_flat = base / Path(rel).name
        if cand_flat.is_file():
            return cand_flat
    raise FileNotFoundError(f"Asset referenced by RC not found: {raw} (searched: {[str(d) for d in search_dirs]})")


def _strip_rc_semicolon_comment(line: str) -> str:
    """Strip Win16 ';' comment outside string literals."""
    in_str = False
    i = 0
    while i < len(line):
        ch = line[i]
        if ch == "\\" and in_str and i + 1 < len(line):
            i += 2
            continue
        if ch == '"':
            in_str = not in_str
        elif ch == ";" and not in_str:
            return line[:i]
        i += 1
    return line


def preprocess_rc(rc_path: Path, include_dirs: list[Path], defines: list[str]) -> str:
    """Preprocess an RC file using gcc -E, neutralizing Win16 resource comments/escapes."""
    raw_lines = rc_path.read_bytes().decode("latin-1").splitlines()
    # Replace backslashes in BITMAP/ICON/CURSOR/RCDATA asset lines so gcc -E won't treat them as escapes.
    sanitized_lines: list[str] = []
    res_asset_re = re.compile(r"^(\s*\S+\s+(?:BITMAP|ICON|CURSOR|RCDATA|FONT)\b)(.*)$", re.IGNORECASE)
    rcinclude_re = re.compile(r"^\s*rcinclude\s+(.+?)\s*$", re.IGNORECASE)
    for line in raw_lines:
        if line.lstrip().startswith(";"):
            sanitized_lines.append("")
            continue
        mc = rcinclude_re.match(line)
        if mc:
            inc_raw = re.sub(r"/\*.*?\*/", "", mc.group(1)).strip()
            inc_target = inc_raw.strip('"').replace("\\", "/").lower()
            sanitized_lines.append(f'#include "{inc_target}"')
            continue
        m = res_asset_re.match(line)
        if m:
            sanitized_lines.append(m.group(1) + m.group(2).replace("\\", "/"))
        else:
            sanitized_lines.append(line)

    with tempfile.NamedTemporaryFile("w", suffix=".rc", delete=False, encoding="latin-1") as tf:
        tf.write("\n".join(sanitized_lines) + "\n")
        tmp_path = Path(tf.name)

    try:
        cmd = [
            "gcc",
            "-E",
            "-x",
            "c",
            "-P",
            "-w",
            "-DRC_INVOKED=1",
            "-I",
            str(rc_path.parent),
        ]
        for inc in include_dirs:
            cmd.extend(["-I", str(inc)])
        for d in defines:
            cmd.extend(["-D", d])
        cmd.append(str(tmp_path))

        res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if res.returncode != 0:
            raise RuntimeError(
                f"RC preprocessing failed for {rc_path}:\n{res.stderr.decode('latin-1', errors='replace')}"
            )
        return res.stdout.decode("latin-1")
    finally:
        tmp_path.unlink(missing_ok=True)


def eval_int_expr(tokens: list[tuple[str, str]]) -> int:
    """Safely evaluate integer expressions (including Win16 NOT <flag> and implicit |)."""
    converted: list[str] = []
    prev_was_val = False
    i = 0
    while i < len(tokens):
        kind, val = tokens[i]
        if kind == "ident" and val.upper() == "NOT":
            if prev_was_val:
                converted.append("|")
            converted.append("~")
            prev_was_val = False
        elif kind == "ident" and val in WIN_STYLE_FALLBACKS:
            if prev_was_val:
                converted.append("|")
            converted.append(str(WIN_STYLE_FALLBACKS[val]))
            prev_was_val = True
        elif kind == "hex":
            if prev_was_val:
                converted.append("|")
            converted.append(val.rstrip("lLuU"))
            prev_was_val = True
        elif kind == "num":
            if prev_was_val:
                converted.append("|")
            converted.append(val.rstrip("lLuU"))
            prev_was_val = True
        elif kind == "char":
            if prev_was_val:
                converted.append("|")
            s = unquote_rc_string(val)
            converted.append(str(ord(s[0]) if s else 0))
            prev_was_val = True
        elif kind == "punct":
            if val == "(" and prev_was_val:
                converted.append("|")
            converted.append(val)
            prev_was_val = (val == ")")
        elif kind == "ident":
            raise ValueError(f"Unresolved RC symbol in expression: {val!r} (tokens={tokens})")
        i += 1
    expr = " ".join(converted)
    if not expr.strip():
        return 0
    return int(eval(expr, {"__builtins__": {}}, {})) & 0xFFFFFFFF


def apply_style_expr(base: int, tokens: list[tuple[str, str]]) -> int:
    """Apply Win16 RC style expression onto base style: `NOT flag` clears bits instead of OR-ing ~flag."""
    if not tokens:
        return base & 0xFFFFFFFF
    # Split on top-level '|'
    terms: list[list[tuple[str, str]]] = []
    cur: list[tuple[str, str]] = []
    depth = 0
    for tok in tokens:
        if tok == ("punct", "("):
            depth += 1
        elif tok == ("punct", ")"):
            depth -= 1
        if tok == ("punct", "|") and depth == 0:
            if cur:
                terms.append(cur)
                cur = []
        else:
            cur.append(tok)
    if cur:
        terms.append(cur)
    val = base & 0xFFFFFFFF
    for t in terms:
        if t and t[0][0] == "ident" and t[0][1].upper() == "NOT":
            val &= ~(eval_int_expr(t[1:]) & 0xFFFFFFFF)
        else:
            val |= eval_int_expr(t) & 0xFFFFFFFF
    return val & 0xFFFFFFFF


def eval_signed_int(tokens: list[tuple[str, str]]) -> int:
    v = eval_int_expr(tokens)
    return v - 0x100000000 if v >= 0x80000000 else v


def tokenize(text: str) -> list[tuple[str, str]]:
    tokens: list[tuple[str, str]] = []
    for m in TOKEN_RE.finditer(text):
        kind = m.lastgroup
        assert kind is not None
        tokens.append((kind, m.group(0)))
    return tokens


def split_top_level_commas(tokens: list[tuple[str, str]]) -> list[list[tuple[str, str]]]:
    parts: list[list[tuple[str, str]]] = []
    cur: list[tuple[str, str]] = []
    depth = 0
    for kind, val in tokens:
        if kind == "punct" and val == "(":
            depth += 1
            cur.append((kind, val))
        elif kind == "punct" and val == ")":
            depth -= 1
            cur.append((kind, val))
        elif kind == "punct" and val == "," and depth == 0:
            parts.append(cur)
            cur = []
        else:
            cur.append((kind, val))
    if cur or parts:
        parts.append(cur)
    return parts


def parse_res_id(tok: tuple[str, str]) -> tuple[int, str | None]:
    kind, val = tok
    if kind in ("num", "hex"):
        return int(val.rstrip("lLuU"), 0) & 0xFFFF, None
    if kind == "string":
        return 0, unquote_rc_string(val)
    return 0, val


def read_block(lines: list[str], start_idx: int) -> tuple[list[str], int]:
    """Read lines from BEGIN/{ to matching END/}."""
    idx = start_idx
    while idx < len(lines):
        up = lines[idx].strip().upper()
        if up in ("BEGIN", "{"):
            idx += 1
            break
        idx += 1
    body: list[str] = []
    depth = 1
    while idx < len(lines):
        s = lines[idx].strip()
        up = s.upper()
        if up in ("BEGIN", "{"):
            depth += 1
            body.append(lines[idx])
        elif up in ("END", "}"):
            depth -= 1
            if depth == 0:
                return body, idx + 1
            body.append(lines[idx])
        else:
            body.append(lines[idx])
        idx += 1
    raise ValueError("Unterminated BEGIN..END block in RC file")


def parse_menu_block(lines: list[str]) -> list[MenuItem]:
    items: list[MenuItem] = []
    i = 0
    while i < len(lines):
        s = lines[i].strip()
        i += 1
        if not s:
            continue
        toks = tokenize(s)
        if not toks:
            continue
        kw = toks[0][1].upper()
        if kw == "POPUP":
            parts = split_top_level_commas(toks[1:])
            title = unquote_rc_string(parts[0][0][1])
            flags = 0x0010  # MF_POPUP
            if len(parts) > 1:
                for kind, val in parts[1]:
                    if kind == "ident":
                        flags |= MENU_FLAGS.get(val.upper(), 0)
            sub_lines, i = read_block(lines, i)
            items.append(MenuItem(text=title, item_id=0, flags=flags, children=parse_menu_block(sub_lines)))
        elif kw == "MENUITEM":
            rest = toks[1:]
            if rest and rest[0][0] == "ident" and rest[0][1].upper() == "SEPARATOR":
                items.append(MenuItem(text=None, item_id=0, flags=0x0800))  # MF_SEPARATOR
            else:
                parts = split_top_level_commas(rest)
                if parts and len(parts[0]) >= 2 and parts[0][0][0] == "string":
                    parts = [[parts[0][0]], parts[0][1:]] + parts[1:]
                title = unquote_rc_string(parts[0][0][1])
                item_id = eval_int_expr(parts[1]) if len(parts) > 1 else 0
                flags = 0
                for p in parts[2:]:
                    for kind, val in p:
                        if kind == "ident":
                            flags |= MENU_FLAGS.get(val.upper(), 0)
                items.append(MenuItem(text=title, item_id=item_id, flags=flags))
    return items


def parse_accel_block(lines: list[str]) -> list[AccelEntry]:
    entries: list[AccelEntry] = []
    for line in lines:
        s = line.strip()
        if not s:
            continue
        toks = tokenize(s)
        if not toks:
            continue
        parts = split_top_level_commas(toks)
        if len(parts) < 2:
            continue
        key_tok = parts[0][0]
        fvirt = 0
        if key_tok[0] == "string":
            ks = unquote_rc_string(key_tok[1])
            if ks.startswith("^") and len(ks) >= 2:
                key = ord(ks[1].upper()) - ord("A") + 1
                fvirt |= 0x08  # FCONTROL
            else:
                key = ord(ks[0]) if ks else 0
        else:
            key = eval_int_expr(parts[0])
        cmd = eval_int_expr(parts[1])
        for p in parts[2:]:
            for kind, val in p:
                if kind == "ident":
                    u = val.upper()
                    if u == "VIRTKEY":
                        fvirt |= 0x01
                    elif u == "NOINVERT":
                        fvirt |= 0x02
                    elif u == "SHIFT":
                        fvirt |= 0x04
                    elif u == "CONTROL":
                        fvirt |= 0x08
                    elif u == "ALT":
                        fvirt |= 0x10
        entries.append(AccelEntry(fvirt=fvirt, key=key, cmd=cmd))
    return entries


def parse_stringtable_block(lines: list[str]) -> list[tuple[int, str]]:
    out: list[tuple[int, str]] = []
    raw_lines = [_strip_rc_semicolon_comment(ln) for ln in lines]
    # Re-tokenize across lines so multi-line string entries work cleanly.
    toks = tokenize("\n".join(raw_lines))
    i = 0
    while i < len(toks):
        expr_toks: list[tuple[str, str]] = []
        while i < len(toks) and toks[i][0] != "string":
            if toks[i][1] != ",":
                expr_toks.append(toks[i])
            i += 1
        if i >= len(toks):
            break
        sid = eval_int_expr(expr_toks)
        parts: list[str] = []
        while i < len(toks) and toks[i][0] == "string":
            parts.append(unquote_rc_string(toks[i][1]))
            i += 1
        out.append((sid, "".join(parts)))
    return out


def parse_dialog_items(lines: list[str]) -> list[DialogItem]:
    items: list[DialogItem] = []
    # Join continuation lines ending with '|', ',', operators, or Win16 'NOT'.
    logical_lines: list[str] = []
    buf = ""
    for line in lines:
        s = line.strip()
        if not s:
            continue
        if (s.startswith(("|", ",")) or (s[0].isdigit() or s.startswith("-"))) and not buf and logical_lines:
            buf = logical_lines.pop()
        buf = (buf + " " + s).strip() if buf else s
        last_tok = buf.split()[-1].upper() if buf.split() else ""
        if not (buf.endswith((",", "|", "~", "&", "+", "-", "(")) or last_tok == "NOT"):
            logical_lines.append(buf)
            buf = ""
    if buf:
        logical_lines.append(buf)

    for line in logical_lines:
        toks = tokenize(line)
        if not toks:
            continue
        kw = toks[0][1].upper()
        parts = split_top_level_commas(toks[1:])
        # Tolerate Win16 RC syntax omitting comma between text string and control ID
        # (and between control ID and X coordinate, e.g. `RTEXT "Short" -1 73,26,50,9`).
        if parts and len(parts[0]) >= 2 and parts[0][0][0] == "string":
            parts = [[parts[0][0]], parts[0][1:]] + parts[1:]
        if len(parts) >= 2 and len(parts[1]) == 3 and parts[1][0] == ("punct", "-") and parts[1][1][0] == "num" and parts[1][2][0] == "num":
            parts = [parts[0], parts[1][:2], parts[1][2:]] + parts[2:]
        elif len(parts) >= 2 and len(parts[1]) == 2 and parts[1][0][0] == "num" and parts[1][1][0] == "num":
            parts = [parts[0], parts[1][:1], parts[1][1:]] + parts[2:]
        WS_CHILD = 0x40000000
        WS_VISIBLE = 0x10000000
        WS_TABSTOP = 0x00010000
        WS_BORDER = 0x00800000

        if kw == "CONTROL":
            text = unquote_rc_string(parts[0][0][1]) if parts[0][0][0] == "string" else ""
            cid = eval_signed_int(parts[1])
            cls_tok = parts[2][0]
            if cls_tok[0] == "string":
                cls_name = unquote_rc_string(cls_tok[1]).lower()
            elif cls_tok[0] == "ident":
                cls_name = cls_tok[1].lower()
            else:
                cls_name = "static"
            style = apply_style_expr(WS_CHILD | WS_VISIBLE, parts[3])
            x = eval_signed_int(parts[4])
            y = eval_signed_int(parts[5])
            cx = eval_signed_int(parts[6])
            cy = eval_signed_int(parts[7])
            items.append(DialogItem(cls_name, text, cid, style, x, y, cx, cy))
        elif kw in ("LTEXT", "CTEXT", "RTEXT"):
            base_style = WS_CHILD | WS_VISIBLE | {"LTEXT": 0, "CTEXT": 1, "RTEXT": 2}[kw]
            text = unquote_rc_string(parts[0][0][1])
            cid = eval_signed_int(parts[1])
            x, y, cx, cy = [eval_signed_int(parts[k]) for k in range(2, 6)]
            style = apply_style_expr(base_style, parts[6] if len(parts) > 6 else [])
            items.append(DialogItem("static", text, cid, style, x, y, cx, cy))
        elif kw in ("PUSHBUTTON", "DEFPUSHBUTTON", "CHECKBOX", "AUTOCHECKBOX", "RADIOBUTTON", "AUTORADIOBUTTON", "GROUPBOX"):
            bmap = {
                "PUSHBUTTON": 0x0 | WS_TABSTOP,
                "DEFPUSHBUTTON": 0x1 | WS_TABSTOP,
                "CHECKBOX": 0x2 | WS_TABSTOP,
                "AUTOCHECKBOX": 0x3 | WS_TABSTOP,
                "RADIOBUTTON": 0x4 | WS_TABSTOP,
                "GROUPBOX": 0x7,
                "AUTORADIOBUTTON": 0x9 | WS_TABSTOP,
            }
            text = unquote_rc_string(parts[0][0][1])
            cid = eval_signed_int(parts[1])
            x, y, cx, cy = [eval_signed_int(parts[k]) for k in range(2, 6)]
            style = apply_style_expr(WS_CHILD | WS_VISIBLE | bmap[kw], parts[6] if len(parts) > 6 else [])
            items.append(DialogItem("button", text, cid, style, x, y, cx, cy))
        elif kw == "EDITTEXT":
            if parts and not parts[0]:
                parts = parts[1:]
            cid = eval_signed_int(parts[0])
            x, y, cx, cy = [eval_signed_int(parts[k]) for k in range(1, 5)]
            style = apply_style_expr(WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP, parts[5] if len(parts) > 5 else [])
            items.append(DialogItem("edit", "", cid, style, x, y, cx, cy))
        elif kw in ("LISTBOX", "COMBOBOX", "SCROLLBAR"):
            if parts and not parts[0]:
                parts = parts[1:]
            cid = eval_signed_int(parts[0])
            x, y, cx, cy = [eval_signed_int(parts[k]) for k in range(1, 5)]
            style = apply_style_expr(WS_CHILD | WS_VISIBLE, parts[5] if len(parts) > 5 else [])
            items.append(DialogItem(kw.lower(), "", cid, style, x, y, cx, cy))
        elif kw == "ICON":
            text = unquote_rc_string(parts[0][0][1]) if parts[0][0][0] == "string" else str(eval_int_expr(parts[0]))
            cid = eval_signed_int(parts[1])
            x = eval_signed_int(parts[2])
            y = eval_signed_int(parts[3])
            cx = eval_signed_int(parts[4]) if len(parts) > 4 else 32
            cy = eval_signed_int(parts[5]) if len(parts) > 5 else 32
            items.append(DialogItem("static", text, cid, WS_CHILD | WS_VISIBLE | 3, x, y, cx, cy))
    return items


def parse_rc(text: str, asset_dirs: list[Path]) -> tuple[
    list[RawRes], list[tuple[int, str]], list[MenuRes], list[AccelRes], list[DialogRes]
]:
    raw_res: list[RawRes] = []
    strings: list[tuple[int, str]] = []
    menus: list[MenuRes] = []
    accels: list[AccelRes] = []
    dialogs: list[DialogRes] = []

    lines = text.splitlines()
    i = 0
    while i < len(lines):
        s = lines[i].strip()
        i += 1
        if not s:
            continue
        toks = tokenize(s)
        if not toks:
            continue
        first_up = toks[0][1].upper() if toks[0][0] == "ident" else ""

        if first_up == "STRINGTABLE":
            if toks[-1][1].upper() in ("{", "BEGIN"):
                # Read body starting right after the opening brace/BEGIN on this line.
                body: list[str] = []
                depth = 1
                while i < len(lines):
                    up = lines[i].strip().upper()
                    if up in ("BEGIN", "{"):
                        depth += 1
                        body.append(lines[i])
                    elif up in ("END", "}"):
                        depth -= 1
                        if depth == 0:
                            i += 1
                            break
                        body.append(lines[i])
                    else:
                        body.append(lines[i])
                    i += 1
                strings.extend(parse_stringtable_block(body))
            else:
                block, i = read_block(lines, i)
                strings.extend(parse_stringtable_block(block))
            continue

        if len(toks) < 2 or toks[1][0] != "ident":
            continue

        res_id, res_name = parse_res_id(toks[0])
        rtype = toks[1][1].upper()

        if rtype in ("BITMAP", "ICON", "CURSOR", "RCDATA"):
            # Skip optional memory flags before filename.
            rest = [t for t in toks[2:] if not (t[0] == "ident" and t[1].upper() in MEM_FLAGS)]
            if not rest:
                continue
            path_str = "".join(t[1] for t in rest)
            asset_path = normalize_asset_path(path_str, asset_dirs)
            data = asset_path.read_bytes()
            if rtype == "BITMAP":
                if len(data) < 14 or data[:2] != b"BM":
                    raise ValueError(f"Invalid BMP file: {asset_path}")
                # Win16 RT_BITMAP omits the 14-byte BITMAPFILEHEADER.
                data = data[14:]
                rt = RT_BITMAP
            elif rtype == "ICON":
                rt = RT_ICON
            elif rtype == "CURSOR":
                rt = RT_CURSOR
            else:
                rt = RT_RCDATA
            raw_res.append(RawRes(rt, res_id, res_name, data))
        elif rtype == "MENU":
            block, i = read_block(lines, i)
            menus.append(MenuRes(res_id, res_name, parse_menu_block(block)))
        elif rtype == "ACCELERATORS":
            block, i = read_block(lines, i)
            accels.append(AccelRes(res_id, res_name, parse_accel_block(block)))
        elif rtype == "DIALOG":
            rest = [t for t in toks[2:] if not (t[0] == "ident" and t[1].upper() in MEM_FLAGS)]
            coords = split_top_level_commas(rest)
            while len([c for c in coords if c]) < 4 and i < len(lines):
                nxt = tokenize(lines[i])
                i += 1
                rest.extend(t for t in nxt if not (t[0] == "ident" and t[1].upper() in MEM_FLAGS))
                coords = split_top_level_commas(rest)
            x, y, cx, cy = [eval_signed_int(coords[k]) for k in range(4)]
            style = 0x80C00000  # WS_POPUP | WS_CAPTION default
            caption = ""
            class_name = None
            menu_name = None
            font_size = 0
            font_name = ""
            while i < len(lines):
                hs = lines[i].strip()
                if not hs:
                    i += 1
                    continue
                if hs.upper() in ("BEGIN", "{"):
                    break
                htoks = tokenize(hs)
                hkw = htoks[0][1].upper() if htoks else ""
                if hkw == "STYLE":
                    style = eval_int_expr(htoks[1:])
                elif hkw == "CAPTION":
                    caption = unquote_rc_string(htoks[1][1])
                elif hkw == "CLASS":
                    class_name = unquote_rc_string(htoks[1][1]) if htoks[1][0] == "string" else htoks[1][1]
                elif hkw == "MENU":
                    menu_name = unquote_rc_string(htoks[1][1]) if htoks[1][0] == "string" else htoks[1][1]
                elif hkw == "FONT":
                    fp = split_top_level_commas(htoks[1:])
                    if len(fp) >= 2:
                        font_size = eval_signed_int(fp[0])
                        font_name = unquote_rc_string(fp[1][0][1])
                    elif len(htoks) >= 3:
                        font_size = eval_signed_int([htoks[1]])
                        font_name = unquote_rc_string(htoks[2][1])
                i += 1
            block, i = read_block(lines, i)
            dialogs.append(DialogRes(res_id, res_name, caption, style, x, y, cx, cy, class_name, font_size, font_name, parse_dialog_items(block), menu_name))
        elif rtype == "VERSIONINFO":
            # Skip VERSIONINFO block cleanly.
            while i < len(lines) and lines[i].strip().upper() not in ("BEGIN", "{"):
                i += 1
            _, i = read_block(lines, i)

    return raw_res, strings, menus, accels, dialogs


def flatten_menu(items: list[MenuItem], flat: list[tuple[str | None, int, int, int, int]]) -> tuple[int, int]:
    start = len(flat)
    for it in items:
        flat.append((it.text, it.item_id, it.flags, 0, 0))
    for idx, it in enumerate(items):
        if it.children:
            cs, cc = flatten_menu(it.children, flat)
            txt, iid, fl, _, _ = flat[start + idx]
            flat[start + idx] = (txt, iid, fl, cs, cc)
    return start, len(items)


def emit_c(
    raw_res: list[RawRes],
    strings: list[tuple[int, str]],
    menus: list[MenuRes],
    accels: list[AccelRes],
    dialogs: list[DialogRes],
    prefix: str = "",
    hinstance: int | None = None,
) -> str:
    out: list[str] = [
        "/* Generated by tools/win16rc.py - do not edit by hand. */",
        '#include "wyn_resources.h"',
        "",
    ]

    for idx, rr in enumerate(raw_res):
        out.append(f"static uint8_t wyn_raw_data_{idx}[] = {{")
        hex_bytes = [f"0x{b:02x}" for b in rr.data]
        for off in range(0, len(hex_bytes), 16):
            out.append("    " + ", ".join(hex_bytes[off : off + 16]) + ",")
        out.append("};")
    out.append("")

    out.append("static const WynRawResource wyn_raw_table[] = {")
    for idx, rr in enumerate(raw_res):
        name_c = c_escape(rr.name) if rr.name is not None else "NULL"
        out.append(f"    {{ {rr.res_type}, NULL, {rr.res_id}, {name_c}, wyn_raw_data_{idx}, sizeof(wyn_raw_data_{idx}) }},")
    out.append("};")
    out.append("")

    out.append("static const WynStringResource wyn_string_table[] = {")
    for sid, text in strings:
        out.append(f"    {{ {sid}U, {c_escape(text)} }},")
    out.append("};")
    out.append("")

    menu_meta: list[tuple[MenuRes, int, int, int]] = []
    for midx, m in enumerate(menus):
        flat: list[tuple[str | None, int, int, int, int]] = []
        rs, rc = flatten_menu(m.items, flat)
        out.append(f"static const WynMenuItemDef wyn_menu_items_{midx}[] = {{")
        for txt, iid, fl, cs, cc in flat:
            txt_c = c_escape(txt) if txt is not None else "NULL"
            out.append(f"    {{ {txt_c}, {iid}U, 0x{fl:x}U, {cs}U, {cc}U }},")
        out.append("};")
        menu_meta.append((m, midx, rs, rc))
    out.append("static const WynMenuResource wyn_menu_table[] = {")
    for m, midx, rs, rc in menu_meta:
        name_c = c_escape(m.name) if m.name is not None else "NULL"
        out.append(
            f"    {{ {m.res_id}, {name_c}, wyn_menu_items_{midx}, "
            f"sizeof(wyn_menu_items_{midx}) / sizeof(wyn_menu_items_{midx}[0]), {rs}U, {rc}U }},"
        )
    out.append("};")
    out.append("")

    for aidx, a in enumerate(accels):
        out.append(f"static const ACCEL wyn_accel_entries_{aidx}[] = {{")
        for e in a.entries:
            out.append(f"    {{ 0x{e.fvirt:02x}, 0x{e.key:04x}, {e.cmd}U }},")
        out.append("};")
    out.append("static const WynAccelResource wyn_accel_table[] = {")
    for aidx, a in enumerate(accels):
        name_c = c_escape(a.name) if a.name is not None else "NULL"
        out.append(
            f"    {{ {a.res_id}, {name_c}, wyn_accel_entries_{aidx}, "
            f"sizeof(wyn_accel_entries_{aidx}) / sizeof(wyn_accel_entries_{aidx}[0]) }},"
        )
    out.append("};")
    out.append("")

    for didx, d in enumerate(dialogs):
        out.append(f"static const WynDialogItemDef wyn_dlg_items_{didx}[] = {{")
        for it in d.items:
            out.append(
                f"    {{ {c_escape(it.class_name)}, {c_escape(it.text)}, {it.ctrl_id}, "
                f"0x{it.style:08x}UL, {it.x}, {it.y}, {it.cx}, {it.cy} }},"
            )
        out.append("};")
    out.append("static const WynDialogResource wyn_dlg_table[] = {")
    for didx, d in enumerate(dialogs):
        name_c = c_escape(d.name) if d.name is not None else "NULL"
        cls_c = c_escape(d.class_name) if d.class_name is not None else "NULL"
        menu_c = c_escape(d.menu_name) if d.menu_name is not None else "NULL"
        out.append(
            f"    {{ {d.res_id}, {name_c}, {cls_c}, {c_escape(d.caption)}, 0x{d.style:08x}UL, "
            f"{d.x}, {d.y}, {d.cx}, {d.cy}, {d.font_size}, {c_escape(d.font_name)}, "
            f"wyn_dlg_items_{didx}, sizeof(wyn_dlg_items_{didx}) / sizeof(wyn_dlg_items_{didx}[0]), {menu_c} }},"
        )
    out.append("};")
    out.append("")

    out.extend(
        [
            "static const WynResourceTable wyn_module_resources = {",
            f"    wyn_raw_table, {len(raw_res)}U,",
            f"    wyn_string_table, {len(strings)}U,",
            f"    wyn_menu_table, {len(menus)}U,",
            f"    wyn_accel_table, {len(accels)}U,",
            f"    wyn_dlg_table, {len(dialogs)}U,",
            "};",
            "",
            "__attribute__((constructor))",
            f"static void {prefix}wyn_auto_register_resources(void) {{",
            (
                f"    wyn_register_module_resources((HINSTANCE){hinstance}U, &wyn_module_resources);"
                if hinstance is not None
                else "    wyn_register_resources(&wyn_module_resources);"
            ),
            "}",
            "",
        ]
    )
    return "\n".join(out)


def main() -> int:
    parser = argparse.ArgumentParser(description="Compile Win16 .rc file into a C resource table.")
    parser.add_argument("rc_file", type=Path, help="Input .rc file")
    parser.add_argument("-o", "--output", type=Path, required=True, help="Output .c file")
    parser.add_argument("-I", "--include", action="append", default=[], type=Path, help="Include directory")
    parser.add_argument("-A", "--asset-dir", action="append", default=[], type=Path, help="Asset search directory")
    parser.add_argument("-D", "--define", action="append", default=[], help="Preprocessor macro definition")
    parser.add_argument("--hinstance", type=int, default=None, help="Register table for a specific module HINSTANCE")
    parser.add_argument("--prefix", type=str, default="", help="Identifier prefix for generated constructor")
    args = parser.parse_args()

    rc_path = args.rc_file.resolve()
    asset_dirs = [d.resolve() for d in args.asset_dir] + [rc_path.parent]
    include_dirs = [d.resolve() for d in args.include]

    preprocessed = preprocess_rc(rc_path, include_dirs, args.define)
    raw_res, strings, menus, accels, dialogs = parse_rc(preprocessed, asset_dirs)
    c_src = emit_c(raw_res, strings, menus, accels, dialogs, prefix=args.prefix, hinstance=args.hinstance)

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(c_src, encoding="utf-8")
    print(
        f"[win16rc] {rc_path.name} -> {args.output}: "
        f"{len(raw_res)} raw, {len(strings)} strings, {len(menus)} menus, "
        f"{len(accels)} accels, {len(dialogs)} dialogs"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
