"""Запускать одну сцену в отдельных процессах и сохранять все замеры."""

import argparse
import hashlib
import json
import os
from pathlib import Path
from statistics import median

from project import BUILD, DEMO, ROOT, tests


def run(args):
    frame = BUILD / "bench-frame.bin"
    frame.unlink(missing_ok=True)
    lines = tests(args)
    result = {}
    environment = None
    for line in lines:
        if line.startswith("D2_ENV\t"):
            environment = line.split("\t")[1:]
        if line.startswith("D2_TIMES\t"):
            _, mode, prep, steps, *frames = line.split("\t")
            if len(frames) != args.samples:
                raise SystemExit("Потеряны исходные замеры")
            samples = list(map(float, frames))
            result[mode] = {"prepare_ms": float(prep), "steps": int(steps), "ms": samples,
                            "median_ms": median(samples),
                            "p95_ms": sorted(samples)[(95 * len(samples) - 1) // 100]}
    if set(result) != {"ref", "auto"} or result["ref"]["steps"] != result["auto"]["steps"]:
        raise SystemExit("Исполнители выполнили разную работу")
    pixels = frame.read_bytes()
    if not environment or len(pixels) != 256000:
        raise SystemExit("Нет сведений о среде или последнего кадра")
    return result, environment, hashlib.sha256(pixels).hexdigest()


def summarize(data):
    summary = {}
    for mode in ("auto", "ref"):
        summary[mode] = {field: median(row[mode][field] for row in data["runs"])
                         for field in ("median_ms", "p95_ms", "prepare_ms")}
    fold = summary["ref"]["median_ms"] / summary["auto"]["median_ms"]
    data.update(medians=summary, speedup=fold)
    print(f"Медианы {len(data['runs'])} серий для {data['image']}")
    for mode, row in summary.items():
        print(f"{mode}   кадр {row['median_ms']:.3f} мс   p95 {row['p95_ms']:.3f} мс")
    print(f"Ускорение относительно ref в {fold:.2f} раза")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--rounds", type=int, default=5)
    parser.add_argument("--samples", type=int, default=60)
    parser.add_argument("--game", type=Path, default=Path(os.getenv("VOXELCORE_ROOT", ROOT / ".local/game")))
    parser.add_argument("--firmware", type=Path, default=DEMO)
    parser.add_argument("--compare", type=Path, help="Базовый образ для парного сравнения")
    parser.add_argument("--output", type=Path, help="Путь к отчёту JSON")
    parser.add_argument("--standalone", action="store_true")
    parser.add_argument("--timeout", type=int, default=90)
    args = parser.parse_args()
    if not (1 <= args.rounds <= 50 and 10 <= args.samples <= 1000 and args.timeout > 0):
        parser.error("Нужно 1-50 запусков, 10-1000 кадров и положительное время ожидания")
    args.action = "test" if args.standalone else "headless"
    args.suites = "bench"
    os.environ["D2_SAMPLES"] = str(args.samples)
    BUILD.mkdir(exist_ok=True)
    images = [args.firmware] + ([args.compare] if args.compare else [])
    reports = []
    for path in images:
        if not path.is_file():
            parser.error(f"Нет образа {path}")
        reports.append({"image": path.name, "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
                        "warmup": 10, "samples": args.samples, "runs": []})
    expected = None
    for index in range(args.rounds):
        # Меняем порядок образов независимо от порядка исполнителей VM
        order = list(range(len(images)))
        if index % 4 in (1, 2):
            order.reverse()
        for i in order:
            args.seed = index + 1
            args.firmware = images[i]
            print(f"Серия {args.seed}   {images[i].name}", flush=True)
            result, env, checksum = run(args)
            if expected and expected != (env, checksum):
                raise SystemExit("Различаются среда запуска или последний кадр")
            expected = env, checksum
            report = reports[i]
            report.update(environment=env, frame_sha256=checksum)
            report["runs"].append(result)
    for report in reports:
        summarize(report)
    data = reports[0]
    if args.compare:
        data["baseline"] = reports[1]
        data["baseline_over_current"] = {}
        for mode in ("auto", "ref"):
            ratio = reports[1]["medians"][mode]["median_ms"] / data["medians"][mode]["median_ms"]
            data["baseline_over_current"][mode] = ratio
            print(f"{mode}   отношение медиан времени базового образа и нового {ratio:.3f}")
    target = args.output or BUILD / f"bench-{args.action}.json"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"Подробности в {target}")


if __name__ == "__main__":
    main()
