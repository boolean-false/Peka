"""Описание программы внутри свободной части первой страницы d2cc."""

import argparse
from pathlib import Path
import struct

TYPES = ("console", "window", "fullscreen", "tool")
ICONS = ("program", "calc", "clock", "edit", "paint", "image", "sound", "term", "joy", "help", "settings")
DESCRIPTOR = struct.Struct("<4sBBBB56s")
OFFSET = 17 + 16


def describe(path, title, icon="program", kind="window"):
    label = title.encode("utf-8")
    if len(label) > 55 or not title or any(ord(c) < 32 for c in title):
        raise SystemExit("Для названия нужно от 1 до 55 байт UTF-8 без управляющих символов")
    image = bytearray(path.read_bytes())
    if len(image) < 17 or image[:4] != b"D2IR" or image[4] not in (2, 3, 4):
        raise SystemExit(f"Ожидался файл D2IR от d2cc  {path}")
    ram, size = struct.unpack_from("<II", image, 9)
    if size > len(image)-17 or ram < 4096 or size > ram:
        raise SystemExit("Неверный размер программы или её начальных данных")
    end = OFFSET + DESCRIPTOR.size
    if size < end-17:
        image[17+size:17+size] = bytes(end-17-size)
        struct.pack_into("<I", image, 13, end-17)
    info = DESCRIPTOR.pack(b"D2AP", 1, TYPES.index(kind), ICONS.index(icon), 0, label)
    old = image[OFFSET:end]
    if old == info:
        return
    if any(old) and old[:5] != b"D2AP\x01":
        raise SystemExit("Место для описания уже занято данными программы")
    image[OFFSET:end] = info
    path.write_bytes(image)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", type=Path)
    parser.add_argument("--title", required=True)
    parser.add_argument("--kind", choices=TYPES, default="window")
    parser.add_argument("--icon", choices=ICONS, default="program")
    args = parser.parse_args()
    describe(args.program, args.title, args.icon, args.kind)
