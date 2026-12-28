"""名画の原画を取得し、ゲームで使う小さな PNG・完成後に見せる原画・Assets/Data/Paintings.json を作る。

    python Tools/make_paintings.py            取得と作成
    python Tools/make_paintings.py --offline  取得済みの画像だけで作り直す

作品の一覧は Tools/catalog.json（名高い順。題・作家・流派・所蔵先などは Wikidata の CC0 のデータから作った）。
取得した画像は Tools/originals/ に置く（リポジトリには入れない）。既にあれば取得し直さない。
どれも Wikimedia Commons でパブリックドメインとされている画像の、幅 960px の縮小版。
"""
import hashlib
import http.client
import json
import sys
import time
import urllib.parse
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
from io import BytesIO
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
ORIGINALS = ROOT / "Tools" / "originals"

# 規約が求める、連絡先の入った名乗り https://foundation.wikimedia.org/wiki/Policy:Wikimedia_Foundation_User-Agent_Policy
USER_AGENT = "IdleAtelier/1.0 (https://github.com/tsukinokun/idle-atelier)"
WAIT = 0.6           # 1枚ごとに空ける秒数
CONNECTIONS = 2      # 同時に取る数。規約の上限 https://wikitech.wikimedia.org/wiki/Robot_policy
LONGEST_ASPECT = 2.4    # これより細長い絵は、ドット絵では中央だけを使う

FULL = (0, 0, 1, 1)

# 手で大きさ・額縁・切り抜き(左, 上, 右, 下。0〜1)を決めた絵と、Commons のファイル名。ほかは catalog.json から自動で決める
CURATED = {
    "beauty": ((16, 32), "black", (0.03, 0.22, 0.84, 1), "Beauty looking back.jpg"),
    "redfuji": ((48, 32), "walnut", FULL, "Red Fuji southern wind clear morning.jpg"),
    "starry": ((64, 51), "oak", (0.015, 0.01, 0.975, 0.985), "Van Gogh - Starry Night - Google Art Project.jpg"),
    "mona": ((22, 32), "walnut", FULL, "Mona Lisa, by Leonardo da Vinci, from C2RMF retouched.jpg"),
    "sunflowers": ((38, 48), "oak", FULL, "Vincent Willem van Gogh 127.jpg"),
    "hare": ((14, 16), "walnut", (0.12, 0.06, 0.88, 0.85), "Albrecht Dürer - Hare, 1502 - Google Art Project.jpg"),
    "pearl": ((41, 48), "black", FULL, "1665 Girl with a Pearl Earring.jpg"),
    "goldfinch": ((11, 16), "walnut", (0.34, 0.17, 0.9, 0.7), "Fabritius-vink.jpg"),
    "wave": ((64, 43), "black", FULL, "Tsunami by hokusai 19th century.jpg"),
    "scream": ((26, 32), "oak", (0.08, 0.18, 0.92, 1), "Edvard Munch, 1893, The Scream, oil, tempera and pastel on cardboard, 91 x 73 cm, National Gallery of Norway.jpg"),
    "milkmaid": ((29, 32), "walnut", (0.12, 0.03, 1, 0.9), "Johannes Vermeer - Het melkmeisje - Google Art Project.jpg"),
    "sunrise": ((48, 37), "oak", FULL, "Monet - Impression, Sunrise.jpg"),
    "shower": ((30, 48), "black", (0.02, 0.035, 0.935, 0.985), "Hiroshige Atake sous une averse soudaine.jpg"),
    "irises": ((48, 20), "walnut", FULL, "Irises screen 2.jpg"),
    "edobei": ((32, 48), "black", (0.02, 0.015, 0.965, 0.985), "Toshusai Sharaku- Otani Oniji, 1794.jpg"),
    "plums": ((48, 21), "walnut", FULL, "Red and White Plum Blossoms.jpg"),
    "rooster": ((33, 48), "black", (0.1, 0.22, 0.9, 0.9), "Itō Jakuchū - Rooster and hen (Colorful Realm of Living Beings).jpg"),
    "fifer": ((19, 32), "oak", FULL, "Manet, Edouard - Young Flautist, or The Fifer, 1866 (2).jpg"),
    "windgod": ((64, 29), "black", FULL, "Wind-God-Fujin-and-Thunder-God-Raijin-by-Tawaraya-Sotatsu.png"),
    "lakeside": ((32, 26), "oak", (0.01, 0.01, 0.98, 0.98), "Kuroda-seiki-kohan00-6-1b.jpeg"),
    "almond": ((48, 38), "oak", FULL, "Vincent van Gogh - Almond blossom - Google Art Project.jpg"),
    "lightning": ((32, 21), "walnut", FULL, "Lightnings below the summit.jpg"),
    "cafe": ((24, 32), "oak", (0, 0.05, 0.85, 0.9), "Van Gogh - Terrasse des Cafés an der Place du Forum in Arles am Abend1.jpeg"),
    "bridge": ((48, 31), "oak", (0.05, 0.15, 0.95, 0.75), "Water-Lilies-and-Japanese-Bridge-(1897-1899)-Monet.jpg"),
    "venus": ((64, 40), "oak", FULL, "Sandro Botticelli - La nascita di Venere - Google Art Project - edited.jpg"),
    "ermine": ((22, 32), "walnut", (0.15, 0.08, 0.95, 0.92), "Dama z gronostajem.jpg"),
    "adam": ((48, 22), "oak", FULL, "Michelangelo - Creation of Adam (cropped).jpg"),
    "arnolfini": ((24, 32), "black", (0.1, 0.08, 1, 0.95), "Van Eyck - Arnolfini Portrait.jpg"),
    "hunters": ((48, 34), "walnut", FULL, "Pieter Bruegel the Elder - Hunters in the Snow (Winter) - Google Art Project.jpg"),
    "swing": ((32, 29), "oak", (0.2, 0.35, 0.9, 0.85), "Fragonard, The Swing.jpg"),
    "babel": ((48, 35), "walnut", FULL, "Pieter Bruegel the Elder - The Tower of Babel (Vienna) - Google Art Project - edited.jpg"),
    "vertumnus": ((32, 32), "black", (0.12, 0, 0.88, 0.62), "Vertumnus årstidernas gud målad av Giuseppe Arcimboldo 1591 - Skoklosters slott - 91503.jpg"),
    "nightwatch": ((64, 52), "black", FULL, "La ronda de noche, por Rembrandt van Rijn.jpg"),
    "meninas": ((32, 26), "walnut", (0.15, 0.5, 0.85, 1), "Las Meninas, by Diego Velázquez, from Prado in Google Earth.jpg"),
    "napoleon": ((28, 32), "oak", (0.05, 0.04, 0.95, 0.87), "David - Napoleon crossing the Alps - Malmaison2.jpg"),
    "wanderer": ((25, 32), "walnut", FULL, "Caspar David Friedrich - Wanderer above the sea of fog.jpg"),
    "liberty": ((64, 51), "black", FULL, "Eugène Delacroix - Le 28 Juillet. La Liberté guidant le peuple.jpg"),
    "star": ((27, 32), "oak", (0, 0.05, 0.85, 0.8), "Edgar Degas - The Star - Google Art Project.jpg"),
    "gleaners": ((48, 36), "walnut", FULL, "Jean-François Millet - Gleaners - Google Art Project 2.jpg"),
    "parasol": ((26, 32), "oak", FULL, "Claude Monet - Woman with a Parasol - Madame Monet and Her Son - Google Art Project.jpg"),
    "temeraire": ((32, 24), "oak", FULL, "The Fighting Temeraire, JMW Turner, National Gallery.jpg"),
    "selfportrait": ((26, 32), "walnut", FULL, "Vincent van Gogh - Self-Portrait - Google Art Project.jpg"),
    "jatte": ((64, 42), "oak", (0.02, 0.03, 0.98, 0.97), "A Sunday on La Grande Jatte, Georges Seurat, 1884.jpg"),
    "apples": ((32, 25), "walnut", FULL, "Pommes et oranges - Paul Cézanne.jpg"),
    "kiss": ((48, 48), "black", FULL, "The Kiss - Gustav Klimt - Google Cultural Institute.jpg"),
    "gypsy": ((32, 20), "walnut", FULL, "La Bohémienne endormie.jpg"),
    "bedroom": ((32, 25), "oak", FULL, "Vincent van Gogh - De slaapkamer - Google Art Project.jpg"),
    "bluehorse": ((24, 32), "black", FULL, "Marc, Franz - Blue Horse I - Google Art Project.jpg"),
}

# 原画の画像に写り込んだ、絵の外側の余白を落とす（左, 上, 右, 下。0〜1）
TRIMS = {
    "starry": (0.015, 0.01, 0.975, 0.985),
    "shower": (0.02, 0.035, 0.935, 0.985),
    "edobei": (0.02, 0.015, 0.965, 0.985),
    "lakeside": (0.01, 0.01, 0.98, 0.98),
    "jatte": (0.02, 0.03, 0.98, 0.97),
    "q6885900": (0.08, 0.055, 0.925, 0.94),      # 額縁ごと写っている
    "q266435": (0.05, 0.045, 0.95, 0.925),       # 台紙
    "q51844091": (0.0, 0.075, 1.0, 0.855),       # 巻物の上下の台
    "q121544312": (0.0, 0.015, 1.0, 1.0),
    "q17633117": (0.16, 0.12, 0.85, 0.88),         # 額縁ごと写っている
    "q27576593": (0.16, 0.24, 0.855, 0.83),
    "q90485037": (0.045, 0.04, 0.955, 0.96),
    "q23982600": (0.03, 0.03, 0.965, 0.97),
    "q18572423": (0.025, 0.02, 0.965, 0.98),
    "q30942303": (0.045, 0.1, 0.96, 0.89),          # 屏風の縁と壁
    "q142383350": (0.065, 0.085, 0.83, 0.92),       # 色見本
    "q62030437": (0.01, 0.01, 0.985, 0.965),
}


def thumbnail_url(name: str) -> str:
    title = name.replace(" ", "_")
    digest = hashlib.md5(title.encode()).hexdigest()
    quoted = urllib.parse.quote(title)
    return f"https://upload.wikimedia.org/wikipedia/commons/thumb/{digest[0]}/{digest[:2]}/{quoted}/960px-{quoted}"


class Fetcher:
    """Wikimedia の画像を1枚ずつ取る。接続は使い回す（毎回つなぎ直すと遅く、先方の負担にもなる）。"""

    def __init__(self) -> None:
        self.connection = None
        self.host = ""

    def get(self, url: str, path: Path) -> None:
        address = urllib.parse.urlsplit(url)
        for _ in range(8):
            time.sleep(WAIT)
            try:
                if self.connection is None or self.host != address.netloc:
                    self.host = address.netloc
                    self.connection = http.client.HTTPSConnection(address.netloc, timeout=60)
                self.connection.request("GET", address.path, headers={"User-Agent": USER_AGENT})
                response = self.connection.getresponse()
                data = response.read()
                if response.status == 429:
                    time.sleep(int(response.getheader("Retry-After") or 30))
                    continue
                if response.status != 200:
                    raise RuntimeError(f"HTTP {response.status}: {url}")
                Image.open(BytesIO(data)).load()    # 途中で切れたものを残さない
                path.write_bytes(data)
                return
            except (OSError, http.client.HTTPException) as error:
                print("retry", repr(error), flush=True)
                self.connection = None
                time.sleep(3)
        raise RuntimeError(f"gave up: {url}")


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


def find_trim(source: Image.Image):
    """画像の端に写り込んだ、一色の余白（白い台紙や黒い背景）を除いた範囲。余白は各辺の 12% までしか探さない。"""
    small = source.convert("L").resize((200, 200), Image.Resampling.BOX)
    pixels = small.load()

    def blank(line) -> bool:
        low, high = min(line), max(line)
        return high - low <= 14 and (low >= 225 or high <= 22)

    def count(line_at) -> int:
        edge = 0
        while edge < 24 and blank(line_at(edge)):
            edge += 1
        return edge if edge < 24 else 0    # 端まで続くなら余白ではなく絵

    left = count(lambda i: [pixels[i, y] for y in range(200)])
    right = count(lambda i: [pixels[199 - i, y] for y in range(200)])
    top = count(lambda i: [pixels[x, i] for x in range(200)])
    bottom = count(lambda i: [pixels[x, 199 - i] for x in range(200)])
    return tuple((edge + 1) / 200 if edge else 0.0 for edge in (left, top)) + tuple(1 - (edge + 1) / 200 if edge else 1.0 for edge in (right, bottom))


def choose_frame(entry) -> str:
    if entry["country"] in ("日本", "中国") or entry["movement"] in ("オランダ黄金時代", "表現主義", "抽象絵画"):
        return "black"
    return "oak" if entry["yearNumber"] >= 1860 or entry["movement"] in ("ロココ", "イタリア・ルネサンス", "ヴェネツィア派") else "walnut"


def make(entry) -> dict:
    """1点ぶんの画像を作り、Paintings.json の1行を返す。"""
    id_ = entry["id"]
    image, full = f"Assets/Paintings/{id_}.png", f"Assets/Originals/{id_}.jpg"
    with Image.open(ORIGINALS / f"{id_}.jpg") as source:
        source.load()
        if id_ in CURATED:
            size, frame, crop, name = CURATED[id_]
            trim = TRIMS.get(id_, FULL)
        else:
            frame, name, trim = choose_frame(entry), entry["file"], TRIMS.get(id_) or find_trim(source)
            width, height = (trim[2] - trim[0]) * source.width, (trim[3] - trim[1]) * source.height
            seen = (min(width, height * LONGEST_ASPECT), min(height, width * LONGEST_ASPECT))    # ドット絵にする範囲
            cut = ((1 - seen[0] / width) * (trim[2] - trim[0]) / 2, (1 - seen[1] / height) * (trim[3] - trim[1]) / 2)
            crop = (trim[0] + cut[0], trim[1] + cut[1], trim[2] - cut[0], trim[3] - cut[1])
            size = tuple(max(1, round(entry["side"] * side / max(seen))) for side in seen)
        shrink(source, crop, size).save(ROOT / image)
        if trim == FULL and source.format == "JPEG":
            (ROOT / full).write_bytes((ORIGINALS / f"{id_}.jpg").read_bytes())    # 圧縮し直して傷めない
        else:
            box = [round(value * side) for value, side in zip(trim, source.size * 2)]
            source.convert("RGB").crop(box).save(ROOT / full, quality=92)
    # 切り抜きの位置を、余白を落とした原画の中の割合に直す
    width, height = trim[2] - trim[0], trim[3] - trim[1]
    inner = [(crop[0] - trim[0]) / width, (crop[1] - trim[1]) / height, (crop[2] - trim[0]) / width, (crop[3] - trim[1]) / height]
    keys = ("id", "title", "artist", "artistBorn", "year", "yearNumber", "era", "movement", "country", "genre", "collection", "note")
    return {key: entry[key] for key in keys} | {
        "image": image, "columns": size[0], "rows": size[1],
        "original": full, "crop": [round(min(max(value, 0.0), 1.0), 4) for value in inner], "frame": frame,
        "source": "https://commons.wikimedia.org/wiki/File:" + urllib.parse.quote(name.replace(" ", "_")),
    }


def main() -> None:
    entries = json.loads((ROOT / "Tools" / "catalog.json").read_text(encoding="utf-8"))
    for folder in (ORIGINALS, ROOT / "Assets" / "Originals", ROOT / "Assets" / "Paintings"):
        folder.mkdir(parents=True, exist_ok=True)
    if "--offline" not in sys.argv:
        def fetch_every(start: int) -> None:
            fetcher = Fetcher()
            for number in range(start, len(entries), CONNECTIONS):
                entry = entries[number]
                path = ORIGINALS / f"{entry['id']}.jpg"
                if not path.exists():
                    try:
                        fetcher.get(entry.get("url") or thumbnail_url(CURATED[entry["id"]][3]), path)
                    except RuntimeError as error:
                        print("skipped", entry["id"], error, flush=True)
                if number % 100 == 0:
                    print(number, "/", len(entries), flush=True)

        with ThreadPoolExecutor(CONNECTIONS) as threads:
            list(threads.map(fetch_every, range(CONNECTIONS)))

    ids = {entry["id"] for entry in entries}
    for folder in ("Originals", "Paintings"):    # 一覧から外した絵を残さない
        for path in (ROOT / "Assets" / folder).iterdir():
            if path.stem not in ids:
                path.unlink()
    entries = [entry for entry in entries if (ORIGINALS / f"{entry['id']}.jpg").exists()]
    with ProcessPoolExecutor(4) as workers:
        rows = list(workers.map(make, entries, chunksize=8))
    lines = ",\n".join("    " + json.dumps(row, ensure_ascii=False) for row in rows)
    (ROOT / "Assets" / "Data" / "Paintings.json").write_text('{\n  "paintings": [\n' + lines + "\n  ]\n}\n", encoding="utf-8", newline="\n")
    print(len(rows), "paintings")


if __name__ == "__main__":
    main()
