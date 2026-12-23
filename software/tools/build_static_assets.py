#!/usr/bin/env python3
"""Build CH582F builtin image assets and the GLYPH1 clock sheet."""

from __future__ import annotations

import json
import struct
from collections import Counter
from pathlib import Path
from typing import Iterable


LCD_WIDTH = 142
LCD_HEIGHT = 428
MONO_ROW_BYTES = (LCD_WIDTH + 7) // 8
GLYPH_WIDTH = 540
GLYPH_HEIGHT = 85
GLYPH_FRAME_WIDTH = 45
GLYPH_FRAME_HEIGHT = 85
GLYPH_FRAME_COUNT = 12

# ---------------------------------------------------------------------------
# MONO1_RLE_PAL2 格式常量，必须与 src/bsp/builtin_rle_codec.h 逐字节同口径
# ---------------------------------------------------------------------------
RLE_HEADER_SIZE = 5
RLE_FLAG_FIRST = 0x01
RLE_RESERVED_MASK = 0xFE
RLE_VARINT_MAX_SHIFT = 21
PIXEL_TOTAL = LCD_WIDTH * LCD_HEIGHT


def paeth(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def read_png(path: Path) -> tuple[int, int, list[tuple[int, int, int, int]]]:
    raw = path.read_bytes()
    if raw[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: invalid PNG signature")

    chunks: dict[bytes, list[bytes]] = {}
    offset = 8
    while offset < len(raw):
        length = struct.unpack(">I", raw[offset : offset + 4])[0]
        kind = raw[offset + 4 : offset + 8]
        data = raw[offset + 8 : offset + 8 + length]
        chunks.setdefault(kind, []).append(data)
        offset += 12 + length

    ihdr = chunks[b"IHDR"][0]
    width, height, bit_depth, color_type, compression, filter_method, interlace = struct.unpack(
        ">IIBBBBB", ihdr
    )
    if bit_depth != 8 or compression != 0 or filter_method != 0 or interlace != 0:
        raise ValueError(
            f"{path}: only 8-bit non-interlaced PNG is supported "
            f"(got depth={bit_depth}, color_type={color_type}, interlace={interlace})"
        )
    if color_type not in (2, 3, 6):
        raise ValueError(f"{path}: expected RGB/RGBa or indexed PNG, got color_type={color_type}")

    palette: list[tuple[int, int, int]] = []
    transparency: list[int] = []
    if color_type == 3:
        if b"PLTE" not in chunks:
            raise ValueError(f"{path}: indexed PNG is missing PLTE")
        plte = chunks[b"PLTE"][0]
        if len(plte) % 3 != 0:
            raise ValueError(f"{path}: malformed PNG palette")
        palette = [
            (plte[index], plte[index + 1], plte[index + 2])
            for index in range(0, len(plte), 3)
        ]
        if b"tRNS" in chunks:
            transparency = list(chunks[b"tRNS"][0])

    channels = 1 if color_type == 3 else (4 if color_type == 6 else 3)
    compressed = b"".join(chunks[b"IDAT"])
    import zlib

    scanlines = zlib.decompress(compressed)
    stride = width * channels
    if len(scanlines) != height * (stride + 1):
        raise ValueError(f"{path}: malformed PNG scanline length")

    pixels: list[tuple[int, int, int, int]] = []
    recon = bytearray(stride)
    source_index = 0
    for y in range(height):
        filter_type = scanlines[source_index]
        source_index += 1
        encoded = scanlines[source_index : source_index + stride]
        source_index += stride
        current = bytearray(stride)
        for x in range(stride):
            left = current[x - channels] if x >= channels else 0
            up = recon[x]
            upper_left = recon[x - channels] if x >= channels else 0
            value = encoded[x]
            if filter_type == 0:
                current[x] = value
            elif filter_type == 1:
                current[x] = (value + left) & 0xFF
            elif filter_type == 2:
                current[x] = (value + up) & 0xFF
            elif filter_type == 3:
                current[x] = (value + ((left + up) >> 1)) & 0xFF
            elif filter_type == 4:
                current[x] = (value + paeth(left, up, upper_left)) & 0xFF
            else:
                raise ValueError(f"{path}: unsupported PNG filter {filter_type}")
        recon = current

        for x in range(width):
            base = x * channels
            if color_type == 3:
                palette_index = recon[base]
                if palette_index >= len(palette):
                    raise ValueError(f"{path}: palette index out of range")
                red, green, blue = palette[palette_index]
                alpha = transparency[palette_index] if palette_index < len(transparency) else 255
            else:
                red = recon[base]
                green = recon[base + 1]
                blue = recon[base + 2]
                alpha = recon[base + 3] if channels == 4 else 255
            pixels.append((red, green, blue, alpha))

    return width, height, pixels


def rotate_ccw_90(width: int, height: int, pixels: list[tuple[int, int, int, int]]) -> list[tuple[int, int, int, int]]:
    rotated = [None] * (width * height)
    for source_x in range(width):
        for source_y in range(height):
            dest_x = height - 1 - source_y
            dest_y = source_x
            rotated[dest_y * height + dest_x] = pixels[source_y * width + source_x]
    if any(pixel is None for pixel in rotated):
        raise ValueError("PNG rotation left an empty pixel")
    return rotated  # type: ignore[return-value]


def to_rgb565(red: int, green: int, blue: int) -> int:
    """全链路锁定的 RGB888->RGB565 高位截断口径（D10，无四舍五入）。"""
    return ((red >> 3) << 11) | ((green >> 2) << 5) | (blue >> 3)


def classify_mono1(pixels: list[tuple[int, int, int, int]]) -> list[int]:
    """亮度阈值二值化，规则与历史 MONO1_MSB 资产完全一致：透明或暗=0，亮=1。"""
    bits: list[int] = []
    for red, green, blue, alpha in pixels:
        luminance = (299 * red + 587 * green + 114 * blue) // 1000
        bits.append(1 if (alpha != 0 and luminance >= 128) else 0)
    return bits


def bits_to_mono1(width: int, height: int, bits: list[int]) -> bytes:
    row_bytes = (width + 7) // 8
    if len(bits) != width * height:
        raise ValueError(f"bit count {len(bits)} != {width}x{height}")
    output = bytearray(row_bytes * height)
    for index, bit in enumerate(bits):
        if bit:
            x = index % width
            y = index // width
            output[y * row_bytes + (x >> 3)] |= 1 << (7 - (x & 7))
    return bytes(output)


def pack_mono1(width: int, height: int, pixels: list[tuple[int, int, int, int]]) -> bytes:
    return bits_to_mono1(width, height, classify_mono1(pixels))


def extract_pal2(
    pixels: list[tuple[int, int, int, int]], bits: list[int]
) -> tuple[int, int]:
    """按二值化索引分别统计 RGB565 众数，返回 (bg=索引0, fg=索引1)。

    抗锯齿灰阶已在二值化阶段归并到 0/1；众数保证干净二值图取到美术原色，
    含灰阶图稳定取到黑白主色。任一索引为空（全屏纯色）拒绝构建。
    """
    counts: list[Counter[int]] = [Counter(), Counter()]
    for (red, green, blue, alpha), bit in zip(pixels, bits):
        if alpha == 0:
            continue
        counts[bit][to_rgb565(red, green, blue)] += 1
    if not counts[0] or not counts[1]:
        raise ValueError("MONO1_RLE_PAL2 asset must contain both bg and fg pixels")
    bg_rgb565 = counts[0].most_common(1)[0][0]
    fg_rgb565 = counts[1].most_common(1)[0][0]
    return bg_rgb565, fg_rgb565


def varint7_encode(value: int) -> bytes:
    if value < 0:
        raise ValueError("varint7 only encodes non-negative values")
    output = bytearray()
    while value >= 0x80:
        output.append((value & 0x7F) | 0x80)
        value >>= 7
    output.append(value)
    return bytes(output)


def encode_mono1_rle_pal2(bits: list[int], bg_rgb565: int, fg_rgb565: int) -> bytes:
    if not bits:
        raise ValueError("empty bitmap cannot be encoded")
    first_color = bits[0]
    runs: list[int] = []
    current = first_color
    run_length = 1
    for bit in bits[1:]:
        if bit == current:
            run_length += 1
        else:
            runs.append(run_length)
            current = bit
            run_length = 1
    runs.append(run_length)

    output = bytearray()
    output += struct.pack("<HHB", bg_rgb565, fg_rgb565, first_color & RLE_FLAG_FIRST)
    for length in runs:
        output += varint7_encode(length - 1)
    return bytes(output)


def decode_mono1_rle_pal2(data: bytes, total_pixels: int) -> tuple[int, int, list[int]]:
    """固件 builtin_rle_codec 的 Python 镜像，构建自检与主机 golden 共用。"""
    if total_pixels <= 0 or len(data) < RLE_HEADER_SIZE:
        raise ValueError("bad RLE asset: missing header")
    flags = data[4]
    if flags & RLE_RESERVED_MASK:
        raise ValueError("bad RLE asset: reserved flag bits set")
    bg_rgb565 = struct.unpack_from("<H", data, 0)[0]
    fg_rgb565 = struct.unpack_from("<H", data, 2)[0]
    color = flags & RLE_FLAG_FIRST

    position = RLE_HEADER_SIZE
    bits: list[int] = []
    run_left = 0
    while len(bits) < total_pixels:
        if run_left == 0:
            value = 0
            shift = 0
            while True:
                if position >= len(data) or shift >= RLE_VARINT_MAX_SHIFT:
                    raise ValueError("bad RLE asset: varint overrun")
                byte = data[position]
                position += 1
                value |= (byte & 0x7F) << shift
                shift += 7
                if not (byte & 0x80):
                    break
            run_length = value + 1
            if run_length > total_pixels - len(bits):
                raise ValueError("bad RLE asset: run exceeds frame")
            run_left = run_length
        bits.append(color)
        run_left -= 1
        if run_left == 0:
            color ^= 1

    if run_left != 0 or position != len(data):
        raise ValueError("bad RLE asset: stream not consumed exactly")
    return bg_rgb565, fg_rgb565, bits


def pack_glyph1(path: Path) -> bytes:
    width, height, pixels = read_png(path)
    if (width, height) != (GLYPH_WIDTH, GLYPH_HEIGHT):
        raise ValueError(f"{path}: expected 540x85, got {width}x{height}")
    if GLYPH_WIDTH != GLYPH_FRAME_WIDTH * GLYPH_FRAME_COUNT:
        raise ValueError("GLYPH1 frame geometry is inconsistent")

    return pack_mono1(width, height, pixels)


def crc32_ieee(data: bytes) -> int:
    crc = 0xFFFFFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ (0xEDB88320 if crc & 1 else 0)
    return crc ^ 0xFFFFFFFF


def format_bytes(values: bytes, indent: str = "    ") -> list[str]:
    lines: list[str] = []
    for offset in range(0, len(values), 12):
        chunk = values[offset : offset + 12]
        lines.append(indent + ", ".join(f"0x{byte:02X}" for byte in chunk) + ",")
    return lines


def write_asset_c(output_header: Path, output_source: Path, assets: dict[str, bytes]) -> None:
    data = bytearray()
    offsets: dict[str, int] = {}
    for name in ("booting", "maintenance", "clock", "scene_invalid"):
        offsets[name] = len(data)
        data.extend(assets[name])

    table_entries = [
        (1, offsets["booting"], len(assets["booting"]), crc32_ieee(assets["booting"])),
        (2, offsets["maintenance"], len(assets["maintenance"]), crc32_ieee(assets["maintenance"])),
        (3, offsets["maintenance"], len(assets["maintenance"]), crc32_ieee(assets["maintenance"])),
        (4, offsets["clock"], len(assets["clock"]), crc32_ieee(assets["clock"])),
        (5, offsets["scene_invalid"], len(assets["scene_invalid"]), crc32_ieee(assets["scene_invalid"])),
    ]

    output_header.write_text(
        """#ifndef SMARTBAR_BUILTIN_ASSETS_H
#define SMARTBAR_BUILTIN_ASSETS_H

#include <stdbool.h>
#include <stdint.h>

#define BUILTIN_ASSET_PIXFMT_MONO1_MSB       1u
#define BUILTIN_ASSET_PIXFMT_MONO1_RLE_PAL2  2u

#define BUILTIN_ASSET_ID_BOOT_SPLASH       1u
#define BUILTIN_ASSET_ID_ERROR             2u
#define BUILTIN_ASSET_ID_MAINTENANCE       3u
#define BUILTIN_ASSET_ID_RTC_NEED_SYNC     4u
#define BUILTIN_ASSET_ID_SCENE_LOAD_FAIL   5u

typedef struct __attribute__((packed)) {
    uint16_t asset_id;
    uint16_t pixfmt;
    uint32_t offset;
    uint32_t length;
    uint32_t crc32;
} builtin_asset_entry_t;

typedef struct __attribute__((packed)) {
    uint16_t magic;
    uint16_t version;
    uint16_t count;
    uint16_t reserved16;
} builtin_asset_table_t;

/* MONO1_RLE_PAL2(pixfmt=2) 资产体 5B 头部，布局与 bsp/builtin_rle_codec.h 冻结一致 */
typedef struct __attribute__((packed)) {
    uint16_t bg_rgb565;   /* 索引 0 颜色，u16 小端，上线高字节先发 */
    uint16_t fg_rgb565;   /* 索引 1 颜色，u16 小端，上线高字节先发 */
    uint8_t  flags;       /* bit0=首游程颜色索引，其余位保留为 0 */
} builtin_mono1_rle_header_t;

const builtin_asset_entry_t *builtin_asset_find(uint16_t asset_id);
bool builtin_asset_verify(uint16_t asset_id);
bool builtin_asset_draw(uint16_t asset_id);

#endif
""",
        encoding="utf-8",
    )

    lines = [
        '#include "builtin_assets.h"',
        "",
        '#include "CH58x_common.h"',
        '#include "builtin_rle_codec.h"',
        '#include "nv3007.h"',
        '#include "spi_bus.h"',
        "",
        "#define BUILTIN_ASSET_TABLE_MAGIC 0x4241u",
        "#define BUILTIN_ASSET_TABLE_VERSION 1u",
        "",
    ]

    lines.extend(
        [
            "static const builtin_asset_table_t g_builtin_asset_table = {",
            "    BUILTIN_ASSET_TABLE_MAGIC,",
            "    BUILTIN_ASSET_TABLE_VERSION,",
            "    5u,",
            "    0u",
            "};",
            "",
        ]
    )

    lines.append("static const builtin_asset_entry_t g_builtin_asset_entries[] = {")
    for asset_id, offset, length, crc in table_entries:
        lines.append(
            f"    {{ {asset_id}u, BUILTIN_ASSET_PIXFMT_MONO1_RLE_PAL2, "
            f"{offset}u, {length}u, 0x{crc:08X}u }},"
        )
    lines.extend(["};", ""])

    lines.extend(
        [
            "static const uint8_t g_builtin_asset_data[] = {",
            *format_bytes(bytes(data)),
            "};",
            "",
            "static uint8_t g_builtin_asset_row[LCD_WIDTH * 2u];",
            "",
            "_Static_assert(sizeof(g_builtin_asset_entries) / sizeof(g_builtin_asset_entries[0]) == 5u,",
            '               "builtin asset table must contain exactly 5 entries");',
            "_Static_assert(sizeof(builtin_asset_entry_t) == 16u,",
            '               "builtin_asset_entry_t size changed");',
            "_Static_assert(sizeof(builtin_asset_table_t) == 8u,",
            '               "builtin_asset_table_t size changed");',
            "_Static_assert(sizeof(builtin_mono1_rle_header_t) =="
            " BUILTIN_MONO1_RLE_HEADER_SIZE,",
            '               "MONO1_RLE_PAL2 header must match codec header size");',
            "",
            "const builtin_asset_entry_t *builtin_asset_find(uint16_t asset_id)",
            "{",
            "    for (uint16_t i = 0u; i < g_builtin_asset_table.count; ++i) {",
            "        if (g_builtin_asset_entries[i].asset_id == asset_id) {",
            "            return &g_builtin_asset_entries[i];",
            "        }",
            "    }",
            "    return 0;",
            "}",
            "",
            "static uint32_t builtin_asset_crc32(const uint8_t *data, uint32_t length)",
            "{",
            "    uint32_t crc = 0xFFFFFFFFu;",
            "    for (uint32_t i = 0u; i < length; ++i) {",
            "        crc ^= data[i];",
            "        for (uint8_t bit = 0u; bit < 8u; ++bit) {",
            "            crc = (crc & 1u) != 0u",
            "                      ? (crc >> 1) ^ 0xEDB88320u",
            "                      : crc >> 1;",
            "        }",
            "    }",
            "    return crc ^ 0xFFFFFFFFu;",
            "}",
            "",
            "bool builtin_asset_verify(uint16_t asset_id)",
            "{",
            "    const builtin_asset_entry_t *entry = builtin_asset_find(asset_id);",
            "    if (entry == 0 || entry->offset + entry->length > sizeof(g_builtin_asset_data)) {",
            "        return false;",
            "    }",
            "    return builtin_asset_crc32(&g_builtin_asset_data[entry->offset],",
            "                               entry->length) == entry->crc32;",
            "}",
            "",
            "static bool builtin_asset_draw_mono1_msb(const builtin_asset_entry_t *entry)",
            "{",
            "    for (uint16_t y = 0u; y < LCD_HEIGHT; ++y) {",
            "        const uint32_t row_offset = entry->offset + y * 18u;",
            "        for (uint16_t x = 0u; x < LCD_WIDTH; ++x) {",
            "            const uint8_t packed = g_builtin_asset_data[row_offset + (x >> 3)];",
            "            const bool is_white = (packed & (uint8_t)(1u << (7u - (x & 7u)))) != 0u;",
            "            const uint16_t rgb565 = is_white ? 0xFFFFu : 0x0000u;",
            "            g_builtin_asset_row[x * 2u] = (uint8_t)(rgb565 >> 8);",
            "            g_builtin_asset_row[x * 2u + 1u] = (uint8_t)rgb565;",
            "        }",
            "        GPIOB_SetBits(GPIO_Pin_4);",
            "        GPIOA_ResetBits(GPIO_Pin_12);",
            "        spi_bus_send(g_builtin_asset_row, sizeof(g_builtin_asset_row));",
            "        GPIOA_SetBits(GPIO_Pin_12);",
            "    }",
            "    return true;",
            "}",
            "",
            "static bool builtin_asset_draw_rle_pal2(const builtin_asset_entry_t *entry)",
            "{",
            "    builtin_rle_dec_t dec;",
            "    if (!builtin_rle_dec_open(&dec, &g_builtin_asset_data[entry->offset],",
            "                              entry->length,",
            "                              (uint32_t)LCD_WIDTH * (uint32_t)LCD_HEIGHT)) {",
            "        return false;",
            "    }",
            "",
            "    for (uint16_t y = 0u; y < LCD_HEIGHT; ++y) {",
            "        for (uint16_t x = 0u; x < LCD_WIDTH; ++x) {",
            "            uint16_t rgb565;",
            "            if (!builtin_rle_dec_pixel(&dec, &rgb565)) {",
            "                return false;",
            "            }",
            "            g_builtin_asset_row[x * 2u] = (uint8_t)(rgb565 >> 8);",
            "            g_builtin_asset_row[x * 2u + 1u] = (uint8_t)rgb565;",
            "        }",
            "        GPIOB_SetBits(GPIO_Pin_4);",
            "        GPIOA_ResetBits(GPIO_Pin_12);",
            "        spi_bus_send(g_builtin_asset_row, sizeof(g_builtin_asset_row));",
            "        GPIOA_SetBits(GPIO_Pin_12);",
            "    }",
            "",
            "    return builtin_rle_dec_finish(&dec);",
            "}",
            "",
            "bool builtin_asset_draw(uint16_t asset_id)",
            "{",
            "    const builtin_asset_entry_t *entry = builtin_asset_find(asset_id);",
            "    if (entry == 0 || entry->offset + entry->length > sizeof(g_builtin_asset_data)) {",
            "        return false;",
            "    }",
            "    if (!builtin_asset_verify(asset_id)) {",
            "        return false;",
            "    }",
            "    if (entry->pixfmt != BUILTIN_ASSET_PIXFMT_MONO1_MSB &&",
            "        entry->pixfmt != BUILTIN_ASSET_PIXFMT_MONO1_RLE_PAL2) {",
            "        return false;",
            "    }",
            "    if (entry->pixfmt == BUILTIN_ASSET_PIXFMT_MONO1_MSB &&",
            "        entry->length != ((LCD_WIDTH + 7u) / 8u) * LCD_HEIGHT) {",
            "        return false;",
            "    }",
            "    if (entry->pixfmt == BUILTIN_ASSET_PIXFMT_MONO1_RLE_PAL2 &&",
            "        entry->length < BUILTIN_MONO1_RLE_HEADER_SIZE) {",
            "        return false;",
            "    }",
            "    if (!spi_bus_acquire(SPI_DEVICE_LCD)) {",
            "        return false;",
            "    }",
            "",
            "    nv3007_set_address(0u, 0u, LCD_WIDTH - 1u, LCD_HEIGHT - 1u);",
            "    bool ok = (entry->pixfmt == BUILTIN_ASSET_PIXFMT_MONO1_RLE_PAL2)",
            "                  ? builtin_asset_draw_rle_pal2(entry)",
            "                  : builtin_asset_draw_mono1_msb(entry);",
            "    spi_bus_release(SPI_DEVICE_LCD);",
            "    return ok;",
            "}",
            "",
        ]
    )

    output_source.write_text("\n".join(lines), encoding="utf-8")


def main() -> None:
    repo = Path(__file__).resolve().parents[2]
    assets_dir = repo / "software" / "assets"
    src_dir = repo / "software" / "src" / "bsp"

    asset_names = ("booting", "maintenance", "clock", "scene_invalid")
    packed_assets: dict[str, bytes] = {}
    raw_total = 0
    rle_total = 0
    for name in asset_names:
        source_path = assets_dir / f"{name}.png"
        width, height, pixels = read_png(source_path)
        if (width, height) != (428, 142):
            raise ValueError(f"{source_path}: expected 428x142, got {width}x{height}")
        rotated = rotate_ccw_90(width, height, pixels)

        bits = classify_mono1(rotated)
        if len(bits) != PIXEL_TOTAL:
            raise ValueError(f"{source_path}: expected {PIXEL_TOTAL} pixels, got {len(bits)}")
        mono1 = bits_to_mono1(LCD_WIDTH, LCD_HEIGHT, bits)
        if mono1 != pack_mono1(LCD_WIDTH, LCD_HEIGHT, rotated):
            raise ValueError(f"{source_path}: MONO1 classification regression")

        bg_rgb565, fg_rgb565 = extract_pal2(rotated, bits)
        encoded = encode_mono1_rle_pal2(bits, bg_rgb565, fg_rgb565)
        dec_bg, dec_fg, dec_bits = decode_mono1_rle_pal2(encoded, PIXEL_TOTAL)
        if dec_bits != bits or dec_bg != bg_rgb565 or dec_fg != fg_rgb565:
            raise ValueError(f"{source_path}: RLE round-trip mismatch")
        if bits_to_mono1(LCD_WIDTH, LCD_HEIGHT, dec_bits) != mono1:
            raise ValueError(f"{source_path}: decoded bitmap differs from MONO1 golden")

        packed_assets[name] = encoded
        raw_total += len(mono1)
        rle_total += len(encoded)
        print(
            f"{name}: 428x142 -> 142x428 MONO1 {len(mono1)}B -> "
            f"RLE_PAL2 {len(encoded)}B (bg=0x{bg_rgb565:04X}, fg=0x{fg_rgb565:04X})"
        )

    write_asset_c(
        src_dir / "builtin_assets.h",
        src_dir / "builtin_assets.c",
        packed_assets,
    )
    print(f"builtin assets: MONO1 {raw_total}B -> RLE_PAL2 {rle_total}B "
          f"({rle_total * 100 // raw_total}% of raw)")

    glyph_path = assets_dir / "GLYPH1.png"
    glyph_data = pack_glyph1(glyph_path)
    (assets_dir / "GLYPH1.mono1.bin").write_bytes(glyph_data)
    glyph_manifest = {
        "source": "software/assets/GLYPH1.png",
        "source_size": [GLYPH_WIDTH, GLYPH_HEIGHT],
        "pixfmt": "MONO1_MSB",
        "frame_width": GLYPH_FRAME_WIDTH,
        "frame_height": GLYPH_FRAME_HEIGHT,
        "frame_count": GLYPH_FRAME_COUNT,
        "frame_mapping": [
            "0",
            "1",
            "2",
            "3",
            "4",
            "5",
            "6",
            "7",
            "8",
            "9",
            "minus",
            "dot",
        ],
        "packed_width": GLYPH_WIDTH,
        "packed_height": GLYPH_HEIGHT,
        "packed_bytes": len(glyph_data),
        "packed_file": "software/assets/GLYPH1.mono1.bin",
    }
    (assets_dir / "GLYPH1.json").write_text(
        json.dumps(glyph_manifest, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"GLYPH1: 12x45x85 -> MONO1 {len(glyph_data)} bytes")


if __name__ == "__main__":
    main()
