#!/usr/bin/env python3
"""Build a reproducible Unicode range manifest from GNU Unifont BDF data."""

from __future__ import annotations

import argparse
import gzip
import json
from pathlib import Path


def read_bdf_glyph_sizes(path: Path) -> dict[int, tuple[int, int]]:
    glyphs: dict[int, tuple[int, int]] = {}
    codepoint: int | None = None
    width = 0
    height = 0
    opener = gzip.open if path.suffix == ".gz" else open
    with opener(path, "rt", encoding="utf-8", errors="replace") as source:
        for raw_line in source:
            line = raw_line.strip()
            if line.startswith("ENCODING "):
                codepoint = int(line.split()[1])
            elif line.startswith("BBX "):
                parts = line.split()
                width = int(parts[1])
                height = int(parts[2])
            elif line == "ENDCHAR":
                if codepoint is not None:
                    glyphs[codepoint] = (width, height)
                codepoint = None
    return glyphs


def read_chars(path: Path) -> set[int]:
    result: set[int] = set()
    for char in path.read_text(encoding="utf-8"):
        if char.isspace():
            continue
        result.add(ord(char))
    return result


def bitmap_bytes(glyphs: dict[int, tuple[int, int]], codepoints: set[int]) -> int:
    return sum(
        ((glyphs[codepoint][0] + 7) // 8) * glyphs[codepoint][1]
        for codepoint in codepoints
        if codepoint in glyphs
    )


def merge_ranges(codepoints: set[int]) -> list[list[int]]:
    ranges: list[list[int]] = []
    for codepoint in sorted(codepoints):
        if not ranges or codepoint > ranges[-1][1] + 1:
            ranges.append([codepoint, codepoint])
        else:
            ranges[-1][1] = codepoint
    return ranges


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--bdf", required=True, type=Path)
    parser.add_argument("--charset", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()

    glyphs = read_bdf_glyph_sizes(args.bdf)
    hanzi = read_chars(args.charset)

    baseline = set(hanzi)
    baseline.update(range(0x20, 0x7F))
    baseline.update((0x2103, 0x2109))

    missing = baseline - glyphs.keys()
    payload_bytes = bitmap_bytes(glyphs, baseline)
    bmp = {codepoint for codepoint in hanzi if codepoint <= 0xFFFF}
    supplementary = hanzi - bmp

    manifest = {
        "font": "GNU Unifont",
        "fontVersion": "16.0.04",
        "baseline": {
            "unicode": {
                "ascii": [0x20, 0x7E],
                "celsius": 0x2103,
                "fahrenheit": 0x2109,
                "common_standard_hanzi": "8105.txt",
            },
            "hanzi_count": len(hanzi),
            "hanzi_bmp_count": len(bmp),
            "hanzi_supplementary_count": len(supplementary),
            "candidate_count": len(baseline),
            "missing_count": len(missing),
            "missing_codepoints": [f"U+{codepoint:04X}" for codepoint in sorted(missing)],
            "bitmap_payload_bytes": payload_bytes,
            "font_capacity_bytes": 256 * 1024,
            "remaining_payload_bytes": 256 * 1024 - payload_bytes,
            "index_not_included": True,
        },
        "cjk_punctuation_extension": {
            "unicode_ranges": [[0x3000, 0x303F]],
            "bitmap_payload_bytes": bitmap_bytes(glyphs, set(range(0x3000, 0x3040))),
        },
    }

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(
        f"baseline={len(baseline)} missing={len(missing)} "
        f"bitmap_payload={payload_bytes}B"
    )


if __name__ == "__main__":
    main()
