"""Проверка драйвера d2cc, перевода LLVM IR и выполнения программ из C."""

import argparse
import os
import re
import subprocess
import sys
import tempfile

import pressure
from project import BUILD, ROOT
from toolchain import CLANG, build_compiler

CASES = ROOT / "tests/cases"
WORK = BUILD / "compiler-tests"


def invoke(*args):
    result = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)
    if result.returncode:
        raise SystemExit(f"Сбой команды {args}\n{result.stderr.decode('utf-8', 'replace')}")
    return result.stdout


def compile_image(name, *args):
    dest = BUILD / f"d2cc-{name}.d2"
    invoke(build_compiler(), *args, "-o", dest)
    return dest


def native_values(source):
    exe = WORK / (source.stem + (".exe" if os.name == "nt" else ""))
    invoke(CLANG, "-std=c11", "-O2", "-ffp-contract=off", "-Wall", "-Wextra", "-DD2_NATIVE",
           "-Dmain=guest_main", "-I", ROOT / "core/sdk", "-I", ROOT / "computer/sdk", source, ROOT / "tests/host.c", "-o", exe)
    return [int(invoke(exe, str(key))) for key in range(8)]


def programs(files=False):
    rows = []

    def fixture(name, expected, *args):
        path = compile_image(name, *args)
        rows.append(" ".join([path.stem, *map(str, expected)]))

    for level in range(4):
        for name in ("files", "resources"):
            fixture(f"{name}-{level}", list(range(8)), CASES / f"libc_{name}.c", f"-O{level}")
    if files:
        return rows
    for name in ("stack", "records", "bulk", "decimal", "single", "jumps", "wide", "division", "wide_calls", "varargs", "variable", "permute", "libc_text"):
        source = CASES / f"{name}.c"
        values = native_values(source)
        for level in range(4):
            fixture(f"{name}-{level}", values, source, f"-O{level}")
    for level in range(4):
        for name in ("heap", "numbers"):
            fixture(f"{name}-{level}", list(range(8)), CASES / f"libc_{name}.c", f"-O{level}")
        fixture(f"exit-{level}", [17, "exit33", "exit34", "exit35", "exit36", "exit37", "exit38", "trap"],
                CASES / "libc_exit.c", f"-O{level}")
    fixture("vla", native_values(CASES / "variable.c"), CASES / "variable.c", "--stack", "1536", "-O0")
    fixture("vla-over", ["memory"] * 8, CASES / "variable.c", "--stack", "160", "-O0")
    fixture("vla-wrap", ["memory"] * 8, CASES / "stack_wrap.c", "-O0")
    fixture("overflow", ["memory"] * 8, CASES / "stack.c", "--ram", "4160")
    def funnel(n):
        k = n * 8
        a = (0x1234567823456789 << (k%32)) >> 32
        b = (0xBEEF1234 >> (k%16)) & 65535
        return ((a ^ b) + 2**31) % 2**32 - 2**31

    fixture("funnel", [funnel(i) for i in range(7)] + ["trap"], CASES / "funnel.ll")
    fixture("saturate", [-128, -128, -12, 0, 255, -1294967169, -128, 0], CASES / "saturate.ll")
    fixture("fpclass", [8, 1, 2, 10, 8, 0, 12, 16], CASES / "fpclass.ll")
    fixture("rotate", [123, 1231, 1312, 1123, 1231, 1312, 1123, 231], CASES / "rotate.ll")
    declaration, definition = WORK / "import.c", WORK / "export.c"
    record = "struct Item { int x, y; };\n"
    declaration.write_text(record + "extern const struct Item items[], origin;\n"
                           "int main(void) { return items[1].y + origin.x; }\n", encoding="ascii")
    definition.write_text(record + "const struct Item items[] = {{9,8}, {6,40}}, origin = {2,3};\n",
                          encoding="ascii")
    fixture("extern", [42] * 8, declaration, definition)
    fixture("reverse", [42] * 8, definition, declaration)
    for kind in ("int", "double", "calls", "mixed", "rotate"):
        name = "spill-" + kind
        listing = WORK / f"{name}.txt"
        if kind == "rotate":
            path = WORK / f"{name}.ll"
            text, values = pressure.rotation(80)
            path.write_text(text, encoding="utf-8")
        else:
            path = WORK / f"{name}.c"
            path.write_text(pressure.source(kind), encoding="utf-8")
            values = native_values(path)
        fixture(name, values, path, "--listing", listing)
        text = listing.read_text(encoding="utf-8")
        if kind == "mixed":
            for level in (0, 2, 3):
                fixture(f"{name}-{level}", values, path, f"-O{level}")
            # Оставляем ровно постоянную часть кадра, без места под VLA
            size = re.search(r"^main .*стек (\d+)", text, re.M)
            if not size:
                raise SystemExit("В листинге нет размера кадра")
            fixture("spill-small", ["memory"] * 8, path, "--stack", size.group(1))
        if not re.search(r"вытеснено [1-9]", text):
            raise SystemExit(f"Ожидалось вытеснение в {name}")
        if kind in ("double", "mixed") and "storef64" not in text:
            raise SystemExit("Нет вытеснения f64")
        if kind in ("calls", "mixed") and "calli " not in text:
            raise SystemExit("Нет косвенного вызова в проверке окна")
        if kind == "int":
            proc = subprocess.run([build_compiler(), path, "--ram", "4512", "-o", WORK / "large.d2"],
                                  capture_output=True, timeout=15)
            if proc.returncode != 1 or "не помещается в стек" not in proc.stderr.decode("utf-8", "replace"):
                raise SystemExit("Нет диагностики превышения стека при вытеснении")
    fixture("layout", list(range(8)), CASES / "layout.c")
    return rows


def save_cases(rows):
    (BUILD / "d2cc-cases.txt").write_text("\n".join(rows) + "\n", encoding="ascii")
    print(f"Образов для восьми вариантов ввода - {len(rows)}", flush=True)


def formats():
    # Пути с пробелами и кириллицей проходят через драйвер и запуск Clang
    directory = WORK / "сборка C"
    directory.mkdir(exist_ok=True)
    source = directory / "вход.c"
    header = directory / "value.h"
    source.write_text('#include <value.h>\nint main(void) { return ANSWER + STEP; }\n', encoding="utf-8")
    header.write_text("#ifndef ANSWER\n#define ANSWER 39\n#endif\n", encoding="utf-8")
    raw = compile_image("flags", source, "-I", directory, "-D", "STEP=3", "-DANSWER=0", "-U", "ANSWER")
    source.write_text("int main(void) { return 42; }\n", encoding="utf-8")
    if raw.read_bytes() != compile_image("constant", source).read_bytes():
        raise SystemExit("Неверный результат обработки -I, -D или -U")

    ir, bc, listing = WORK / "program.ll", WORK / "program.bc", WORK / "program.txt"
    original = compile_image("clang", ROOT / "examples/hello.c", "--ir", ir, "--listing", listing)
    invoke(CLANG, "-target", "i386-unknown-none", "-emit-llvm", "-c", ir, "-o", bc)
    text = listing.read_text(encoding="utf-8")
    if "sys " not in text or "hello.c:" not in text:
        raise SystemExit("В листинге отсутствует вызов устройства или привязка к исходнику")
    for path in (ir, bc):
        binary = compile_image("from-" + path.suffix[1:], path, "--clang", "unused-clang")
        if binary.read_bytes() != original.read_bytes():
            raise SystemExit(f"Входы C и {path.suffix} дали разный код")
    print("C, LLVM IR и bitcode дали одинаковые образы D2IR")
    sources = [ROOT / f"examples/{name}.c" for name in ("boot", "title")]
    objects = [WORK / (source.stem + ".bc") for source in sources]
    for source, obj in zip(sources, objects):
        invoke(build_compiler(), "-c", source, "-o", obj)
    combined = compile_image("combined", *sources)
    separate = compile_image("separate", *objects, "--clang", "unused-clang")
    mixed = compile_image("mixed", sources[0], objects[1])
    if not combined.read_bytes() == separate.read_bytes() == mixed.read_bytes():
        raise SystemExit("Раздельная сборка изменила образ")
    print("Сборки заставки из двух .c, двух .bc и смеси .c с .bc совпали")


def library():
    # Неразрешённые ссылки сохраняются в объекте до окончательной сборки
    src = WORK / "library.c"
    src.write_text('#include <string.h>\nint main(void){return (int)strlen("guest");}\n', encoding="ascii")
    obj, ir = WORK / "library.bc", WORK / "library.ll"
    invoke(build_compiler(), "-c", src, "-o", obj, "--ir", ir)
    if not re.search(r"^declare .*@strlen\(", ir.read_text(encoding="utf-8"), re.M):
        raise SystemExit("В объектный файл преждевременно добавлена libc")
    linked = compile_image("library", obj, "--clang", "unused-clang", "--ir", ir)
    text = ir.read_text(encoding="utf-8")
    if not re.search(r"^define .*@strlen\(", text, re.M) or "@malloc(" in text or "@printf(" in text:
        raise SystemExit("Нарушена выборка функций libc при связывании")
    if linked.read_bytes() != compile_image("library-source", src).read_bytes():
        raise SystemExit("Раздельная сборка с libc изменила образ")
    impl = WORK / "own.c"
    impl.write_text('#include <string.h>\nsize_t strlen(const char *s){(void)s;return 3;}\n', encoding="ascii")
    user = compile_image("provided", obj, impl)
    if user.read_bytes() != compile_image("provided-alone", obj, impl, "-nostdlib").read_bytes():
        raise SystemExit("libc заменила определение программы")
    src.write_text('#include <stdio.h>\nint main(void){return printf("%d",42);}\n', encoding="ascii")
    full = compile_image("printf", src)
    small = compile_image("printf-int", src, "--no-printf-float")
    if small.stat().st_size>=full.stat().st_size:
        raise SystemExit("Компактная libc оставила в программе вывод вещественных чисел")
    print("Выборочное связывание libc, компактный printf, -c, -nostdlib и собственная реализация прошли")


def diagnostics():
    dest = WORK / "old.d2"
    previous = b"previous"
    dest.write_bytes(previous)
    count = 0

    def reject(expected, *args):
        nonlocal count
        proc = subprocess.run([build_compiler(), *args, "-o", dest], capture_output=True, timeout=15)
        errors = proc.stderr.decode("utf-8", "replace")
        if (proc.returncode != 1 or expected not in errors or dest.read_bytes() != previous
                or (expected == "missing" and "reject.c:4:" not in errors)):
            raise SystemExit(f"Ошибка проверки диагностики {expected!r}, код {proc.returncode}\n{errors}")
        count += 1

    def source(name, text):
        path = WORK / name
        path.write_text(text + "\n", encoding="utf-8")
        return path

    def ir(text):
        return source("invalid.ll", 'target datalayout = "e-p:32:32"\n' + text)

    hello = ROOT / "examples/hello.c"
    reject("missing", CASES / "reject.c")
    reject("strlen", source("missing-library.c", '#include <string.h>\nint main(void){return strlen("a");}'),
           "-nostdlib")
    reject("Несовместимое объявление libc", source("wrong.c", "int strlen(int); int main(void){return strlen(0);}"))
    reject("Несовместимые объявления", ir("declare void @legacy(...)\ndefine i32 @main(){call void (...) @legacy(i32 1)\nret i32 0}"),
           source("impl.ll", 'target datalayout = "e-p:32:32"\ndefine void @legacy(ptr %p){ret void}'))
    reject("Путь используется дважды", hello, "--listing", dest)
    reject("Путь используется дважды", dest)
    reject("Для -c", "-c", hello, hello)
    reject("Не найден Clang", hello, "--clang", "d2-missing-clang")
    reject("ОЗУ", hello, "--ram", "-1")
    reject("ОЗУ", hello, "--ram", "67108865")
    reject("Стек", hello, "--stack", "0")
    reject("стек C", CASES / "stack.c", "--stack", "4")
    reject("Данные не помещаются", hello, "--ram", "4097")
    port = source("port.c", '#include "d2_vm.h"\nint main(void){return d2_sys(2,65536);}')
    compile_image("port", port, "--ram", "131072", "-nostdlib")
    reject("буфера", ROOT / "examples/boot.c", ROOT / "examples/title.c", "--ram", "320000")
    for length in ("d2_sys(1,0)", "-1"):
        reject("буфера", source("buffer.c", '#include "d2_vm.h"\nint main(void){return '
                                f'd2_sys_buffer(7,8192,{length});}}'))
    reject("32-битными", source("wide.ll", 'target datalayout = "e-p:64:64"\ndefine i32 @main(){ ret i32 1 }'))
    reject("little-endian", source("big.ll", 'target datalayout = "E-p:32:32"\ndefine i32 @main(){ ret i32 1 }'))
    reject("LLVM", ir("define i32 @main(){ ret void }"))
    reject("main", ir("define i32 @another(){ ret i32 0 }"))
    reject("i128", ir("define i128 @big(){ ret i128 0 }\ndefine i32 @main(){ ret i32 0 }"))
    reject("Порт", ir("declare i32 @d2_sys(i32,i32)\ndefine i32 @main(){ %x = call i32 @d2_sys(i32 -1, i32 2)\nret i32 %x }"))
    reject("выравнивание", ir("define ptr @vla(i32 %n){ %x = alloca i8, i32 %n, align 32\nret ptr %x }\ndefine i32 @main(){ ret i32 0 }"))
    reject("сигнатура", ir("declare void @d2_sys(i32)\ndefine i32 @main(){ call void @d2_sys(i32 1)\nret i32 0 }"))
    reject("64 параметров", ir("define void @many(" + ",".join(["i32"] * 65) + "){ ret void }\ndefine i32 @main(){ ret i32 0 }"))
    reject("Несовместимые объявления", source("a.c", "int f(int); int main(void) { return f(4); }"),
           source("b.c", "double f(double x) { return x; }"))
    reject("Несовместимые объявления", source("a.c", "struct X {int n;}; extern struct X v; int main(void){return v.n;}"),
           source("b.c", "struct X {short n;}; struct X v = {13};"))
    reject("Несовместимые объявления", source("a.c", "extern int v[3]; int main(void){return v[1];}"),
           source("b.c", "int v[2] = {5,9};"))
    reject("связывания", hello, hello)
    print(f"Проверок отказа с сохранением прежнего образа - {count}", flush=True)


def scenes(engines):
    examples = ROOT / "examples"
    sources = {"boot": [examples / "boot.c", examples / "title.c"],
               "island": [examples / "island" / f"{name}.c" for name in ("main", "draw", "sky")]}
    for scene, files in sources.items():
        for level in range(4):
            image = compile_image(f"{scene}-{level}", *files, f"-O{level}")
            print(f"{scene} -O{level}   {image.stat().st_size} байт", flush=True)
            for engine in engines:
                subprocess.run([sys.executable, "-B", ROOT / "tools/project.py", engine, "--suites", "boot",
                                "--firmware", image, "--scene", scene], check=True)
    with tempfile.TemporaryDirectory(dir=WORK) as tmp:
        exe = os.path.join(tmp, "native.exe" if os.name == "nt" else "native")
        frames = os.path.join(tmp, "turn.bin")
        invoke(CLANG, "-std=c11", "-O2", "-DD2_NATIVE", "-DD2_FULL_TURN", "-I", ROOT / "core/sdk", "-I", ROOT / "computer/sdk",
               *sources["island"], ROOT / "tests/native.c", "-o", exe)
        with open(frames, "wb") as stream:
            subprocess.run([exe], stdout=stream, stderr=subprocess.PIPE, timeout=30, check=True)
        subprocess.run([os.environ.get("LUAJIT", "luajit"), ROOT / "tests/turn.lua",
                        BUILD / "d2cc-island-1.d2", frames], check=True, timeout=90)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--standalone", action="store_true", help="Проверять без VoxelCore")
    parser.add_argument("--files", action="store_true", help="Только файловая libc и ресурсы")
    parser.add_argument("--full", action="store_true", help="Сверить обе сцены на -O0..-O3 и оборот камеры")
    args = parser.parse_args()
    WORK.mkdir(exist_ok=True, parents=True)
    build_compiler()
    if not args.files:
        formats()
        library()
        diagnostics()
    save_cases(programs(args.files))
    engines = ["test"] if args.standalone else ["test", "headless"]
    for engine in engines:
        subprocess.run([sys.executable, "-B", ROOT / "tools/project.py", engine, "--suites", "d2cc"], check=True)
    if args.full:
        scenes(engines)


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as error:
        sys.exit(error.returncode)
