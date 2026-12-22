"""Проверка синтеза и стереовыхода без игровых исходников и ресурсов."""

import argparse
from array import array
import math
import os
from pathlib import Path
import struct
import shutil
import subprocess

from project import BUILD, ROOT, tests


RATE = 44100


def channels(path):
    # OpenAL Soft пишет PCM с расширенным заголовком WAVE_FORMAT_EXTENSIBLE
    data = path.read_bytes()
    assert data[:4] == b"RIFF" and data[8:12] == b"WAVE"
    pos = 12
    fmt = None
    while pos <= len(data) - 8:
        chunk, n = struct.unpack_from("<4sI", data, pos)
        pos += 8
        if chunk == b"fmt ":
            fmt = struct.unpack_from("<HHIIHH", data, pos)
        if chunk == b"data":
            assert fmt and fmt[0] in (1, 65534) and fmt[1:] == (2, RATE, RATE*4, 4, 16)
            assert n and n % 4 == 0 and pos + n <= len(data)
            pcm = array("h", data[pos:pos+n])
            return pcm[::2], pcm[1::2]
        pos += n + n % 2
    raise AssertionError("Нет стереоданных")


def check_mix(path):
    # Измеряем амплитуду нужной частоты в окнах по 50 мс, без привязки к скорости загрузки мира
    left, right = channels(path)
    n = RATE // 20

    def levels(frequency):
        basis = [complex(math.cos(i * math.tau * frequency / RATE), math.sin(i * math.tau * frequency / RATE))
                 for i in range(n)]
        def amplitude(samples, start):
            return abs(sum(a*b for a, b in zip(samples[start:start+n], basis))) * 2/n
        return [(amplitude(left, j), amplitude(right, j)) for j in range(0, len(left)-n+1, n)]

    assert any(l>250 and r<100 for l,r in levels(330)), "Нет левого канала стереопотока PCM"
    print("330 Гц   стереопоток PCM, левый канал")
    for frequency in (660, 440):
        rows = levels(frequency)
        strongest_left = max(rows, key=lambda x: x[0]-x[1])
        strongest_right = max(rows, key=lambda x: x[1]-x[0])
        assert strongest_left[0] > max(100, 4*strongest_left[1])
        assert strongest_right[1] > max(100, 4*strongest_right[0])
        if frequency == 660:
            a, b = rows.index(strongest_left), rows.index(strongest_right)
            assert any(min(l, r) > 100 and 0.9 < l/r < 1.1 for l, r in rows[a:b])
        else:
            # При повторе начало партитуры снова звучит слева
            hits = [i for i, (l, r) in enumerate(rows) if l > 300 and r < 100]
            assert hits and hits[-1] - hits[0] >= 19, "Нет повторной ноты в записи"
        print(f"{frequency} Гц   слева {strongest_left[0]:.0f}/{strongest_left[1]:.0f}"
              f"   справа {strongest_right[0]:.0f}/{strongest_right[1]:.0f}")
    peaks = levels(880)
    assert max(min(row) for row in peaks) > 250, "Нет завершающей ноты FM"
    print("Последняя нота 880 Гц присутствует в обоих каналах")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--display", action="store_true", help="Проверить также микшер OpenAL Soft в VoxelCore")
    parser.add_argument("--game", type=Path, default=Path(os.getenv("VOXELCORE_ROOT", ROOT / ".local/game")))
    args = parser.parse_args()
    exe = shutil.which(os.getenv("LUAJIT", "luajit"))
    if not exe:
        raise SystemExit("Нужен LuaJIT")
    subprocess.run([exe, "tests/fm_unit.lua"], cwd=ROOT, check=True, timeout=30)
    if args.display:
        tests(argparse.Namespace(game=args.game, action="display", capture_test=True,
                                 suites="", seed=1, timeout=60, firmware=None))
        check_mix(BUILD / "test-mix.wav")


if __name__ == "__main__":
    main()
