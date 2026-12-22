"""Сборка общих модулей linuxdoom-1.10 через d2cc."""

from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
import os
from pathlib import Path, PurePosixPath
import re
import subprocess
import tarfile
import tempfile

from project import BUILD, ROOT

WORK = BUILD / "doom"
DEFAULT = ROOT / ".local/doom-src"
MODULES = """
am_map d_items d_main d_net doomdef doomstat dstrings f_finale f_wipe g_game hu_lib hu_stuff
info m_argv m_bbox m_cheat m_fixed m_menu m_misc m_random m_swap p_ceilng p_doors p_enemy
p_floor p_inter p_lights p_map p_maputl p_mobj p_plats p_pspr p_saveg p_setup p_sight p_spec
p_switch p_telept p_tick p_user r_bsp r_data r_draw r_main r_plane r_segs r_sky r_things
s_sound sounds st_lib st_stuff tables v_video w_wad wi_stuff z_zone
""".split()


@contextmanager
def source_tree(path):
    WORK.mkdir(parents=True, exist_ok=True)
    if path.is_dir():
        for directory in (path, path / "linuxdoom-1.10", path / "doom-dagger/linuxdoom-1.10"):
            if (directory / "d_main.c").is_file():
                yield directory
                return
        path = path / "engine.tar.gz"
    if not path.is_file():
        raise SystemExit("Нужны исходники linuxdoom-1.10. Укажите DOOM_SOURCE или --source <каталог или tar.gz>")
    # Берём только обычные файлы C из одного каталога. Имена и ссылки из архива не извлекаем
    with tempfile.TemporaryDirectory(dir=WORK) as tmp, tarfile.open(path, "r:*") as archive:
        directory = Path(tmp)
        total = 0
        for item in archive:
            name = PurePosixPath(item.name)
            if (not item.isfile() or name.parent.name != "linuxdoom-1.10"
                    or not re.fullmatch(r"[a-z0-9_]+\.[ch]", name.name, re.ASCII)):
                continue
            dst = directory / name.name
            total += item.size
            if item.size < 0 or total > 16 * 1024**2 or dst.exists():
                raise SystemExit(f"Недопустимый размер или повтор файла {name.name}")
            with archive.extractfile(item) as source:
                dst.write_bytes(source.read())
        yield directory


def build(cc, src, files, level, out, name, ram, defines=()):
    out.mkdir(parents=True, exist_ok=True)
    missing = [p.name for p in files if not p.is_file()]
    if missing:
        raise SystemExit(f"Нет файлов linuxdoom-1.10  {', '.join(missing)}")
    objects = [out / f"{p.stem}.bc" for p in files]
    flags = [f"-O{level}", "-fcommon", "-fwrapv", "-I", src, "-DNORMALUNIX", "-DLINUX", "-D__NO_FLONUM",
             f"-ffile-prefix-map={ROOT}=.", f"-ffile-prefix-map={src}=linuxdoom-1.10",
             f"-ffile-prefix-map={out}=linuxdoom-1.10", *defines]

    def compile_one(pair):
        path, obj = pair
        extra = ["-Wno-error=implicit-int"] if path.name == "am_map.c" else []
        cmd = [cc, *flags, *extra, "-c", path, "-o", obj]
        return subprocess.run(cmd, capture_output=True, timeout=60)

    with ThreadPoolExecutor(max_workers=min(os.cpu_count() or 1, 6)) as pool:
        results = list(pool.map(compile_one, zip(files, objects)))
    log = out / "clang.log"
    log.write_bytes(b"".join(r.stderr for r in results))
    errors = [path.name for path, r in zip(files, results) if r.returncode]
    if errors:
        raise SystemExit(f"Ошибка сборки {', '.join(errors)}, диагностика в {log}")
    print(f"-O{level}   модулей движка {len(MODULES)}   платформенных {len(files) - len(MODULES)}"
          f"   предупреждений Clang {log.read_bytes().count(b'warning:')}   журнал {log}", flush=True)
    image = out / f"{name}.d2"
    subprocess.run([cc, *objects, "--ram", str(ram), "--stack", "524288", "--ir", out / f"{name}.ll",
                    "--listing", out / f"{name}.txt", "-o", image], check=True, timeout=90)
    data = image.read_bytes()
    if any(os.fsencode(str(path)) in data for path in (src, ROOT)):
        raise SystemExit("В образ попал абсолютный путь к исходным модулям")
    return image


# Правки действуют только на временные копии четырёх модулей в build/
# В тесте без WAD по-прежнему компилируем исходные файлы без изменений
ADAPTER = {
    "r_things": [
        ("while (*check != NULL)", "while (check - namelist < NUMSPRITES && *check != NULL)"),
    ],
    "d_main": [
        ("(++eventhead)", "(eventhead+1)"),
        ("(++eventtail)", "(eventtail+1)"),
        ("if (gamestate != wipegamestate)", "if (!singletics && gamestate != wipegamestate)"),
        ("tics = nowtime - wipestart;", "tics = nowtime - wipestart; if (!tics) D2_WaitTic(wipestart);"),
    ],
    "d_net": [
        ("(++eventtail)", "(eventtail+1)"),
        ("void NetUpdate (void)\n{", "void NetUpdate (void)\n{\n    if (singletics) return;"),
        ("if (I_GetTime ()/ticdup - entertic >= 20)",
         "if (lowtic < gametic/ticdup + counts) D2_WaitTic(gametime);\n"
         "\tif (I_GetTime ()/ticdup - entertic >= 20)"),
    ],
    "g_game": [
        ("memset (mousebuttons, 0, sizeof(mousebuttons))", "memset (mousearray, 0, sizeof(mousearray))"),
        ("memset (joybuttons, 0, sizeof(joybuttons))", "memset (joyarray, 0, sizeof(joyarray))"),
        ("if ( *demo_p++ != VERSION)", "if (*demo_p++ != VERSION && demo_p[-1] != 109)"),
        ('I_Error ("timed %i gametics in %i realtics",gametic', 'printf ("D2_END %i %i\\n",gametic'),
        ("endtime-starttime);", "endtime-starttime); I_Quit();"),
    ],
}


# Для дисковой сборки ошибка фиксации при close должна дойти до меню игры
DISK_ADAPTER = {
    "m_misc": [
        ("count = write (handle, source, length);\n    close (handle);",
         "count = write (handle, source, length);\n    if (close(handle)<0) return false;"),
        ("%79s %[^\\n]", "%79s %99[^\\n]"),
    ],
    "g_game": [
        ("M_WriteFile (name, savebuffer, length);", "boolean saved = M_WriteFile (name, savebuffer, length);"),
        ("message = GGSAVED;", 'message = saved ? GGSAVED : "SAVE FAILED";'),
    ],
}


def prepare_module(src, out, name, disk=False):
    original = src / f"{name}.c"
    patches = ADAPTER.get(name, []) + (DISK_ADAPTER.get(name, []) if disk else [])
    if not patches:
        return original
    if not original.is_file():
        raise SystemExit(f"Нет файла {original}")
    data = original.read_bytes().replace(b"\r\n", b"\n")
    for before, after in patches:
        if data.count(before.encode()) != 1:
            raise SystemExit(f"Отличается версия {original.name}, ожидается один фрагмент {before!r}")
        data = data.replace(before.encode(), after.encode())
    if name in ("d_main", "d_net"):
        data = b"extern void D2_WaitTic(int);\n" + data
    path = out / original.name
    path.write_bytes(data)
    return path


PLAY = BUILD / "doom-play"


def build_port(cc, src, level, mode, rgba=False, audio=False, shareware=None):
    variant = f"{mode}-O{level}" + ("-rgba" if rgba else "")
    if shareware:
        variant += "-shareware"
    if audio and mode.startswith("demo"):
        variant += "-audio"
    out = PLAY / variant
    out.mkdir(parents=True, exist_ok=True)
    # В s_sound.c это отключает попытку загрузить старые сэмплы DOS
    flags = ["-DSNDSRV"]
    if mode == "disk":
        flags.append("-DD2_DISK")
    if rgba:
        flags.append("-DD2_RGBA")
    if audio or not mode.startswith("demo"):
        flags.append("-DDOOM_AUDIO")
    if mode.startswith("demo"):
        flags.append(f'-DD2_TIMEDEMO="{mode}"')
    elif mode.startswith("play-"):
        flags.append(f'-DD2_PLAYDEMO="{mode[5:]}"')
    elif mode in ("title", "trace"):
        flags.append(f"-DD2_{mode.upper()}")
    files = [prepare_module(src, out, name, mode=="disk") for name in MODULES]
    files.extend([ROOT / "ports/doom/platform.c", ROOT / "ports/doom/main.c"])
    if shareware:
        flags.extend(["-DD2_SHAREWARE", "-I", shareware, f"-ffile-prefix-map={shareware}=puff"])
        files.extend([ROOT / "ports/doom/shareware.c", shareware / "puff.c"])
    return build(cc, src, files, level, out, "doom", (10 if shareware else 12) * 1024**2, flags)
