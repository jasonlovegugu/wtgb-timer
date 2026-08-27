#!/usr/bin/env python3
"""Lock ILI9488 glyph orientation without flashing.

Firmware writes glyphs into a logical buffer; the panel then mirrors Y.
This test compiles the same sampling functions the firmware uses, applies that
MY, and checks the result against:

- CJK packing in font_cjk.h (row0=top, bit15=left)
- well-known 5x7 shapes (F / L / 4)

Wrong X or Y sampling is asserted to score worse, so we stop guessing.
"""

from __future__ import annotations

import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIRMWARE_MAIN = ROOT / "firmware" / "main"
DUMP_C = ROOT / "tools" / "glyph_orient_dump.c"
DISPLAY_C = FIRMWARE_MAIN / "hal_display.c"
ORIENT_H = FIRMWARE_MAIN / "font_orient.h"

CJK_NAMES = {
    0x4E0B: "下",
    0x624B: "手",
    0x626B: "扫",
    0x7528: "用",
    0x914D: "配",
}


def fail(msg: str) -> None:
    print(f"FAIL: {msg}", file=sys.stderr)
    sys.exit(1)


def parse_cjk_header() -> dict[int, list[int]]:
    text = (FIRMWARE_MAIN / "font_cjk.h").read_text(encoding="utf-8")
    glyphs: dict[int, list[int]] = {}
    for match in re.finditer(r"\{ 0x([0-9A-Fa-f]+), \{ ([0-9A-Fx, ]+) \} \}", text):
        cp = int(match.group(1), 16)
        bits = [int(part.strip(), 16) for part in match.group(2).split(",") if part.strip()]
        glyphs[cp] = bits
    return glyphs


def parse_dump(text: str) -> dict[str, list[str]]:
    out: dict[str, list[str]] = {}
    key = None
    rows: list[str] = []
    for line in text.splitlines():
        if line.startswith("ASCII ") or line.startswith("CJK "):
            if key is not None:
                out[key] = rows
            key = line.strip()
            rows = []
            continue
        if key is not None:
            rows.append(line)
    if key is not None:
        out[key] = rows
    return out


def flip_y(rows: list[str]) -> list[str]:
    return list(reversed(rows))


def flip_x(rows: list[str]) -> list[str]:
    return [row[::-1] for row in rows]


def overlap(a: list[str], b: list[str]) -> float:
    if len(a) != len(b) or not a:
        return 0.0
    n = 0
    hit = 0
    for ra, rb in zip(a, b):
        if len(ra) != len(rb):
            return 0.0
        for ca, cb in zip(ra, rb):
            on_a = ca == "#"
            on_b = cb == "#"
            if on_a or on_b:
                n += 1
                if on_a and on_b:
                    hit += 1
    return hit / n if n else 1.0


def packed_to_rows(packed: list[int]) -> list[str]:
    size = len(packed)
    rows = []
    for bits in packed:
        rows.append("".join("#" if bits & (1 << (size - 1 - col)) else "." for col in range(size)))
    return rows


def assert_madctl() -> None:
    src = DISPLAY_C.read_text(encoding="utf-8")
    if "esp_lcd_panel_swap_xy(s_panel, true)" not in src:
        fail("hal_display.c 缺少 swap_xy(true)；改 MADCTL 必须同步改 font_orient.h")
    if "esp_lcd_panel_mirror(s_panel, true, true)" not in src:
        fail("hal_display.c 缺少 mirror(true, true)；改 MADCTL 必须同步改 font_orient.h")


def assert_formula_locked() -> None:
    src = ORIENT_H.read_text(encoding="utf-8")
    if "bits[CJK_GLYPH_SIZE - 1 - gy]" not in src:
        fail("font_orient.h CJK Y 采样已偏离实机锁定值")
    if "1U << (CJK_GLYPH_SIZE - 1 - gx)" not in src:
        fail("font_orient.h CJK X 采样已偏离实机锁定值")
    if "col[gx] & (1U << gy)" not in src:
        fail("font_orient.h ASCII 采样已偏离实机锁定值")


def compile_dump(bin_path: Path) -> None:
    cmd = ["cc", "-I", str(FIRMWARE_MAIN), "-o", str(bin_path), str(DUMP_C)]
    subprocess.check_call(cmd, cwd=ROOT)


def ink(rows: list[str], col: int | None = None, row: int | None = None) -> int:
    total = 0
    for y, line in enumerate(rows):
        if row is not None and y != row:
            continue
        for x, ch in enumerate(line):
            if col is not None and x != col:
                continue
            if ch == "#":
                total += 1
    return total


def check_ascii(screen: dict[str, list[str]]) -> None:
    f = screen["ASCII F"]
    if ink(f, col=0) <= ink(f, col=4):
        fail("F 左右反了：竖笔应在左边")
    if ink(f, row=0) <= ink(f, row=6):
        fail("F 上下反了：横笔应在顶部")
    l = screen["ASCII L"]
    if ink(l, col=0) <= ink(l, col=4):
        fail("L 左右反了：竖笔应在左边")
    if ink(l, row=6) <= ink(l, row=0):
        fail("L 上下反了：横笔应在底部")
    four = screen["ASCII 4"]
    if ink(four, col=3) <= ink(four, col=0):
        fail("4 左右反了：竖笔应偏右")


def check_cjk(buffer: dict[str, list[str]]) -> None:
    glyphs = parse_cjk_header()
    for cp, name in CJK_NAMES.items():
        key = f"CJK {cp:04X}"
        buf = buffer[key]
        screen = flip_y(buf)
        expected = packed_to_rows(glyphs[cp])
        score = overlap(screen, expected)
        x_wrong = overlap(flip_x(screen), expected)
        y_wrong = overlap(buf, expected)
        xy_wrong = overlap(flip_x(buf), expected)
        if score < 0.99:
            fail(f"{name} 与生成器朝向不一致 overlap={score:.3f}")
        if not (score > x_wrong and score > y_wrong and score > xy_wrong):
            fail(
                f"{name} 锁定公式不是唯一最优 "
                f"ok={score:.3f} x={x_wrong:.3f} y={y_wrong:.3f} xy={xy_wrong:.3f}"
            )
        print(f"ok {name} overlap={score:.3f} (x={x_wrong:.3f} y={y_wrong:.3f})")


def main() -> None:
    assert_madctl()
    assert_formula_locked()
    with tempfile.TemporaryDirectory() as tmp:
        bin_path = Path(tmp) / "glyph_orient_dump"
        compile_dump(bin_path)
        text = subprocess.check_output([str(bin_path)], cwd=ROOT).decode("ascii")
    buffer = parse_dump(text)
    screen = {k: flip_y(v) for k, v in buffer.items()}
    check_ascii(screen)
    print("ok ASCII F/L/4")
    check_cjk(buffer)
    print("glyph orientation locked")


if __name__ == "__main__":
    main()
