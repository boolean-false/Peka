"""Проверка и публикация независимых выпусков PekOS и Dev."""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

import app_package as apps
import release
import signing
from project import ROOT, BUILD

CONFIG = ROOT / "distribution"
VERSIONS = CONFIG / "versions.json"
CANDIDATES = release.DIST / "updates"
PRODUCTS = ("pekos", "dev")


def channel():
    header = (ROOT / "system/os/channel.h").read_text(encoding="utf-8")
    site = re.search(r'^#define PEK_SITE "([^"]+)"$', header, re.M)[1]
    key = re.search(r'^#define PEK_PUBLIC_KEY "([a-f0-9]{64})"$', header, re.M)[1]
    return site, bytes.fromhex(key)


def site(directory, data, message, sig, image):
    target = directory / "pekos"
    files = target / data["version"]
    files.mkdir(parents=True)
    if release.image_info(image, files) != data["image"]:
        raise ValueError("Установочный образ отличается от подписанного")
    (target / "index.bin").write_bytes(sig + message)


def read(path):
    return json.loads(path.read_text(encoding="utf-8"))


def assemble(commit, products, output):
    """Выполняется внутри архива. Версии, упаковщик и лицензии берутся из того же коммита."""
    for name in products:
        script, action = release.TARGETS[name]
        subprocess.run([sys.executable, "-B", f"tools/{script}.py", action], cwd=ROOT, check=True)
        data = release.write_or_check(release.DIST, name, commit, write=True)
        folder = output / name
        if folder.exists():
            if release.write_or_check(folder, name, commit) != data:
                raise ValueError(f"В {folder} лежит другая сборка")
            shutil.rmtree(release.DIST)
        else:
            folder.parent.mkdir(parents=True, exist_ok=True)
            shutil.move(release.DIST, folder)
        print(name, data["version"], data["files"][0]["sha256"], folder, flush=True)


def build(products, folder):
    # В подписанном манифесте остаётся исходный идентификатор выпуска.
    # Тот же архив можно воспроизвести из тега мода.
    groups = {}
    for name, item in products.items():
        commit = item["commit"]
        if not re.fullmatch("[0-9a-f]{40}", commit):
            raise ValueError("Укажите полный хеш коммита")
        source = commit
        if "sourceTag" in item:
            tag = item["sourceTag"]
            if not re.fullmatch(r"peka-v[0-9]+\.[0-9]+\.[0-9]+", tag):
                raise ValueError("Укажите тег выпуска Peka")
            source = release.git("rev-parse", "--verify", f"refs/tags/{tag}^{{commit}}")
        groups.setdefault((source, commit), []).append(name)
    for (source_id, commit), selected in groups.items():
        subprocess.run(["git", "merge-base", "--is-ancestor", source_id, "HEAD"], cwd=ROOT, check=True)
        with release.snapshot(source_id) as (source, env):
            subprocess.run([sys.executable, "-B", "tools/updates.py", "assemble", *selected,
                            "--commit", commit, "--folder", folder.resolve()], cwd=source, env=env, check=True)


def manifest(folder, product, commit, dest=None):
    """Подписываем и образ для гостя, и архив для установки вручную."""
    root = folder / product
    raw = (root / "manifest.json").read_bytes()
    data = json.loads(raw)
    number = apps.version(data["version"])
    if data["commit"] != commit or data["product"] != product or len(data["files"]) != 1:
        raise ValueError(f"Чужой выпуск в {root}")
    title = "PekOS" if product == "pekos" else "PekaDev"
    filename = f"{title}-{number}.zip"
    path = root / filename
    if data["files"][0] != release.describe(filename, path.read_bytes()):
        raise ValueError(f"Изменён {filename}")
    if dest:
        dest.mkdir(parents=True, exist_ok=True)
        for name in (filename, "SHA256SUMS", "manifest.json"):
            shutil.copyfile(root / name, dest / name)
        # Постоянная ссылка из инструкции остаётся рабочей после следующего выпуска
        shutil.copyfile(path, dest / f"{title}.zip")
    if product == "pekos":
        return raw, {}
    with zipfile.ZipFile(path) as archive, tempfile.TemporaryDirectory() as work:
        package = Path(work) / "dev.pek"
        package.write_bytes(archive.read("dev.pek"))
        meta = apps.info(package, "Редактор кода, C, Lua, SDK и примеры", out=dest)
        if dest:
            shutil.copyfile(package, dest / "dev.pek")
    if (meta["id"] != "peka.dev" or meta["version"] != number or
            meta["update"] != channel()[0] + "/dev" or meta["requires"]["pekos"] != data["requires"]["pekos"]):
        raise ValueError("Проверьте версию, адрес и зависимости Dev в package.app")
    meta["package"] = data
    return apps.encoded(meta), apps.row(meta, "dev", meta["notes"], "code")


def game_files(item, output, public=None):
    row, commit = item["app"], item["commit"]
    name = apps.identifier(row["channel"])
    if not re.fullmatch("[a-z0-9][a-z0-9_-]*", name) or name in PRODUCTS or not re.fullmatch("[0-9a-f]{40}", commit):
        raise ValueError(f"Недопустимый канал или коммит {name}")

    def blob(filename):
        return subprocess.check_output(["git", "show", f"{commit}:{name}/{filename}"], cwd=ROOT)

    target = output / name
    target.mkdir()
    image = target / "app.pek"
    image.write_bytes(blob("app.pek"))
    meta = apps.info(image, row["notes"], out=target)
    if meta["update"] != channel()[0] + "/" + name or apps.row(meta, name, row["description"], row["icon"]) != row:
        raise ValueError(f"Карточка {name} не совпадает с пакетом")
    msg = apps.encoded(meta)
    if public is None:
        return msg
    sig = bytes.fromhex(item["signature"])
    signing.verify(msg, sig, public)
    (target / "index.bin").write_bytes(public + sig + msg)
    if "source" in item:
        source = blob("source.zip")
        if release.digest(source) != item["source"]:
            raise ValueError(f"Изменились исходники {name}")
        (target / "source.zip").write_bytes(source)
    print(row["title"], row["version"], meta["image"]["sha256"])


def catalog(versions):
    sources = read(CONFIG / "sources.json")
    if not isinstance(sources, list):
        raise ValueError("В sources.json нужен список")
    rows = [versions["dev"]["app"]]
    rows.extend(item["app"] for item in versions.get("apps", []))
    return apps.encoded(apps.catalog("Peka", channel()[0], rows, sources))


def newer(number, old):
    def parts(value):
        return tuple(map(int, apps.version(value).split(".")))
    if parts(number) <= parts(old):
        raise ValueError(f"Версия {number} должна быть выше {old}")


def prepare(work, mode, name):
    versions = read(VERSIONS)
    commit = release.git("rev-parse", "HEAD")
    products = PRODUCTS if mode == "both" else [mode] if mode in PRODUCTS else []
    folder = work / "packages"
    requests = work / "requests"
    requests.mkdir(parents=True)
    if mode == "app":
        if not re.fullmatch("[a-z0-9][a-z0-9_-]*", name) or name in PRODUCTS:
            raise ValueError("Укажите канал приложения")
        ref = release.git("rev-parse", "origin/pages-packages")
        item = json.loads(release.git("show", f"{ref}:{name}/card.json"))
        row = item["app"]
        if row["channel"] != name or row["id"].startswith("peka."):
            raise ValueError("Проверьте канал и id приложения")
        item["commit"] = ref
        entries = versions.setdefault("apps", [])
        for i, old in enumerate(entries):
            if old["app"]["channel"] == name:
                if old["app"]["id"] != row["id"]:
                    raise ValueError("Сохраните id приложения")
                newer(row["version"], old["app"]["version"])
                entries[i] = item
                break
        else:
            entries.append(item)
        with tempfile.TemporaryDirectory() as tmp:
            message = game_files(item, Path(tmp))
        (requests / "app.json").write_bytes(message)
        print(name, row["version"], ref, release.digest(message))
    elif name:
        raise ValueError("Канал заполняют только для app")

    build({k: {"commit": commit} if k in products else versions[k] for k in PRODUCTS}, folder)
    for product in products:
        data = release.write_or_check(folder / product, product, commit)
        newer(data["version"], versions[product]["version"])
        message, row = manifest(folder, product, commit)
        item = dict(version=data["version"], commit=commit)
        if row:
            item["app"] = row
        versions[product] = item
        (requests / (product + ".json")).write_bytes(message)
    message = catalog(versions)
    if mode in ("check", "publish", "pekos"):
        signing.verify(message, bytes.fromhex(versions["catalog"]), channel()[1])
    (requests / "catalog.json").write_bytes(message)
    (work / "versions.json").write_bytes(apps.encoded(versions))


def finish(work, output, mode):
    versions = read(work / "versions.json")
    def proof(name):
        message = (work / "requests" / (name + ".json")).read_bytes()
        sig = (work / "signed" / (name + ".sig")).read_bytes()
        signing.verify(message, sig, channel()[1])
        return sig.hex()

    for name in PRODUCTS:
        if "signature" not in versions[name]:
            versions[name]["signature"] = proof(name)
    for item in versions.get("apps", []):
        if "signature" not in item:
            item["signature"] = proof("app")
    versions["catalog"] = proof("catalog")
    if mode in ("check", "publish") and versions != read(VERSIONS):
        raise ValueError("Изменились опубликованные версии")
    VERSIONS.write_bytes((json.dumps(versions, ensure_ascii=False, indent=2) + "\n").encode())
    publish(output, work / "packages")


def publish(output, folder):
    versions = read(VERSIONS)
    public = channel()[1]
    if output.exists() and any(output.iterdir()):
        raise ValueError("Для сайта нужен пустой каталог")
    if folder is None:
        folder = output.parent / "packages"
        build({k: versions[k] for k in PRODUCTS}, folder)
    for name in PRODUCTS:
        target = output / name
        item = versions[name]
        message, row = manifest(folder, name, item["commit"], target)
        sig = bytes.fromhex(item["signature"])
        signing.verify(message, sig, public)
        data = read(target / "manifest.json")
        if data["version"] != item["version"]:
            raise ValueError(f"Версия {name} не совпадает с подписанной")
        if name == "pekos":
            with zipfile.ZipFile(target / data["files"][0]["name"]) as archive:
                site(output, data, message, sig, archive.read("install.img"))
                for f in ("LICENSE", "ASSETS.md", "OFL-Unifont.txt"):
                    (output / f).write_bytes(archive.read(f))
        else:
            if row != item["app"]:
                raise ValueError("Карточка Dev не совпадает с выпуском")
            (target / "index.bin").write_bytes(public + sig + message)
        print(data["title"], data["files"][0]["sha256"])
    for item in versions.get("apps", []):
        game_files(item, output, public)
    msg = catalog(versions)
    sig = bytes.fromhex(versions["catalog"])
    signing.verify(msg, sig, public)
    (output / "catalog.bin").write_bytes(public + sig + msg)
    link = "https://github.com/boolean-false/Peka#readme"
    (output / "index.html").write_text(
        f'<!doctype html><meta charset="utf-8"><title>Peka</title>'
        f'<meta http-equiv="refresh" content="0;url={link}"><a href="{link}">Peka</a>\n', encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("build", "assemble", "prepare", "finish", "site"))
    parser.add_argument("products", nargs="*")
    parser.add_argument("--mode", choices=(*PRODUCTS, "both", "sources", "app", "check", "publish"))
    parser.add_argument("--channel", default="")
    parser.add_argument("--commit")
    parser.add_argument("--folder", type=Path)
    parser.add_argument("--output", type=Path, default=BUILD / "pages")
    args = parser.parse_args()
    if args.action in ("prepare", "finish"):
        if not args.mode or not args.folder:
            parser.error("Нужны --mode и --folder")
        if args.action == "prepare":
            prepare(args.folder, args.mode, args.channel)
        else:
            finish(args.folder, args.output, args.mode)
        return
    products = args.products or PRODUCTS
    if not set(products) <= set(PRODUCTS):
        parser.error("Укажите pekos или dev")
    if args.action == "assemble":
        assemble(args.commit, products, args.folder)
        return
    if args.action == "site":
        if args.products:
            parser.error("На сайте должны быть обе версии")
        with tempfile.TemporaryDirectory(dir=ROOT) as temp:
            path = Path(temp) / "pages"
            publish(path, args.folder)
            if args.output.exists() and any(args.output.iterdir()):
                parser.error("Укажите пустой каталог через --output")
            args.output.parent.mkdir(exist_ok=True, parents=True)
            shutil.copytree(path, args.output, dirs_exist_ok=True)
        return
    if release.git("status", "--porcelain", "--untracked-files=no"):
        parser.error("Сначала зафиксируйте изменения в Git")
    commit = release.git("rev-parse", "HEAD")
    folder = args.folder or CANDIDATES / commit
    build(dict.fromkeys(products, {"commit": commit}), folder)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, OSError, subprocess.CalledProcessError, zipfile.BadZipFile) as exc:
        sys.exit(str(exc))
