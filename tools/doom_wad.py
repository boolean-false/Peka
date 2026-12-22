"""Проверка каталога локального IWAD и длины однопользовательской записи."""

from hashlib import sha256
import struct

LIMIT = 64 * 1024**2


def read_wad(path):
    if not path.is_file() or not 12 <= path.stat().st_size <= LIMIT:
        raise SystemExit(f"Нужен doom1.wad до 64 МиБ. Проверьте DOOM_WAD или --wad  {path}")
    with path.open("rb") as stream:
        data = stream.read(LIMIT + 1)
    if not 12 <= len(data) <= LIMIT:
        raise SystemExit("Неверный размер IWAD")
    kind, count, directory = struct.unpack_from("<4sII", data)
    if kind != b"IWAD" or not 1 <= count <= 65535 or not 12 <= directory <= len(data) - count * 16:
        raise SystemExit("Неверный заголовок или границы каталога IWAD")
    entries = {}
    for i in range(count):
        pos, size, name = struct.unpack_from("<II8s", data, directory + i * 16)
        if pos > len(data) - size:
            raise SystemExit(f"Запись {i} выходит за границы IWAD")
        entries[name.partition(b"\0")[0].upper()] = i, pos, size
    return data, entries, count


def inspect_wad(path, demo=None):
    data, entries, count = read_wad(path)
    if b"E1M1" not in entries or entries.get(b"PLAYPAL", (0, 0, 0))[2] < 768:
        raise SystemExit("Нужен IWAD с E1M1 и палитрой PLAYPAL")
    result = {"sha256": sha256(data).hexdigest(), "bytes": len(data), "entries": count}
    if demo:
        key = demo.upper().encode("ascii")
        _, pos, size = entries.get(key, (0, 0, 0))
        tape = memoryview(data)[pos:pos+size]
        if (size < 18 or (size - 14) % 4 or tape[0] not in (109, 110) or tape[8] != 0
                or tape[9:13] != b"\1\0\0\0" or tape[-1] != 128 or 128 in tape[13:-1:4]):
            raise SystemExit(f"В IWAD нет подходящей однопользовательской записи {demo.upper()}")
        level = f"E{tape[2]}M{tape[3]}"
        if level.encode("ascii") not in entries:
            raise SystemExit(f"В IWAD нет карты {level}")
        result.update(demo=demo.upper(), level=level, ticks=(size - 14) // 4)
        name = b"D_" + level.encode("ascii")
        if name in entries:
            result["music_slot"] = entries[name][0]
    return result
