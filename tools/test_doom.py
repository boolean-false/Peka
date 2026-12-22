"""Раздельная сборка исходных модулей linuxdoom-1.10 и проверка D2IR без игрового WAD."""

import argparse
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from doom_build import DEFAULT, MODULES, WORK, build, source_tree
from doom_wad import inspect_wad
from project import BUILD, ROOT
from toolchain import build_compiler


def check_directory():
    # Искусственный каталог с маркером карты, палитрой и одним тиком
    header = struct.pack("<4sII", b"IWAD", 3, 12)
    entries = b"".join(struct.pack("<II8s", *row) for row in [
        (0, 0, b"E1M1"), (60, 768, b"PLAYPAL"), (828, 18, b"DEMO1")])
    tape = bytes([109, 2, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 128])
    data = header + entries + bytes(768) + tape
    with tempfile.TemporaryDirectory(dir=WORK) as tmp:
        path = Path(tmp) / "test.wad"
        path.write_bytes(data)
        if inspect_wad(path, "demo1")["ticks"] != 1:
            raise SystemExit("Неверная длина записи")
        for invalid in [data[:11], b"PWAD" + data[4:], data[:8] + b"\xff"*4 + data[12:],
                        data[:28] + b"\xff"*4 + data[32:], data[:-1], data[:-1] + b"\0",
                        data.replace(b"E1M1", b"E2M2"), data.replace(b"DEMO1", b"DEMO2")]:
            path.write_bytes(invalid)
            try:
                inspect_wad(path, "demo1")
            except SystemExit:
                continue
            raise SystemExit("Проверка пропустила неверный IWAD")
    print("Проверены каталог IWAD и восемь случаев неверных данных", flush=True)


def reference_frame():
    rgba = bytearray()
    for y in range(200):
        for x in range(320):
            index = x % 32 * 128 + y if y < 100 else y % 64 * 64 + x % 64
            value = 255 - (index * 19 + index // 128 * 11 + 5) % 256
            rgba.extend((value, (7 * value + 11) % 256, value ^ 85, 255))
    return bytes(rgba)


def verify(image, expected, standalone):
    for action, host in [("test", "standalone")] + ([] if standalone else [("headless", "voxel")]):
        frame = BUILD / f"doom-{host}.bin"
        frame.unlink(missing_ok=True)
        subprocess.run([sys.executable, "-B", ROOT / "tools/project.py", action, "--suites", "doom",
                        "--firmware", image], check=True)
        if frame.read_bytes() != expected:
            raise SystemExit(f"Кадр в {host} не совпадает с расчётом, см. {frame}")
        (image.parent / frame.name).write_bytes(frame.read_bytes())
        print(f"Кадр {host} проверен, байт {len(expected)}, SHA-256 {hashlib.sha256(expected).hexdigest()}",
              flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, default=Path(os.environ.get("DOOM_SOURCE", DEFAULT)),
                        help="Каталог linuxdoom-1.10 или tar.gz с этим каталогом")
    parser.add_argument("--standalone", action="store_true", help="Проверять без VoxelCore")
    opt = parser.add_mutually_exclusive_group()
    opt.add_argument("--opt", type=int, choices=range(4), default=1, help="Уровень оптимизации Clang")
    opt.add_argument("--full", action="store_true", help="Проверить все уровни -O0..-O3")
    args = parser.parse_args()
    WORK.mkdir(parents=True, exist_ok=True)
    check_directory()
    with source_tree(args.source.resolve()) as src:
        files = [src / f"{name}.c" for name in MODULES]
        files.extend([ROOT / "ports/doom/platform.c", ROOT / "tests/doom/check.c"])
        cc = build_compiler()
        expected = reference_frame()
        for level in range(4) if args.full else [args.opt]:
            image = build(cc, src, files, level, WORK / f"O{level}", "check", 8388608, ["-DD2_RGBA"])
            verify(image, expected, args.standalone)


if __name__ == "__main__":
    main()
