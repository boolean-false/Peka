"""Сборка, запуск и измерение локального порта Doom на Peka."""

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import shutil
from statistics import median

from doom_build import DEFAULT, PLAY, build_port, source_tree
from doom_wad import inspect_wad, read_wad
from project import BUILD, ROOT, tests
from screen import write_png
from toolchain import build_compiler


def arguments():
    parser = argparse.ArgumentParser(description=__doc__)
    common = argparse.ArgumentParser(add_help=False)
    common.add_argument("--source", type=Path, default=Path(os.getenv("DOOM_SOURCE", DEFAULT)),
                        help="Каталог linuxdoom-1.10 или tar.gz")
    common.add_argument("--wad", type=Path, default=Path(os.getenv("DOOM_WAD", DEFAULT / "doom1.wad")))
    common.add_argument("--game", type=Path, default=Path(os.getenv("VOXELCORE_ROOT", ROOT / ".local/game")))
    sound = common.add_mutually_exclusive_group()
    sound.add_argument("--mute", dest="audio", action="store_const", const="off", help="Без звука")
    sound.add_argument("--audio", choices=("off", "effects", "full"), help="Без звука, эффекты или эффекты с музыкой")
    common.add_argument("--stock-jit", action="store_true", help="Оставить исходные параметры LuaJIT")
    common.add_argument("--opt", type=int, choices=range(4), default=1, help="Уровень оптимизации Clang")
    actions = parser.add_subparsers(dest="command", required=True)
    disk = actions.add_parser("disk", parents=[common], help="Создать локальный диск D2FS для установки через PekOS")
    disk.add_argument("-o", "--output", type=Path, default=BUILD / "doom.img")
    play = actions.add_parser("play", parents=[common], help="Запустить игру до закрытия экрана")
    play.add_argument("--title", action="store_true", help="Начать с заставки вместо E1M1")
    play.add_argument("--build-only", action="store_true", help="Только собрать гостевую программу")
    check = actions.add_parser("check", parents=[common], help="Проверить ввод, таймеры и экран")
    checks = check.add_mutually_exclusive_group()
    checks.add_argument("--standalone", action="store_true", help="Исключить VoxelCore")
    checks.add_argument("--display", action="store_true", help="Дополнительно проверить ввод в окне")
    check.add_argument("--only", choices=("input", "video", "window", "music"),
                       help="Только ввод E1M1, сверка палитры, управление в окне либо переход музыки")
    check.add_argument("--samples", type=int, help="Число кадров DEMO1 для сверки видео, по умолчанию 120")
    bench = actions.add_parser("bench", parents=[common], help="Измерить скорость на записи из IWAD")
    host = bench.add_mutually_exclusive_group()
    host.add_argument("--standalone", action="store_true", help="Измерить отдельно от VoxelCore")
    host.add_argument("--display", action="store_true", help="Измерить с экраном VoxelCore")
    host.add_argument("--live", action="store_true", help="Игра в окне с таймером 35 Гц на E1M1 или в записи --demo")
    bench.add_argument("--no-vsync", action="store_true", help="Снять ограничение частоты окна в тестовом мире")
    bench.add_argument("--demo", type=str.lower, choices=("demo1", "demo2", "demo3"))
    length = bench.add_mutually_exclusive_group()
    length.add_argument("--samples", type=int, help="Сколько кадров измерять, по умолчанию 350")
    length.add_argument("--full", action="store_true", help="До конца демозаписи")
    bench.add_argument("--rounds", type=int, help="Число запусков, по умолчанию 6 для --compare-audio, иначе 1")
    bench.add_argument("--warmup", type=int, default=65, help="Пропустить первые N кадров")
    output = bench.add_mutually_exclusive_group()
    output.add_argument("--rgba", action="store_true", help="Раскрывать палитру силами гостя")
    output.add_argument("--compare", action="store_true", help="Сравнить палитру ПК и RGBA гостя")
    output.add_argument("--compare-audio", action="store_true",
                        help="Сравнить тишину, эффекты и музыку в окне без VSync и ожидания тиков")
    output.add_argument("--profile-audio", action="store_true",
                        help="Отдельно измерить время команд звуковой карты в оконном timedemo")
    args = parser.parse_args()
    if args.command == "bench":
        if args.compare_audio:
            if args.live or args.standalone or args.audio is not None:
                parser.error("--compare-audio сам выбирает звуковые режимы и требует оконный timedemo")
            args.display, args.no_vsync, args.audio = True, True, "full"
        if args.profile_audio:
            if args.live or args.standalone or args.audio == "off":
                parser.error("--profile-audio требует оконный timedemo со звуком")
            args.display, args.no_vsync, args.audio = True, True, args.audio or "full"
        if args.rounds is None:
            args.rounds = 6 if args.compare_audio else 1
        if args.audio in ("effects", "full") and not (args.display or args.live):
            parser.error("Звук в замере требует --display или --live")
        if args.no_vsync and not (args.display or args.live):
            parser.error("--no-vsync применяется только с --display или --live")
        if args.live and (args.full or args.compare):
            parser.error("При 35 Гц число игровых тиков за кадр может меняться. Используйте --samples")
        if not (1 <= args.rounds <= 50 and 1 <= args.warmup <= 10000):
            parser.error("Нужно 1-50 запусков и 1-10000 кадров прогрева")
        if args.samples is None:
            args.samples = 350
    if args.audio is None:
        args.audio = "off" if args.command == "bench" and not args.live else "full"
    if args.command == "check":
        if args.only and args.display:
            parser.error("--only задаёт один сценарий, уберите --display")
        if args.only in ("window", "music") and args.standalone:
            parser.error("Для выбранного сценария нужно окно VoxelCore")
        if args.only == "music" and args.audio != "full":
            parser.error("Проверка музыки требует --audio full")
        args.scenarios = {args.only} if args.only else {"input", "video"}
        if args.display:
            args.scenarios.add("window")
            if args.audio == "full":
                args.scenarios.add("music")
        if args.samples is not None and "video" not in args.scenarios:
            parser.error("--samples задаёт длину проверки видео")
        if args.samples is None:
            args.samples = 120
    return args


def run(args, action, firmware, suite="", second=None, **settings):
    settings = {"D2_KEYS": "no", "D2_DEMO": "", "D2_FULL": "no", "D2_AUDIO_ORDER": "",
                "D2_TEST_INTRO": "", "D2_TEST_LEVEL": "",
                "D2_LARGE_JIT": "no" if args.stock_jit else "yes",
                "D2_PROFILE_AUDIO": "yes" if getattr(args, "profile_audio", False) else "no", **settings}
    audible = action in ("play", "display") and args.audio != "off"
    settings["D2_SOUND"] = "yes" if audible else "no"
    settings["D2_FM"] = "yes" if audible and args.audio == "full" else "no"
    options = argparse.Namespace(action=action, game=args.game, firmware=firmware,
                                 compare_firmware=second, suites=suite, resource=args.wad,
                                 seed=1, timeout=None if action == "play" else 600,
                                 settings={k: str(v) for k, v in settings.items()})
    return tests(options)


def check_port(args, src, cc, wad):
    def compare_hosts(suite, filename, image, other=None):
        expected = None
        for action in (["test"] if args.standalone else ["test", "headless"]):
            frame = BUILD / f"{filename}.bin"
            frame.unlink(missing_ok=True)
            run(args, action, image, suite, other, D2_SAMPLES=args.samples)
            data = frame.read_bytes()
            if len(data) != 256000 or (expected is not None and data != expected):
                raise SystemExit(f"Различаются кадры проверки {suite}")
            expected = data
        write_png(PLAY / f"{filename}.png", expected)
        print(f"{suite}   SHA-256 {hashlib.sha256(expected).hexdigest()}", flush=True)

    # Собираем только нужные образы. Две проверки ввода делят одну сборку trace
    scenarios = args.scenarios
    if args.audio == "full" and scenarios & {"window", "music"}:
        _, entries, _ = read_wad(args.wad)
        if "window" in scenarios and b"D_E1M1" not in entries:
            raise SystemExit("Для проверки в окне нужна музыка E1M1")
        if "music" in scenarios and (b"D_INTRO" not in entries or "music_slot" not in wad):
            raise SystemExit("Для проверки смены музыки нужны дорожки заставки и DEMO1")
    if scenarios & {"input", "window"}:
        controls = build_port(cc, src, args.opt, "trace")
    if "input" in scenarios:
        compare_hosts("doom/controls", "doom-input", controls)
    if "video" in scenarios:
        indexed = build_port(cc, src, args.opt, "demo1")
        rgba = build_port(cc, src, args.opt, "demo1", True)
        compare_hosts("doom/compare", "doom-compare", indexed, rgba)
    if "window" in scenarios:
        screen = BUILD / "display.png"
        screen.unlink(missing_ok=True)
        run(args, "display", controls, D2_KEYS="yes",
            D2_TEST_LEVEL=entries[b"D_E1M1"][0] if args.audio == "full" else "")
        shutil.copyfile(screen, PLAY / "controls-display.png")
    if "music" in scenarios:
        title = build_port(cc, src, args.opt, "title")
        run(args, "display", title, D2_TEST_INTRO=entries[b"D_INTRO"][0], D2_TEST_LEVEL=wad["music_slot"])


def measurement(lines, args):
    times, env, meta, audio = [], None, None, None
    profile = {}
    mix = None
    for line in lines:
        tag, *values = line.split("\t")
        if tag == "D2_TIMES":
            times.extend(map(float, values))
        elif tag == "D2_ENV":
            env = values
        elif tag == "D2_AUDIO":
            plays, pcm, pans, slot, seconds, active = values
            audio = dict(plays=int(plays), pcm_bytes=int(pcm), pan_updates=int(pans),
                         track=int(slot), position=float(seconds), active=bool(int(active)))
        elif tag == "D2_FM_TIME":
            calls, us, peak = values
            mix = dict(calls=int(calls), total_us=float(us), peak_us=float(peak))
        elif tag == "D2_PROFILE_AUDIO":
            port, calls, total, peak = values
            profile[port] = dict(calls=int(calls), total_us=float(total), peak_us=float(peak))
        elif tag == "D2_MEASURE":
            warmup, n, sec, steps, read, cost, first_ms = values
            meta = dict(warmup=int(warmup), samples=int(n), seconds=float(sec), steps=int(steps),
                        bytes_read=int(read), io_cost=int(cost), first_ms=float(first_ms))
    if (not env or not meta or not audio or meta["warmup"] != args.warmup or meta["samples"] != args.samples
            or len(times) != args.samples or any(t <= 0 or not math.isfinite(t) for t in times)
            or not math.isclose(sum(times), meta["seconds"] * 1000, rel_tol=1e-6)):
        raise SystemExit("Неполная серия измерений")
    meta.update(audio=audio, ms=times, fps=len(times) / meta["seconds"], median_ms=median(times),
                p95_ms=sorted(times)[math.ceil(len(times)*0.95)-1])
    if args.profile_audio:
        if not mix or not mix["calls"]:
            raise SystemExit("Нет измерений обновления карты")
        meta["audio_update"] = dict(**mix, us_per_frame=mix["total_us"] / len(times),
                                    percent=mix["total_us"] / (meta["seconds"] * 10000))
        total = sum(v["total_us"] for v in profile.values())
        meta["audio_profile"] = dict(ports=profile, us_per_frame=total / len(times),
                                     percent=total / (meta["seconds"] * 10000))
    return env, meta


def audio_measurements(args, image, order, demo):
    # В длинном тесте запускаем процессы заново, чтобы скорость не зависела от возраста окна.
    groups = [(mode,) for mode in order] if args.full else [order]
    for group in groups:
        for mode in group:
            for name in ("middle", "doom-frame"):
                (BUILD / f"{mode}-{name}.bin").unlink(missing_ok=True)
        lines = run(args, "display", image, "doom/play", D2_FULL="yes" if args.full else "no",
                    D2_NO_VSYNC="yes", D2_REALTIME="no", D2_AUDIO_ORDER=",".join(group),
                    D2_WARMUP=args.warmup, D2_SAMPLES=args.samples, D2_DEMO=demo)
        marks = [j for j, line in enumerate(lines) if line.startswith("D2_SERIES\t")]
        if [lines[j].split("\t")[1] for j in marks] != list(group):
            raise SystemExit("Нарушен порядок запусков")
        for mode, start, end in zip(group, marks, marks[1:]+[len(lines)]):
            env, data = measurement(lines[:marks[0]] + lines[start:end], args)
            yield mode, env, data


def compare_audio(args, image, stem, report):
    # Каждый режим дважды стоит на каждой позиции
    orders = (("off", "effects", "full"), ("full", "effects", "off"),
              ("effects", "full", "off"), ("off", "full", "effects"),
              ("full", "off", "effects"), ("effects", "off", "full"))
    runs = {mode: [] for mode in orders[0]}
    report.update(audio="compare", image_sha256=hashlib.sha256(image.read_bytes()).hexdigest(),
                  order=[], runs=runs, process_per_mode=args.full)
    reference = None
    size = "full" if args.full else str(args.samples)
    file = PLAY / f"{stem}-compare-audio-{size}.json"
    for i in range(args.rounds):
        order = orders[i % len(orders)]
        print(f"Серия {i+1}/{args.rounds}   {' / '.join(order)}", flush=True)
        for mode, env, data in audio_measurements(args, image, order, report["wad"]["demo"]):
            audio = data["audio"]
            if ((mode == "off" and (audio["plays"] or audio["pcm_bytes"] or audio["pan_updates"]))
                    or (mode != "off" and not audio["plays"])
                    or (mode == "full") != audio["active"]
                    or (mode == "full" and audio["track"] != report["wad"].get("music_slot"))
                    or (mode == "full" and audio["position"] <= 0)):
                raise SystemExit(f"Звук не соответствует режиму {mode}, проверьте длину отрезка и устройство")
            for name, key in (("middle", "middle_sha256"), ("doom-frame", "frame_sha256")):
                pixels = (BUILD / f"{mode}-{name}.bin").read_bytes()
                if len(pixels) != 256000:
                    raise SystemExit("Неполный контрольный кадр")
                data[key] = hashlib.sha256(pixels).hexdigest()
            current = env, data["middle_sha256"], data["frame_sha256"]
            if reference is not None and current != reference:
                raise SystemExit(f"Различается окружение или кадры, серия {i+1}, режим {mode}")
            reference = current
            report["environment"] = env
            runs[mode].append(data)
        report["order"].append(order)
        print("   ".join(f"{mode} {series[-1]['fps']:.2f} FPS" for mode, series in runs.items()), flush=True)
        file.write_text(json.dumps(report, ensure_ascii=False) + "\n", encoding="utf-8")
    report["medians"] = {}
    report["pooled_fps"] = {}
    for mode, series in runs.items():
        stats = {k: median(row[k] for row in series) for k in ("fps", "median_ms", "p95_ms")}
        report["medians"][mode] = stats
        pooled = sum(row["samples"] for row in series) / sum(row["seconds"] for row in series)
        report["pooled_fps"][mode] = pooled
        print(f"{mode}   {stats['fps']:.2f} FPS   p95 {stats['p95_ms']:.2f} мс   по общему времени {pooled:.2f} FPS")
    report["pairs"] = {}
    for mode, base in (("effects", "off"), ("full", "effects"), ("full", "off")):
        changes = [100 * (m["fps"]/b["fps"] - 1) for m, b in zip(runs[mode], runs[base])]
        pooled = 100 * (report["pooled_fps"][mode] / report["pooled_fps"][base] - 1)
        report["pairs"][f"{mode}/{base}"] = dict(fps_percent=changes, median=median(changes), pooled_percent=pooled)
        print(f"{mode} / {base}   медиана парных изменений FPS {median(changes):+.2f}%"
              f"   разброс от {min(changes):+.2f}% до {max(changes):+.2f}%   по общему времени {pooled:+.2f}%")
    file.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"Исходные измерения в {file}")


def benchmark(args, src, cc, wad):
    mode = args.demo or "demo1"
    if args.live:
        mode = f"play-{args.demo}" if args.demo else "live"
    host = "display" if args.display or args.live else "test" if args.standalone else "headless"
    variants = [False, True] if args.compare else [args.rgba]
    images = {key: build_port(cc, src, args.opt, mode, key, audio=args.audio != "off") for key in variants}
    runs = {key: [] for key in variants}
    report = dict(wad=wad, host=host, mode=mode, opt=args.opt, full=args.full, rounds=args.rounds)
    report["sound"] = args.audio != "off"
    report["audio"] = args.audio
    report["jit"] = "stock" if args.stock_jit else "8MiB"
    if host == "display":
        report["vsync"] = "off" if args.no_vsync else "default"
    frame, screen = BUILD / "doom-frame.bin", BUILD / "display.png"
    stem = f"{mode}-{host}-O{args.opt}" + ("-stock" if args.stock_jit else "")
    if args.audio != "off":
        stem += "-" + ("fm" if args.audio == "full" else args.audio)
    if args.no_vsync:
        stem += "-no-vsync"
    if args.profile_audio:
        stem += "-profile"
    if args.compare_audio:
        return compare_audio(args, images[False], stem, report)
    expected = None
    for i in range(args.rounds):
        for rgba in variants[::(-1 if i % 2 else 1)]:
            label = "rgba" if rgba else "indexed"
            print(f"Серия {i+1}   {mode}   {host}   {label}", flush=True)
            frame.unlink(missing_ok=True)
            if host == "display":
                screen.unlink(missing_ok=True)
            lines = run(args, host, images[rgba], "doom/play", D2_FULL="yes" if args.full else "no",
                        D2_NO_VSYNC="yes" if args.no_vsync else "no",
                        D2_REALTIME="yes" if args.live else "no",
                        D2_WARMUP=args.warmup, D2_SAMPLES=args.samples, D2_DEMO=wad.get("demo", ""))
            env, data = measurement(lines, args)
            pixels = frame.read_bytes()
            digest = hashlib.sha256(pixels).hexdigest()
            if len(pixels) != 256000 or (expected and expected != (env, digest)):
                raise SystemExit("Различаются среда запуска или кадры записи")
            if not args.live:
                expected = env, digest
            report["environment"] = env
            data["frame_sha256"] = digest
            if not args.live and args.audio == "off" and runs[rgba]:
                first = runs[rgba][0]
                if (data["steps"], data["bytes_read"]) != (first["steps"], first["bytes_read"]):
                    raise SystemExit("В сериях выполнено разное число команд или прочитано разное число байт")
            runs[rgba].append(data)
            write_png(PLAY / f"{stem}-{label}-frame.png", pixels)
            if host == "display":
                shutil.copyfile(screen, PLAY / f"{stem}-{label}.png")
    for rgba, series in runs.items():
        name = "rgba" if rgba else "indexed"
        summary = {k: median(row[k] for row in series) for k in ("fps", "median_ms", "p95_ms", "first_ms")}
        report[name] = dict(image_sha256=hashlib.sha256(images[rgba].read_bytes()).hexdigest(),
                            runs=series, medians=summary)
        print(f"{name}   {summary['fps']:.2f} FPS   медиана {summary['median_ms']:.2f} мс"
              f"   p95 {summary['p95_ms']:.2f} мс")
    if args.compare:
        ratio = report["indexed"]["medians"]["fps"] / report["rgba"]["medians"]["fps"]
        report["speedup"] = ratio
        print(f"Ускорение палитры ПК по FPS   {ratio:.3f}")
    suffix = "compare" if args.compare else "rgba" if args.rgba else "indexed"
    filename = PLAY / f"{stem}-{suffix}-{'full' if args.full else args.samples}.json"
    filename.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"Исходные измерения в {filename}")


def main():
    args = arguments()
    demo = None
    if args.command == "check" and args.scenarios & {"video", "music"}:
        demo = "demo1"
    if args.command == "bench":
        demo = args.demo if args.live else args.demo or "demo1"
    if args.command != "play" or not args.build_only:
        wad = inspect_wad(args.wad, demo)
        print(f"IWAD   байт {wad['bytes']}   записей {wad['entries']}   SHA-256 {wad['sha256']}", flush=True)
    if args.command == "bench" or (args.command == "check" and "video" in args.scenarios):
        warmup = getattr(args, "warmup", 0)
        if getattr(args, "full", False):
            args.samples = wad["ticks"] - warmup
        if not 1 <= args.samples <= wad.get("ticks", 10000) - warmup:
            raise SystemExit("Проверьте длину записи, число кадров и прогрев")
    with source_tree(args.source.resolve()) as src:
        cc = build_compiler()
        if args.command == "disk":
            from volume import volume
            image = build_port(cc, src, args.opt, "disk")
            volume(args.output, medium="data", files=[
                ("GAMES/DOOM.D2", image),
                ("GAMES/DOOM.APP", ROOT / "ports/doom/doom.app"),
                ("GAMES/DOOM.BMP", ROOT / "ports/doom/icon.bmp"),
                ("GAMES/DOOM1.WAD", args.wad),
                ("GAMES/CONFIG.CFG", ROOT / "ports/doom/CONFIG.CFG")])
            print(f"Для установки с диска   task os -- --data {args.output}")
        elif args.command == "play":
            image = build_port(cc, src, args.opt, "title" if args.title else "live")
            if not args.build_only:
                print("WASD, стрелки, F, пробел. Клик по экрану захватывает мышь. "
                      "Правый Option на macOS или правый Ctrl на Windows и Linux освобождает её. "
                      "Esc открывает меню, Shift + Esc завершает сеанс.", flush=True)
                run(args, "play", image)
        elif args.command == "check":
            check_port(args, src, cc, wad)
        else:
            benchmark(args, src, cc, wad)


if __name__ == "__main__":
    main()
