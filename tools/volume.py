"""Сборка, чтение и изменение образов D2FS тем же кодом, который исполняет PekOS."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from project import ROOT, BUILD
from toolchain import CLANG

CAPACITY = {"floppy": 2880, "data": 32768, "data32": 65536, "hdd32": 65536, "hdd": 262144}
ERRORS = {2: "нет файла", 5: "ошибка чтения или записи", 13: "защита от записи",
          17: "имя занято", 20: "ожидался каталог", 21: "ожидался файл",
          22: "неверный путь или формат", 23: "каталог заполнен", 28: "нет места", 36: "длинное имя",
          39: "каталог не пуст"}


def driver():
    target = BUILD / ("volume.exe" if os.name == "nt" else "volume")
    sources = [ROOT / "tools/volume.c", ROOT / "system/os/fs.c"]
    inputs = [*sources, ROOT / "tools/packed.h", ROOT / "system/os/packed.h", ROOT / "system/os/pack.h", ROOT / "system/os/fs.h", ROOT / "core/sdk/d2_vm.h", ROOT / "computer/sdk/d2.h",
              ROOT / "computer/sdk/include/d2_boot.h", ROOT / "computer/sdk/include/d2_devices.h"]
    BUILD.mkdir(exist_ok=True)
    if not target.is_file() or any(p.stat().st_mtime_ns > target.stat().st_mtime_ns for p in inputs):
        subprocess.run([CLANG, "-std=c11", "-O2", "-Wall", "-Wextra", "-DD2_NATIVE",
                        "-I", ROOT / "core/sdk", "-I", ROOT / "computer/sdk", "-I", ROOT / "computer/sdk/include", *sources, "-o", target], check=True)
    return target


def volume(image, *, medium=None, files=(), boot=None, tools=(), managed=(), directories=(), action=None, name="", output=None):
    command = [driver(), "package" if medium=="package" else str(CAPACITY[medium] if medium else 0)]
    with tempfile.TemporaryDirectory(dir=BUILD) as folder:
        disk = Path(folder) / "disk.img"
        if not medium:
            shutil.copyfile(image, disk)
        for i, (dest, path) in enumerate(files):
            filename = f"data{i}"
            if image.resolve() == path.resolve():
                raise SystemExit("Исходный файл совпадает с образом")
            shutil.copyfile(path, disk.parent / filename)
            command.extend(["put", dest.replace("\\", "/"), filename])
        for path in directories:
            command.extend(["mkdir", path])
        for path in managed:
            command.extend(["managed", path])
        for path in tools:
            command.extend(["tool", path])
        if boot:
            command.extend(["boot", boot])
        if action:
            command.extend([action, name])
        result = subprocess.run(command, cwd=folder, stdout=subprocess.PIPE)
        if result.returncode:
            raise SystemExit("D2FS - " + ERRORS.get(result.returncode, str(result.returncode)))
        if action == "capacity":
            return int(result.stdout)
        if action == "space":
            return tuple(map(int, result.stdout.split()))
        if action == "ls":
            return result.stdout.decode("utf-8")
        if action == "expand":
            expanded = disk.parent / "out.bin"
            if expanded.exists():
                shutil.copyfile(expanded, image)
            return
        if action == "compress":
            packed = disk.parent / "out.bin"
            if packed.stat().st_size < image.stat().st_size:
                os.replace(packed, image)
            return
        if action == "get":
            if output.resolve() == image.resolve():
                raise SystemExit("Нельзя перезаписать образ его содержимым")
            shutil.copyfile(disk.parent / "out.bin", output)
            return
        image.parent.mkdir(exist_ok=True, parents=True)
        tmp = tempfile.NamedTemporaryFile(dir=image.parent, delete=False)
        try:
            with tmp, disk.open('rb') as src:
                shutil.copyfileobj(src, tmp)
                if medium=="data32" and tmp.tell()<=16*1024**2:
                    tmp.truncate(16*1024**2 + 512)
            os.replace(tmp.name, image)
        finally:
            Path(tmp.name).unlink(missing_ok=True)
    print(f"{image}   D2FS   {image.stat().st_size // 512} секторов в образе")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    for name in ("create", "put", "ls", "capacity", "space", "get", "rm", "mkdir"):
        cmd = commands.add_parser(name)
        cmd.add_argument("image", type=Path)
        if name == "create":
            cmd.add_argument("--medium", choices=CAPACITY, default="floppy")
            cmd.add_argument("--boot")
        if name in ("create", "put"):
            cmd.add_argument("--add", action="append", default=[], metavar="КУДА=ОТКУДА", required=name=="put")
        if name in ("get", "rm", "mkdir"):
            cmd.add_argument("name")
        if name == "get":
            cmd.add_argument("-o", "--output", required=True, type=Path)
    args = parser.parse_args()
    files = []
    for arg in getattr(args, "add", []):
        dest, eq, path = arg.partition("=")
        if not dest or not eq or not path:
            parser.error("Нужен аргумент вида --add BIN/TEST.D2=build/test.d2")
        files.append((dest, Path(path)))
    result = volume(args.image, medium=getattr(args, "medium", None), files=files,
                    boot=getattr(args, "boot", None), name=getattr(args, "name", ""),
                    output=getattr(args, "output", None),
                    action=None if args.action in ("create", "put") else args.action)
    if args.action == "capacity":
        print(f"Ёмкость {result//2} КиБ   секторов {result}")
    elif args.action == "space":
        free, entries, limit = result
        print(f"Свободно {free/1024:g} КиБ   записей {entries} из {limit}")
    elif result:
        print(result, end="")


if __name__ == "__main__":
    main()
