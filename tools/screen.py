"""Записать ровно один необработанный кадр RGBA от устройства Peka."""

import struct
import zlib


def write_png(path, data, width=320, height=200):
    if len(data) != width * height * 4:
        raise ValueError(f"Неправильный размер кадра {len(data)}")

    def chunk(tag, payload):
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", zlib.crc32(tag+payload))

    head = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    stride = width*4
    rows = b"".join(b"\0" + data[i:i+stride] for i in range(0, len(data), stride))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", head) +
                     chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))
