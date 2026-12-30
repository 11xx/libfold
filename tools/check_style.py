#!/usr/bin/env python3
"""Verify lexical style gates for libfold sources and documentation."""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
C_DIRS = ["include", "src", "tools", "tests", "examples"]
C_EXTS = {".c", ".h", ".cpp"}
PUNCT_EXTS = {".c", ".h", ".cpp", ".md"}
BANNER_RE = re.compile(r"(?:----|====|\*\*\*\*|####)")
FUNC_STATIC_LOCAL_RE = re.compile(r"^\s+static\s+(?!const\b)")
BANNED_CHARS = [
    ("\u2014", "em dash (U+2014)"),
    ("\u00b7", "middle dot (U+00B7)"),
]


def is_generated_table(path: Path) -> bool:
    name = path.name
    return name.startswith("fold_tables_") and name.endswith(".inc")


def check_banned_punctuation(path: Path) -> list[str]:
    errors: list[str] = []
    text = path.read_text(encoding="utf-8")
    rel = path.relative_to(ROOT)
    for idx, line in enumerate(text.splitlines(), start=1):
        for ch, label in BANNED_CHARS:
            if ch in line:
                errors.append(f"{rel}:{idx}: banned punctuation: {label}")
    return errors


def check_c_file(path: Path) -> list[str]:
    errors: list[str] = []
    text = path.read_text(encoding="utf-8")
    rel = path.relative_to(ROOT)

    if text and not text.endswith("\n"):
        errors.append(f"{rel}: missing trailing newline")

    lines = text.splitlines()
    is_public_header = rel.parts[0] == "include"
    check_funcs = rel.suffix in (".c", ".cpp")
    seen_code_or_decl = False
    opening_block_used = False
    in_block_comment = False
    comment_run = 0
    comment_run_start = 0

    brace_depth = 0
    func_start = None
    in_func = False

    for idx, line in enumerate(lines, start=1):
        if "\t" in line:
            errors.append(f"{rel}:{idx}: tab character")
        if line.endswith(" "):
            errors.append(f"{rel}:{idx}: trailing whitespace")
        if len(line) > 120:
            errors.append(f"{rel}:{idx}: line exceeds 120 columns ({len(line)})")

        for ch, label in BANNED_CHARS:
            if ch in line:
                errors.append(f"{rel}:{idx}: banned punctuation: {label}")

        stripped = line.strip()

        is_comment_only = False
        if in_block_comment:
            is_comment_only = True
            if "*/" in stripped:
                in_block_comment = False
        elif stripped.startswith("//"):
            is_comment_only = True
        elif stripped.startswith("/*"):
            is_comment_only = True
            if "*/" not in stripped[2:]:
                in_block_comment = True

        if is_comment_only:
            if BANNER_RE.search(stripped):
                errors.append(f"{rel}:{idx}: ornamental comment banner")
            if comment_run == 0:
                comment_run_start = idx
            comment_run += 1
        else:
            if comment_run > 3:
                allowed_opening = is_public_header and not seen_code_or_decl and not opening_block_used
                if allowed_opening:
                    opening_block_used = True
                else:
                    errors.append(
                        f"{rel}:{comment_run_start}: comment run of {comment_run} lines exceeds limit of 3"
                    )
            comment_run = 0
            if stripped and not stripped.startswith("#ifndef") and not stripped.startswith("#define"):
                seen_code_or_decl = True

        if check_funcs and not is_comment_only:
            if in_func and FUNC_STATIC_LOCAL_RE.match(line):
                errors.append(f"{rel}:{idx}: writable function-local static variable")

            opens = line.count("{")
            closes = line.count("}")
            if (
                brace_depth == 0
                and opens > 0
                and not stripped.startswith(("typedef", "struct", "enum", "union", "static const", "extern", "namespace"))
                and "=" not in stripped.split("{", 1)[0]
            ):
                head = stripped.split("{", 1)[0]
                if "(" in head or ")" in head:
                    in_func = True
                    func_start = idx
            brace_depth += opens - closes
            if in_func and brace_depth == 0:
                func_len = idx - func_start + 1
                if func_len > 100:
                    errors.append(f"{rel}:{func_start}: function length {func_len} exceeds 100 lines")
                in_func = False
                func_start = None

    if comment_run > 3:
        errors.append(f"{rel}:{comment_run_start}: comment run of {comment_run} lines exceeds limit of 3")

    return errors


def main() -> int:
    c_files: list[Path] = []
    for d in C_DIRS:
        base = ROOT / d
        if base.exists():
            for p in sorted(base.rglob("*")):
                if p.is_file() and p.suffix in C_EXTS and not is_generated_table(p):
                    c_files.append(p)

    md_files: list[Path] = []
    for p in sorted(ROOT.rglob("*.md")):
        if p.is_file() and ".git" not in p.parts and "build" not in p.parts:
            md_files.append(p)

    all_errors: list[str] = []
    for path in c_files:
        all_errors.extend(check_c_file(path))
    for path in md_files:
        all_errors.extend(check_banned_punctuation(path))

    if all_errors:
        for err in all_errors:
            print(f"STYLE ERROR: {err}", file=sys.stderr)
        return 1

    print(f"OK: lexical style gates passed ({len(c_files)} C/C++ files, {len(md_files)} Markdown files)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
