"""Проверка настоящих поставок в изолированных каталогах, включая пробелы в пути."""

import argparse
import os
import shutil
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

from disk import pack
import platform_pack
from project import BUILD, ROOT
from toolchain import NATIVE_BUILD, build_native, configure, install_sdk


def extract(archive, dest, excluded):
    with zipfile.ZipFile(archive) as source:
        for name in source.namelist():
            if name.startswith(excluded):
                raise ValueError(f"{archive.name} содержит чужой компонент {name}")
        source.extractall(dest)
    return dest


def custom_pack(src, pc, kernel):
    # В распакованном D2 SDK есть компилятор. Добавляем только ПК и адаптер игры
    shutil.copytree(pc / "computer", src / "computer")
    game = Path("platforms/voxelcore/peka")
    shutil.copytree(ROOT / game, src / game)
    for name in ("ASSETS.md", "examples/diagnostics.c", "examples/panel.h", "examples/boot.h", "tools/disk.py",
                 "tools/project.py", "tools/screen.py", "tools/toolchain.py", "tools/firmware.py"):
        (src / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT / name, src / name)
    subprocess.run([sys.executable, "-EsB", "tools/project.py", "package", "--boot", kernel, "--boot-label", "Kernel SDK"],
                   cwd=src, check=True, timeout=90)
    archive, = (src / "dist").glob("Peka-*-custom.zip")
    with zipfile.ZipFile(archive) as z:
        if z.read("peka/disks/boot.img")!=kernel.read_bytes():
            raise ValueError("В заводской сборке другой диск")
        if b"Kernel SDK" not in z.read("peka/modules/media_api.lua"):
            raise ValueError("В загруженном моде нет имени диска")
    print("VoxelCore   отдельная сборка мода с пользовательским ядром без system/",flush=True)


def verify(tmp, clean):
    runtime, sdk = platform_pack.d2()
    standalone = platform_pack.computer()
    system = platform_pack.pekos()
    run = extract(runtime, tmp / "D2 Runtime",
                  ("core/sdk/", "core/compiler/", "core/lua/", "computer/", "system/", "platforms/"))
    src = extract(sdk, tmp / "D2 SDK", ("computer/", "system/", "platforms/"))
    pc = extract(standalone, tmp / "Peka Computer",
                 ("system/", "platforms/voxelcore/", "core/compiler/", "core/lua/"))
    os_disk = extract(system, tmp / "PekOS", ("core/", "platforms/", "computer/", "system/"))
    env = {k:v for k,v in os.environ.items() if not k.startswith(("LUA_PATH", "LUA_CPATH", "LUA_INIT"))}
    env.update(LUA_PATH="disabled/?.lua", LUA_CPATH="disabled/?.so")

    def lua(script, *args, stdin=b""):
        process = subprocess.run([os.environ.get("LUAJIT","luajit"),script,*args], cwd=tmp, env=env,
                                 input=stdin, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)
        if process.returncode:
            raise SystemExit(process.stderr.decode("utf-8", "replace"))
        return process.stdout.replace(b"\r\n",b"\n").decode("utf-8")

    assert "12 * 12 = 144" in lua(run / "examples/d2/quickstart.lua")
    native = NATIVE_BUILD
    if clean:
        native = src / "build/compiler"
        configure(src / "core/compiler", native, extended=False)
        build_native(native)
    cc = install_sdk(native, tmp / "Installed SDK")
    for lib in cc.parents[1].joinpath("sdk").glob("*.bc"):
        if os.fsencode(str(Path.home())) in lib.read_bytes():
            raise ValueError(f"В файле {lib.name} остался путь домашнего каталога")
    example = src / "examples/d2"
    for lang in ("c","lua"):
        target = tmp / f"guest-{lang}.d2"
        if lang=="c":
            cmd = [cc,example / "guest.c"]
        else:
            cmd = [sys.executable,"-B",src / "core/lua/d2lua.py","--cc",cc,
                   example / "guest.lua","--bindings",example / "bindings.c"]
        subprocess.run([*cmd,"-o",target], cwd=tmp, check=True, timeout=60)
        result = lua(example / "host.lua",target)
        if result!="D2  23 -> 77\nD2  91 -> 9\n":
            raise ValueError(f"Неверный обмен с гостем {lang}  {result}")
    print("D2 Runtime   собственный порт, C и Lua, два экземпляра",flush=True)

    # Ядро и дочерний процесс собираем только из материалов двух независимых архивов
    for name,ram in (("main","262144"),("child","131072")):
        subprocess.run([cc,pc / f"examples/kernel/{name}.c","-nostdlib",
                        "-I",pc / "computer/sdk","-I",pc / "computer/sdk/include",
                        "--ram",ram,"-o",tmp / f"{name}.d2"], cwd=tmp, check=True, timeout=30)
    kernel = pc / "build/kernel.img"
    if kernel.read_bytes()!=pack(tmp / "main.d2","data")+pack(tmp / "child.d2","data"):
        raise ValueError("Независимая пересборка ядра дала другой образ")
    console = pc / "platforms/standalone/console.lua"
    if "SERIAL     OK" not in lua(console,kernel):
        raise ValueError("Ядро не получило ответ приложения")
    if clean:
        custom_pack(src, pc, kernel)
    hdd = os_disk / "hdd.img"
    original = hdd.read_bytes()
    text = lua(console,hdd,"--shift",stdin=b"ver\necho platform > host.txt\ntype host.txt\n")
    if text.count("D2FS")!=1 or "\n platform\n" not in text or hdd.read_bytes()!=original:
        raise ValueError(f"Сбой загрузки или записи во временный HDD\n{text}")
    print("Peka Computer   BIOS, своё ядро, PekOS, запись и чтение файла без изменения HDD")


if __name__=="__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--clean", action="store_true", help="Пересобрать d2cc из изолированного архива SDK")
    args = parser.parse_args()
    BUILD.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=BUILD, prefix="Platform ") as folder:
        verify(Path(folder), args.clean)
