"""名画の原画を取得し、ゲームで使う小さな PNG と Assets/Data/Paintings.json を作る。

    python Tools/make_paintings.py

原画は Tools/originals/ に置く（リポジトリには入れない）。既にあれば取得し直さない。
どれも Wikimedia Commons でパブリックドメインとされている画像の、幅 500px の縮小版。
"""
import hashlib
import json
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
ORIGINALS = ROOT / "Tools" / "originals"

# id, 作品名, 作者, 制作年, 大きさ, 額縁, 壁の位置(左端, 中心の高さ), 切り抜き(左, 上, 右, 下。0〜1), Commons のファイル名
PAINTINGS = [
    ("beauty", "見返り美人図", "菱川師宣", "17世紀", (16, 32), "black", (20, 52), (0.03, 0.22, 0.84, 1), "Beauty looking back.jpg"),
    ("redfuji", "凱風快晴", "葛飾北斎", "1831年頃", (48, 32), "walnut", (60, 52), (0, 0, 1, 1), "Red Fuji southern wind clear morning.jpg"),
    ("starry", "星月夜", "フィンセント・ファン・ゴッホ", "1889年", (64, 51), "oak", (134, 52), (0.015, 0.01, 0.975, 0.985), "Van Gogh - Starry Night - Google Art Project.jpg"),
    ("mona", "モナ・リザ", "レオナルド・ダ・ヴィンチ", "1503年頃", (22, 32), "walnut", (228, 52), (0, 0, 1, 1), "Mona Lisa, by Leonardo da Vinci, from C2RMF retouched.jpg"),
    ("sunflowers", "ひまわり", "フィンセント・ファン・ゴッホ", "1888年", (38, 48), "oak", (276, 52), (0, 0, 1, 1), "Vincent Willem van Gogh 127.jpg"),
    ("hare", "野うさぎ", "アルブレヒト・デューラー", "1502年", (14, 16), "walnut", (342, 52), (0.12, 0.06, 0.88, 0.85), "Albrecht Dürer - Hare, 1502 - Google Art Project.jpg"),
    ("pearl", "真珠の耳飾りの少女", "ヨハネス・フェルメール", "1665年頃", (41, 48), "black", (14, 140), (0, 0, 1, 1), "1665 Girl with a Pearl Earring.jpg"),
    ("goldfinch", "ごしきひわ", "カレル・ファブリティウス", "1654年", (11, 16), "walnut", (80, 140), (0.34, 0.17, 0.90, 0.70), "Fabritius-vink.jpg"),
    ("wave", "神奈川沖浪裏", "葛飾北斎", "1831年頃", (64, 43), "black", (112, 140), (0, 0, 1, 1), "Tsunami by hokusai 19th century.jpg"),
    ("scream", "叫び", "エドヴァルド・ムンク", "1893年", (26, 32), "oak", (203, 140), (0.08, 0.18, 0.92, 1),
     "Edvard Munch, 1893, The Scream, oil, tempera and pastel on cardboard, 91 x 73 cm, National Gallery of Norway.jpg"),
    ("milkmaid", "牛乳を注ぐ女", "ヨハネス・フェルメール", "1658年頃", (29, 32), "walnut", (252, 140), (0.12, 0.03, 1, 0.90), "Johannes Vermeer - Het melkmeisje - Google Art Project.jpg"),
    ("sunrise", "印象・日の出", "クロード・モネ", "1872年", (48, 37), "oak", (304, 140), (0, 0, 1, 1), "Monet - Impression, Sunrise.jpg"),
]


def fetch(name: str, path: Path) -> None:
    title = name.replace(" ", "_")
    digest = hashlib.md5(title.encode()).hexdigest()
    quoted = urllib.parse.quote(title)
    url = f"https://upload.wikimedia.org/wikipedia/commons/thumb/{digest[0]}/{digest[:2]}/{quoted}/500px-{quoted}"
    request = urllib.request.Request(url, headers={"User-Agent": "painting-thumbnail-fetch/1.0"})
    for wait in (2, 10, 20, 30):    # 続けて取ると 429 で断られる
        time.sleep(wait)
        try:
            path.write_bytes(urllib.request.urlopen(request, timeout=30).read())
            return
        except urllib.error.HTTPError as error:
            if error.code != 429:
                raise
    raise RuntimeError(f"too many requests: {name}")


def shrink(source: Image.Image, crop, size) -> Image.Image:
    """線形の明るさで縮める（sRGB のまま平均すると、細かい模様が暗く濁る）。
    LANCZOS は明暗の境に黒い縁が出るので使わない。"""
    width, height = source.size
    box = (crop[0] * width, crop[1] * height, crop[2] * width, crop[3] * height)
    to_linear = [(value / 255.0) ** 2.2 for value in range(256)]
    channels = []
    for channel in source.convert("RGB").split():
        small = channel.point(to_linear, "F").resize(size, Image.Resampling.HAMMING, box=box)
        encoded = Image.new("L", size)
        encoded.putdata([round(min(max(value, 0.0), 1.0) ** (1 / 2.2) * 255.0) for value in small.getdata()])
        channels.append(encoded)
    return Image.merge("RGB", channels)


def main() -> None:
    ORIGINALS.mkdir(parents=True, exist_ok=True)
    rows = []
    for id_, title, artist, year, size, frame, wall, crop, name in PAINTINGS:
        original = ORIGINALS / f"{id_}.jpg"
        if not original.exists():
            fetch(name, original)
        image = f"Assets/Paintings/{id_}.png"
        with Image.open(original) as source:
            shrink(source, crop, size).save(ROOT / image)
        rows.append({
            "id": id_, "title": title, "artist": artist, "year": year, "image": image, "frame": frame,
            "wallX": wall[0], "wallY": wall[1],
            "source": "https://commons.wikimedia.org/wiki/File:" + urllib.parse.quote(name.replace(" ", "_")),
        })
    text = json.dumps({"paintings": rows}, ensure_ascii=False, indent=2) + "\n"
    (ROOT / "Assets" / "Data" / "Paintings.json").write_text(text, encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
