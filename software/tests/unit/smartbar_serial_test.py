import sys
import unittest

sys.path.insert(0, str(__file__).rsplit("software", 1)[0] + "software/tools")

from smartbar_serial import crc16_ccitt_false, make_frame, rgb565


class SerialFrameTest(unittest.TestCase):
    def test_ping_frame(self):
        frame = make_frame(0x00, 1)
        self.assertEqual(frame[:2], b"\xaa\x55")
        self.assertEqual(frame[2], 0x00)
        self.assertEqual(frame[3:5], b"\x00\x00")
        self.assertEqual(frame[5], 1)
        self.assertEqual(
            int.from_bytes(frame[-2:], "little"),
            crc16_ccitt_false(frame[:-2]),
        )

    def test_crc_vector(self):
        self.assertEqual(crc16_ccitt_false(b"123456789"), 0x29B1)

    def test_disp_rgb565_wire_is_msb_first(self):
        red = rgb565("red")
        self.assertEqual(red.to_bytes(2, "big"), b"\xf8\x00")
        disp_pixels = red.to_bytes(2, "big") * 2
        self.assertEqual(disp_pixels, b"\xf8\x00\xf8\x00")


if __name__ == "__main__":
    unittest.main()
