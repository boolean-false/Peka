"""Локальная сборка Quake для D2IR. Исходники и данные остаются у пользователя."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import re

from project import ROOT, BUILD, tests
from screen import write_png
from toolchain import build_compiler

LOCAL = ROOT / ".local/quake"
OUT = BUILD / "quake"
PORT = ROOT / "ports/quake"
MODULES = """cd_null chase cl_demo cl_input cl_main cl_parse cl_tent cmd common console crc cvar
d_edge d_fill d_init d_modech d_part d_polyse d_scan d_sky d_sprite d_surf d_vars d_zpoint draw
host host_cmd keys mathlib menu model net_loop net_main net_bsd net_dgrm nonintel pr_cmds pr_edict pr_exec
r_aclip r_alias r_bsp r_draw r_edge r_efrag r_light r_main r_misc r_part r_sky r_sprite r_surf r_vars
sbar screen snd_dma snd_mem snd_mix sv_main sv_move sv_phys sv_user view wad world zone""".split()


def adapt(name, source):
    """Проверяем места врезки в локальные исходники перед записью временной копии."""
    if name == "net_dgrm.c":
        source = b"#define HAVE_NET_DGRM 1\n"+source
        # Определение in_addr локально для net_dgrm. Между модулями передаём его поле
        source = source.replace(b"char *inet_ntoa(struct in_addr in);",
            b"extern char *D2_AddrView(unsigned long);\n"
            b"static char *inet_ntoa(struct in_addr in) { return D2_AddrView(in.s_addr); }")
        # Отдаём квант другим процессам при ожидании ответа на запрос о подключении
        source, count = re.subn(rb"(ret\s*=\s*dfunc.Read\s*\(newsock,[^;]*;)",
                                rb"\1 if (ret == 0) Sys_Sleep();", source)
        if count!=1:
            raise ValueError("Проверьте ожидание ответа в net_dgrm.c")
    if name == "net_main.c":
        # Все четыре обработчика UDP и поиска принимают ровно ноль аргументов
        source, count = re.subn(rb"pp->procedure\(pp->arg\)", b"pp->procedure()", source)
        if count!=1:
            raise ValueError("Проверьте вызов PollProcedure в net_main.c")
        source, count = re.subn(rb"while\s*\(slistInProgress\)\s*NET_Poll\(\);",
                               b"while (slistInProgress) { NET_Poll(); Sys_Sleep(); }",source)
        if count!=1:
            raise ValueError("Проверьте поиск серверов в net_main.c")
    if name == "cmd.c":
        # Минус внутри значения (+connect pc-1) не начинает следующий параметр
        source, count = re.subn(rb"\(text\[j\] != '-'\)",
                                b"(text[j] != '-' || (j > i && text[j - 1] > ' '))", source)
        if count!=1:
            raise ValueError("Проверьте разбор +connect в cmd.c")
    # На последней строке ребро удаляется до следующего шага. Для одной строки
    # наклон может выйти за диапазон 12.20 или 16.16. volatile не даёт LLVM
    # вынести преобразование в int перед выбором безопасного значения
    patch = {
        "r_draw.c": (rb"edge->u_step\s*=\s*u_step\s*\*\s*0x100000\s*;",
                     b"{ volatile float step = v == v2 ? 0.f : u_step; edge->u_step = step * 0x100000; }", 1),
        "d_sprite.c": (rb"u_step\s*=\s*\(int\)\s*\(slope\s*\*\s*0x10000\)\s*;",
                       b"{ volatile float step = vbottom == vtop + 1 ? 0.f : slope; u_step = (int)(step * 0x10000); }", 2),
    }.get(name)
    if name == "r_draw.c":
        # Даже если верхняя плоскость отсекла ребро целиком, смежной грани
        # потребуется пересечение с правой плоскостью для уровня детализации
        source, cached = re.subn(rb"if\s*\(\s*!r_leftclipped\s*\)(?=\s*cacheoffset\s*=\s*FULLY_CLIPPED_CACHED)",
            b"if (!r_leftclipped && !r_rightclipped)", source)
        if cached != 1:
            raise ValueError("Проверьте кэш отсечённых рёбер в r_draw.c")
    if name == "world.c":
        # Если оба конца отрезка с одной стороны плоскости, меняется только
        # номер узла. Для пересечения с плоскостью остаётся обычная рекурсия
        source, label = re.subn(rb"(qboolean\s+SV_RecursiveHullCheck\s*\([^{};]*\)\s*\{[^{}]*?)(if\s*\(num\s*<\s*0\))",
            rb"\1d2_next_plane:" + b"\n    " + rb"\2", source)
        source, jumps = re.subn(rb"return\s+SV_RecursiveHullCheck\s*\(hull,\s*node->children\[([01])\],\s*p1f,\s*p2f,\s*p1,\s*p2,\s*trace\);",
            rb"{ num=node->children[\1]; goto d2_next_plane; }", source)
        if label != 1 or jumps not in (2,4):
            raise ValueError("Проверьте обход плоскостей в world.c")
    if name == "host.c":
        source, frames = re.subn(rb"SCR_UpdateScreen\s*\(\s*\)\s*;",
            b"{ extern int d2_render; if (d2_render) SCR_UpdateScreen(); }", source)
        if frames != 1:
            raise ValueError("Проверьте вывод кадра в host.c")
    if name == "host_cmd.c":
        # Обработчики после #ifdef QUAKE2 не участвуют в этой сборке
        source, opened = re.subn(rb'f\s*=\s*fopen\s*\(name,\s*"w"\);',
            b'f = D2_OpenSave(name);', source, count=1)
        source, saved = re.subn(rb"fflush\s*\(f\);\s*}\s*fclose\s*\(f\);",
            b'}\n    if (!D2_CloseSave(f)) return;', source, count=1)
        source, loaded = re.subn(rb"sv\.time\s*=\s*time;\s*fclose\s*\(f\);",
            b'sv.time = time;\n    fclose(f);\n    D2_Loaded();', source, count=1)
        source, clock = re.subn(rb"float\s+time,\s*tfloat;", b"double time; float tfloat;", source, count=1)
        source, read_time = re.subn(rb'fscanf\s*\(f,\s*"%f\\n",\s*&time\);',
            lambda _: br'fscanf(f,"%lf\n",&time);', source, count=1)
        if (opened,saved,loaded,clock,read_time) != (1,1,1,1,1):
            raise ValueError("Проверьте сохранение игры в host_cmd.c")
        source = source.replace(b'#include "quakedef.h"', b'#include "quakedef.h"\n'
            b'FILE *D2_OpenSave(const char *); int D2_CloseSave(FILE *); void D2_Loaded(void);')
    if name == "d_surf.c":
        source, flag = re.subn(rb"(cache\s*=\s*surface->cachespots\[miplevel\];)",
            rb"\1" + b"\n    extern int D2_Affects(const msurface_t *);\n"
            b"    int d2_lit=surface->dlightframe==r_framecount && D2_Affects(surface);", source)
        source, test = re.subn(rb"surface->dlightframe\s*!=\s*r_framecount", b"!d2_lit", source)
        source, mark = re.subn(rb"if\s*\(surface->dlightframe\s*==\s*r_framecount\)", b"if (d2_lit)", source)
        if (flag,test,mark) != (1,1,1):
            raise ValueError("Проверьте освещение кэша в d_surf.c")
    if name == "r_surf.c":
        source, matches = re.subn(rb"pcolumndest\s*=\s*r_drawsurf\.surfdat;",
            b"extern int D2_Shade(byte *,int,int,int,int,unsigned *,int);\n"
            b"    if (r_pixbytes==1 && r_lightwidth==r_numhblocks+1 &&\n"
            b"        D2_Shade(r_source,smax,tmax,soffset,(basetptr-r_source)/twidth,blocklights,blocksize)) return;\n"
            b"    pcolumndest = r_drawsurf.surfdat;", source)
        if matches != 1:
            raise ValueError("Проверьте наложение света в r_surf.c")
    if name == "r_alias.c":
        source, matches = re.subn(rb"(void\s+R_AliasTransformAndProjectFinalVerts\s*\([^)]*\)\s*\{)",
            rb"\1" + b"\n    extern int D2_Transform(finalvert_t *,stvert_t *,int);\n"
            b"    if (D2_Transform(fv,pstverts,NUMVERTEXNORMALS)) return;", source)
        if matches != 1:
            raise ValueError("Проверьте проекцию вершин в r_alias.c")
    if name == "d_polyse.c":
        source, pairs = re.subn(rb"void\s+D_DrawNonSubdiv\s*\(void\)\s*\{",
            b"extern int D2_Models(void);\nvoid D_DrawNonSubdiv(void) {\n    if (D2_Models()) return;", source)
        if pairs != 1:
            raise ValueError("Проверьте вывод моделей в d_polyse.c")
    if name == "r_bsp.c":
        source, pairs = re.subn(rb"R_RenderFace\s*\(surf,\s*clipflags\);",
            b"D2_Polygon(surf, clipflags);", source)
        source, flush = re.subn(rb"R_RecursiveWorldNode\s*\(clmodel->nodes,\s*15\);",
            b"D2_BeginMesh(); R_RecursiveWorldNode(clmodel->nodes, 15); D2_EndMesh();", source)
        if (pairs,flush) != (2,1):
            raise ValueError("Проверьте вывод мира в r_bsp.c")
        source = source.replace(b'#include "r_local.h"', b'#include "r_local.h"\n'
            b'void D2_BeginMesh(void); void D2_Polygon(msurface_t *,int); void D2_EndMesh(void);')
    if name == "r_edge.c":
        source, pairs = re.subn(rb"void\s+R_ScanEdges\s*\(void\)\s*\{",
            b"extern int D2_Coverage(void);\nvoid R_ScanEdges(void) {\n    if (D2_Coverage()) return;", source)
        if pairs != 1:
            raise ValueError("Проверьте обход рёбер в r_edge.c")
    if name == "d_edge.c":
        # Переключаем всю поверхность целиком. На старой карте остаётся программный путь
        source, begin = re.subn(rb"(void\s+D_DrawSurfaces\s*\(void\)\s*\{)",
            rb"\1" + b"\n    D2_StartView();", source)
        source, pairs = re.subn(rb"D_CalcGradients\s*\(pface\);\s*\(\*d_drawspans\)\s*\(s->spans\);\s*D_DrawZSpans\s*\(s->spans\);",
            b"if (!D2_RasterSpans(s,pface,miplevel)) {\n"
            b"                    D_CalcGradients(pface); (*d_drawspans)(s->spans); D_DrawZSpans(s->spans);\n"
            b"                }", source)
        if (begin,pairs) != (1,1):
            raise ValueError("Проверьте вывод поверхностей в d_edge.c")
        source = source.replace(b'#include "d_local.h"', b'#include "d_local.h"\n'
            b'void D2_StartView(void); int D2_RasterSpans(surf_t *,msurface_t *,int);')
    if patch:
        pattern, replacement, expected = patch
        source, replacements = re.subn(pattern, replacement, source)
        if replacements != expected:
            raise ValueError(f"Проверьте расчёт шага в этой версии {name}")
    return source


def build(src, level):
    src = src.resolve()
    files = [src / f"{m}.c" for m in MODULES] + sorted(PORT.glob("*.c"))
    for path in files:
        if not path.is_file():
            raise SystemExit(f"Нет {path.name}. Укажите --source с каталогом исходников Quake")
    cc = build_compiler()
    OUT.mkdir(parents=True, exist_ok=True)
    flags = [f"-O{level}", "-fcommon", "-fwrapv", "-fno-strict-aliasing", "-I", src, "-I", PORT,
             "-I", src / "dagger", f"-ffile-prefix-map={ROOT}=.", f"-ffile-prefix-map={src}=quake"]
    stamp = hashlib.sha256(str(flags).encode())
    for directory in (src, src / "dagger", PORT, cc.parents[1] / "sdk", cc.parents[1] / "sdk/include"):
        for path in sorted(directory.glob("*.h")):
            stamp.update(path.read_bytes())
    stamp.update((src / "progdefs.q1").read_bytes())
    stamp.update((PORT.parent / "keys.h").read_bytes())
    stamp.update(str(cc.stat().st_mtime_ns).encode())

    def compile_one(path):
        obj = OUT / (path.stem + ".bc")
        mark = obj.with_suffix(".sha")
        digest = stamp.copy()
        original = path.read_bytes()
        try:
            source = adapt(path.name, original)
        except ValueError as error:
            return None, (str(error) + "\n").encode()
        digest.update(source)
        key = digest.hexdigest()
        if obj.is_file() and mark.is_file() and mark.read_text() == key:
            return obj, b""
        mark.unlink(missing_ok=True)
        def compile_file(unit):
            return subprocess.run([cc, *flags, "-c", unit, "-o", obj], capture_output=True, timeout=60)

        if source != original:
            with tempfile.TemporaryDirectory(dir=OUT) as tmp:
                unit = Path(tmp) / path.name
                unit.write_bytes(f'#line 1 "quake/{path.name}"\n'.encode() + source)
                res = compile_file(unit)
        else:
            res = compile_file(path)
        if res.returncode:
            return None, res.stderr
        mark.write_text(key)
        return obj, res.stderr

    with ThreadPoolExecutor(max_workers=min(os.cpu_count() or 1, 6)) as pool:
        results = list(pool.map(compile_one, files))
    log = OUT / "clang.log"
    log.write_bytes(b"".join(r[1] for r in results))
    errors = [p.name for p, r in zip(files, results) if not r[0]]
    if errors:
        raise SystemExit(f"Ошибка сборки {', '.join(errors)}, диагностика в {log}")
    image = OUT / "quake.d2"
    objects = [r[0] for r in results]
    cmd = [cc, *objects, "--ram", str(12 * 1024**2), "--stack", "524288", "--ir", OUT / "quake.ll",
           "--listing", OUT / "quake.txt", "-o", image]
    deps = [*objects, cc, Path(__file__), *(cc.parents[1] / "sdk").glob("*.bc")]
    if not image.exists() or any(p.stat().st_mtime_ns > image.stat().st_mtime_ns for p in deps if p.is_file()):
        if subprocess.run(cmd, timeout=90).returncode:
            raise SystemExit("Не удалось скомпоновать Quake")
    if any(os.fsencode(str(directory)) in image.read_bytes() for directory in (src, ROOT)):
        raise SystemExit("В образ попал абсолютный путь сборки")
    print(f"Quake -O{level}, {len(files)} модулей, {image.stat().st_size} байт")
    return image


def hdd(args, disk, frames):
    # Может работать с установленным диском на машине без исходников игры и LLVM
    if not disk.is_file() or not 16*1024**2 < disk.stat().st_size <= 32*1024**2 or disk.stat().st_size % 512:
        raise SystemExit(f"Ожидается образ D2FS с диска Quake на 32 МиБ, получен {disk}")
    settings = {
        "D2_RASTER": "no" if args.soft else "yes",
        "D2_SESSION": "yes" if args.session else "no",
        "D2_HDD_FRAMES": str(frames),
        "D2_HDD_MOTION": "yes" if args.motion else "no",
        "D2_MENU": "yes" if args.menu else "no",
        "D2_QUAKE": "desk" if args.desk else "hdd"
    }
    tests(argparse.Namespace(game=args.game, action="display", settings=settings,
                             firmware=None, suites="", seed=1, timeout=110+frames//3, pc=True, bios=True,
                             system=True, floppy=None, hdd=None, data=[disk], game_check=True))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["build","play","check","bench","disk","hdd"])
    parser.add_argument("--source", type=Path, default=Path(os.getenv("QUAKE_SOURCE", LOCAL / "src")))
    parser.add_argument("-O", type=int, choices=range(4), default=1)
    parser.add_argument("--game", type=Path, default=Path(os.getenv("VOXELCORE_ROOT", ROOT / ".local/game")))
    parser.add_argument("--pak", type=Path, default=Path(os.getenv("QUAKE_PAK", LOCAL / "pak0.pak")))
    parser.add_argument("--disk", type=Path, help="Запустить quake:hdd с готовым quake.img без пересборки")
    parser.add_argument("--headless", action="store_true", help="Выполнить проверку внутри VoxelCore")
    parser.add_argument("--motion", action="store_true", help="Проверить движение, повороты и стрельбу")
    parser.add_argument("--menu", action="store_true", help="Начать новую игру через меню")
    parser.add_argument("--mute", action="store_true")
    parser.add_argument("--soft", action="store_true", help="Проверить работу без ускорителя")
    parser.add_argument("--raster-mask", type=int, help="Ограничить набор операций ускорителя для профиля или поиска расхождения")
    parser.add_argument("--hashes", action="store_true", help="Записать контрольные суммы кадров и последний цвет и глубину")
    parser.add_argument("--compare", action="store_true", help="Сравнить цвет и глубину каждого кадра на двух картах")
    parser.add_argument("--session", action="store_true", help="Проверить F6, переход на E1M2 и F9 с HDD")
    parser.add_argument("--desk", action="store_true", help="На HDD запустить с рабочего стола PekOS и вернуться к окнам")
    parser.add_argument("--large-jit", action="store_true", help="Увеличить кэш только в отдельном процессе")
    parser.add_argument("--profile", action="store_true", help="Собрать распределение команд по функциям")
    parser.add_argument("--frames", type=int)
    parser.add_argument("--step-ms", type=int, help="Длительность кадра симуляции для проверки физики при просадках")
    args = parser.parse_args()
    if args.step_ms is not None and (args.action!="check" or args.menu or not 16<=args.step_ms<=500):
        parser.error("--step-ms от 16 до 500 используется только с quake:check без --menu")
    if args.raster_mask is not None and (args.soft or not 1<=args.raster_mask<=255 or args.action not in ("check","bench")):
        parser.error("--raster-mask от 1 до 255 используется в quake:check или quake:bench без --soft")
    if args.hashes and args.action not in ("check","bench"):
        parser.error("--hashes используется с quake:check или quake:bench")
    if args.compare and (args.soft or args.action not in ("check","bench")):
        parser.error("--compare используется в quake:check или quake:bench без --soft")
    if args.session and (args.action!="hdd" or args.menu):
        parser.error("--session используется только с quake:hdd без --menu")
    if args.desk and args.action!="hdd":
        parser.error("--desk используется с quake:hdd")
    if args.motion and args.action not in ("check", "bench", "hdd"):
        parser.error("--motion используется с quake:check, quake:bench или quake:hdd")
    if args.menu and args.action not in ("check","hdd") and not (args.action=="play" and args.frames):
        parser.error("--menu используется с quake:check, quake:hdd или quake -- --frames N")
    if args.menu and args.action=="hdd": args.desk=True
    frames = args.frames if args.frames is not None else {"bench": 12, "hdd": 10}.get(args.action, 3)
    if not 1<=frames<=600:
        parser.error("Число кадров от 1 до 600")
    if args.disk:
        if args.action!="hdd":
            parser.error("--disk используется только с quake:hdd")
        hdd(args,args.disk,frames)
        return
    image = build(args.source, args.O)
    if args.action == "build":
        return
    if not args.pak.is_file():
        raise SystemExit("Укажите собственный id1/pak0.pak через --pak или QUAKE_PAK")
    with args.pak.open("rb") as f:
        if f.read(4) != b"PACK":
            raise SystemExit("Неверная сигнатура файла PAK")
    if args.action in ("disk","hdd"):
        from volume import volume
        disk = BUILD / "quake.img"
        volume(disk, medium="data32", files=[
            ("GAMES/QUAKE.D2", image),
            ("GAMES/QUAKE.APP", ROOT / "ports/quake/quake.app"),
            ("GAMES/QUAKE.BMP", ROOT / "ports/quake/icon.bmp"),
            ("GAMES/ID1/PAK0.PAK", args.pak)])
        if args.action=="hdd":
            hdd(args,disk,frames)
        return
    play = args.action == "play"
    settings = dict(D2_PLAYTEST="yes" if args.motion else "no", D2_MENU="yes" if args.menu else "no",D2_SOUND="no" if args.mute else "yes", D2_FM="yes", D2_QUAKE=args.action,
                    D2_FRAMES=str(frames), D2_LARGE_JIT="yes" if args.large_jit else "no", D2_PROFILE="yes" if args.profile else "no")
    action = "play" if play else ("headless" if args.headless else "test")
    job = argparse.Namespace(game=args.game, action=action, settings=settings, firmware=image,
                             suites="quake", seed=1, timeout=None if play and args.frames is None else 120+frames//3, resource=args.pak)
    settings["D2_PLAY_FRAMES"] = str(frames) if play and args.frames is not None else ""
    settings["D2_RASTER_MASK"] = str(args.raster_mask or "")
    settings["D2_STEP_MS"] = str(args.step_ms or 0)
    settings["D2_COMPARE_RASTER"] = "yes" if args.compare or args.hashes else "no"
    settings["D2_SOFT"] = "yes" if args.soft or args.compare else "no"
    def run():
        lines = tests(job)
        hashes = [s for s in lines if s.startswith("D2_BUFFER")]
        if args.compare or args.hashes:
            if len(hashes) != frames:
                raise SystemExit("Не все кадры прошли проверку")
            name = "software" if settings["D2_SOFT"] == "yes" else "raster"
            (OUT / f"{name}.tsv").write_text("\n".join(hashes) + "\n", encoding="utf-8")
        return lines, hashes

    lines, expected = run()
    if args.compare:
        settings["D2_SOFT"] = "no"
        lines, found = run()
        different = [(a, b) for a,b in zip(expected,found) if a != b]
        if different:
            a,b = different[0]
            labels = ("номер", "цвет", "глубина", "RGBA")
            fields = ", ".join(k for k,x,y in zip(labels,a.split()[1:],b.split()[1:]) if x!=y)
            raise SystemExit(f"Различаются {len(different)} из {frames} кадров. Первое отличие ({fields})\n"
                             f"Программный вывод {a}\nУскоритель {b}")
        print(f"Контрольные суммы цвета, глубины и вывода совпали для {frames} кадров")
    if not play:
        frame = (BUILD / "quake-frame.bin").read_bytes()
        write_png(OUT / "frame.png",frame)
        print("Итоговый кадр",hashlib.sha256(frame).hexdigest())
        if args.profile:
            names = [s.split()[0] for s in (OUT / "quake.txt").read_text(encoding="utf-8").splitlines() if " параметров " in s]
            trace_counts = [line.split()[1:] for line in lines if line.startswith("D2_TRACE")]
            for fid, amount in sorted(trace_counts, key=lambda x: -int(x[1])):
                print(f"{names[int(fid)-1]:<34} новых трасс {amount}")
            for line in lines:
                if line.startswith("D2_HOT"):
                    _,fid,share,ms = line.split()
                    print(f"{names[int(fid)-1]:<34} {float(share):5.1f} % команд  {float(ms):6.2f} мс/кадр")


if __name__ == "__main__":
    main()
