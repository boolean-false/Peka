"""Инструменты для разработки программ внутри PekOS."""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

import system
from dev_sources import Sources, save
from project import ROOT, BUILD, archive_files, tests
from volume import volume, driver

OUT = BUILD / "dev"
LUA = ROOT / "core/lua"


def opcodes():
    source = (ROOT / "core/vm/isa.lua").read_text(encoding="utf-8")
    ops = re.findall(r'\{"(\w+)","([idrknpf]+)"\}', source)
    assert ops and len(ops) <= 255
    limits = dict(re.findall(r'(lastV[23])=(\d+)', source))
    names = ",\n".join(f"    OP_{name.upper()}={i}" for i, (name, _) in enumerate(ops, 1))
    inputs = ",\n".join(f'    "{schema}"' for _, schema in ops)
    out = OUT / "ops.h"
    text = (f"/* Из vm/isa.lua */\nenum {{\n#ifdef D2_LUA_ENCODER\n"
            f"{names.replace('OP_', 'IR_')},\n#else\n{names},\n#endif\n"
            f"    LAST_V2={limits['lastV2']},LAST_V3={limits['lastV3']}\n}};\n"
            f'#ifdef D2_ENCODER\nstatic const char *forms[]={{"",\n{inputs}\n}};\n#endif\n')
    out.parent.mkdir(exist_ok=True, parents=True)
    if not out.exists() or out.read_bytes() != text.encode():
        out.write_bytes(text.encode())


DEV = ROOT / "system/dev"
CC = DEV / "cc"
XCC = CC / "xcc"
SDK = tuple(ROOT / folder / "sdk" for folder in ("core", "computer", "system"))
EXAMPLES = (
    "hello.c", "sum.lua", "counter.lua", "icon.c", "alpha.c", "notes.lua",
    "hello_net.c", "reply.lua", "wifi.lua", "web.lua", "echo.lua", "house.lua", "menu.c",
    "project/Makefile", "project/disk.lst", "project/main.c", "project/sum.c", "project/sum.h",
    "boot/Makefile", "boot/disk.lst", "boot/main.c",
)
INCLUDES = [DEV, CC, XCC, XCC / "cc/frontend", XCC / "util", XCC / "cpp", OUT]
FLAGS = ["-DD2_GUEST", "-Dmalloc=cc_alloc", "-Drealloc=cc_resize", "-Dcalloc=cc_zeros", "-Dfree=cc_free"]


def source_files():
    return [*sorted(CC.rglob("*.c")), DEV / "driver.c", DEV / "object.c", DEV / "ld/link.c"]


def tree(prefix, folder, pattern):
    return [(prefix + "/" + p.relative_to(folder).as_posix(), p)
            for p in sorted(folder.rglob(pattern))
            if p.is_file() and not any(part.startswith(".") for part in p.relative_to(folder).parts)]


def headers(prefix="include"):
    return [*((prefix+"/"+h.name, h) for sdk in SDK for h in sorted(sdk.glob("*.h"))),
            *(header for sdk in SDK for header in tree(prefix, sdk / "include", "*.h")),
            *tree(prefix, DEV / "include", "*.h"), *tree(prefix, DEV / "compat", "*.h")]


def source_project():
    project = Sources(headers("APPS/DEV/INCLUDE"))
    project.compiler(source_files(), FLAGS, INCLUDES[:-1], OUT / "ops.h")
    project.lua(system.lua_sources())
    project.operating_system()
    project.tools()
    return project


def catalog(base, project, tools, source):
    # Совпадающие имена на дисках и общие каталоги считаем один раз
    names = set(system.HOME)
    for entries in (base, tools, source):
        names.update(n.lower() for n, _ in entries if n.lower() not in ("setup.d2", "readme.txt"))
    names.update("src/"+name.lower() for name in project.targets)
    names.add("src/.d2make")
    entries = set()
    for name in names:
        parts = name.split("/")
        entries.update("/".join(parts[:i+1]) for i in range(len(parts)))
    _, _, limit = volume(system.IMAGE, action="space")
    free = limit-len(entries)
    print(f"HDD   PekOS, DEV, SRC и все цели MAKE   занято {len(entries)}/{limit}   запас {free}")
    if free < 1:
        raise SystemExit("В каталоге HDD не осталось места для публикации результатов сборки")


def guest(hdd, commands, floppy=None, *, log=None):
    exe = shutil.which(os.getenv("LUAJIT", "luajit"))
    if not exe:
        raise SystemExit("Для запуска Peka нужен LuaJIT. Можно указать путь в LUAJIT")
    cmd = [exe, "tests/development.lua", hdd]
    if floppy:
        cmd.append(floppy)
    with subprocess.Popen(cmd, cwd=ROOT, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT) as proc:
        proc.stdin.write((commands.strip()+"\n").encode())
        proc.stdin.close()
        result = []
        for raw in proc.stdout:
            line = raw.decode("utf-8", errors="replace").rstrip()
            if not line.startswith("D2_DEV  ввод  "):
                print(line, flush=True)
            result.append(line)
        if log:
            (OUT / log).write_text("\n".join(result)+"\n", encoding="utf-8")
        if proc.wait():
            raise SystemExit("Проверка внутри PekOS не прошла")
    return result


def changed(target, inputs):
    return not target.is_file() or any(p.stat().st_mtime_ns > target.stat().st_mtime_ns for p in inputs)


def bootstrap(cc, programs):
    """Выпускаем LIBC.A на том же гостевом CC. Нативный порт CC для этого не нужен."""
    library = OUT / "libc.a"
    sources = [("apps/dev/bin/cc.d2", cc), ("libc.c", DEV / "libc.c"),
               *(item for sdk in SDK for item in tree("sdk/libc", sdk / "libc", "*")), *headers("apps/dev/include")]
    if changed(library, [p for _, p in sources]):
        apps = [f for f in programs if f[0].upper() in ("SYS/KERNEL.D2", "SYS/INIT.D2", "BIN/SHELL.D2")]
        with tempfile.TemporaryDirectory(dir=OUT) as folder:
            temp = Path(folder)
            volume(temp / "boot.img", medium="hdd32", files=[*apps, *sources], boot="SYS/KERNEL.D2")
            src = temp.relative_to(OUT).as_posix()
            guest(src+"/boot.img", f"cc -c libc.c -Isdk/libc -o libc.a\n@ok\n@save {src}/lib.img")
            volume(temp / "lib.img", action="get", name="libc.a", output=temp / "libc.a")
            if (temp / "libc.a").read_bytes()[:4] != b"D2O1":
                raise SystemExit("CC не создал библиотеку")
            os.replace(temp / "libc.a", library)
    return library


def programs(compile_guest):
    common = [DEV / "args.h", DEV / "object.h"]
    ops = OUT / "ops.h"
    compat = [*sorted((DEV / "compat").glob("*.h"))]

    def build(name, files, ram, stack, extra=(), flags=()):
        # Диагностика __FILE__ не должна включать путь к проекту на компьютере разработчика
        flags = (*flags, f"-ffile-prefix-map={ROOT}=.")
        params = save(name + ".flags", "\n".join([str(ram), str(stack), *flags,
                      *(p.relative_to(ROOT).as_posix() for p in files)]))
        return compile_guest("dev/" + name, *files, ram=ram, stack=stack,
                             headers=[params, *common, *extra], flags=flags)

    flags = ("-DD2_GUEST", "-Isystem/dev")
    cc = build("cc", source_files(), 8388608, 262144, [ops, *CC.rglob("*.h"), *compat],
               [*FLAGS, *("-I"+str(p.relative_to(ROOT)) for p in INCLUDES), "-Isystem/dev/compat"])
    ld = build("ld", [DEV / "driver.c", DEV / "object.c", DEV / "ld/link.c"],
               4194304, 65536, flags=(*flags, "-DLINK_ONLY"))
    lua = build("lua", system.lua_sources(), 4194304, 262144, [ops, *LUA.rglob("*.h"), *(DEV/"lua").glob("*.h"), *compat],
                (*flags, "-Isystem/dev/compat", "-Icore/lua/src", "-Ibuild/dev"))
    make = build("make", [DEV / "make.c", DEV / "object.c"], 1048576, 131072, flags=flags)
    disk = build("mkdisk", [DEV / "mkdisk.c", DEV / "object.c", ROOT / "system/os/fs.c", ROOT / "system/os/bundle.c"],
                 4194304, 196608, [ROOT / "system/os/fs.h", ROOT / "system/os/bundle.h", ROOT / "system/os/pack.h", ROOT / "system/os/packed.h"], (*flags, "-DD2_DISK_IMAGE"))
    return cc, ld, lua, make, disk


def disk(name, files):
    target = OUT / name
    index = target.with_suffix(".list")
    names = "\n".join(name for name, _ in files)
    if (not index.is_file() or index.read_text(encoding="utf-8") != names or
            changed(target, [driver(), Path(__file__), ROOT / "tools/volume.py", *(f for _, f in files)])):
        if target.suffix == ".pek":
            from app_package import package
            package(target, files)
        else:
            volume(target, medium="data", files=files)
        index.write_text(names, encoding="utf-8")
    return target


def build():
    import firmware
    firmware.build()
    opcodes()
    compile_guest = system.guest_compiler()
    base, _, _ = system.build(compile_guest)
    binaries = programs(compile_guest)
    library = bootstrap(binaries[0], base)
    setup = system.media_setup(compile_guest, developer=True)
    editor = next(p for p in system.programs() if p.name == "desk-notepad")
    code = compile_guest("dev/code", *editor.modules, DEV/"highlight.c",
                         headers=list((ROOT/"system/os").glob("*.h")), flags=("-DPEK_CODE",),
                         ram=458752, stack=editor.stack)
    system.describe(code, "Код", "edit", "window")
    license_xcc, license_lua = XCC / "LICENSE", LUA / "COPYRIGHT"
    window = save("window.c", b"// @window\n"+(ROOT / "examples/desk/counter.c").read_bytes())
    examples = [("ex/readme.txt", DEV / "guide.txt"), ("ex/window.c", window),
                *(("ex/" + name, ROOT / "examples/dev" / name) for name in EXAMPLES)]
    tool_files = [
        ("package.app", DEV / "package.app"), ("code.d2", code),
        ("lib/xcc.txt", license_xcc), ("lib/lua.txt", license_lua), ("lib/peka.txt", ROOT / "LICENSE"),
        *(("bin/"+p.name, p) for p in binaries), ("lib/libc.a", library),
        *headers(), *examples]
    project = source_project()
    src_files = [("setup.d2", setup), ("readme.txt", DEV / "source.txt"),
                 ("src/readme.txt", DEV / "source.txt"), *project.disk()]
    catalog(base, project, [*(("apps/dev/"+name, path) for name, path in tool_files), *examples], src_files)
    package = disk("dev.pek", tool_files)
    return package, src_files


def disks(package, sources):
    tools = disk("tools.img", [("setup.bat", DEV / "setup.bat"), ("readme.txt", DEV / "guide.txt"), ("dev.pek", package)])
    return tools, disk("source.img", sources)


def archive(package, sources):
    import release
    files = {name: path for name, path in sources if name.startswith("src/")}
    files.update({"dev.pek": package, "LICENSE": ROOT/"LICENSE", "ASSETS.md": ROOT/"ASSETS.md",
                  "OFL-Unifont.txt": ROOT/"computer/licenses/OFL-Unifont.txt",
                  "lua.txt": LUA/"COPYRIGHT", "xcc.txt": XCC/"LICENSE"})
    archive_files(release.DIST/release.archives("dev")["dev"], files)


def voxelcore(game, play, images):
    import media
    with tempfile.TemporaryDirectory(dir=BUILD) as folder:
        pack = Path(folder)/media.PACK.name
        media.template(pack, ())
        media.add_dev(pack, images)
        tests(argparse.Namespace(game=game, action="play" if play else "headless", media_pack=pack, dev_disks=True,
                                 system_image=system.IMAGE, suites="", seed=1,
                                 timeout=None if play else 90, firmware=None,
                                 pc=True, bios=True, system=True, floppy=None, hdd=None))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("build", "package", "play", "test"))
    parser.add_argument("--game", type=Path, default=Path(os.getenv("VOXELCORE_ROOT", ROOT / ".local/game")))
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--headless", action="store_true", help="Диски в инвентаре и обе среды в VoxelCore")
    mode.add_argument("--compare", action="store_true", help="Сравнить C с d2cc на одинаковых входах")
    mode.add_argument("--self", action="store_true", help="Две полные пересборки CC и libc в госте")
    mode.add_argument("--system", action="store_true", help="Собрать PekOS, перенести и запустить рабочий стол")
    mode.add_argument("--lua", action="store_true", help="Пересобрать Lua в госте и проверить выпуск .D2")
    args = parser.parse_args()
    if args.action != "test" and (args.headless or args.compare or args.self or args.system or args.lua):
        parser.error("Режим проверки можно указать только для test")
    package, sources = build()
    if args.action == "package":
        archive(package, sources)
        return
    images = disks(package, sources)
    if args.action == "build":
        print(package, *images)
    elif args.action == "play" or args.headless:
        voxelcore(args.game, args.action == "play", images)
    elif args.action == "test":
        import dev_tests
        if args.self:
            dev_tests.self_build(guest)
        elif args.system:
            dev_tests.system_build(guest)
        elif args.lua:
            dev_tests.lua_build(guest)
        elif args.compare:
            dev_tests.compare(guest)
        else:
            dev_tests.quick(guest)


if __name__ == "__main__":
    main()
