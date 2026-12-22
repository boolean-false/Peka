"""Дисковая сборка для каталога PekOS с оригинальным дистрибутивом Shareware 1.9."""
import hashlib
import shutil
import tempfile
from pathlib import Path

from app_package import pack
from doom_build import DEFAULT, build_port
from project import ROOT, BUILD, archive_files
from toolchain import build_compiler

FILES = {
    "doom19s.zip": "cacf0142b31ca1af00796b4a0339e07992ac5f21bc3f81e7532fe1b5e1b486e6",
    "puff.c": "5b9d75aeb5baf3575415bc6ade3f2a02e50b6b971b3f8b4fda2b03543bc6e52f",
    "puff.h": "969b7be2a930db0cdcb19b0e5b29ae6741f5a8f663b6dba6d647e12ec60cfa8e",
}


def main():
    for name, digest in FILES.items():
        path = DEFAULT / name
        if not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest() != digest:
            raise SystemExit(f"Проверьте {path}")
    linux = DEFAULT / "linuxdoom-1.10"
    port = ROOT / "ports/doom"
    binary = build_port(build_compiler(), linux, 1, "disk", shareware=DEFAULT)
    output = BUILD / "doom-shareware"
    output.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output) as tmp:
        folder = Path(tmp)
        for src in (binary, port / "package.app", port / "icon.bmp", DEFAULT / "doom19s.zip", DEFAULT / "LICENSE.TXT",
                    port / "CONFIG.CFG", DEFAULT / "puff.h"):
            shutil.copyfile(src, folder / src.name)
        pack(folder, output / "doom.pek")
    sources = {f"doom-src/{name}": DEFAULT / name for name in ("puff.h", "puff.c", "LICENSE.TXT")}
    for path in sorted(linux.iterdir()):
        if path.suffix in (".h", ".c"):
            sources[f"doom-src/linuxdoom-1.10/{path.name}"] = path
    sources["ports/keys.h"] = ROOT / "ports/keys.h"
    suffixes = {".c", ".h", ".inc", ".cpp", ".hpp", ".cmake", ".md"}
    for name in ("ports/doom", "core/sdk", "system/sdk", "computer/sdk", "core/compiler"):
        for path in sorted((ROOT / name).rglob("*")):
            if path.suffix not in suffixes and path.name not in ("package.app", "icon.bmp", "CONFIG.CFG", "CMakeLists.txt"):
                continue
            if path.is_file() and not path.is_symlink() and not any(p.startswith(".") for p in path.relative_to(ROOT).parts):
                sources[path.relative_to(ROOT).as_posix()] = path
    for name in ("doom_build", "doom_shareware",
                 "app_package", "appinfo", "release", "signing", "project", "volume", "toolchain", "disk", "screen"):
        sources[f"tools/{name}.py"] = ROOT / f"tools/{name}.py"
    for name in ("LICENSE", "core/VERSION", "core/vm/isa.lua", "docs/DOOM.md", "docs/D2CC.md", "tools/volume.c", "tools/packed.h", "system/os/packed.h", "system/os/pack.h", "system/os/fs.c", "system/os/fs.h"):
        sources[name] = ROOT / name
    archive_files(output / "source.zip", sources)


if __name__ == "__main__":
    main()
