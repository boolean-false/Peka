"""Обновление PekOS на двух отдельных HDD в мире VoxelCore."""

import argparse
from functools import partial
from http.server import BaseHTTPRequestHandler, SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import shutil
import tempfile
from threading import Thread
import zipfile

from project import ROOT, BUILD, tests
from screen import write_png
from appinfo import describe, OFFSET, DESCRIPTOR
from volume import volume
import release
import app_package as packages
import system
import signing
import updates


def launch(game, disk, live, pack=None, current=False, apps=None, port=None):
    settings = {"D2_NET": "update", "PEK_VERSION": system.version(), "PEK_LIVE": "yes" if live else "no"}
    settings["PEK_CURRENT"] = "yes" if current else "no"
    if apps:
        settings["PEK_APPS"] = str(apps)
        settings["DEV_VERSION"] = release.version("dev")
    if port:
        settings["PEK_PREVIEW"] = str(port)
    tests(argparse.Namespace(game=game, action="headless", settings=settings, pack=pack,
                             seed=1, suites="", pc=True, bios=True, system=True, firmware=None,
                             floppy=None, hdd=disk, timeout=100))


def screenshots(*names):
    for name in names:
        image = BUILD / f"{name}.bin"
        write_png(image.with_suffix(".png"), image.read_bytes(), 640, 400)
        image.unlink()


def earlier_dev(disk, site, folder):
    # Локальная копия с меньшим номером выпуска для проверки замены уже установленного Dev
    app = folder / "first.pek"
    meta = folder / "package.app"
    shutil.copyfile(site / "dev/dev.pek", app)
    volume(app, action="get", name="package.app", output=meta)
    version = release.version("dev")
    meta.write_bytes(meta.read_bytes().replace(f"version={version}".encode(), b"version=0.0.1"))
    volume(app, action="expand")
    volume(app, files=[("package.app",meta)])
    volume(app, action="compress")
    volume(disk, files=[("first.pek",app)])


def fixture(folder, key, url, apps=False):
    cc = system.guest_compiler()
    files, tools, managed = system.build(cc)
    app = next(a for a in system.programs() if a.name == "update")
    src = ROOT / "system/os"
    (folder / "channel.h").write_text(f'#define PEK_SITE "{url}"\n#define PEK_CHANNEL PEK_SITE\n'
                                      f'#define PEK_PUBLIC_KEY "{signing.public_key(key).hex()}"\n')
    if not apps:
        (folder / "version.h").write_text('#define PEK_VERSION "0.0.0"\n')
    modules = []
    for p in app.modules:
        if p.name in ("fetch.c","catalog.c","applications.c"):
            shutil.copyfile(p, folder / p.name)
            p = folder / p.name
        modules.append(p)
    program = cc(str(folder / "update"), *modules, ram=app.ram, stack=app.stack,
                 headers=[folder / "channel.h"], flags=("-I", str(src), "--no-printf-float"))
    describe(program, *app.meta)
    init = folder / "init.d2"
    shutil.copyfile(dict(files)["sys/init.d2"], init)
    describe(init, "PekOS 0.0.0", "term", "tool")
    overrides = {"sys/init.d2": init, "bin/update.d2": program}
    if apps:
        del overrides["sys/init.d2"]
    else:
        kernel = next(a for a in system.programs() if a.name == "kernel")
        shutil.copyfile(src / "process.c", folder / "process.c")
        modules = [folder / p.name if p.name == "process.c" else p for p in kernel.modules]
        overrides["sys/kernel.d2"] = cc(str(folder / "kernel"), *modules,
                                      ram=kernel.ram, stack=kernel.stack,
                                      headers=[folder / "version.h"], flags=(*kernel.flags, "-I", str(src)))
    base = [(n, overrides.get(n, p)) for n, p in files if n not in ("setup.d2", "readme.txt", "autoexec.bat")]
    disk = folder / "hdd.img"
    volume(disk, medium="hdd32", files=base, tools=tools[1:], managed=managed,
           boot=base[0][0], directories=system.HOME)
    return disk


def local(game, folder, apps):
    key = folder / "test.pem"
    signing.openssl("genpkey", "-algorithm", "ED25519", "-out", key)
    urls = {}
    seen = []

    class Server(BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            pass

        def do_GET(self):
            if apps and self.path.startswith(("/direct/", "/tag/")):
                # Постоянный адрес последней версии, тег, временный адрес файла
                dest = "tag" if self.path.startswith("/direct/") else "asset"
                self.send_response(302)
                self.send_header("Location", "https://apps.test/" + dest + "/" + self.path.rsplit("/", 1)[-1])
                self.end_headers()
                return
            if apps and self.path.startswith("/asset/"):
                self.path = self.path.replace("/asset/", "/direct/", 1)
            if self.path not in urls:
                return self.send_error(404)
            seen.append(self.path)
            data = urls[self.path]
            n = seen.count(self.path)
            if apps:
                data = change(self.path, data)
            elif self.path == "/index.bin":
                if n == 1:
                    data = bytes([data[0] ^ 1]) + data[1:]
                elif n == 2:
                    data = incompatible
                elif n == 3:
                    data = large
            if self.path.endswith("/install-01.part"):
                if n == 1:
                    data = data[:-1] + bytes([data[-1] ^ 1])
                elif n == 2:
                    return self.send_error(503)
            self.send_response(200)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

    with ThreadingHTTPServer(("127.0.0.1", 0), Server) as server:
        if apps:
            disk = fixture(folder, key, "https://apps.test", True)
            change = catalogs(folder, key, urls)
            volume(disk, files=[("time.pek", folder/"older.pek")])
            serve(server, partial(launch, game, disk, False, apps=server.server_port))
            screenshots("apps-package","apps-catalog","apps-sources","apps-app-update")
            return
        disk = fixture(folder, key, f"http://127.0.0.1:{server.server_port}")
        image = system.IMAGE.read_bytes()
        data = release.metadata("pekos", "0" * 40)
        data["image"] = release.image_info(image)
        raw = json.dumps(data).encode()
        sig = signing.signature(raw, key)
        signing.verify(raw, sig, signing.public_key(key))
        site = folder / "site"
        updates.site(site, data, raw, sig, image)
        for file in (site / "pekos").rglob("*"):
            if file.is_file():
                urls["/" + file.relative_to(site / "pekos").as_posix()] = file.read_bytes()
        data["requires"]["computer"] = "999.0.0"
        raw = json.dumps(data).encode()
        incompatible = signing.signature(raw, key) + raw
        data["requires"]["computer"] = release.version("computer")
        data["image"] = release.image_info(image.ljust(16*1024**2, b"\0"))
        raw = json.dumps(data).encode()
        large = signing.signature(raw, key) + raw
        serve(server, partial(launch, game, disk, False))
    prefix = "/" + system.version() + "/install-"
    if seen.count(prefix + "00.part") != 2 or seen.count(prefix + "01.part") != 4:
        raise SystemExit(f"Неверное число повторных запросов   {seen}")


def catalogs(folder, owner, urls):
    base = "https://apps.test"
    keys = {}
    for name in ("community","personal","flat","direct"):
        key = folder / (name+".pem")
        signing.openssl("genpkey", "-algorithm", "ED25519", "-out", key)
        keys[name] = key
    sources = [{"name": name, "url": base+"/"+name, "key": signing.public_key(keys[name]).hex()}
               for name in ("community","flat")]
    sources[1]["app"] = "flat.test"
    keys["peka"] = owner
    program = folder / "program"
    program.mkdir()
    shutil.copyfile(BUILD/"desk-clock.d2", program/"time.d2")

    def site(name, number, flat=False):
        address = base+"/"+name
        channel = address if flat else address+"/test"
        (program/"package.app").write_text(
            f"entry=time.d2\ntitle=Time\nid={name}.test\nversion={number}\nauthor={name}\n"
            f"requires=pekos>=1.6.0\nupdate={channel}\n", encoding="utf-8")
        (program/"data").write_text(number, encoding="utf-8")
        if number=="1.1.0":
            (program/"custom.ini").write_text("theme=light", encoding="utf-8")
        image = folder / "time.pek"
        packages.pack(program, image)
        dest = folder / (name+number)
        pkg = packages.info(image, "Окно часов", flat, dest if flat else dest/"test")
        ((dest if flat else dest/"test")/"index.bin").write_bytes(packages.signed(pkg,keys[name]))
        if not flat:
            rows = [packages.row(pkg, "test", "Часы для рабочего стола", "clock")]
            for i in range(1,20):
                rows.append(dict(rows[0], id=f"{name}.demo{i}", channel=f"demo{i}", title=f"Demo {i}"))
            (dest/"catalog.bin").write_bytes(packages.signed(packages.catalog(name,address,rows),keys[name]))
        return {"/"+name+"/"+p.relative_to(dest).as_posix():p.read_bytes() for p in dest.rglob("*") if p.is_file()}

    urls.update(site("peka", "1.0.0", True))
    official = json.loads(urls["/peka/index.bin"][96:])
    row = packages.row(official, "peka", "Часы", "clock")
    urls["/catalog.bin"] = packages.signed(packages.catalog("Peka", base, [row], sources), owner)
    urls.update(site("community", "1.0.0"))
    shutil.copyfile(folder / "time.pek", folder / "older.pek")
    urls.update(site("personal", "1.0.0"))
    urls.update(site("flat", "1.0.0", True))
    urls.update(site("direct", "1.0.0", True))
    upgrade = site("community", "1.1.0")
    manifest = json.loads(upgrade["/community/test/index.bin"][96:])
    wrong = packages.signed(manifest, keys["personal"])
    attempts = 0

    def change(path, data):
        nonlocal attempts
        if path=="/community/test/1.0.0/app-00.part":
            urls.update(upgrade)
        if path=="/community/test/index.bin" and data==upgrade[path]:
            attempts+=1
            if attempts==1:
                return wrong
        return data
    return change


def serve(server, session):
    thread = Thread(target=server.serve_forever, args=(.03,), daemon=True)
    thread.start()
    try:
        session()
    finally:
        server.shutdown()
        thread.join()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, default=Path(os.getenv("VOXELCORE_ROOT", ROOT / ".local/game")))
    parser.add_argument("--live", type=Path, help="ZIP предыдущей PekOS для проверки через GitHub Pages")
    parser.add_argument("--pack", type=Path, help="Проверить с готовым архивом мода")
    parser.add_argument("--site", type=Path, help="Проверить подписанный сайт локально перед публикацией")
    parser.add_argument("--apps", action="store_true", help="Каталоги авторов и установка приложений")
    parser.add_argument("--game-id", help="Установить игру через окно Программы и дождаться первых кадров")
    args = parser.parse_args()
    if args.game_id:
        if not args.live or args.apps:
            parser.error("--game-id требует --live без --apps")
        import app_package
        os.environ["PEK_GAME_ID"] = app_package.identifier(args.game_id)
    if (args.pack or args.site) and not args.live:
        parser.error("--pack и --site используются вместе с --live")
    BUILD.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        folder = Path(tmp)
        if args.live:
            disk = folder / "hdd.img"
            with zipfile.ZipFile(args.live) as archive:
                if archive.getinfo("hdd.img").file_size > 128 * 1024**2:
                    parser.error("Образ HDD больше 128 МиБ")
                disk.write_bytes(archive.read("hdd.img"))
            init = folder / "init.d2"
            volume(disk, action="get", name="sys/init.d2", output=init)
            title = DESCRIPTOR.unpack_from(init.read_bytes(), OFFSET)[-1].rstrip(b"\0")
            current = title == ("PekOS " + system.version()).encode()
            session = partial(launch, args.game, disk, True, args.pack, current, "live" if args.apps else None)
            if args.site:
                if args.apps and current:
                    earlier_dev(disk, args.site, folder)
                handler = partial(SimpleHTTPRequestHandler, directory=str(args.site.resolve(strict=True)))
                with ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
                    serve(server, partial(session, port=server.server_port))
            else:
                session()
            if args.game_id:
                screenshots("apps-game")
            elif not current:
                screenshots("update-ready", "update-done")
            elif args.apps and args.site:
                screenshots("apps-dev", "apps-dev-result")
        else:
            local(args.game, folder, args.apps)


if __name__ == "__main__":
    main()
