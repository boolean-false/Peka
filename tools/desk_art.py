"""Сборка палитры PekOS, значков двух размеров и метрик шрифта из ресурсов гостя."""

from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
DIGITS = ".123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz+-"


def artwork():
    source = (ROOT / "system/desk/icons.txt").read_text(encoding="utf-8")
    blocks = source.split("\n\n")[1:]
    names, icons, mini = [], [], []
    for block in blocks:
        name, *rows = block.splitlines()
        if not name.isidentifier() or name in names or len(rows)!=32:
            raise ValueError(f"Имя или высота значка {name}")
        if any(len(row)!=(49 if y<16 else 32) for y,row in enumerate(rows)):
            raise ValueError(f"Ширина значка {name}")
        names.append(name)
        icons.append([DIGITS.index(c) for row in rows for c in row[:32]])
        mini.append([DIGITS.index(c) for row in rows[:16] for c in row[33:]])
    return names, icons, mini


def generate(output):
    def array(values):
        return "{" + ",".join(map(str, values)) + "}"
    names,pics,small = artwork()
    themes = (ROOT / "system/desk/themes.h").read_text(encoding="utf-8")
    colors = [tuple(bytes.fromhex(c)) for c in re.findall("0x([0-9a-f]{6})", themes)[:64]]
    if len(colors)!=64:
        raise ValueError("Неполная палитра PekOS")
    rows = ["/* Файл готовит tools/desk_art.py */",
            "enum { " + ", ".join("ICON_" + name for name in names) + " };",
            "#ifdef DESK_DRAW", "static unsigned char palette[256][3]={"]
    # Цвета кисти и растровых изображений. Куб RGB 6×6×5 начинается с 64
    extended=colors+[(0,0,0)]*(64-len(colors))+[(r*51,g*51,(b*255+2)//4)
                                               for r in range(6) for g in range(6) for b in range(5)]
    rows.extend(array(c) + "," for c in extended)
    rows.extend(["};", "#ifndef PEK_INSTALLER", "static const unsigned char icons[][1024]={"])
    rows.extend(array(pic) + "," for pic in pics)
    rows.extend(["};", "static const unsigned char mini[][256]={"])
    rows.extend(array(pic) + "," for pic in small)
    font=(ROOT / "system/os/pekfont.h").read_text(encoding="utf-8")
    metrics=[]
    for row in font.splitlines():
        if "0x" not in row:
            continue
        bits=0
        for byte in re.findall("0x([0-9a-f]{2})",row):
            bits|=int(byte,16)
        left=8-bits.bit_length() if bits else 0
        right=(bits&-bits).bit_length()-1 if bits else 5
        metrics.append(left*16+9-left-right)
    rows.extend(["};", "#endif", "static const unsigned char metrics[]="+array(metrics)+";", "#endif", ""])
    data = "\n".join(rows).encode("utf-8")
    if not output.exists() or output.read_bytes() != data:
        output.write_bytes(data)
    return output
