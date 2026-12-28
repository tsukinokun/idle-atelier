"""アプリのアイコンを描く。

    python -X utf8 Tools/make_icon.py

描きかけの赤富士を、樫の額縁に入れた絵。大きさごとに画素を打ち直し、引き伸ばしてぼやけた画像は作らない。
  Assets/Icon/App.ico      exe のアイコン（16〜256px）
  Assets/Icon/Tray*.png    通知領域のアイコン
"""
import struct
from io import BytesIO
from pathlib import Path

from PIL import Image

OUT = Path(__file__).resolve().parent.parent / "Assets" / "Icon"
WOOD, GILT, CANVAS = (139, 101, 62), (190, 154, 88), (236, 230, 215)
SKY_TOP, SKY_LOW, CLOUD = (45, 88, 128), (150, 182, 190), (226, 226, 212)
PEAK, SLOPE, FOOT, SNOW = (122, 52, 40), (176, 82, 52), (58, 78, 56), (240, 236, 224)


def shade(color, amount):
    return tuple(max(0, min(255, round(c * amount))) for c in color)


def chance(x, y, seed):
    h = (x * 374761393 + y * 668265263 + seed * 2246822519) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((h ^ (h >> 16)) & 0xFFFF) / 65535


def picture(u, v, x, y):
    """絵の中の (u, v) の色。どちらも 0〜1"""
    top = 0.24 + 1.05 * abs(u - 0.42) ** 0.82    # 裾へ向かってなだらかになる稜線
    if v >= top:
        if v > 0.84:
            return shade(FOOT, 0.9 + 0.2 * chance(x, y, 1))
        if v < 0.40 and (v < 0.35 or x % 2 == 0):
            return SNOW
        return PEAK if v < 0.54 else SLOPE
    if 0.44 < v < 0.52 and u > 0.66 or 0.20 < v < 0.28 and u < 0.24:
        return CLOUD
    return tuple(round(a + (b - a) * v / 0.8) for a, b in zip(SKY_TOP, SKY_LOW))


def draw(n):
    image = Image.new("RGB", (n, n))
    t = 3 if n < 24 else 4 if n < 32 else 5
    inner = n - t * 2
    for y in range(n):
        for x in range(n):
            left, right, top, bottom = x, n - 1 - x, y, n - 1 - y
            depth = min(left, right, top, bottom)
            if depth >= t:
                u, v = (x - t + 0.5) / inner, (y - t + 0.5) / inner
                blank = chance(x, y, 7) < (u + v - 1.10) * 1.5    # 右下ほど、まだ塗られていない
                color = CANVAS if blank else picture(u, v, x, y)
            else:
                lit = left < right if min(left, right) < min(top, bottom) else top < bottom    # 光は左上から
                if depth == t - 1:
                    color = shade(GILT, 0.90 if lit else 1.08)
                else:
                    color = shade(WOOD, (1.12 if lit else 0.84) * (0.62 if depth == 0 else 1.0))
            image.putpixel((x, y), color)
    return image


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    grids = {n: draw(n) for n in (16, 20, 24, 32)}
    for n, image in grids.items():
        image.save(OUT / f"Tray{n}.png")

    # Pillow の ICO 保存は1枚を縮めて使うので、描き分けた画像を自分で並べる
    pages = []
    for size, grid in ((16, 16), (20, 20), (24, 24), (32, 32), (40, 20), (48, 24), (64, 32), (128, 32), (256, 32)):
        data = BytesIO()
        grids[grid].convert("RGBA").resize((size, size), Image.NEAREST).save(data, "PNG")
        pages.append((size, data.getvalue()))
    offset = 6 + 16 * len(pages)
    header, body = struct.pack("<HHH", 0, 1, len(pages)), b""
    for size, data in pages:
        header += struct.pack("<BBBBHHII", size % 256, size % 256, 0, 0, 1, 32, len(data), offset + len(body))
        body += data
    (OUT / "App.ico").write_bytes(header + body)


if __name__ == "__main__":
    main()
