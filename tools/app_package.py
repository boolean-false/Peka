"""Пакеты программ PekOS и статические каталоги авторов."""
import argparse
import base64
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
from urllib.parse import urlsplit

import appinfo
from project import ROOT
import release
import signing
from volume import volume

FIELDS = {"entry": 48, "title": 48, "icon": 48, "id": 40, "author": 64,
          "version": 12, "requires": 19, "update": 160}
ICONS = set(appinfo.ICONS) | {"code"}


def field(s, limit, required=True):
    if (not isinstance(s, str) or (required and not s) or len(s.encode()) >= limit or
            any(ord(c) < 32 for c in s)):
        raise ValueError(f"Недопустимое поле или длина от {limit} байт: {s!r}")
    return s


def version(s):
    if not re.fullmatch(rf"{release.VERSION}\.{release.VERSION}\.{release.VERSION}", s):
        raise ValueError(f"Неверная версия {s!r}")
    return s


def identifier(s):
    if not re.fullmatch(r"[a-z0-9][a-z0-9_-]*(?:\.[a-z0-9][a-z0-9_-]*)*", field(s, 40)):
        raise ValueError(f"Неверный идентификатор {s!r}")
    return s


def url(s):
    u = urlsplit(field(s, 160))
    if (not re.fullmatch(r"https://[a-zA-Z0-9.-]+(?::[0-9]+)?(?:/[-a-zA-Z0-9_./~]*)?", s) or
            ".." in s or "//" in s[8:] or not u.hostname or u.port == 0 or
            u.hostname.startswith(".") or u.hostname.endswith(".")):
        raise ValueError(f"Нужен адрес HTTPS без параметров: {s!r}")
    return s.removesuffix("/")


def metadata(data, online=False):
    if len(data) >= 1024 or not data.startswith(b"entry="):
        raise ValueError("package.app начинается с entry= и занимает меньше 1024 байт")
    obj = {}
    for line in data.decode().split("\n"):
        line = line.removesuffix("\r")
        if not line:
            continue
        key, sep, value = line.partition("=")
        if not sep or key not in FIELDS or key in obj:
            raise ValueError(f"Проверьте строку package.app: {line!r}")
        obj[key] = field(value, FIELDS[key], required=key not in {"title","icon"})
    for key, extensions in (("entry", (".d2",".lua")), ("icon", (".bmp",))):
        if obj.get(key) and (not any(obj[key].lower().endswith(ext) and len(obj[key])>len(ext) for ext in extensions)
                           or re.search(r'[\\/:*?"<>|]', obj[key])):
            raise ValueError(f"Проверьте {key} в package.app")
    if online and missing(obj, ("id", "title", "author", "version", "requires", "update")):
        raise ValueError("Для публикации укажите id, title, author, version, requires и update")
    if "id" in obj:
        identifier(obj["id"])
    if "version" in obj:
        version(obj["version"])
    if "requires" in obj:
        if not obj["requires"].startswith("pekos>="):
            raise ValueError("Укажите requires=pekos>=1.6.0 или более новую версию")
        obj["requires"] = version(obj["requires"][7:])
    if "update" in obj:
        if missing(obj, ("id", "version")):
            raise ValueError("У обновляемой программы должны быть id и version")
        obj["update"] = url(obj["update"])
    return obj


def missing(obj, keys):
    return any(not obj.get(key) for key in keys)


def executable(path):
    data = path.read_bytes()
    if path.suffix.lower()==".lua":
        return bool(data) and not data.startswith(b"\x1b") and b"\0" not in data
    return data.startswith(b"D2IR")


def pack(folder, target):
    folder, target = folder.resolve(strict=True), target.resolve()
    if folder in target.parents:
        raise ValueError("Создайте .pek за пределами исходной папки")
    files = []
    for path in sorted(folder.rglob("*")):
        if path.is_symlink():
            raise ValueError(f"Ссылка в пакете: {path}")
        rel = path.relative_to(folder)
        if path.is_dir() or any(name.startswith(".") for name in rel.parts):
            continue
        if not path.is_file() or len(rel.parts)>17 or len(rel.as_posix().encode())>253:
            raise ValueError(f"Проверьте путь {rel}")
        if path.suffix.lower() in (".key", ".pem", ".p12", ".pfx"):
            raise ValueError(f"Уберите ключи из папки программы: {rel}")
        files.append((rel.as_posix(), path))
    app = metadata((folder / "package.app").read_bytes())
    names = {name.lower(): path for name, path in files}
    if len(names) != len(files):
        raise ValueError("Имена в пакете различаются только регистром")
    entry = names.get(app["entry"].lower())
    if not entry or not executable(entry):
        raise ValueError("Точка входа должна указывать на программу D2IR или исходник Lua")
    if app.get("icon") and app["icon"].lower() not in names:
        raise ValueError("Нет указанного значка")
    package(target, files)


def package(target, files):
    volume(target, medium="package", files=files)
    size = target.stat().st_size
    volume(target, action="compress")
    print(f"{target.name}   {size} -> {target.stat().st_size} байт")


def info(image, notes="", flat=False, out=None):
    raw = image.read_bytes()
    packed = raw.startswith(b"PKZ1")
    if not 512 <= len(raw) <= 128*1024**2 or len(raw)%512 or (not packed and any(raw[:512])):
        raise ValueError(f"Неверный размер или загрузочный сектор {image}")
    with tempfile.TemporaryDirectory() as work:
        path = Path(work) / "file"
        volume(image, action="get", name="package.app", output=path)
        app = metadata(path.read_bytes(), online=True)
        path = path.with_suffix(Path(app["entry"]).suffix)
        volume(image, action="get", name=app["entry"], output=path)
        if not executable(path):
            raise ValueError(f"Проверьте точку входа в {image}")
    if out:
        out = out if flat else out / app["version"]
        out.mkdir(parents=True, exist_ok=True)
    image = release.parts(raw, "app.pek", out)
    if (packed or len(image["parts"])>32) and tuple(map(int,app["requires"].split("."))) < (1,6,0):
        raise ValueError("Для этого пакета укажите requires=pekos>=1.6.0 в package.app")
    if packed:
        image["unpacked"] = int.from_bytes(raw[4:8], "little")
    if packed or len(image["parts"]) > 32:
        hashes = b"".join(bytes.fromhex(p["sha256"]) for p in image.pop("parts"))
        image["hashes"] = base64.b64encode(hashes).decode()
    return dict(format=1, product="app", id=app["id"], title=app["title"], author=app["author"],
                version=app["version"], entry=app["entry"], update=app["update"],
                requires={"pekos": app["requires"]}, notes=field(notes, 160, False),
                layout="flat" if flat else "version", image=image)


def encoded(data):
    message = json.dumps(data, ensure_ascii=False, separators=(",", ":"), allow_nan=False).encode()
    if len(message)>16384:
        raise ValueError("Подписываемый документ занимает больше 16 КиБ")
    return message


def fingerprint(public):
    return " ".join(hashlib.sha256(public).hexdigest()[i:i+4] for i in range(0, 32, 4))


def signed(data, key):
    msg = encoded(data)
    pub = signing.public_key(key)
    sig = signing.signature(msg, key)
    signing.verify(msg, sig, pub)
    return pub + sig + msg


def row(app, channel, description, icon):
    if icon not in ICONS:
        raise ValueError(f"Нет значка {icon}")
    return dict(id=app["id"], title=app["title"], version=app["version"], channel=identifier(channel),
                size=app["image"]["size"], requires=app["requires"]["pekos"], notes=app["notes"],
                description=field(description, 160, False), icon=icon)


def catalog(name, address, apps, sources=()):
    if len(apps)>48 or len(sources)>31:
        raise ValueError("В каталоге может быть до 48 приложений и 31 источника")
    for key in ("channel", "id"):
        if len({a[key] for a in apps})!=len(apps):
            raise ValueError(f"Повторяется {key}")
    urls = {url(address)}
    for source in sources:
        if set(source)-{"name","url","key","app"}:
            raise ValueError("Неизвестное поле источника")
        field(source["name"], 48)
        base = url(source["url"])
        if base in urls or base!=source["url"] or not re.fullmatch("[a-f0-9]{64}", source["key"]):
            raise ValueError(f"Проверьте адрес и ключ {base}")
        urls.add(base)
        if "app" in source and identifier(source["app"]).startswith("peka."):
            raise ValueError("Идентификаторы peka.* предназначены для Peka")
    return dict(format=1, product="catalog", name=field(name, 48), url=url(address), apps=apps, sources=list(sources))


def publish(path, out, key, notes):
    if out.exists() and any(out.iterdir()):
        raise ValueError("Для выпуска укажите пустой каталог")
    if path.suffix.lower()==".pek":
        data = info(path, notes, True, out)
        if data["id"].startswith("peka."):
            raise ValueError("Идентификаторы peka.* предназначены для Peka")
        (out/"index.bin").write_bytes(signed(data, key))
        print(data["update"]+"/index.bin")
    else:
        config = json.loads(path.read_text(encoding="utf-8"))
        base, rows = url(config["url"]), []
        for app in config["apps"]:
            channel = identifier(app["channel"])
            dest = out / channel
            if dest.exists():
                raise ValueError(f"Повторяется канал {channel}")
            data = info(path.parent / app["file"], app.get("notes",""), out=dest)
            if data["id"].startswith("peka.") or data["update"] != base+"/"+channel:
                raise ValueError(f"Проверьте id и update у {channel}")
            (dest/"index.bin").write_bytes(signed(data, key))
            rows.append(row(data, channel, app.get("description",""), app.get("icon","program")))
        if not rows:
            raise ValueError("Добавьте хотя бы одно приложение")
        (out/"catalog.bin").write_bytes(signed(catalog(config["name"], base, rows), key))
        print(base)
    public = signing.public_key(key)
    print("Открытый ключ", public.hex())
    print("Отпечаток", fingerprint(public))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    build = sub.add_parser("pack")
    build.add_argument("folder", type=Path)
    build.add_argument("-o","--output", type=Path, required=True)
    site = sub.add_parser("publish")
    site.add_argument("input", type=Path)
    site.add_argument("-o","--output", type=Path, required=True)
    site.add_argument("--key", type=Path, default=os.getenv("PEK_APP_SIGNING_KEY"))
    site.add_argument("--notes", default="")
    args = parser.parse_args()
    if args.action=="pack":
        pack(args.folder,args.output)
    else:
        if not args.key:
            parser.error("Укажите --key или PEK_APP_SIGNING_KEY")
        key = args.key.resolve(strict=True)
        if ROOT in key.parents or (os.name!="nt" and key.stat().st_mode & 0o077):
            parser.error("Храните ключ вне Git с доступом только владельцу")
        publish(args.input,args.output,key,args.notes)


if __name__=="__main__":
    try:
        main()
    except (ValueError, KeyError, OSError, subprocess.CalledProcessError) as err:
        sys.exit(str(err))
