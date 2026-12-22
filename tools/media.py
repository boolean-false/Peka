"""Отдельный пак с локальными установочными дисками для Peka."""

import argparse
import json
import os
from pathlib import Path
import shutil
import tempfile

from project import ROOT, BUILD, archive_pack, tests
from volume import CAPACITY, volume
from system import guest_compiler, media_setup

PACK = BUILD / "content" / "peka_media"


def check(image, medium, program, resource):
    if not image.is_file():
        raise SystemExit(f"Нет образа {image}. Соберите его командой task {program.lower()}:disk")
    size = image.stat().st_size
    if not 0 < size <= CAPACITY[medium]*512 or size % 512:
        raise SystemExit(f"Неверный размер образа {image}")
    listing = volume(image, action="ls")
    files = {line.split(maxsplit=1)[1].replace("\\", "/").upper() for line in listing.splitlines()}
    for name in (program + ".D2", program + ".APP", program + ".BMP", resource):
        if "/GAMES/" + name not in files:
            raise SystemExit(f"На диске {image} нет GAMES/{name}")


def template(folder, games):
    shutil.copytree(ROOT / "platforms/voxelcore/peka_media", folder, ignore=shutil.ignore_patterns("disks", ".*"))
    (folder / "disks").mkdir()
    (folder / "licenses").mkdir()
    content = folder / "content.json"
    items = json.loads(content.read_text(encoding="utf-8"))["items"]
    for game in ("doom", "quake"):
        if game not in games:
            items.remove("disk_" + game)
            (folder/"items"/f"disk_{game}.json").unlink()
            (folder/"textures/items"/f"d2m_{game}.png").unlink()
    content.write_text(json.dumps({"items":items}, indent=4) + "\n", encoding="utf-8")


def add_dev(stage, images):
    for image in images:
        shutil.copyfile(image, stage/"disks"/image.name)
    for path, dest in (("system/dev/cc/xcc/LICENSE","xcc.txt"), ("core/lua/COPYRIGHT","lua.txt"),
                       ("computer/licenses/OFL-Unifont.txt","OFL-Unifont.txt")):
        shutil.copyfile(ROOT/path, stage/"licenses"/dest)


def build(args):
    import development
    games = {}
    for name, medium, resource in (("doom","data","DOOM1.WAD"), ("quake","data32","ID1/PAK0.PAK")):
        image = getattr(args, name)
        if image or args.games or args.action=="install":
            games[name] = image or BUILD / (name+".img")
            check(games[name], medium, name.upper(), resource)
    images = development.disks(*development.build())
    if games:
        setup = media_setup(guest_compiler())
    PACK.parent.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
        stage = Path(tmp) / PACK.name
        template(stage, games)
        add_dev(stage, images)
        if games:
            shutil.copyfile(ROOT / "ports/COPYING", stage / "licenses/COPYING")
        for game, source in games.items():
            image = stage / "disks" / (game + ".img")
            shutil.copyfile(source, image)
            readme = Path(tmp) / "README.TXT"
            lan = ("\nПодключите обе M1 к одной сети Wi-Fi или Ethernet.\n"
                   "На первом ПК в C:/GAMES выполните NET, запомните имя.\n"
                   "Запустите QUAKE -listen 2 +map e1m1 и дождитесь карты.\n"
                   "На втором ПК в C:/GAMES введите QUAKE +connect pc-1,\n"
                   "заменив pc-1 именем первого ПК. Интернет не нужен.\n") if game=="quake" else ""
            readme.write_text(f"{game.capitalize()} для PekOS\n\n"
                              "Откройте SETUP.D2 или наберите A:/SETUP в терминале.\n"
                              "Нажмите Enter для установки в обычную папку, затем Y.\n"
                              f"Для запуска откройте C:/GAMES/{game.upper()}.D2.\n"
                              "Исходные файлы остаются на дискете.\n"+lan, encoding="utf-8")
            volume(image, files=[("SETUP.D2", setup), ("README.TXT", readme)])
        if PACK.exists():
            shutil.rmtree(PACK)
        stage.rename(PACK)
    print(f"Пак собран в {PACK}", flush=True)
    return games


def run(args, pack):
    actions = {"test": "headless", "install": "display", "play": "play"}
    system = args.action != "test"
    tests(argparse.Namespace(game=args.game, action=actions[args.action], media_pack=pack,
                             suites="", seed=1, timeout=None if args.action == "play" else 90,
                             settings={"D2_MEDIA_LAUNCH": "yes" if args.launch else "no",
                                       "D2_HDD_MOTION": "yes" if args.launch else "no",
                                       "D2_RASTER": "yes" if args.launch else "no"},
                             firmware=None, pc=True, bios=system, system=system,
                             floppy=None, hdd=None, game_check=args.action == "install"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("build", "package", "play", "test", "install"))
    parser.add_argument("--game", type=Path, default=Path(os.getenv("VOXELCORE_ROOT", ROOT / ".local/game")))
    parser.add_argument("--games", action="store_true", help="Добавить оба игровых диска")
    parser.add_argument("--doom", type=Path, nargs="?", const=BUILD / "doom.img")
    parser.add_argument("--quake", type=Path, nargs="?", const=BUILD / "quake.img")
    parser.add_argument("--launch", action="store_true", help="После установки запустить первые уровни с HDD")
    args = parser.parse_args()
    if args.launch and args.action != "install":
        parser.error("--launch используется с test:media:install")
    if args.action == "test":
        BUILD.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
            pack = Path(tmp) / PACK.name
            template(pack, ("doom", "quake"))
            (pack / "disks/doom.img").write_bytes(b"A"*16384 + b"B"*512)
            (pack / "disks/quake.img").write_bytes(b"Q"*512)
            run(args, pack)
        return
    games = build(args)
    if args.action == "package":
        archive_pack(PACK, "PekaMedia", "-local" if games else "")
    elif args.action != "build":
        run(args, PACK)


if __name__ == "__main__":
    main()
