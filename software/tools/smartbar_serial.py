import argparse
import sys
import time

try:
    import serial
except ImportError:
    print("pyserial is required: install it in the project venv")
    sys.exit(2)


SOF = b"\xaa\x55"
CMD_PING = 0x00
CMD_CAP = 0x01
CMD_DISP_RECT = 0x10
CMD_SCENE_SWITCH = 0x20
CMD_SCENE_SET_VALUE = 0x21
CMD_SCENE_REFRESH = 0x22
CMD_SCENE_SET_GLYPHS = 0x23
CMD_SCENE_SET_TEXT = 0x24
CMD_REPORT_ACK = 0xF0
CMD_REPORT_NACK = 0xF1

ERR_NAMES = {
    0: "ERR_OK",
    1: "ERR_BAD_FRAME",
    2: "ERR_UNKNOWN_CMD",
    3: "ERR_BAD_ARG",
    4: "ERR_BUSY",
    5: "ERR_FLASH",
    6: "ERR_CRC_MISMATCH",
    7: "ERR_NOT_FOUND",
    8: "ERR_NO_SPACE",
    9: "ERR_NOT_READY",
    10: "ERR_UNAUTH",
    11: "ERR_AUTH_LOCKED",
}


def crc16_ccitt_false(data: bytes) -> int:
    crc = 0xFFFF
    for value in data:
        crc ^= value << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def make_frame(cmd: int, seq: int, payload: bytes = b"") -> bytes:
    header = SOF + bytes((cmd,)) + len(payload).to_bytes(2, "little") + bytes((seq,))
    crc = crc16_ccitt_false(header + payload)
    return header + payload + crc.to_bytes(2, "little")


def read_exact(stream, length: int, timeout_s: float = 1.0) -> bytes:
    end = time.monotonic() + timeout_s
    data = bytearray()
    while len(data) < length:
        if time.monotonic() >= end:
            break
        chunk = stream.read(length - len(data))
        if chunk:
            data.extend(chunk)
    return bytes(data)


def find_frame(stream, timeout_s: float = 2.0):
    end = time.monotonic() + timeout_s
    buffer = bytearray()
    while time.monotonic() < end:
        chunk = stream.read(64)
        if not chunk:
            continue
        buffer.extend(chunk)
        while len(buffer) >= 8:
            if len(buffer) >= 2 and buffer[:2] != bytearray(SOF):
                buffer.pop(0)
                continue
            if len(buffer) < 6:
                break
            payload_len = int.from_bytes(buffer[3:5], "little")
            frame_len = 6 + payload_len + 2
            if len(buffer) < frame_len:
                break
            frame = bytes(buffer[:frame_len])
            del buffer[:frame_len]
            covered = frame[:-2]
            actual_crc = int.from_bytes(frame[-2:], "little")
            expected_crc = crc16_ccitt_false(covered)
            if actual_crc != expected_crc:
                continue
            return frame
    return None


def decode_ack(frame: bytes):
    cmd = frame[2]
    seq = frame[5]
    payload_len = int.from_bytes(frame[3:5], "little")
    payload = frame[6:6 + payload_len]
    if payload_len < 2:
        return cmd, seq, None, payload
    echo_seq = payload[0]
    err = payload[1]
    body = payload[2:]
    return cmd, echo_seq, err, body


def decode_cap(body: bytes):
    if len(body) < 25:
        return "invalid CAP body"
    protocol_ver = int.from_bytes(body[0:2], "little")
    firmware_ver = int.from_bytes(body[2:6], "little")
    bootloader_ver = int.from_bytes(body[6:10], "little")
    product_id = int.from_bytes(body[10:12], "little")
    capability_flags = int.from_bytes(body[12:16], "little")
    screen_w = int.from_bytes(body[16:18], "little")
    screen_h = int.from_bytes(body[18:20], "little")
    pool_free_bytes = int.from_bytes(body[20:24], "little")
    auth_state = body[24]
    return {
        "protocol_ver": f"0x{protocol_ver:04X}",
        "firmware_ver": firmware_ver,
        "bootloader_ver": bootloader_ver,
        "product_id": f"0x{product_id:04X}",
        "capability_flags": f"0x{capability_flags:08X}",
        "screen": f"{screen_w}x{screen_h}",
        "pool_free_bytes": pool_free_bytes,
        "auth_state": auth_state,
    }


def rgb565(name: str) -> int:
    colors = {
        "red": 0xF800,
        "green": 0x07E0,
        "blue": 0x001F,
        "white": 0xFFFF,
        "black": 0x0000,
        "yellow": 0xFFE0,
    }
    if name.lower() not in colors:
        raise argparse.ArgumentTypeError(
            "color must be red, green, blue, white, black or yellow"
        )
    return colors[name.lower()]


def build_disp_payload(args) -> bytes:
    width = args.width
    height = args.height
    if width <= 0 or height <= 0:
        raise ValueError("width and height must be positive")
    if width > 142 or height > 428:
        raise ValueError("rectangle exceeds 142x428")
    data_len = width * height * 2
    if data_len > 228:
        raise ValueError("pixel data exceeds 228 bytes")

    payload = bytearray()
    payload.extend(args.x.to_bytes(2, "little"))
    payload.extend(args.y.to_bytes(2, "little"))
    payload.extend(width.to_bytes(2, "little"))
    payload.extend(height.to_bytes(2, "little"))
    payload.append(1)
    payload.extend(data_len.to_bytes(2, "little"))

    color = rgb565(args.color)
    for _ in range(width * height):
        # Pixel wire bytes follow the same MSB-first RGB565 order used by the
        # LCD test firmware: red=F800 is transmitted as F8 00.
        payload.extend(color.to_bytes(2, "big"))
    return bytes(payload)


def open_serial(port: str, baud: int):
    return serial.Serial(port, baud, timeout=0.05)


def main():
    parser = argparse.ArgumentParser(
        description="Send SmartBar binary protocol frames over USB CDC."
    )
    parser.add_argument("port", help="COM port, for example COM4")
    parser.add_argument("--baud", type=int, default=115200)
    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("ping")
    sub.add_parser("cap")

    disp = sub.add_parser("disp")
    disp.add_argument("x", type=int)
    disp.add_argument("y", type=int)
    disp.add_argument("width", type=int)
    disp.add_argument("height", type=int)
    disp.add_argument("color")
 
    scene_switch = sub.add_parser("scene-switch")
    scene_switch.add_argument("scene_id", type=int)

    sub.add_parser("scene-refresh")

    set_value = sub.add_parser("set-value")
    set_value.add_argument("sprite_id", type=int)
    set_value.add_argument("value", type=int)

    set_glyphs = sub.add_parser("set-glyphs")
    set_glyphs.add_argument("sprite_id", type=int)
    set_glyphs.add_argument("indices", nargs="+", type=int)

    set_text = sub.add_parser("set-text")
    set_text.add_argument("sprite_id", type=int)
    set_text.add_argument("text")

    args = parser.parse_args()

    try:
        with open_serial(args.port, args.baud) as stream:
            seq = 1
            if args.command == "ping":
                frame = make_frame(CMD_PING, seq)
                print("TX:", frame.hex(" "))
            elif args.command == "cap":
                frame = make_frame(CMD_CAP, seq)
                print("TX:", frame.hex(" "))
            elif args.command == "disp":
                payload = build_disp_payload(args)
                frame = make_frame(CMD_DISP_RECT, seq, payload)
                print("TX:", frame.hex(" "))
            elif args.command == "scene-switch":
                if args.scene_id < 0 or args.scene_id > 15:
                    raise ValueError("scene_id must be 0..15")
                frame = make_frame(CMD_SCENE_SWITCH, seq,
                                   bytes((args.scene_id,)))
                print("TX:", frame.hex(" "))
            elif args.command == "scene-refresh":
                frame = make_frame(CMD_SCENE_REFRESH, seq)
                print("TX:", frame.hex(" "))
            elif args.command == "set-value":
                if args.sprite_id < 0 or args.sprite_id > 63:
                    raise ValueError("sprite_id must be 0..63")
                payload = bytes((args.sprite_id, 0)) + \
                    args.value.to_bytes(4, "little", signed=True)
                frame = make_frame(CMD_SCENE_SET_VALUE, seq, payload)
                print("TX:", frame.hex(" "))
            elif args.command == "set-glyphs":
                if args.sprite_id < 0 or args.sprite_id > 63:
                    raise ValueError("sprite_id must be 0..63")
                if len(args.indices) > 16:
                    raise ValueError("indices must contain at most 16 glyphs")
                if any(index < 0 or index > 255 for index in args.indices):
                    raise ValueError("glyph indices must be 0..255")
                payload = bytes((args.sprite_id, len(args.indices))) + \
                    bytes(args.indices)
                frame = make_frame(CMD_SCENE_SET_GLYPHS, seq, payload)
                print("TX:", frame.hex(" "))
            elif args.command == "set-text":
                if args.sprite_id < 0 or args.sprite_id > 63:
                    raise ValueError("sprite_id must be 0..63")
                encoded = args.text.encode("utf-8")
                if len(encoded) > 23:
                    raise ValueError("UTF-8 text exceeds 23 bytes")
                payload = bytes((args.sprite_id, len(encoded))) + encoded
                frame = make_frame(CMD_SCENE_SET_TEXT, seq, payload)
                print("TX:", frame.hex(" "))

            stream.reset_input_buffer()
            stream.write(frame)
            stream.flush()

            response = find_frame(stream, 2.0)
            if response is None:
                print("RX: timeout")
                return 1
            cmd, echo_seq, err, body = decode_ack(response)
            print("RX:", response.hex(" "))
            print(
                "ACK:",
                "F0" if cmd == CMD_REPORT_ACK else "F1",
                "echo_seq=", echo_seq,
                "err=", ERR_NAMES.get(err, hex(err)) if err is not None else "n/a",
            )
            if args.command == "cap" and err == 0:
                print(decode_cap(body))
            return 0
    except serial.SerialException as exc:
        print(f"serial error: {exc}")
        return 2
    except (argparse.ArgumentTypeError, ValueError) as exc:
        print(f"argument error: {exc}")
        return 3


if __name__ == "__main__":
    raise SystemExit(main())
