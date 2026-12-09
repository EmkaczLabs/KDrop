#!/usr/bin/env python3
"""Validate KDrop gettext catalogs (po/kdrop.pot, po/en.po, po/pl.po).

Checks:
- Valid catalog entries, no fuzzy markers, no untranslated entries, no duplicates.
- Exact key parity between po/kdrop.pot and each language catalog.
- Placeholder multiset parity (%1..%99, %L1..%L99, %n, escaped %%).
- English catalog identity: every singular msgstr must equal msgid, and plural
  forms must preserve %n and all numbered placeholders.
"""

from __future__ import annotations

import pathlib
import re
import sys
from dataclasses import dataclass

PLACEHOLDER_RE = re.compile(r"%%|%(?:L?\d+|n)")


@dataclass(frozen=True)
class Entry:
    context: str
    msgid: str
    msgid_plural: str | None
    msgstrs: dict[int, str]
    fuzzy: bool
    obsolete: bool


def unescape_po(raw: str) -> str:
    out: list[str] = []
    i = 0
    while i < len(raw):
        ch = raw[i]
        if ch == "\\" and i + 1 < len(raw):
            nxt = raw[i + 1]
            if nxt == "n":
                out.append("\n")
            elif nxt == "t":
                out.append("\t")
            elif nxt == "r":
                out.append("\r")
            elif nxt == '"':
                out.append('"')
            elif nxt == "\\":
                out.append("\\")
            else:
                out.append("\\" + nxt)
            i += 2
        else:
            out.append(ch)
            i += 1
    return "".join(out)


def parse_quoted_block(lines: list[str], start: int, prefix: str) -> tuple[str, int]:
    first = lines[start][len(prefix) :].strip()
    parts = [unescape_po(first[1:-1])]
    idx = start + 1
    while idx < len(lines) and lines[idx].startswith('"'):
        parts.append(unescape_po(lines[idx].strip()[1:-1]))
        idx += 1
    return "".join(parts), idx


def parse_po(path: pathlib.Path) -> tuple[str, list[Entry]]:
    text = path.read_text(encoding="utf-8")
    blocks = [b for b in text.split("\n\n") if b.strip()]
    header = blocks[0] if blocks else ""
    entries: list[Entry] = []

    for block in blocks[1:]:
        lines = block.splitlines()
        obsolete = all(l.startswith("#~") or l.startswith("#") or not l.strip() for l in lines)
        fuzzy = any(l.startswith("#,") and "fuzzy" in l for l in lines)
        if obsolete:
            entries.append(Entry("", "", None, {}, fuzzy, True))
            continue

        context = ""
        msgid = ""
        msgid_plural: str | None = None
        msgstrs: dict[int, str] = {}

        i = 0
        while i < len(lines):
            line = lines[i]
            if line.startswith("#"):
                i += 1
                continue
            if line.startswith("msgctxt "):
                context, i = parse_quoted_block(lines, i, "msgctxt ")
            elif line.startswith("msgid "):
                msgid, i = parse_quoted_block(lines, i, "msgid ")
            elif line.startswith("msgid_plural "):
                msgid_plural, i = parse_quoted_block(lines, i, "msgid_plural ")
            elif line.startswith("msgstr "):
                val, i = parse_quoted_block(lines, i, "msgstr ")
                msgstrs[0] = val
            elif line.startswith("msgstr["):
                m = re.match(r"msgstr\[(\d+)\]\s+", line)
                if not m:
                    raise ValueError(f"{path}: malformed plural msgstr line: {line}")
                idx_num = int(m.group(1))
                val, i = parse_quoted_block(lines, i, m.group(0))
                msgstrs[idx_num] = val
            else:
                raise ValueError(f"{path}: unexpected line: {line}")

        entries.append(Entry(context, msgid, msgid_plural, msgstrs, fuzzy, False))

    return header, entries


def extract_placeholders(text: str) -> list[str]:
    return sorted(tok for tok in PLACEHOLDER_RE.findall(text) if tok != "%%")


def validate_catalogs(po_dir: pathlib.Path) -> list[str]:
    errors: list[str] = []
    pot_path = po_dir / "kdrop.pot"
    _, pot_entries = parse_po(pot_path)
    pot_keys: dict[tuple[str, str], Entry] = {}
    for entry in pot_entries:
        if entry.obsolete:
            errors.append(f"{pot_path.name}: contains obsolete entry")
            continue
        key = (entry.context, entry.msgid)
        if key in pot_keys:
            errors.append(f"{pot_path.name}: duplicate key {key!r}")
        pot_keys[key] = entry

    for lang, expected_plurals in (("en", 2), ("pl", 3)):
        path = po_dir / f"{lang}.po"
        _, entries = parse_po(path)
        seen: set[tuple[str, str]] = set()
        for entry in entries:
            if entry.obsolete:
                errors.append(f"{path.name}: contains obsolete #~ entry")
                continue
            if entry.fuzzy:
                errors.append(f"{path.name}: fuzzy entry [{entry.context}] {entry.msgid!r}")
            key = (entry.context, entry.msgid)
            if key in seen:
                errors.append(f"{path.name}: duplicate key {key!r}")
            seen.add(key)

            if entry.msgid_plural is not None:
                if len(entry.msgstrs) != expected_plurals:
                    errors.append(
                        f"{path.name}: plural count {len(entry.msgstrs)} != {expected_plurals} for [{entry.context}] {entry.msgid!r}"
                    )
                src_phs = extract_placeholders(entry.msgid)
                for p_idx in range(expected_plurals):
                    val = entry.msgstrs.get(p_idx, "")
                    if not val:
                        errors.append(f"{path.name}: empty msgstr[{p_idx}] for [{entry.context}] {entry.msgid!r}")
                    elif extract_placeholders(val) != src_phs:
                        errors.append(
                            f"{path.name}: placeholder mismatch in msgstr[{p_idx}] for [{entry.context}] {entry.msgid!r}: {extract_placeholders(val)} != {src_phs}"
                        )
            else:
                val = entry.msgstrs.get(0, "")
                if not val:
                    errors.append(f"{path.name}: untranslated [{entry.context}] {entry.msgid!r}")
                elif extract_placeholders(val) != extract_placeholders(entry.msgid):
                    errors.append(
                        f"{path.name}: placeholder mismatch for [{entry.context}] {entry.msgid!r}: {extract_placeholders(val)} != {extract_placeholders(entry.msgid)}"
                    )
                if lang == "en" and val != entry.msgid:
                    errors.append(
                        f"{path.name}: English msgstr != msgid for [{entry.context}] {entry.msgid!r} -> {val!r}"
                    )

        missing = set(pot_keys) - seen
        extra = seen - set(pot_keys)
        for key in sorted(missing):
            errors.append(f"{path.name}: missing pot key {key!r}")
        for key in sorted(extra):
            errors.append(f"{path.name}: extra key not in pot {key!r}")

    return errors


def main() -> int:
    po_dir = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path("po")
    errors = validate_catalogs(po_dir)
    if errors:
        for err in errors[:30]:
            print(err, file=sys.stderr)
        if len(errors) > 30:
            print(f"... and {len(errors) - 30} more errors", file=sys.stderr)
        return 1
    print(f"Localization catalogs in {po_dir} validated successfully.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
