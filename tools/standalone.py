"""Загрузка Peka Computer без VoxelCore. Можно подставить диск собственной ОС."""

import argparse
import os
from pathlib import Path
import subprocess
import sys

import firmware
from project import ROOT


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--disk", type=Path, help="Свой загрузочный образ D2B1 вместо PekOS")
    parser.add_argument("--shift", action="store_true", help="Удерживать Shift во время загрузки своего диска")
    parser.add_argument("commands", nargs="*", help="Команды оболочки. По умолчанию читаем строки со stdin")
    args = parser.parse_args()
    firmware.build()
    disk = args.disk
    if not disk:
        import system
        system.build(system.guest_compiler(), demo=True)
        disk = system.DEMO
    cmd = [os.getenv("LUAJIT", "luajit"), ROOT / "platforms/standalone/console.lua", disk]
    if not args.disk or args.shift:
        cmd.append("--shift")
    sys.stdout.flush()
    raise SystemExit(subprocess.run([*cmd, *args.commands]).returncode)


if __name__ == "__main__":
    main()
