"""Упаковка Lua и привязок пользователя в автономную программу D2IR."""

import argparse
from pathlib import Path
import subprocess
import tempfile

LUA = Path(__file__).resolve().parent


def compile_lua(cc, source, output, bindings=None, sdk=None):
    text = source.read_bytes()
    if len(text) > 1024 * 1024 or b"\0" in text or text.startswith(b"\x1b"):
        raise ValueError("Нужен исходный текст Lua размером до 1 МиБ")
    src = LUA / "src"
    sources = [p for p in sorted(src.glob("*.c")) if p.name not in ("liolib.c", "loadlib.c")]
    output.parent.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as temp:
        data = Path(temp) / "source.h"
        rows = [",".join(map(str, text[i : i + 32])) + "," for i in range(0, len(text), 32)]
        data.write_text("static const char source[]={\n" + "\n".join(rows) + "0};\n", encoding="ascii")
        command = [cc, *sources, LUA / "guest.c", "-I", src, "-I", temp, "-DD2_EMBEDDED_LUA",
                   f"-ffile-prefix-map={LUA}=lua", "--ram", "4194304", "--stack", "262144"]
        if sdk:
            command.extend(["--sdk", sdk])
        if bindings:
            command.extend([bindings, "-DD2_BINDINGS"])
        subprocess.run([*command, "-o", output], check=True)


if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("source", type=Path)
    args.add_argument("-o", "--output", type=Path, required=True)
    args.add_argument("--bindings", type=Path, help="Модуль C с функцией d2_open")
    args.add_argument("--cc", default="d2cc", help="Имя или путь к d2cc")
    args.add_argument("--sdk", type=Path, help="Каталог заголовков и libc.bc")
    opt = args.parse_args()
    try:
        compile_lua(opt.cc, opt.source, opt.output, opt.bindings, opt.sdk)
    except subprocess.CalledProcessError as error:
        args.exit(error.returncode)
    except (ValueError, OSError) as error:
        args.exit(1, f"{error}\n")
