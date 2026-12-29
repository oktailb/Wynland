#!/usr/bin/env python3
"""Selectively extract Windows 3.1 sources and assets from user-supplied media.

Supports:
  - ISO 9660 images (.iso) via xorriso, 7z, or bsdtar
  - BIN/CUE images (.cue or .bin with sibling .cue) via bchunk -> ISO
  - Already-extracted directory containing win31/ (or the win31/ root itself)

Original files under payload/ are never modified. Selected files are copied to
the output directory (default: build/extracted/) with lowercase relative paths
(to avoid case-sensitivity issues with 1991 DOS/Win16 #includes on Linux) and
byte-safe CRLF -> LF normalization on known text extensions.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import stat
import subprocess
import sys
import tempfile
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_PAYLOAD_DIR = REPO_ROOT / "payload"
DEFAULT_MANIFEST = REPO_ROOT / "payload_manifest.json"
DEFAULT_OUTPUT = REPO_ROOT / "build" / "extracted"

INCLUDE_RE = re.compile(rb"^([ \t]*#[ \t]*include[ \t]*[<\"])([^>\"]+)([>\"])", re.MULTILINE)
INCLUDE_EXTS = {".c", ".h", ".rc", ".rcv", ".dlg", ".inc"}


def _normalize_include(match: re.Match[bytes]) -> bytes:
    prefix, target, suffix = match.group(1), match.group(2), match.group(3)
    return prefix + target.replace(b"\\", b"/").lower() + suffix


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def ensure_writable(root: Path) -> None:
    """CD-ROM extractions are often read-only; make dirs/files user-writable."""
    for dirpath, dirnames, filenames in os.walk(root):
        dp = Path(dirpath)
        try:
            mode = dp.stat().st_mode
            if not (mode & stat.S_IWUSR):
                dp.chmod(mode | stat.S_IWUSR | stat.S_IXUSR)
        except OSError:
            pass
        for name in filenames:
            fp = dp / name
            try:
                mode = fp.stat().st_mode
                if not (mode & stat.S_IWUSR):
                    fp.chmod(mode | stat.S_IWUSR)
            except OSError:
                pass


def find_win31_root(base: Path) -> Path:
    """Locate the directory containing win31/ (with apps/ and core/)."""
    candidates = [base]
    for child in sorted(base.iterdir()) if base.is_dir() else []:
        if child.is_dir():
            candidates.append(child)

    for cand in candidates:
        win31_sub = _find_child_ci(cand, "win31")
        sonic_sub = _find_child_ci(cand, "sonic")
        if win31_sub and _find_child_ci(win31_sub, "core") and _find_child_ci(win31_sub, "apps"):
            return cand
        if win31_sub and sonic_sub:
            return cand

    raise FileNotFoundError(
        f"Could not locate Windows 3.1 source tree (expected win31/core and win31/apps) under {base}"
    )


def _find_child_ci(parent: Path, name_lower: str) -> Path | None:
    if not parent.is_dir():
        return None
    for child in parent.iterdir():
        if child.name.lower().split(";", 1)[0] == name_lower:
            return child
    return None


def find_tool(names: list[str]) -> str | None:
    for name in names:
        path = shutil.which(name)
        if path:
            return path
    return None


def run_cmd(cmd: list[str], cwd: Path | None = None) -> None:
    res = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    if res.returncode != 0:
        raise RuntimeError(
            f"Command failed ({res.returncode}): {' '.join(cmd)}\n"
            f"stdout:\n{res.stdout[-2000:]}\nstderr:\n{res.stderr[-2000:]}"
        )


def convert_bin_cue_to_iso(cue_path: Path, tmp_dir: Path) -> Path:
    bchunk = find_tool(["bchunk"])
    if not bchunk:
        raise RuntimeError("Missing 'bchunk' tool required to convert BIN/CUE images.")

    # bchunk expects the BIN referenced inside the CUE to resolve relative to CWD.
    out_prefix = tmp_dir / "track"
    cue_abs = cue_path.resolve()
    bin_path = _resolve_bin_from_cue(cue_abs)
    print(f"[extract] Converting BIN/CUE ({bin_path.name} + {cue_abs.name}) -> ISO via bchunk...")
    run_cmd([bchunk, str(bin_path), str(cue_abs), str(out_prefix)], cwd=cue_abs.parent)

    isos = sorted(tmp_dir.glob("track*.iso"))
    if not isos:
        raise RuntimeError(f"bchunk produced no .iso file in {tmp_dir}")
    return isos[0]


def _resolve_bin_from_cue(cue_path: Path) -> Path:
    for line in cue_path.read_text(encoding="latin-1").splitlines():
        stripped = line.strip()
        if stripped.upper().startswith("FILE "):
            parts = stripped.split('"')
            if len(parts) >= 2:
                candidate = cue_path.parent / parts[1]
                if candidate.is_file():
                    return candidate
                # Case-insensitive fallback on Linux filesystems.
                ci = _find_child_ci(cue_path.parent, parts[1].lower())
                if ci and ci.is_file():
                    return ci
    # Fallback: same stem with .bin
    sibling = cue_path.with_suffix(".bin")
    if sibling.is_file():
        return sibling
    raise FileNotFoundError(f"Could not find BIN file referenced by {cue_path}")


def extract_iso(iso_path: Path, dest_dir: Path) -> None:
    xorriso = find_tool(["xorriso"])
    sevenz = find_tool(["7z"])
    bsdtar = find_tool(["bsdtar"])

    if xorriso:
        print(f"[extract] Extracting {iso_path.name} via xorriso...")
        run_cmd([xorriso, "-osirrox", "on", "-indev", str(iso_path), "-extract", "/", str(dest_dir)])
    elif sevenz:
        print(f"[extract] Extracting {iso_path.name} via 7z...")
        run_cmd([sevenz, "x", "-y", f"-o{dest_dir}", str(iso_path)])
    elif bsdtar:
        print(f"[extract] Extracting {iso_path.name} via bsdtar...")
        run_cmd([bsdtar, "-xf", str(iso_path), "-C", str(dest_dir)])
    else:
        raise RuntimeError("No ISO extractor found (install xorriso, p7zip/7z, or libarchive/bsdtar).")

    ensure_writable(dest_dir)


def detect_input(payload_dir: Path, prefer: str) -> Path:
    if not payload_dir.exists():
        raise FileNotFoundError(f"Payload directory does not exist: {payload_dir}")

    isos = sorted(p for p in payload_dir.iterdir() if p.is_file() and p.suffix.lower() == ".iso")
    cues = sorted(p for p in payload_dir.iterdir() if p.is_file() and p.suffix.lower() == ".cue")
    dirs = sorted(p for p in payload_dir.iterdir() if p.is_dir())

    if prefer == "iso" and isos:
        return isos[0]
    if prefer == "cue" and cues:
        return cues[0]
    if prefer == "dir":
        for d in dirs:
            try:
                find_win31_root(d)
                return d
            except FileNotFoundError:
                continue

    if isos:
        return isos[0]
    if cues:
        return cues[0]
    for d in dirs:
        try:
            find_win31_root(d)
            return d
        except FileNotFoundError:
            continue

    raise FileNotFoundError(f"No .iso, .cue, or extracted Windows 3.1 tree found in {payload_dir}")


def normalize_rel(rel: str) -> str:
    parts = []
    for part in rel.replace("\\", "/").split("/"):
        if not part or part == ".":
            continue
        parts.append(part.split(";", 1)[0].lower())
    return "/".join(parts)


def match_group(norm_rel: str, group_prefixes: list[tuple[str, str]]) -> str | None:
    for group_name, prefix in group_prefixes:
        if norm_rel == prefix or norm_rel.startswith(prefix + "/"):
            return group_name
    return None


def copy_selected(
    source_root: Path,
    output_dir: Path,
    manifest: dict,
    selected_groups: list[str],
    dry_run: bool,
) -> dict:
    groups_def = manifest["groups"]
    unknown = [g for g in selected_groups if g not in groups_def]
    if unknown:
        raise ValueError(f"Unknown manifest group(s): {', '.join(unknown)}")

    prefixes: list[tuple[str, str]] = []
    for group in selected_groups:
        for entry in groups_def[group]:
            prefixes.append((group, normalize_rel(entry)))
    # Prefer longest prefix match first.
    prefixes.sort(key=lambda item: len(item[1]), reverse=True)

    exclude_names = {n.lower() for n in manifest.get("exclude_filenames", [])}
    exclude_exts = {e.lower() for e in manifest.get("exclude_extensions", [])}
    exclude_subdirs = {d.lower() for d in manifest.get("exclude_subdirs", [])}
    text_exts = {e.lower() for e in manifest.get("text_extensions", [])}

    if not dry_run:
        if output_dir.exists():
            ensure_writable(output_dir)
            shutil.rmtree(output_dir)
        output_dir.mkdir(parents=True, exist_ok=True)

    stats_by_group: dict[str, dict[str, int]] = {g: {"files": 0, "bytes": 0} for g in selected_groups}
    seen_targets: dict[str, Path] = {}
    crlf_converted = 0
    includes_normalized = 0
    total_files = 0
    total_bytes = 0
    skipped_excluded = 0

    for dirpath, dirnames, filenames in os.walk(source_root):
        dirnames.sort()
        filenames.sort()
        for fname in filenames:
            src_path = Path(dirpath) / fname
            rel_raw = src_path.relative_to(source_root).as_posix()
            norm_rel = normalize_rel(rel_raw)

            group = match_group(norm_rel, prefixes)
            if group is None:
                continue

            parts = norm_rel.split("/")
            base_name = parts[-1]
            parent_parts = parts[:-1]
            ext = os.path.splitext(base_name)[1].lower()

            if base_name in exclude_names or ext in exclude_exts:
                skipped_excluded += 1
                continue
            if any(p in exclude_subdirs for p in parent_parts):
                skipped_excluded += 1
                continue

            if norm_rel in seen_targets:
                raise RuntimeError(
                    f"Case-normalization collision: {seen_targets[norm_rel]} and {src_path} -> {norm_rel}"
                )
            seen_targets[norm_rel] = src_path

            data = src_path.read_bytes()
            if ext in text_exts and b"\r\n" in data:
                data = data.replace(b"\r\n", b"\n")
                crlf_converted += 1
            if ext in INCLUDE_EXTS:
                prev_data = data
                data = INCLUDE_RE.sub(_normalize_include, data)
                if data != prev_data:
                    includes_normalized += 1

            if not dry_run:
                dst_path = output_dir / norm_rel
                dst_path.parent.mkdir(parents=True, exist_ok=True)
                dst_path.write_bytes(data)

            total_files += 1
            total_bytes += len(data)
            stats_by_group[group]["files"] += 1
            stats_by_group[group]["bytes"] += len(data)

    return {
        "groups": selected_groups,
        "total_files": total_files,
        "total_bytes": total_bytes,
        "skipped_excluded": skipped_excluded,
        "crlf_converted": crlf_converted,
        "includes_normalized": includes_normalized,
        "by_group": stats_by_group,
    }


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Extract useful Windows 3.1 source/asset subset for Wynland.")
    parser.add_argument(
        "--input",
        type=Path,
        default=None,
        help="Path to .iso, .cue, .bin, or extracted directory (default: auto-detect inside payload/).",
    )
    parser.add_argument(
        "--prefer",
        choices=("auto", "iso", "cue", "dir"),
        default="auto",
        help="When auto-detecting inside payload/, prefer a specific source kind.",
    )
    parser.add_argument(
        "--manifest",
        type=Path,
        default=DEFAULT_MANIFEST,
        help=f"Path to extraction manifest JSON (default: {DEFAULT_MANIFEST.relative_to(REPO_ROOT)}).",
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=DEFAULT_OUTPUT,
        help=f"Destination directory (default: {DEFAULT_OUTPUT.relative_to(REPO_ROOT)}).",
    )
    parser.add_argument(
        "--groups",
        default=None,
        help="Comma-separated list of manifest groups to extract (default: manifest default_groups).",
    )
    parser.add_argument(
        "--all-groups",
        action="store_true",
        help="Extract every group defined in the manifest, including reference_core.",
    )
    parser.add_argument(
        "--force",
        action="store_true",
        help="Re-extract even if build/extracted/manifest_report.json already matches source and manifest.",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Scan and report what would be extracted without writing output.",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    manifest_path = args.manifest.resolve()
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    manifest_hash = sha256_file(manifest_path)

    if args.all_groups:
        selected_groups = list(manifest["groups"].keys())
    elif args.groups:
        selected_groups = [g.strip() for g in args.groups.split(",") if g.strip()]
    else:
        selected_groups = list(manifest["default_groups"])

    input_path = args.input.resolve() if args.input else detect_input(DEFAULT_PAYLOAD_DIR, args.prefer)
    if not input_path.exists():
        print(f"[extract] ERROR: input path not found: {input_path}", file=sys.stderr)
        return 1

    output_dir = args.output.resolve()
    report_path = output_dir / "manifest_report.json"

    source_kind: str
    source_id: str | None = None
    if input_path.is_dir():
        source_kind = "dir"
    elif input_path.suffix.lower() == ".iso":
        source_kind = "iso"
        source_id = sha256_file(input_path)
    elif input_path.suffix.lower() == ".cue":
        source_kind = "cue"
        source_id = sha256_file(_resolve_bin_from_cue(input_path))
    elif input_path.suffix.lower() == ".bin":
        cue_candidate = input_path.with_suffix(".cue")
        if not cue_candidate.is_file():
            ci = _find_child_ci(input_path.parent, cue_candidate.name.lower())
            if ci and ci.is_file():
                cue_candidate = ci
            else:
                print(
                    f"[extract] ERROR: .bin image requires a matching .cue file next to {input_path}",
                    file=sys.stderr,
                )
                return 1
        input_path = cue_candidate
        source_kind = "cue"
        source_id = sha256_file(_resolve_bin_from_cue(input_path))
    else:
        print(f"[extract] ERROR: unsupported input format: {input_path}", file=sys.stderr)
        return 1

    if not args.force and not args.dry_run and source_id and report_path.is_file():
        try:
            prev = json.loads(report_path.read_text(encoding="utf-8"))
            if (
                prev.get("source_sha256") == source_id
                and prev.get("manifest_sha256") == manifest_hash
                and prev.get("groups") == selected_groups
            ):
                print(f"[extract] Up to date ({output_dir}); use --force to re-extract.")
                return 0
        except (OSError, json.JSONDecodeError):
            pass

    print(f"[extract] Input ({source_kind}): {input_path}")
    print(f"[extract] Groups: {', '.join(selected_groups)}")

    with tempfile.TemporaryDirectory(prefix="wynland_extract_") as tmp_str:
        tmp_dir = Path(tmp_str)
        if source_kind == "dir":
            win31_root = find_win31_root(input_path)
        else:
            iso_path = input_path if source_kind == "iso" else convert_bin_cue_to_iso(input_path, tmp_dir)
            iso_out = tmp_dir / "iso"
            iso_out.mkdir(parents=True, exist_ok=True)
            extract_iso(iso_path, iso_out)
            win31_root = find_win31_root(iso_out)

        stats = copy_selected(win31_root, output_dir, manifest, selected_groups, args.dry_run)

    report = {
        "source_kind": source_kind,
        "source_path": str(input_path.name),
        "source_sha256": source_id,
        "manifest_sha256": manifest_hash,
        **stats,
    }

    if not args.dry_run:
        report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

    mb = stats["total_bytes"] / (1024 * 1024)
    print(
        f"[extract] Done: {stats['total_files']} files ({mb:.2f} MiB), "
        f"{stats['crlf_converted']} CRLF->LF normalized, "
        f"{stats['includes_normalized']} files with #include normalized, "
        f"{stats['skipped_excluded']} excluded by rules."
    )
    for g in selected_groups:
        gs = stats["by_group"][g]
        print(f"  - {g:16s}: {gs['files']:4d} files, {gs['bytes'] / (1024 * 1024):5.2f} MiB")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
