"""Сборка компактного загрузочного диска D2B1 из программы D2IR."""

import argparse
from pathlib import Path
import struct
import zlib

SECTOR = 512
MAX_IMAGE = 4 * 1024**2
CAPACITY = {"floppy": 2880, "data": 32768, "hdd": 262144}


def check_boot(data, capacity):
    if not SECTOR <= len(data) <= capacity*SECTOR or len(data)%SECTOR:
        raise ValueError(f"Допустимый размер загрузочного диска от 1 до {capacity} секторов")
    magic, version, first, size, checksum = struct.unpack_from("<4s4I", data)
    if magic != b"D2B1" or version != 1 or not first or not 17 <= size <= MAX_IMAGE:
        raise ValueError("На диске нет загрузочной записи D2B1")
    image = data[first*SECTOR:first*SECTOR+size]
    if len(image)!=size or image[:4]!=b"D2IR" or image[4] not in (2,3,4) or zlib.adler32(image)!=checksum:
        raise ValueError("Повреждена загрузочная программа D2IR")


def pack(path, medium):
    if not path.is_file() or not 17 <= path.stat().st_size <= MAX_IMAGE:
        raise SystemExit("Нужен образ D2IR размером до 4 МиБ")
    data = path.read_bytes()
    if data[:5] not in (b"D2IR\x02", b"D2IR\x03", b"D2IR\x04"):
        raise SystemExit("Неизвестный формат D2IR")
    if len(data) > (CAPACITY[medium] - 1) * SECTOR:
        raise SystemExit("Программа не помещается на носитель")
    header = struct.pack("<4s4I", b"D2B1", 1, 1, len(data), zlib.adler32(data))
    return header.ljust(SECTOR, b"\0") + data + bytes(-len(data) % SECTOR)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", type=Path)
    parser.add_argument("-o", "--output", required=True, type=Path)
    parser.add_argument("--medium", choices=CAPACITY, default="floppy")
    parser.add_argument("--child", type=Path, help="Добавить второй образ сразу после загрузочной программы")
    args = parser.parse_args()
    if args.output.resolve() in (p.resolve() for p in (args.program,args.child) if p):
        parser.error("Программа и диск должны быть разными файлами")
    result = pack(args.program, args.medium)
    if args.child:
        result += pack(args.child, args.medium)
        if len(result) > CAPACITY[args.medium] * SECTOR:
            parser.error("Обе программы не помещаются на носитель")
    args.output.parent.mkdir(exist_ok=True, parents=True)
    args.output.write_bytes(result)
    print(f"{args.output}   D2B1   секторов {len(result) // SECTOR} из {CAPACITY[args.medium]}")


if __name__ == "__main__":
    main()
