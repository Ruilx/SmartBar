import struct
import sys
import unittest
from pathlib import Path

_SOFTWARE = str(__file__).rsplit("software", 1)[0] + "software"
sys.path.insert(0, str(Path(_SOFTWARE) / "tools"))

import build_static_assets as bsa  # noqa: E402

ASSETS = Path(_SOFTWARE) / "assets"


class Rgb565TruncationTest(unittest.TestCase):
    def test_known_colors(self):
        self.assertEqual(bsa.to_rgb565(0, 0, 0), 0x0000)
        self.assertEqual(bsa.to_rgb565(255, 255, 255), 0xFFFF)
        self.assertEqual(bsa.to_rgb565(255, 0, 0), 0xF800)
        self.assertEqual(bsa.to_rgb565(0, 255, 0), 0x07E0)
        self.assertEqual(bsa.to_rgb565(0, 0, 255), 0x001F)

    def test_high_bits_are_dropped_not_rounded(self):
        # 255,128,0：红 31、绿 32（128>>2）、蓝 0，无四舍五入
        self.assertEqual(bsa.to_rgb565(255, 128, 0), 0xFC00)
        # 绿 250>>2=62 而非 63（>=252 才满幅），截断不做四舍五入：0xFFDF
        self.assertEqual(bsa.to_rgb565(249, 250, 251), 0xFFDF)


class Varint7Test(unittest.TestCase):
    def test_boundaries(self):
        cases = {
            0: b"\x00",
            127: b"\x7f",
            128: b"\x80\x01",
            16383: b"\xff\x7f",
            16384: b"\x80\x80\x01",
        }
        for value, expected in cases.items():
            self.assertEqual(bsa.varint7_encode(value), expected)

    def test_max_frame_run(self):
        # 全屏最大游程 60776，run-1=60775 必须 3 字节封顶
        encoded = bsa.varint7_encode(60775)
        self.assertEqual(len(encoded), 3)
        value = 0
        for shift, byte in enumerate(encoded):
            value |= (byte & 0x7F) << (7 * shift)
            self.assertEqual(byte & 0x80, 0x80 if shift < 2 else 0)
        self.assertEqual(value, 60775)


class RleGoldenVectorTest(unittest.TestCase):
    """与 smartbar_builtin_rle_test.c 使用同一批手工字节向量。"""

    def test_encoder_matches_handcrafted_body(self):
        # bg=0x0000 fg=0xF800 first=1；游程 3/5/2 共 10 像素
        bits = [1, 1, 1, 0, 0, 0, 0, 0, 1, 1]
        body = bsa.encode_mono1_rle_pal2(bits, 0x0000, 0xF800)
        self.assertEqual(body, bytes([0x00, 0x00, 0x00, 0xF8, 0x01, 2, 4, 1]))

        bg, fg, decoded = bsa.decode_mono1_rle_pal2(body, 10)
        self.assertEqual((bg, fg), (0x0000, 0xF800))
        self.assertEqual(decoded, bits)

    def test_two_byte_varint_vector(self):
        # 300 像素单游程，run-1=299 -> AB 02
        bits = [0] * 300
        body = bsa.encode_mono1_rle_pal2(bits, 0x07E0, 0x1234)
        self.assertEqual(body[:5], bytes([0xE0, 0x07, 0x34, 0x12, 0x00]))
        self.assertEqual(body[5:], b"\xab\x02")
        bg, fg, decoded = bsa.decode_mono1_rle_pal2(body, 300)
        self.assertEqual((bg, fg), (0x07E0, 0x1234))
        self.assertEqual(decoded, bits)

    def test_corrupt_streams_rejected(self):
        good = bsa.encode_mono1_rle_pal2([1] * 10, 0xFFFF, 0x0000)

        with self.assertRaises(ValueError):
            bsa.decode_mono1_rle_pal2(good[:4], 10)  # 头部过短
        bad_flags = good[:4] + b"\x02" + good[5:]
        with self.assertRaises(ValueError):
            bsa.decode_mono1_rle_pal2(bad_flags, 10)
        with self.assertRaises(ValueError):
            bsa.decode_mono1_rle_pal2(good + b"\x00", 10)  # 尾多字节
        with self.assertRaises(ValueError):
            bsa.decode_mono1_rle_pal2(good, 11)  # 总像素大于流实际容量
        # varint 截断
        with self.assertRaises(ValueError):
            bsa.decode_mono1_rle_pal2(good[:5] + b"\x80", 10)
        # 第 4 个 varint 字节非法
        with self.assertRaises(ValueError):
            bsa.decode_mono1_rle_pal2(good[:5] + b"\x80\x80\x80\x01", 100000)


class PaletteExtractionTest(unittest.TestCase):
    def test_solid_color_is_rejected(self):
        pixels = [(0, 0, 0, 255)] * 16
        bits = bsa.classify_mono1(pixels)
        with self.assertRaises(ValueError):
            bsa.extract_pal2(pixels, bits)

    def test_two_color_palette_uses_actual_rgb565(self):
        # 红底黄字：暗类众数为红 0xF800、亮类众数为黄 0xFFE0
        pixels = [(255, 0, 0, 255)] * 12 + [(255, 255, 0, 255)] * 4
        bits = bsa.classify_mono1(pixels)
        bg, fg = bsa.extract_pal2(pixels, bits)
        self.assertEqual((bg, fg), (0xF800, 0xFFE0))


class RealAssetEndToEndTest(unittest.TestCase):
    def test_all_four_assets_roundtrip_and_shrink(self):
        total_raw = 0
        total_rle = 0
        for name in ("booting", "maintenance", "clock", "scene_invalid"):
            width, height, pixels = bsa.read_png(ASSETS / f"{name}.png")
            self.assertEqual((width, height), (428, 142))
            rotated = bsa.rotate_ccw_90(width, height, pixels)

            bits = bsa.classify_mono1(rotated)
            mono1 = bsa.bits_to_mono1(bsa.LCD_WIDTH, bsa.LCD_HEIGHT, bits)
            self.assertEqual(mono1, bsa.pack_mono1(bsa.LCD_WIDTH, bsa.LCD_HEIGHT, rotated))

            bg, fg = bsa.extract_pal2(rotated, bits)
            self.assertEqual((bg, fg), (0x0000, 0xFFFF))
            encoded = bsa.encode_mono1_rle_pal2(bits, bg, fg)
            dec_bg, dec_fg, dec_bits = bsa.decode_mono1_rle_pal2(
                encoded, bsa.PIXEL_TOTAL
            )
            self.assertEqual((dec_bg, dec_fg), (bg, fg))
            self.assertEqual(dec_bits, bits)
            self.assertEqual(
                bsa.bits_to_mono1(bsa.LCD_WIDTH, bsa.LCD_HEIGHT, dec_bits), mono1
            )

            total_raw += len(mono1)
            total_rle += len(encoded)

        self.assertEqual(total_raw, 30816)
        # 锁定压缩收益：含 5B 色板头不得超过 6 KiB
        self.assertLessEqual(total_rle, 6 * 1024)
        self.assertLess(total_rle, total_raw // 5)


if __name__ == "__main__":
    unittest.main()
