"""名画の原画を取得し、ゲームで使う小さな PNG・完成後に見せる原画・Assets/Data/Paintings.json を作る。

    python Tools/make_paintings.py

取得した画像は Tools/originals/ に置く（リポジトリには入れない）。既にあれば取得し直さない。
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

from captions import CAPTIONS

ROOT = Path(__file__).resolve().parent.parent
ORIGINALS = ROOT / "Tools" / "originals"

WALL_WIDTH = 376
WALL_MARGIN = 14
ROW_CENTERS = (52, 140)

# 部屋ごとに、上の段と下の段の絵を左から並べる。壁の位置は layout() が決める
# id, 作品名, 作者, 制作年, 大きさ, 額縁, 切り抜き(左, 上, 右, 下。0〜1), Commons のファイル名
FULL = (0, 0, 1, 1)
ROOMS = [
    (   # 第1室
        [
            ("beauty", "見返り美人図", "菱川師宣", "17世紀", (16, 32), "black", (0.03, 0.22, 0.84, 1), "Beauty looking back.jpg"),
            ("redfuji", "凱風快晴", "葛飾北斎", "1831年頃", (48, 32), "walnut", FULL, "Red Fuji southern wind clear morning.jpg"),
            ("starry", "星月夜", "フィンセント・ファン・ゴッホ", "1889年", (64, 51), "oak", (0.015, 0.01, 0.975, 0.985), "Van Gogh - Starry Night - Google Art Project.jpg"),
            ("mona", "モナ・リザ", "レオナルド・ダ・ヴィンチ", "1503年頃", (22, 32), "walnut", FULL, "Mona Lisa, by Leonardo da Vinci, from C2RMF retouched.jpg"),
            ("sunflowers", "ひまわり", "フィンセント・ファン・ゴッホ", "1888年", (38, 48), "oak", FULL, "Vincent Willem van Gogh 127.jpg"),
            ("hare", "野うさぎ", "アルブレヒト・デューラー", "1502年", (14, 16), "walnut", (0.12, 0.06, 0.88, 0.85), "Albrecht Dürer - Hare, 1502 - Google Art Project.jpg"),
        ],
        [
            ("pearl", "真珠の耳飾りの少女", "ヨハネス・フェルメール", "1665年頃", (41, 48), "black", FULL, "1665 Girl with a Pearl Earring.jpg"),
            ("goldfinch", "ごしきひわ", "カレル・ファブリティウス", "1654年", (11, 16), "walnut", (0.34, 0.17, 0.90, 0.70), "Fabritius-vink.jpg"),
            ("wave", "神奈川沖浪裏", "葛飾北斎", "1831年頃", (64, 43), "black", FULL, "Tsunami by hokusai 19th century.jpg"),
            ("scream", "叫び", "エドヴァルド・ムンク", "1893年", (26, 32), "oak", (0.08, 0.18, 0.92, 1),
             "Edvard Munch, 1893, The Scream, oil, tempera and pastel on cardboard, 91 x 73 cm, National Gallery of Norway.jpg"),
            ("milkmaid", "牛乳を注ぐ女", "ヨハネス・フェルメール", "1658年頃", (29, 32), "walnut", (0.12, 0.03, 1, 0.90), "Johannes Vermeer - Het melkmeisje - Google Art Project.jpg"),
            ("sunrise", "印象・日の出", "クロード・モネ", "1872年", (48, 37), "oak", FULL, "Monet - Impression, Sunrise.jpg"),
        ],
    ),
    (   # 第2室: 日本の絵と、浮世絵に惹かれた画家たち
        [
            ("shower", "大はしあたけの夕立", "歌川広重", "1857年", (30, 48), "black", (0.02, 0.035, 0.935, 0.985), "Hiroshige Atake sous une averse soudaine.jpg"),
            ("irises", "燕子花図屏風（右隻）", "尾形光琳", "18世紀初め", (48, 20), "walnut", FULL, "Irises screen 2.jpg"),
            ("edobei", "三代目大谷鬼次の奴江戸兵衛", "東洲斎写楽", "1794年", (32, 48), "black", (0.02, 0.015, 0.965, 0.985), "Toshusai Sharaku- Otani Oniji, 1794.jpg"),
            ("plums", "紅白梅図屏風", "尾形光琳", "18世紀初め", (48, 21), "walnut", FULL, "Red and White Plum Blossoms.jpg"),
            ("rooster", "動植綵絵 大鶏雌雄図", "伊藤若冲", "18世紀", (33, 48), "black", (0.1, 0.22, 0.9, 0.9), "Itō Jakuchū - Rooster and hen (Colorful Realm of Living Beings).jpg"),
            ("fifer", "笛を吹く少年", "エドゥアール・マネ", "1866年", (19, 32), "oak", FULL, "Manet, Edouard - Young Flautist, or The Fifer, 1866 (2).jpg"),
        ],
        [
            ("windgod", "風神雷神図屏風", "俵屋宗達", "17世紀", (64, 29), "black", FULL, "Wind-God-Fujin-and-Thunder-God-Raijin-by-Tawaraya-Sotatsu.png"),
            ("lakeside", "湖畔", "黒田清輝", "1897年", (32, 26), "oak", (0.01, 0.01, 0.98, 0.98), "Kuroda-seiki-kohan00-6-1b.jpeg"),
            ("almond", "花咲くアーモンドの木の枝", "フィンセント・ファン・ゴッホ", "1890年", (48, 38), "oak", FULL, "Vincent van Gogh - Almond blossom - Google Art Project.jpg"),
            ("lightning", "山下白雨", "葛飾北斎", "1831年頃", (32, 21), "walnut", FULL, "Lightnings below the summit.jpg"),
            ("cafe", "夜のカフェテラス", "フィンセント・ファン・ゴッホ", "1888年", (24, 32), "oak", (0, 0.05, 0.85, 0.9), "Van Gogh - Terrasse des Cafés an der Place du Forum in Arles am Abend1.jpeg"),
            ("bridge", "睡蓮の池と日本の橋", "クロード・モネ", "1899年", (48, 31), "oak", (0.05, 0.15, 0.95, 0.75), "Water-Lilies-and-Japanese-Bridge-(1897-1899)-Monet.jpg"),
        ],
    ),
    (   # 第3室: 19世紀の初めまで
        [
            ("venus", "ヴィーナスの誕生", "サンドロ・ボッティチェリ", "1485年頃", (64, 40), "oak", FULL, "Sandro Botticelli - La nascita di Venere - Google Art Project - edited.jpg"),
            ("ermine", "白貂を抱く貴婦人", "レオナルド・ダ・ヴィンチ", "1490年頃", (22, 32), "walnut", (0.15, 0.08, 0.95, 0.92), "Dama z gronostajem.jpg"),
            ("adam", "アダムの創造", "ミケランジェロ", "1511年頃", (48, 22), "oak", FULL, "Michelangelo - Creation of Adam (cropped).jpg"),
            ("arnolfini", "アルノルフィーニ夫妻像", "ヤン・ファン・エイク", "1434年", (24, 32), "black", (0.1, 0.08, 1, 0.95), "Van Eyck - Arnolfini Portrait.jpg"),
            ("hunters", "雪中の狩人", "ピーテル・ブリューゲル", "1565年", (48, 34), "walnut", FULL, "Pieter Bruegel the Elder - Hunters in the Snow (Winter) - Google Art Project.jpg"),
            ("swing", "ぶらんこ", "ジャン・オノレ・フラゴナール", "1767年頃", (32, 29), "oak", (0.2, 0.35, 0.9, 0.85), "Fragonard, The Swing.jpg"),
        ],
        [
            ("babel", "バベルの塔", "ピーテル・ブリューゲル", "1563年", (48, 35), "walnut", FULL, "Pieter Bruegel the Elder - The Tower of Babel (Vienna) - Google Art Project - edited.jpg"),
            ("vertumnus", "ウェルトゥムヌス", "ジュゼッペ・アルチンボルド", "1591年", (32, 32), "black", (0.12, 0, 0.88, 0.62), "Vertumnus årstidernas gud målad av Giuseppe Arcimboldo 1591 - Skoklosters slott - 91503.jpg"),
            ("nightwatch", "夜警", "レンブラント・ファン・レイン", "1642年", (64, 52), "black", FULL, "La ronda de noche, por Rembrandt van Rijn.jpg"),
            ("meninas", "ラス・メニーナス", "ディエゴ・ベラスケス", "1656年", (32, 26), "walnut", (0.15, 0.5, 0.85, 1), "Las Meninas, by Diego Velázquez, from Prado in Google Earth.jpg"),
            ("napoleon", "ナポレオンのアルプス越え", "ジャック＝ルイ・ダヴィッド", "1801年", (28, 32), "oak", (0.05, 0.04, 0.95, 0.87), "David - Napoleon crossing the Alps - Malmaison2.jpg"),
            ("wanderer", "雲海の上の旅人", "カスパー・ダーヴィト・フリードリヒ", "1818年頃", (25, 32), "walnut", FULL, "Caspar David Friedrich - Wanderer above the sea of fog.jpg"),
        ],
    ),
    (   # 第4室: 19世紀から20世紀へ
        [
            ("liberty", "民衆を導く自由の女神", "ウジェーヌ・ドラクロワ", "1830年", (64, 51), "black", FULL, "Eugène Delacroix - Le 28 Juillet. La Liberté guidant le peuple.jpg"),
            ("star", "エトワール", "エドガー・ドガ", "1878年頃", (27, 32), "oak", (0, 0.05, 0.85, 0.8), "Edgar Degas - The Star - Google Art Project.jpg"),
            ("gleaners", "落穂拾い", "ジャン＝フランソワ・ミレー", "1857年", (48, 36), "walnut", FULL, "Jean-François Millet - Gleaners - Google Art Project 2.jpg"),
            ("parasol", "散歩、日傘をさす女", "クロード・モネ", "1875年", (26, 32), "oak", FULL, "Claude Monet - Woman with a Parasol - Madame Monet and Her Son - Google Art Project.jpg"),
            ("temeraire", "戦艦テメレール号", "J・M・W・ターナー", "1839年", (32, 24), "oak", FULL, "The Fighting Temeraire, JMW Turner, National Gallery.jpg"),
            ("selfportrait", "自画像", "フィンセント・ファン・ゴッホ", "1889年", (26, 32), "walnut", FULL, "Vincent van Gogh - Self-Portrait - Google Art Project.jpg"),
        ],
        [
            ("jatte", "グランド・ジャット島の日曜日の午後", "ジョルジュ・スーラ", "1886年", (64, 42), "oak", (0.02, 0.03, 0.98, 0.97), "A Sunday on La Grande Jatte, Georges Seurat, 1884.jpg"),
            ("apples", "リンゴとオレンジ", "ポール・セザンヌ", "1899年頃", (32, 25), "walnut", FULL, "Pommes et oranges - Paul Cézanne.jpg"),
            ("kiss", "接吻", "グスタフ・クリムト", "1908年", (48, 48), "black", FULL, "The Kiss - Gustav Klimt - Google Cultural Institute.jpg"),
            ("gypsy", "眠るジプシー女", "アンリ・ルソー", "1897年", (32, 20), "walnut", FULL, "La Bohémienne endormie.jpg"),
            ("bedroom", "ファンゴッホの寝室", "フィンセント・ファン・ゴッホ", "1888年", (32, 25), "oak", FULL, "Vincent van Gogh - De slaapkamer - Google Art Project.jpg"),
            ("bluehorse", "青い馬 I", "フランツ・マルク", "1911年", (24, 32), "black", FULL, "Marc, Franz - Blue Horse I - Google Art Project.jpg"),
        ],
    ),
]


# 原画の画像に写り込んだ、絵の外側の余白を落とす（左, 上, 右, 下。0〜1）
TRIMS = {
    "starry": (0.015, 0.01, 0.975, 0.985),
    "shower": (0.02, 0.035, 0.935, 0.985),
    "edobei": (0.02, 0.015, 0.965, 0.985),
    "lakeside": (0.01, 0.01, 0.98, 0.98),
    "jatte": (0.02, 0.03, 0.98, 0.97),
}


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


def layout(row, center):
    """1段ぶんの絵を、間が同じになるよう壁の幅いっぱいに並べる。大きさは壁の画素（AtelierScene の kWallWidth と揃える）。"""
    def framed(size):    # PixelArt::FrameThickness と同じ
        side = max(size)
        return size[0] + 2 * (6 if side >= 60 else 5 if side >= 44 else 4 if side >= 28 else 3)

    widths = [framed(painting[4]) for painting in row]
    gap = (WALL_WIDTH - sum(widths) - WALL_MARGIN * 2) / (len(row) - 1)
    if gap < 8:
        raise ValueError(f"the row starting with {row[0][0]} is too wide (gap {gap:.1f})")
    x = float(WALL_MARGIN)
    for painting, width in zip(row, widths):
        yield painting, round(x), center
        x += width + gap


def main() -> None:
    ORIGINALS.mkdir(parents=True, exist_ok=True)
    (ROOT / "Assets" / "Originals").mkdir(exist_ok=True)
    rows = []
    placed = ((number, *spot) for number, room in enumerate(ROOMS, 1) for row, center in zip(room, ROW_CENTERS) for spot in layout(row, center))
    for room, (id_, title, artist, year, size, frame, crop, name), x, y in placed:
        original = ORIGINALS / f"{id_}.jpg"
        if not original.exists():
            fetch(name, original)
        image = f"Assets/Paintings/{id_}.png"
        full = f"Assets/Originals/{id_}.jpg"
        trim = TRIMS.get(id_, FULL)
        with Image.open(original) as source:
            shrink(source, crop, size).save(ROOT / image)
            if trim == FULL and source.format == "JPEG":
                (ROOT / full).write_bytes(original.read_bytes())    # 圧縮し直して傷めない
            else:
                box = [round(value * side) for value, side in zip(trim, source.size * 2)]
                source.convert("RGB").crop(box).save(ROOT / full, quality=92)
        # 切り抜きの位置を、余白を落とした原画の中の割合に直す
        width, height = trim[2] - trim[0], trim[3] - trim[1]
        inner = [(crop[0] - trim[0]) / width, (crop[1] - trim[1]) / height, (crop[2] - trim[0]) / width, (crop[3] - trim[1]) / height]
        collection, note = CAPTIONS[id_]
        rows.append({
            "id": id_, "title": title, "artist": artist, "year": year, "collection": collection, "note": note,
            "image": image, "original": full, "crop": [round(value, 4) for value in inner], "frame": frame,
            "room": room, "wallX": x, "wallY": y,
            "source": "https://commons.wikimedia.org/wiki/File:" + urllib.parse.quote(name.replace(" ", "_")),
        })
    text = json.dumps({"paintings": rows}, ensure_ascii=False, indent=2) + "\n"
    (ROOT / "Assets" / "Data" / "Paintings.json").write_text(text, encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
