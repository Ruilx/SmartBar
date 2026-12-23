import argparse
import struct
from pathlib import Path


CFG_SLOT_SIZE = 32 * 1024
SCENE_SLOT_SIZE = 64 * 1024
SCENE_SLOT_HEADER_SIZE = 20
SCENE_RECORD_SIZE = 3104
SCENE_COUNT = 16
SPRITE_SLOT_SIZE = 128
CFG_SLOT_SIZE = 32 * 1024
SCENE_SLOT_SIZE = 64 * 1024
SCENE_PAYLOAD_SIZE = SCENE_RECORD_SIZE * SCENE_COUNT

SBC1 = 0x31434253
SBS1 = 0x31534253
SCENE_REC_MAGIC = 0x5352
SCENE_VALID_FALSE = 0
SCENE_VALID_TRUE = 1


def crc32_ieee(data: bytes) -> int:
    crc = 0xFFFFFFFF
    for value in data:
        crc ^= value
        for _ in range(8):
            crc = (crc >> 1) ^ 0xEDB88320 if crc & 1 else crc >> 1
    return (crc ^ 0xFFFFFFFF) & 0xFFFFFFFF


def crc32_skip_field(data: bytes, field_offset: int, field_length: int) -> int:
    chunk = data[:field_offset] + bytes(field_length) + data[field_offset + field_length:]
    return crc32_ieee(chunk)


def slot_header(magic: int, seq: int, payload_len: int, payload: bytes) -> bytes:
    header = bytearray(SCENE_SLOT_HEADER_SIZE)
    struct.pack_into("<I", header, 0, magic)
    struct.pack_into("<H", header, 4, 1)
    struct.pack_into("<H", header, 6, SCENE_SLOT_HEADER_SIZE)
    struct.pack_into("<I", header, 8, seq)
    struct.pack_into("<I", header, 12, payload_len)
    struct.pack_into("<I", header, 16, 0)
    crc_data = bytes(header[:16]) + payload
    crc = crc32_ieee(crc_data)
    struct.pack_into("<I", header, 16, crc)
    return bytes(header)


def build_cfg_slot(seq: int) -> bytes:
    payload = bytearray(CFG_SLOT_SIZE - 20)
    payload[16:18] = struct.pack("<H", 0)
    payload[18] = 0
    payload[19] = 0
    name = "SmartBar".encode("utf-8")
    payload[20:20 + len(name)] = name
    payload[36] = 200
    payload[37] = 0x80
    payload[39] = 5
    payload[84] = 0
    payload[85:100] = bytes(15)
    return slot_header(SBC1, seq, 100, bytes(payload[:100])) + bytes(payload)


def build_sprite_def(slot: int,
                     type_id: int,
                     text: str = "",
                     numeric_decimals: int = 0,
                     fmt_mode: int = 0,
                     proc_id: int = 0) -> bytes:
    payload = bytearray(SPRITE_SLOT_SIZE)
    payload[0] = type_id
    payload[1] = 0
    payload[2] = 1 if type_id in (1, 2, 3, 4) else 0
    payload[3] = 0
    struct.pack_into("<HH", payload, 4, 142, 32)
    struct.pack_into("<HH", payload, 8, 0xFFFF, 0)

    if type_id == 1:
        payload[12] = 0
        text_bytes = text.encode("utf-8")
        payload[13:13 + len(text_bytes)] = text_bytes
    elif type_id == 4:
        payload[12] = 12
        payload[13] = 0
        payload[14] = 12
        payload[15] = 18

    struct.pack_into("<I", payload, 120, 0)
    struct.pack_into("<I", payload, 124, 0)
    def_crc = crc32_skip_field(bytes(payload), 124, 4)
    struct.pack_into("<I", payload, 124, def_crc)
    return bytes(payload)


def build_scene_record() -> bytes:
    record = bytearray(SCENE_RECORD_SIZE)
    record[0] = 0
    record[1] = 0
    struct.pack_into("<H", record, 2, 0xFFFF)
    struct.pack_into("<H", record, 4, SCENE_REC_MAGIC)
    struct.pack_into("<I", record, 6, 0)
    record[10] = SCENE_VALID_TRUE

    relation = bytearray(MAX_RELATION := 64 * 40)
    for i in range(64):
        struct.pack_into("<H", relation, i * 40, 0xFFFF)
        relation[i * 40 + 2] = 0
        relation[i * 40 + 3] = 0
        struct.pack_into("<h", relation, i * 40 + 4, 0)
        struct.pack_into("<h", relation, i * 40 + 6, 0)

    def relation_at(i: int,
                    def_slot: int,
                    x: int,
                    y: int,
                    present_kind: str,
                    text: str = "",
                    decimals: int = 0,
                    src: int = 0,
                    ch: int = 0) -> None:
        off = i * 40
        struct.pack_into("<H", relation, off, def_slot)
        relation[off + 2] = 0
        relation[off + 3] = 0
        struct.pack_into("<h", relation, off + 4, x)
        struct.pack_into("<h", relation, off + 6, y)
        if present_kind == "text":
            text_bytes = text.encode("utf-8")
            struct.pack_into("<H", relation, off + 8, 0xFFFF)
            struct.pack_into("<H", relation, off + 10, 0x0000)
            relation[off + 12] = len(text_bytes)
            relation[off + 13:off + 13 + len(text_bytes)] = text_bytes
        elif present_kind == "glyph":
            relation[off + 8] = src
            relation[off + 9] = ch
            relation[off + 10] = 1
            relation[off + 11] = decimals
            relation[off + 12] = 16
            relation[off + 13] = 0
            struct.pack_into("<i", relation, off + 14, -5000)
            struct.pack_into("<i", relation, off + 18, 12500)
            relation[off + 22] = 0

    relation_at(0, 0, 10, 10, "text", "TEMP")
    relation_at(1, 1, 50, 10, "glyph", decimals=1)
    relation_at(2, 2, 82, 10, "glyph")
    relation_at(3, 3, 10, 100, "text", "RH")
    relation_at(4, 4, 50, 100, "glyph", decimals=1)

    record[32:32 + 2560] = relation
    record[32 + 2560:32 + 2560 + 512] = bytes(512)

    rec_crc = crc32_skip_field(bytes(record), 6, 4)
    struct.pack_into("<I", record, 6, rec_crc)
    return bytes(record)


def build_scene_payload() -> bytes:
    payload = bytearray(SCENE_PAYLOAD_SIZE if False else SCENE_RECORD_SIZE * SCENE_COUNT)
    record = build_scene_record()
    for i in range(SCENE_COUNT):
        payload[i * SCENE_RECORD_SIZE:(i + 1) * SCENE_RECORD_SIZE] = record
    return bytes(payload)


def build_flash_image() -> bytes:
    image = bytearray(8 * 1024 * 1024)
    cfg_a = build_cfg_slot(1)
    cfg_b = build_cfg_slot(2)
    scene_payload = build_scene_payload()
    scene_a = slot_header(SBS1, 1, len(scene_payload), scene_payload) + scene_payload
    scene_b = slot_header(SBS1, 2, len(scene_payload), scene_payload) + scene_payload

    image[0:len(cfg_a)] = cfg_a
    image[0x8000:0x8000 + len(cfg_b)] = cfg_b
    image[0x020000:0x020000 + len(scene_a)] = scene_a
    image[0x030000:0x030000 + len(scene_b)] = scene_b

    def_slot_defs = [
        build_sprite_def(0, 1, "TEMP"),
        build_sprite_def(1, 4),
        build_sprite_def(2, 4),
        build_sprite_def(3, 1, "RH"),
        build_sprite_def(4, 4),
    ]
    for i, sprite_def in enumerate(def_slot_defs):
        offset = 0x100000 + i * SPRITE_SLOT_SIZE
        image[offset:offset + SPRITE_SLOT_SIZE] = sprite_def

    return bytes(image)


def emit_c_header(image: bytes, output: Path) -> None:
    output.parent.mkdir(parents=True, exist_ok=True)
    cfg_a = image[0:CFG_SLOT_SIZE]
    cfg_b = image[0x8000:0x8000 + CFG_SLOT_SIZE]
    scene_a = image[0x020000:0x020000 + SCENE_SLOT_SIZE]
    scene_b = image[0x030000:0x030000 + SCENE_SLOT_SIZE]
    defs = image[0x100000:0x100000 + 5 * SPRITE_SLOT_SIZE]
    lines = [
        "#ifndef SMARTBAR_FLASH_PRIMER_H",
        "#define SMARTBAR_FLASH_PRIMER_H",
        "",
        "#include <stdint.h>",
        "",
        f"#define FLASH_PRIMER_IMAGE_SIZE {len(image)}u",
        f"#define CFG_SLOT_A_SIZE {len(cfg_a)}u",
        f"#define CFG_SLOT_B_SIZE {len(cfg_b)}u",
        f"#define SCENE_SLOT_A_SIZE {len(scene_a)}u",
        f"#define SCENE_SLOT_B_SIZE {len(scene_b)}u",
        f"#define SPRITE_DEFS_SIZE {len(defs)}u",
        "static const uint8_t g_cfg_slot_a[CFG_SLOT_A_SIZE] = {",
    ]
    for i in range(0, len(cfg_a), 16):
        chunk = cfg_a[i:i + 16]
        line = "    " + ", ".join(f"0x{value:02X}" for value in chunk) + ","
        lines.append(line)
    lines.extend(["};", "", "static const uint8_t g_cfg_slot_b[CFG_SLOT_B_SIZE] = {"])
    for i in range(0, len(cfg_b), 16):
        chunk = cfg_b[i:i + 16]
        line = "    " + ", ".join(f"0x{value:02X}" for value in chunk) + ","
        lines.append(line)
    lines.extend(["};", "", "static const uint8_t g_scene_slot_a[SCENE_SLOT_A_SIZE] = {"])
    for i in range(0, len(scene_a), 16):
        chunk = scene_a[i:i + 16]
        line = "    " + ", ".join(f"0x{value:02X}" for value in chunk) + ","
        lines.append(line)
    lines.extend(["};", "", "static const uint8_t g_scene_slot_b[SCENE_SLOT_B_SIZE] = {"])
    for i in range(0, len(scene_b), 16):
        chunk = scene_b[i:i + 16]
        line = "    " + ", ".join(f"0x{value:02X}" for value in chunk) + ","
        lines.append(line)
    lines.extend(["};", "", "static const uint8_t g_sprite_defs[SPRITE_DEFS_SIZE] = {"])
    for i in range(0, len(defs), 16):
        chunk = defs[i:i + 16]
        line = "    " + ", ".join(f"0x{value:02X}" for value in chunk) + ","
        lines.append(line)
    lines.extend(["};", "", "#endif"])
    output.write_text("\n".join(lines), encoding="ascii")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--bin", default="software/tests/flash_primer.bin")
    parser.add_argument("--header", default="software/tests/board/flash_primer.h")
    args = parser.parse_args()

    image = build_flash_image()
    bin_path = Path(args.bin)
    bin_path.parent.mkdir(parents=True, exist_ok=True)
    bin_path.write_bytes(image)
    emit_c_header(image, Path(args.header))
    print(f"wrote {bin_path} ({len(image)} bytes)")


if __name__ == "__main__":
    main()
