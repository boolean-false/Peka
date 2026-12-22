"""Переносимые комплекты из одного дерева исходников. Никаких обращений к сети."""

import argparse
import re

from project import ROOT, archive_files

DIST = ROOT / "dist"


def select(*patterns):
    files = {}
    for pattern in patterns:
        paths = sorted(ROOT.glob(pattern))
        if not paths:
            raise FileNotFoundError(pattern)
        for path in paths:
            rel = path.relative_to(ROOT)
            if path.is_file() and not any(p.startswith(".") or p=="__pycache__" for p in rel.parts):
                files[rel.as_posix()] = path
    return files


def pack(title, version, files, readme):
    if not re.fullmatch(r"[0-9]+(?:\.[0-9]+){2}", version):
        raise ValueError(f"Неверная версия {title} {version}")
    contents = {"README.md": ROOT / readme, "LICENSE": ROOT / "LICENSE", **files}
    return archive_files(DIST / f"{title}-{version}.zip", dict(sorted(contents.items())))


def runtime():
    return select("core/VERSION", "core/d2.lua", "core/d2/*.lua", "core/vm/*.lua",
                  "examples/d2/quickstart.lua", "docs/D2IR.md")


def d2():
    version = (ROOT / "core/VERSION").read_text().strip()
    files = runtime()
    vm = pack("D2-Runtime", version, files, "core/README.md")
    files.update(select("core/compiler/CMakeLists.txt", "core/compiler/cmake/*.cmake",
                        "core/compiler/src/*.cpp", "core/compiler/src/*.hpp", "core/compiler/include/**/*.hpp",
                        "core/sdk/**/*.h", "core/sdk/**/*.inc", "core/sdk/standalone/libc.c",
                        "core/lua/**/*.c", "core/lua/**/*.h", "core/lua/COPYRIGHT", "core/lua/d2lua.py",
                        "examples/d2/*.c", "examples/d2/*.lua", "core/README.md"))
    return vm, pack("D2-SDK", version, files, "core/compiler/README.md")


def computer():
    import firmware
    firmware.build()
    firmware.kernel()
    version = (ROOT / "computer/VERSION").read_text().strip()
    files = runtime()
    files.update(select("computer/VERSION", "computer/machine/*.lua", "computer/sdk/**/*.h",
                        "computer/firmware/*.c", "computer/firmware/*.h", "computer/fonts/unifont.bitmap",
                        "computer/licenses/*.txt", "platforms/standalone/*.lua", "examples/kernel/*.c", "examples/kernel/*.h",
                        "core/sdk/d2_vm.h", "core/README.md"))
    files["build/kernel.img"] = firmware.KERNEL
    files["build/programs/bios.d2"] = firmware.BIOS
    return pack("Peka-Computer", version, files, "computer/README.md")


def pekos():
    import system
    system.build(system.guest_compiler(), demo=True)
    return pack("PekOS", system.version(), {"install.img": system.IMAGE, "hdd.img": system.DEMO,
                                   "ASSETS.md": ROOT / "ASSETS.md",
                                   "OFL-Unifont.txt": ROOT / "computer/licenses/OFL-Unifont.txt"},
                "system/README.md")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", choices=("d2", "computer", "pekos", "all"))
    target = parser.parse_args().target
    for name, make in (("d2", d2), ("computer", computer), ("pekos", pekos)):
        if target in (name, "all"):
            make()
