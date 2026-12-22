"""Прошивка M1 и диски, которые загружаются без PekOS."""

import argparse
from pathlib import Path
import subprocess

from disk import pack
from project import ROOT, BUILD
from toolchain import BARE_SDK, build_compiler

PROGRAMS = BUILD / "programs"
BIOS = PROGRAMS / "bios.d2"
SERVICE = PROGRAMS / "service.img"
KERNEL = BUILD / "kernel.img"
SDK = ROOT / "computer/sdk"
FIRMWARE = ROOT / "computer/firmware"


def changed(target, inputs):
    return not target.is_file() or any(p.stat().st_mtime_ns > target.stat().st_mtime_ns for p in inputs)


def compile_guest(source, target, headers=(), *, ram=None):
    cc = build_compiler()
    inputs = [cc, ROOT / "core/sdk/d2_vm.h", Path(__file__), source, *headers, *SDK.rglob("*.h")]
    if changed(target, inputs):
        args = ["--ram", str(ram)] if ram else []
        target.parent.mkdir(exist_ok=True, parents=True)
        subprocess.run([cc, source, "--sdk", BARE_SDK, "-nostdlib", "-I", SDK, "-I", SDK / "include",
                        *args, "-o", target], cwd=ROOT, check=True)


def build():
    compile_guest(FIRMWARE / "bios.c", BIOS, FIRMWARE.glob("*.h"))
    diagnostics = BUILD / "diagnostics.d2"
    compile_guest(ROOT / "examples/diagnostics.c", diagnostics, [ROOT / "examples/panel.h", ROOT / "examples/boot.h"])
    if changed(SERVICE, [diagnostics, ROOT / "tools/disk.py"]):
        SERVICE.write_bytes(pack(diagnostics, "floppy"))


def kernel():
    main, child = BUILD / "minimal.d2", BUILD / "child.d2"
    folder = ROOT / "examples/kernel"
    compile_guest(folder / "main.c", main, [folder / "font.h"], ram=262144)
    compile_guest(folder / "child.c", child, ram=131072)
    if changed(KERNEL, [main, child, ROOT / "tools/disk.py"]):
        KERNEL.write_bytes(pack(main, "data") + pack(child, "data"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kernel", action="store_true", help="Собрать независимое ядро и его приложение")
    if parser.parse_args().kernel:
        kernel()
    else:
        build()
