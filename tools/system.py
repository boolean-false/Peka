"""Сборка гостевых программ и установочного диска без игровых данных."""

import argparse
from dataclasses import dataclass
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import wave
import math
import zlib
import re
from project import ROOT, BUILD
from toolchain import build_compiler
from volume import volume, driver
from appinfo import describe
import desk_art

IMAGE = BUILD / "os-boot.img"


DEMO = BUILD / "pekos-hdd.img"
HOME = ("games", "home/documents", "home/pictures", "temp")
APPS = {
    "calc": ("Калькулятор", "calc"), "clock": ("Часы", "clock"),
    "notepad": ("Блокнот", "edit"), "paint": ("Рисование", "paint"),
    "view": ("Просмотр", "image"), "player": ("Проигрыватель", "sound"),
    "guide": ("Гайд", "help"), "demo": ("Демо", "joy"),
}
PACKAGES = ("player", "guide", "demo")


def guest_compiler():
    cc = build_compiler()
    inputs = [cc, Path(__file__), *cc.parents[1].joinpath("sdk").rglob("*.h"),
              *cc.parents[1].joinpath("sdk").glob("*.bc")]

    def compile_guest(name, *files, ram=262144, stack=65536, headers=(), flags=()):
        target = BUILD / (name + ".d2")
        target.parent.mkdir(parents=True, exist_ok=True)
        if not target.is_file() or any(p.stat().st_mtime_ns > target.stat().st_mtime_ns
                                       for p in [*files, *headers, *inputs]):
            subprocess.run([cc, *files, *flags, "--ram", str(ram), "--stack", str(stack), "-o", target],
                           cwd=ROOT, check=True)
        return target

    return compile_guest


def media_setup(compile_guest, *, developer=False):
    src = ROOT / "system/os"
    flags = ("-DD2_MEDIA_SETUP", "-DD2_DEV_SETUP") if developer else ("-DD2_MEDIA_SETUP",)
    return compile_guest("dev/setup" if developer else "media-setup", src / "install.c", src / "errors.c",
                         src / "package.c", src / "bundle.c", headers=list(src.glob("*.h")), flags=flags)


@dataclass(frozen=True)
class Program:
    dest: str
    name: str
    modules: tuple
    ram: int
    stack: int
    flags: tuple
    meta: tuple
    compact: bool = False


TOOLS = ("SETUP.D2", "BIN/FORMAT.D2", "BIN/UPDATE.D2")
ASSETS = ("SYS/START.PCM", "SYS/COAST.PWA", "SYS/OPEN.INI", "SYS/STOCK.INI",
          "BIN/IPCONFIG.BAT", "BIN/PING.BAT")


def managed_file(dest):
    return dest in ASSETS or dest.startswith(("APPS/", "SYS/LICENSES/"))


def check_book(path):
    """Статьи имеют фиксированную высоту. Не допускаем обрезанных страниц и неверных переходов."""
    data = path.read_bytes()
    topics, links = set(), set()
    rows = 0
    for n, line in enumerate(data.decode("utf-8").splitlines(), 1):
        if line.startswith("#"):
            name, caption, title = line[1:].split("|")
            if not all((name, caption, title)) or name.casefold() in topics:
                raise ValueError(f"{path}:{n}   Проверьте раздел {name}")
            topics.add(name.casefold())
            rows = 0
            button = False
        elif line.startswith("@"):
            caption, action = line[1:].split("|")
            if not topics or button or not caption or not action.startswith(("page ", "open ", "term ", "edit ")):
                raise ValueError(f"{path}:{n}   Проверьте действие под статьёй")
            button = True
            if action.startswith("page "):
                links.add(action[5:].casefold())
        else:
            rows += 1
            if rows > 9 or len(line.removeprefix(">")) > 47:
                raise ValueError(f"{path}:{n}   Строка выходит за границы статьи")
    if links - topics:
        raise ValueError(f"{path}   Нет статей {sorted(links - topics)}")
    if not topics or len(topics) > 64 or len(data) >= 28672:
        raise ValueError(f"{path}   Проверьте размер книги")


def version():
    header = (ROOT / "system/os/version.h").read_text(encoding="utf-8")
    return re.search(r'^#define PEK_VERSION "([^"]+)"', header, re.M)[1]


def lua_sources():
    dev = ROOT / "system/dev"
    return [*sorted((ROOT/"core/lua/src").glob("*.c")), *sorted((dev/"lua").glob("*.c")), dev/"object.c"]


def programs():
    """Один набор программ для d2cc и для сборки на самом Peka."""
    src, desk = ROOT / "system/os", ROOT / "system/desk"

    def guest(name, modules, dst=None, ram=262144, flags=(), stack=65536):
        dest = dst or "BIN/" + name.upper() + ".D2"
        meta = (Path(dest).stem, "term", "tool") if dest.startswith("BIN/") and name!="edit" else ()
        if name=="init":
            meta = ("PekOS " + version(), "term", "tool")
        return Program(dest, name, tuple(src / (m + ".c") for m in modules.split()), ram, stack, flags, meta, True)

    yield guest("kernel", "main process console text tty errors transfer fs shared wifi", "SYS/KERNEL.D2",
                flags=("-DD2_KERNEL",), ram=2621440, stack=196608)
    yield guest("init", "init", "SYS/INIT.D2", ram=65536, stack=16384)
    yield guest("shell", "shell commands errors stream text", ram=131072)
    runtime = tuple(p for p in lua_sources() if p.name not in ("pack.c","loop.c"))
    yield Program("BIN/LUA.D2", "runtime", runtime, 1536*1024, 98304,
                  ("-DD2_GUEST", "-DPEK_RUNTIME", "-Isystem/dev", "-Isystem/dev/compat",
                   "-Icore/lua/src", f"-ffile-prefix-map={ROOT}=."), ("Lua", "term", "tool"))
    yield guest("edit", "editor console text tty document errors build", ram=393216)
    installer = tuple(src / f"{m}.c" for m in ("setup", "text", "errors", "package", "bundle"))
    yield Program("SETUP.D2", "setup", (*installer,desk/"brand.c",desk/"draw.c"), 512*1024, 65536, ("-DPEK_INSTALLER",), (), True)
    yield guest("format", "format errors")
    yield guest("install", "install errors package bundle stream")
    yield guest("update", "update fetch applications catalog errors netio package bundle", ram=1024*1024, stack=98304)
    yield guest("net", "net netio netterm errors")
    for tool in ("dev", "time", "mem", "ps", "kill", "tree", "more", "find"):
        yield guest(tool, "utility errors", flags=("-DTOOL_" + tool.upper(),), ram=147456)
    shared = ("commands", "package", "bundle", "errors", "text", "tty", "stream", "build")
    units = (*sorted(desk.glob("*.c")), *(src / f"{m}.c" for m in shared))
    yield Program("BIN/DESK.D2", "desk", units, 1280*1024, 81920, (), ("Desk", "term", "tool"), True)
    for app in sorted(desk.glob("apps/*.c")):
        extra, ram = [], 65536
        if app.stem == "notepad":
            extra, ram = [src / f"{m}.c" for m in ("document", "text", "errors")], 393216
        if app.stem in ("paint", "view"):
            extra = [src / "errors.c", src / "png.c"]
            ram = 557056 if app.stem == "paint" else 1310720
        if app.stem in PACKAGES:
            ram = 131072
        if app.stem == "guide":
            extra = [src / "text.c"]
        if app.stem == "demo":
            extra = [src / "errors.c"]
        prefix = app.stem.upper() + "/" if app.stem in PACKAGES else ""
        yield Program("APPS/" + prefix + app.stem.upper() + ".D2", "desk-" + app.stem, (app, *extra), ram, 32768,
                      (), (*APPS.get(app.stem, (app.stem, "program")), "window"))


    # То же соглашение о первой строке, что и у компилятора в Peka Dev
    gallery = src / "apps/demo"
    cards = (gallery / "gallery.txt").read_bytes()
    lines = cards.decode("utf-8").splitlines()
    if not lines or len(lines) % 4 or len(lines) > 40 or len(cards) >= 8192:
        raise ValueError(f"{gallery}   Для каждого примера нужны заголовок и три строки описания")
    for entry in lines[::4]:
        key, title, _, _ = entry.split("|")
        if key.endswith(".lua"):
            source = gallery / "src" / key
            if not source.read_bytes().startswith(b"-- @window\n"):
                raise ValueError(f"{source}   В первой строке нужно -- @window")
            continue
        source = gallery / "src" / (key + ".c")
        tag = source.read_text(encoding="utf-8").splitlines()[0]
        kind = {"// @window": "window", "// @fullscreen": "fullscreen"}.get(tag, "console")
        icon = "sound" if key in ("keys", "scope") else "term" if kind=="console" else "joy"
        yield Program("APPS/DEMO/BIN/" + key.upper() + ".D2", "demo-" + key,
                      (source,), 262144, 32768, (), (title, icon, kind))


def examples(compile_guest, *names):
    """Демонстрационные программы ставятся на отдельный диск для проверок."""
    for name in names:
        modules = [ROOT / "examples/os" / (name+".c")]
        if name in ("chat", "five"):
            modules.append(ROOT / "examples/os/netui.c")
            modules.extend(ROOT / "system/os" / (m+".c") for m in ("netio", "console", "text", "tty", "errors"))
        target = compile_guest("os-" + name, *modules, headers=list((ROOT/"system/os").glob("*.h")))
        yield "bin/" + name + ".d2", target


def auxiliary():
    src = ROOT / "system/os"
    yield "AUTOEXEC.BAT", src / "autoexec.bat"
    yield "SYS/START.PCM", src / "start.pcm"
    yield "SYS/COAST.PWA", src / "coast.pwa"
    yield "SYS/OPEN.INI", src / "open.ini"
    yield "SYS/STOCK.INI", src / "stock.ini"
    yield "SYS/LICENSES/LUA.TXT", ROOT / "core/lua/COPYRIGHT"
    yield "SYS/LICENSES/PEKA.TXT", ROOT / "LICENSE"
    yield "SYS/LICENSES/ASSETS.TXT", ROOT / "ASSETS.md"
    yield "SYS/LICENSES/UNIFONT.TXT", ROOT / "computer/licenses/OFL-Unifont.txt"
    for folder in ("apps", "home"):
        for path in sorted((src / folder).rglob("*")):
            if path.is_file() and not path.name.startswith("."):
                yield path.relative_to(src).as_posix().upper(), path
    yield "README.TXT", src / "floppy.txt"
    yield "BIN/IPCONFIG.BAT", src / "ipconfig.bat"
    yield "BIN/PING.BAT", src / "ping.bat"
    for name in ("COMPUTER", "DOCUMENTS", "TERMINAL", "TRASH"):
        link = name + ".LNK"
        yield "HOME/DESKTOP/" + link, src / "desktop" / link


def protection(program):
    if program.dest in TOOLS:
        return "tool"
    if program.dest=="SYS/KERNEL.D2":
        return "boot"
    return "managed"


def build(compile_guest, demo=False):
    check_book(ROOT / "system/os/apps/guide/book.txt")
    native = driver()
    artwork = desk_art.generate(BUILD / "desk_art.h")
    files, managed, tools = [], [], TOOLS
    for app in programs():
        headers = list((ROOT / "system/os").glob("*.h"))
        flags = (*app.flags, "--no-printf-float") if app.compact else app.flags
        if app.name=="runtime":
            headers.extend((ROOT/"core/lua").rglob("*.h"))
            headers.extend((ROOT/"system/dev").glob("*.h"))
            headers.extend((ROOT/"system/dev/lua").glob("*.h"))
            headers.extend((ROOT/"system/dev/compat").glob("*.h"))
        if app.name.startswith("desk") or app.name=="setup":
            headers.extend((ROOT / "system/desk").glob("*.h"))
        if app.name in ("desk", "setup"):
            flags = (*flags, "-I", str(BUILD))
            headers.append(artwork)
        target = compile_guest(app.name, *app.modules, ram=app.ram, stack=app.stack,
                               headers=headers, flags=flags)
        if app.meta:
            describe(target, *app.meta)
        if protection(app)=="managed":
            managed.append(app.dest)
        files.append((app.dest.lower(), target))
    for dest, path in auxiliary():
        files.append((dest.lower(), path))
        if managed_file(dest):
            managed.append(dest)
    sources = [native, Path(__file__), ROOT / "tools/volume.py", *(path for _,path in files)]
    if not IMAGE.is_file() or any(p.stat().st_mtime_ns > IMAGE.stat().st_mtime_ns for p in sources):
        volume(IMAGE, medium="data", files=files, boot=files[0][0],
               tools=tools, managed=managed)
    if demo and (not DEMO.exists() or DEMO.stat().st_mtime_ns < IMAGE.stat().st_mtime_ns):
        volume(DEMO, medium="hdd", files=[f for f in files if f[0] not in ("setup.d2", "readme.txt")],
               tools=tools[1:], managed=managed, boot=files[0][0], directories=HOME)

    return files, tools, managed


def disk_space(image):
    free, entries, _ = volume(image, action="space")
    print(f"{image.name}   свободно {free/1024:g} КиБ   мест в каталоге {entries}")
    return free


def pictures(folder):
    # Широкий рисунок проходит через несколько сообщений SDK. На обычной
    # дискете он помещается только без второй крупной программы.
    for name, width, height, depth in (("wide", 800, 500, 24), ("small", 128, -80, 32)):
        if depth == 24:
            row = (b"\x00\x00\xff" * 200 + b"\x00\xff\x00" * 400 + b"\xff\x00\x00" * 200)
        else:
            row = b"\xff\xff\x00\xff" * width
        pixels = row * abs(height)
        path = folder / (name + ".bmp")
        path.write_bytes(struct.pack("<2sIII IiiHHII16x", b"BM", 54 + len(pixels), 0, 54,
                                     40, width, height, 1, depth, 0, len(pixels)) + pixels)
        yield "pics/" + path.name, path

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    # Пять фильтров PNG и разрыв потока посреди IDAT
    signature = b"\x89PNG\r\n\x1a\n"
    rows = bytearray()
    last = bytes(160 * 4)
    for y in range(96):
        row = b"\xff\0\0\xff" * 40 + b"\0\xff\0\xff" * 80 + b"\0\0\xff\0" * 40
        rows.append(y % 5)
        for i, v in enumerate(row):
            a, b, c = row[i-4] if i >= 4 else 0, last[i], last[i-4] if i >= 4 else 0
            paeth = min((a, b, c), key=lambda x: abs(a + b - c - x))
            rows.append((v - (0, a, b, (a+b)//2, paeth)[y % 5]) & 255)
        last = row
    header = signature + chunk(b"IHDR", struct.pack(">2I5B", 160, 96, 8, 6, 0, 0, 0))
    data = zlib.compress(rows)
    rgba = header + chunk(b"IDAT", data[:15]) + chunk(b"IDAT", data[15:]) + chunk(b"IEND", b"")
    indexed = (signature + chunk(b"IHDR", struct.pack(">2I5B", 80, 48, 1, 3, 0, 0, 0))
               + chunk(b"PLTE", b"\0\0\xff\xff\xff\0") + chunk(b"tRNS", b"\xff\0")
               + chunk(b"IDAT", zlib.compress((b"\0" * 6 + b"\xff" * 5) * 48)) + chunk(b"IEND", b""))
    # Полоса шире экрана. В окно SDK должен попасть уменьшенный растр
    strip = (signature + chunk(b"IHDR", struct.pack(">2I5B", 1280, 8, 16, 0, 0, 0, 0))
             + chunk(b"IDAT", zlib.compress((b"\0" + b"\xff\xff" * 1280) * 8, 0)) + chunk(b"IEND", b""))
    # У большого PNG нет кэша. Обрыв потока при перелистывании должен оставить прежний кадр
    broken = signature + chunk(b"IHDR", struct.pack(">2I5B", 2048, 1024, 8, 2, 0, 0, 0)) + chunk(b"IDAT", data[:15])
    for name, content in (("rgba", rgba), ("indexed", indexed), ("broken", broken), ("strip", strip)):
        path = folder / (name + ".png")
        path.write_bytes(content)
        yield "png/" + path.name, path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tests", action="store_true")
    parser.add_argument("--desk", action="store_true", help="Собрать HDD для знакомства с PekOS")
    args = parser.parse_args()
    compile_guest = guest_compiler()
    build(compile_guest, args.desk)
    disk_space(IMAGE)
    if args.desk or args.tests:
        setup = media_setup(compile_guest)
    if args.desk:
        app = compile_guest("counter", ROOT / "examples/desk/counter.c", ram=65536, stack=32768)
        describe(app, "Счётчик")
        probe = compile_guest("window-test", ROOT / "tests/cases/window.c", ram=65536, stack=32768)
        describe(probe, "Проверка окна")
        disk = BUILD / "desk-example.img"
        samples = list(examples(compile_guest, "hello", "video"))
        if not disk.exists() or disk.stat().st_mtime_ns < max(p.stat().st_mtime_ns for p in (app, setup, probe, driver(), Path(__file__), *(p for _,p in samples))):
            with tempfile.TemporaryDirectory(dir=BUILD) as temp:
                tone = Path(temp) / "SAMPLE.WAV"
                with wave.open(str(tone), "wb") as stream:
                    stream.setparams((1, 1, 8000, 0, "NONE", ""))
                    stream.writeframes(bytes(128 + round(64 * math.sin(math.tau * 440 * i / 8000))
                                             for i in range(4000)))
                volume(disk, medium="data", files=[("APPS/COUNTER.D2", app), ("SAMPLE.WAV", tone), ("TEST.D2", probe),
                                                    ("SETUP.D2", setup), *samples, *pictures(Path(temp))])
        return
    if args.tests:
        app = compile_guest("os-probe", ROOT / "tests/cases/system.c")
        image = BUILD / "os-test.img"
        samples = list(examples(compile_guest, "hello", "timer", "video"))
        if not image.exists() or image.stat().st_mtime_ns < max(p.stat().st_mtime_ns for p in (app, setup, driver(), *(p for _,p in samples))):
            volume(image, medium="data", files=[("PROBE.D2", app), ("SETUP.D2", setup), *samples])


if __name__ == "__main__":
    main()
