"""Сборка примеров, сравнение с нативным C и запуск вне игры."""

import argparse
from functools import lru_cache
import os
from pathlib import Path
import shutil
import subprocess
import sys

from project import BUILD, DEMO, ROOT, check_frames
from screen import write_png

NATIVE_BUILD = BUILD / "compiler"
D2CC = NATIVE_BUILD / "bin" / ("d2cc.exe" if os.name == "nt" else "d2cc")
CLANG = os.environ.get("CLANG", "clang")
EXTENSIONS = [ROOT / "computer/sdk", ROOT / "system/sdk"] if (ROOT / "system/sdk/libc/libc.c").is_file() else []
BARE_SDK = NATIVE_BUILD / ("d2-sdk" if EXTENSIONS else "sdk")


def configure(source=ROOT / "core/compiler", output=NATIVE_BUILD, *, extended=True):
    cmake = ["cmake", "-S", source, "-B", output, "-DCMAKE_BUILD_TYPE=Release"]
    extra = ";".join(p.as_posix() for p in EXTENSIONS) if extended else ""
    cmake.append(f"-DD2_SDK_EXTENSIONS={extra}")
    if (os.name != "nt" and "CMAKE_GENERATOR" not in os.environ and shutil.which("ninja")
            and not (output / "CMakeCache.txt").exists()):
        cmake.extend(["-G", "Ninja"])
    if clang := shutil.which(CLANG):
        cmake.append(f"-DD2_CLANG:FILEPATH={clang}")
    paths = [ROOT / ".local/llvm/lib/cmake/llvm"]
    brew = shutil.which("brew")
    if brew:
        opt = Path(subprocess.check_output([brew, "--prefix"], text=True).strip()) / "opt"
        paths.extend(opt / name / "lib/cmake/llvm" for name in ("llvm@21", "llvm"))
        if "CMAKE_PREFIX_PATH" not in os.environ and (opt / "zstd").is_dir():
            cmake.append(f"-DCMAKE_PREFIX_PATH={opt / 'zstd'}")
    llvm_dir = os.getenv("LLVM_DIR") or next((p for p in paths if (p / "LLVMConfig.cmake").is_file()), None)
    if llvm_dir:
        cmake.append(f"-DLLVM_DIR={llvm_dir}")
    subprocess.run(cmake, check=True)


@lru_cache(maxsize=1)
def build_compiler(reconfigure=False):
    if reconfigure or not (NATIVE_BUILD / "CMakeCache.txt").exists() or not D2CC.is_file():
        configure()
    build_native(NATIVE_BUILD)
    return D2CC


def build_native(output):
    subprocess.run(["cmake", "--build", output, "--config", "Release", "--target", "d2cc",
                    "--parallel", os.getenv("CMAKE_BUILD_PARALLEL_LEVEL") or "4"], check=True)


def install_sdk(output, dest):
    subprocess.run(["cmake", "--install", output, "--config", "Release", "--prefix", dest], check=True)
    return dest / "bin" / D2CC.name


def compiler(*args):
    return [build_compiler(), *args]


def compile_example(name, *sources):
    dest = BUILD / f"{name}.d2"
    subprocess.run(compiler(*sources, "-o", dest, "--listing", BUILD / f"{name}.txt",
                            "--ir", BUILD / f"{name}.ll"), check=True)
    return dest


def verify(scene="boot", standalone=False):
    if scene == "boot":
        sources = [ROOT / "examples/boot.c", ROOT / "examples/title.c"]
        firmware = compile_example("candidate", *sources)
        compile_example("hello", ROOT / "examples/hello.c")
        for name in ("abi", "phi", "widths"):
            compile_example(name, ROOT / f"tests/cases/{name}.c")
        suites = "compiler,boot"
    else:
        sources = [ROOT / f"examples/island/{name}.c" for name in ("main", "draw", "sky")]
        firmware = compile_example("island", *sources)
        suites = "boot"
    prefix = "" if scene == "boot" else f"{scene}-"
    native = BUILD / (prefix + ("native.exe" if os.name == "nt" else "native"))
    subprocess.run([CLANG, "-std=c11", "-O2", "-Wall", "-Wextra", "-DD2_NATIVE",
                    "-I", ROOT / "core/sdk", "-I", ROOT / "computer/sdk", *sources, ROOT / "tests/native.c", "-o", native], check=True)
    result = subprocess.run([native], check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=10)
    if result.stderr.replace(b"\r\n", b"\n") != b"D2\n":
        raise SystemExit("Ошибка последовательного порта в проверочной сборке")
    (BUILD / f"{prefix}native.bin").write_bytes(result.stdout)
    check_frames(prefix + "native", scene)
    runner = [sys.executable, "-B", ROOT / "tools/project.py"]
    for engine, filename in (("test", "standalone.bin"), ("headless", "voxel.bin")):
        if standalone and engine == "headless":
            continue
        subprocess.run([*runner, engine, "--suites", suites, "--scene", scene, "--firmware", firmware], check=True)
        if (BUILD / (prefix + filename)).read_bytes() != result.stdout:
            raise SystemExit(f"Кадры {filename} не совпадают с нативным C")
    if prefix:
        write_png(BUILD / f"{scene}.png", (BUILD / f"{prefix}standalone.bin").read_bytes()[:256000])
    print("Проверены нативная сборка и LuaJIT" + ("" if standalone else ", включая VoxelCore"))
    return firmware


def run_guest(argv):
    parser = argparse.ArgumentParser(description="Запустить D2IR вне VoxelCore")
    parser.add_argument("image", type=Path, nargs="?", default=DEMO)
    parser.add_argument("--frames", type=int, default=1)
    parser.add_argument("--budget", type=int, default=50_000_000)
    parser.add_argument("--mode", choices=("ref", "auto"), default="auto")
    parser.add_argument("--resource", type=Path, help="Доступный только для чтения ресурс 0")
    parser.add_argument("--keys", type=lambda n: int(n, 0), default=0, help="Удерживаемые клавиши D2_KEY_*")
    args = parser.parse_args(argv)
    exe = shutil.which(os.getenv("LUAJIT", "luajit"))
    if not exe:
        raise SystemExit("Не найден LuaJIT. Укажите путь в LUAJIT")
    if args.frames < 1 or args.budget < 1:
        parser.error("Нужны положительные лимиты")
    if not 0 <= args.keys < 2**31:
        parser.error("Неверная маска клавиатуры")
    if args.resource and (not args.resource.is_file() or args.resource.stat().st_size > 64 * 1024**2):
        parser.error("Нужен файл до 64 МиБ")
    raw = BUILD / "run.bin"
    raw.unlink(missing_ok=True)
    jit = ["-Osizemcode=8192,maxmcode=8192,maxtrace=8000"] if args.resource else []
    subprocess.run([exe, *jit, ROOT / "platforms/standalone/run.lua", args.image, str(args.frames), str(args.budget),
                    args.mode, raw, str(args.keys), *([args.resource] if args.resource else [])], check=True)
    if raw.exists():
        output = BUILD / "run.png"
        write_png(output, raw.read_bytes())
        print(f"Кадр записан в {output}")


def main():
    BUILD.mkdir(exist_ok=True)
    command, *args = sys.argv[1:]
    if command == "setup":
        subprocess.run([build_compiler(reconfigure=True), "--version"], check=True)
    elif command in ("d2-cc", "d2-lua", "d2-sdk"):
        cc = build_compiler()
        if command == "d2-sdk":
            install_sdk(NATIVE_BUILD, BUILD / "d2-sdk")
        elif command == "d2-cc":
            subprocess.run([cc, "--sdk", BARE_SDK, *args], check=True)
        else:
            subprocess.run([sys.executable, "-B", ROOT / "core/lua/d2lua.py", "--cc", cc,
                            "--sdk", BARE_SDK, *args], check=True)
    elif command == "cc":
        subprocess.run(compiler(*args), check=True)
    elif command == "run":
        run_guest(args)
    elif command in ("demo", "island"):
        parser = argparse.ArgumentParser(description="Сравнить три кадра с нативной сборкой")
        parser.add_argument("--standalone", action="store_true", help="Проверять без VoxelCore")
        verify("boot" if command == "demo" else "island", parser.parse_args(args).standalone)
    elif command == "firmware":
        shutil.copyfile(verify(), DEMO)
        print("Эталонная программа обновлена")
    else:
        raise SystemExit("Неизвестный режим")


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as exc:
        sys.exit(exc.returncode)
    except FileNotFoundError as exc:
        sys.exit(f"Файл или инструмент не найден {exc.filename}")
