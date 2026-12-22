"""Сборка из архива Git и проверка состава выпуска."""

import argparse
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import zipfile

from project import ROOT, BUILD

PACKS = {"peka": "peka", "media": "peka_media"}
PEKA_IMAGES = {"programs/bios.d2", "disks/service.img", "disks/boot.img"}
PEKA_RUNTIME = {
    "modules/vm/runtime.lua", "modules/machine/platform.lua", "modules/machine/crypto.lua",
    "modules/machine/VERSION", "modules/shared.lua", "modules/shared_store.lua", "fonts/unifont.bitmap",
}
TARGETS = {
    "peka": ("project", "package"),
    "dev": ("development", "package"),
    "media": ("media", "package"),
    "d2": ("platform_pack", "d2"),
    "computer": ("platform_pack", "computer"),
    "pekos": ("platform_pack", "pekos"),
}
TITLES = {"peka": "Peka", "dev": "Peka Dev", "media": "Peka Media",
          "computer": "Peka Computer", "d2": "D2", "pekos": "PekOS"}
VERSION = r"(?:0|[1-9][0-9]{0,2})"
TAG = re.compile(rf"peka-v({VERSION}\.{VERSION}\.{VERSION})(?:-rc\.([1-9][0-9]{{0,2}}))?")
PART = 512 * 1024
DIST = ROOT / "dist"


def package(product):
    path = ROOT / "platforms/voxelcore" / PACKS[product] / "package.json"
    data = json.loads(path.read_text(encoding="utf-8"))
    if data["id"] != PACKS[product]:
        raise ValueError(f"Проверьте id в {path}")
    return data


def dev_info():
    from app_package import metadata
    return metadata((ROOT/"system/dev/package.app").read_bytes(), online=True)


def version(product):
    if product == "dev":
        return dev_info()["version"]
    if product in PACKS:
        return package(product)["version"]
    if product == "pekos":
        import system
        return system.version()
    return (ROOT / ("core" if product == "d2" else "computer") / "VERSION").read_text().strip()


def release_number(tag):
    match = TAG.fullmatch(tag)
    if not match:
        raise ValueError(f"Неизвестный тег {tag}")
    expected = version("peka")
    if match[1] != expected:
        raise ValueError(f"Тег {tag} не совпадает с версией в исходниках {expected}")
    return tag.removeprefix("peka-v")


def metadata(product, commit, tag=None):
    number = version(product)
    requires, includes = {}, {}
    if product in PACKS:
        for dep in package(product).get("dependencies", ()):
            name, minimum = dep.removeprefix("!").split("@>=")
            requires["voxelcore" if name == "base" else name] = minimum
    if product == "peka":
        includes = {p: version(p) for p in ("d2", "computer", "pekos")}
    elif product == "dev":
        includes["pekos_src"] = version("pekos")
        requires["pekos"] = dev_info()["requires"]
    elif product == "pekos":
        requires["computer"] = "0.11.0"
    elif product == "computer":
        includes["d2"] = version("d2")
        requires["luajit"] = "2.1"
    elif product == "d2":
        requires["luajit"] = "2.1"
    data = dict(format=1, product=product, title=f"{TITLES[product]} {number}", version=number,
                commit=commit, requires=requires, includes=includes, local=False)
    if product == "peka":
        data["tag"] = tag or f"peka-v{number}"
        label = release_number(data["tag"])
        data["prerelease"] = label != number
        data["title"] = "Peka " + label.replace("-rc.", " RC")
    return data


def archives(product, tag=None):
    v = release_number(tag) if product == "peka" and tag else version(product)
    if product == "d2":
        return {"runtime": f"D2-Runtime-{v}.zip", "sdk": f"D2-SDK-{v}.zip"}
    base = {"peka": "Peka", "dev": "PekaDev", "media": "PekaMedia",
            "computer": "Peka-Computer", "pekos": "PekOS"}[product]
    return {product: f"{base}-{v}.zip"}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def describe(name, data):
    return dict(name=name, size=len(data), sha256=digest(data))


def image_info(image, output=None):
    if not image.startswith(b"D2B1") or len(image) % 512 or len(image) > 16 * 1024**2:
        raise ValueError("Повреждён установочный диск PekOS")
    return parts(image, "install.img", output)


def parts(image, filename, output=None):
    info = describe(filename, image)
    info["parts"] = []
    for pos in range(0, len(image), PART):
        block = image[pos:pos+PART]
        name = f"{Path(filename).stem}-{pos//PART:02d}.part"
        info["parts"].append(describe(name, block))
        if output:
            (output / name).write_bytes(block)
    return info


def check_zip(path, kind):
    """Проверка состава отделена от упаковщика, в том числе для локальной сборки."""
    licenses = {"LICENSE": "LICENSE"}
    disks = set()
    required = set()
    if kind in PACKS:
        name = PACKS[kind]
        licenses = {f"{name}/licenses/{n}": n for n in ("LICENSE", "ASSETS.md")}
        required.update((f"{name}/package.json", f"{name}/icon.png", f"{name}/scripts/world.lua"))
        if kind == "peka":
            disks = {f"{name}/{path}" for path in PEKA_IMAGES}
            required.update(f"{name}/{path}" for path in PEKA_RUNTIME)
            licenses["peka/licenses/MECHANICS.md"] = "platforms/voxelcore/peka/licenses/MECHANICS.md"
            for n in ("OFL-Unifont.txt", "Unicode.txt"):
                licenses["peka/licenses/" + n] = "computer/licenses/" + n
        else:
            disks = {"peka_media/disks/tools.img", "peka_media/disks/source.img"}
            licenses.update({"peka_media/licenses/lua.txt": "core/lua/COPYRIGHT",
                             "peka_media/licenses/xcc.txt": "system/dev/cc/xcc/LICENSE",
                             "peka_media/licenses/OFL-Unifont.txt": "computer/licenses/OFL-Unifont.txt"})
    elif kind == "dev":
        required.update(("dev.pek", "src/readme.txt"))
        licenses.update({"lua.txt": "core/lua/COPYRIGHT", "xcc.txt": "system/dev/cc/xcc/LICENSE",
                         "ASSETS.md": "ASSETS.md", "OFL-Unifont.txt": "computer/licenses/OFL-Unifont.txt"})
    elif kind == "pekos":
        disks = {"install.img", "hdd.img"}
        licenses.update({"ASSETS.md": "ASSETS.md", "OFL-Unifont.txt": "computer/licenses/OFL-Unifont.txt"})
    else:
        required.update(("core/d2.lua", "core/vm/isa.lua", "core/vm/runtime.lua"))
        if kind == "sdk":
            required.add("core/compiler/CMakeLists.txt")
            licenses["core/lua/COPYRIGHT"] = "core/lua/COPYRIGHT"
        elif kind == "computer":
            disks = {"build/kernel.img", "build/programs/bios.d2"}
            required.add("platforms/standalone/console.lua")
            for n in ("OFL-Unifont.txt", "Unicode.txt"):
                licenses["computer/licenses/" + n] = "computer/licenses/" + n

    with zipfile.ZipFile(path) as z:
        names = z.namelist()
        if len(set(n.casefold() for n in names)) != len(names) or z.testzip():
            raise ValueError(f"Повреждён архив или повторяются имена в {path.name}")
        missing = (required | disks | licenses.keys()) - set(names)
        if missing:
            raise ValueError(f"В {path.name} нет {sorted(missing)}")
        for entry in names:
            if ("\\" in entry or ":" in entry or any(not p or p.startswith(".") for p in entry.split("/"))
                    or entry.lower().endswith((".pak", ".wad", ".zip", ".key", ".pem", ".exe", ".dll"))
                    or (entry.lower().endswith((".img", ".d2")) and entry not in disks)
                    or (kind == "dev" and entry not in required and entry not in licenses and not entry.startswith("src/"))
                    or (kind in PACKS and not entry.startswith(PACKS[kind] + "/"))):
                raise ValueError(f"Лишний файл в {path.name}   {entry}")
        for dest, src in licenses.items():
            if z.read(dest) != (ROOT / src).read_bytes():
                raise ValueError(f"Проверьте лицензию {dest}")
        if kind in PACKS and json.loads(z.read(PACKS[kind] + "/package.json")) != package(kind):
            raise ValueError(f"Изменён package.json в {path.name}")
        if kind == "pekos":
            return image_info(z.read("install.img"))
        if kind == "peka":
            if z.read("peka/modules/machine/VERSION").decode().strip() != version("computer"):
                raise ValueError("Неверная версия компьютера в моде")
            image_info(z.read("peka/disks/boot.img"))


def manifest(product, commit, folder, tag=None):
    data = metadata(product, commit, tag)
    data["files"] = []
    for kind, name in archives(product, tag).items():
        path = folder / name
        update = check_zip(path, kind)
        if update:
            data["image"] = update
        data["files"].append(describe(name, path.read_bytes()))
    return data


def write_or_check(folder, product, commit, *, write=False, tag=None):
    data = manifest(product, commit, folder, tag)
    raw = (json.dumps(data, ensure_ascii=False, indent=2) + "\n").encode()
    sums = "".join(f"{f['sha256']}  {f['name']}\n" for f in data["files"])
    sums += f"{digest(raw)}  manifest.json\n"
    for name, content in (("manifest.json", raw), ("SHA256SUMS", sums.encode())):
        path = folder / name
        if write:
            path.write_bytes(content)
        elif path.read_bytes() != content:
            raise ValueError(f"Не совпадает {name} в {folder}")
    expected = {f["name"] for f in data["files"]} | {"manifest.json", "SHA256SUMS"}
    if {p.name for p in folder.iterdir()} != expected or any(p.is_symlink() for p in folder.iterdir()):
        raise ValueError(f"Проверьте состав каталога {folder}")
    return data


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT, text=True).strip()


@contextmanager
def snapshot(commit):
    BUILD.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=BUILD, prefix="release-") as tmp:
        folder = Path(tmp)
        # Архив Git исключает кэш компилятора, локальные диски и файлы из соседних сборок.
        source = folder / "source.zip"
        git("archive", "--format=zip", f"--output={source}", commit)
        with zipfile.ZipFile(source) as z:
            z.extractall(folder)
        env = os.environ.copy()
        env.pop("PYTHONPATH", None)
        llvm = ROOT / ".local/llvm/lib/cmake/llvm"
        if (llvm / "LLVMConfig.cmake").is_file():
            env.setdefault("LLVM_DIR", str(llvm))
        yield folder, env


def build(tag, commit, dest):
    with snapshot(commit) as (folder, env):
        subprocess.run([sys.executable, "-B", "tools/project.py", "package"], cwd=folder, env=env, check=True)
        output = folder / "dist"
        name = archives("peka")["peka"]
        target = archives("peka", tag)["peka"]
        if name != target:
            (output / name).rename(output / target)
        data = write_or_check(output, "peka", commit, write=True, tag=tag)
        if dest.exists():
            if write_or_check(dest, "peka", commit, tag=tag) != data:
                raise ValueError(f"Уже есть другой выпуск {dest}. Сохраните его отдельно")
        else:
            dest.parent.mkdir(parents=True, exist_ok=True)
            output.rename(dest)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("build", "check", "list"))
    parser.add_argument("tag", nargs="?")
    args = parser.parse_args()
    if not args.tag and args.action != "list":
        parser.error("Нужен тег выпуска")
    tag = args.tag or f"peka-v{version('peka')}"
    names = archives("peka", tag)
    if args.action == "list":
        print(tag, *names.values())
        return
    commit = git("rev-parse", "--verify", f"refs/tags/{tag}^{{commit}}")
    if git("rev-parse", "HEAD") != commit or git("status", "--porcelain", "--untracked-files=no"):
        raise ValueError("Для выпуска нужен чистый рабочий каталог на коммите тега")
    dest = DIST / "releases" / tag
    if args.action == "build":
        build(tag, commit, dest)
    data = write_or_check(dest, "peka", commit, tag=tag)
    print(f"{data['title']}   {commit}   {dest}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, zipfile.BadZipFile, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
