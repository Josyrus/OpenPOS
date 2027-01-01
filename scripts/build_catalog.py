#!/usr/bin/env python3
"""Genera resources/catalog/{mx,us,fr,cn}.json, la lista precargada de la bienvenida, con lo más consultado de Open Food Facts.
Uso (descarga más de 1 GB, sin guardarla):
  curl -L https://static.openfoodfacts.org/data/en.openfoodfacts.org.products.csv.gz | gzip -dc | scripts/build_catalog.py
Cada renglón: [código, nombre, categoría (ver ProductRepository::addCatalog), foto en base64]."""
import base64, collections, concurrent.futures, heapq, itertools, json, pathlib, re, sys, urllib.request

PER_COUNTRY, PER_BRAND = 150, 10  # por marca: que no sea todo de la misma
# País: etiqueta y prefijos GS1 de sus códigos.
COUNTRIES = {
    "mx": ("en:mexico", ("750",)),
    "us": ("en:united-states", ("00", "01", "03", "04", "05", "06", "07", "08")),
    "fr": ("en:france", tuple(str(n) for n in range(30, 38))),
    "cn": ("en:china", tuple(str(n) for n in range(690, 700))),
}
# La primera que coincida manda: una leche también es bebida.
CATEGORIES = [
    ("snacks", "chips|crisps|popcorn"),
    ("pantry", "nut-butters|peanut-butters|oils|sauces"),
    ("dairy", "yogurts|cheeses|skyrs"),
    ("cereals", "breads|breakfast-cereals|mueslis|rusks|toasts"),
    ("sweets", "chocolates|candies|biscuits|cookies|confectioner|cakes|ice-creams|desserts|sweet-snacks|pastries|sweet-spreads|brioches|madeleines"),
    ("dairy", "dairies|milks|butters|creams"),
    ("drinks", "beverages|waters|juices|sodas|teas|coffees|refrescos"),
    ("meat", "meats|hams|sausages|fishes|seafood|tunas|sardines"),
    ("snacks", "salty-snacks|nuts|appetizers|snacks|crackers|botanas"),
]
NOT_FOOD = re.compile("old spice|酒精|发膜", re.I)  # colados en la base: desodorante, alcohol y mascarilla
NOT_DAIRY = ("plant-based-milk-alternatives", "milk-substitutes", "dairy-substitutes")
HAN = re.compile(r"[\u4e00-\u9fff]")
FOREIGN = re.compile(r"[^\u0000-\u024f\u2000-\u206f\u2122]")  # fuera de China, solo letras latinas


def category(tags):
    tags = [t.split(":", 1)[-1].lower() for t in tags.split(",")]
    tags = [t for t in tags if not t.endswith("-foods-and-beverages")]  # genéricas: cualquier vegetal las trae
    for key, words in CATEGORIES:
        if key == "dairy" and any(t in NOT_DAIRY for t in tags):
            continue
        if any(re.search(rf"(^|-)({words})($|-)", t) for t in tags):
            return key
    return "pantry"


def title(r):
    def tidy(s):
        s = " ".join(s.replace("\u200b", "").split())
        return s.title().replace("'S", "'s").replace("’S", "’s") if s.isupper() else s[:1].upper() + s[1:]
    name, brand = tidy(r["product_name"]), tidy(r["brands"].split(",")[0])
    if brand and not any(b.strip() and b.strip().casefold() in name.casefold() for b in r["brands"].split(",")):
        name += " " + brand
    size = re.match(r"\s*(\d+(?:[.,]\d+)?)\s*(kg|g|ml|cl|l|fl\.? ?oz|oz|lb)\b", r["quantity"], re.I)
    if size and not re.search(rf"(?<!\d){re.escape(size[1])}(?!\d)", name):
        name += f" {size[1]} {size[2] if size[2] == 'L' else size[2].lower()}".replace(" l", " L")[:12]
    return name


def candidates(lines):
    header = next(lines).decode().rstrip("\n").split("\t")
    heaps = {c: [] for c in COUNTRIES}
    for n, line in enumerate(lines):
        row = line.decode("utf-8", "replace").rstrip("\n").split("\t")
        if len(row) != len(header):
            continue
        r = dict(zip(header, row))
        if not re.fullmatch(r"\d{13}", r["code"]) or not r["product_name"].strip() or not r["image_small_url"]:
            continue
        for c, (tag, prefixes) in COUNTRIES.items():
            if tag in r["countries_tags"].split(",") and r["code"].startswith(prefixes) and bool(HAN.search(r["product_name"])) == (c == "cn"):
                item = (int(float(r["unique_scans_n"] or 0)), n, r)
                (heapq.heappush if len(heaps[c]) < 1000 else heapq.heappushpop)(heaps[c], item)
    return {c: [r for _, _, r in sorted(h, key=lambda i: -i[0])] for c, h in heaps.items()}


def valid_code(code):  # dígito verificador: hay códigos mal escritos
    return sum(int(d) * (3 if i % 2 else 1) for i, d in enumerate(code)) % 10 == 0


def choose(country, rows):
    titles, brands = set(), collections.Counter()
    for r in rows:
        name, brand = title(r), r["brands"].split(",")[0].strip().casefold()
        if not valid_code(r["code"]) or NOT_FOOD.search(name) or name.casefold() in titles or len(name) > 90 or (brand and brands[brand] >= PER_BRAND):
            continue
        if country != "cn" and FOREIGN.search(name):
            continue
        titles.add(name.casefold())
        brands[brand] += 1
        # Los de Estados Unidos son UPC-A: 12 dígitos, como los manda el lector; Open Food Facts les antepone un 0.
        yield r["code"].removeprefix("0"), name, category(r["categories_tags"]), r["image_small_url"]


def photo(product):
    request = urllib.request.Request(product[3], headers={"User-Agent": "OpenPOS-catalog/1.0"})
    for _ in range(3):
        try:
            data = urllib.request.urlopen(request, timeout=40).read()
            return base64.b64encode(data).decode() if data.startswith(b"\xff\xd8") else None
        except OSError as e:
            error = e
    print(product[0], error, file=sys.stderr)


def build(country, rows):
    chosen = list(itertools.islice(choose(country, rows), PER_COUNTRY + 5))  # de más, por si falta alguna foto
    with concurrent.futures.ThreadPoolExecutor(6) as pool:  # pocas a la vez: es un servicio gratuito
        photos = list(pool.map(photo, chosen))
    return [[*p[:3], data] for p, data in zip(chosen, photos) if data][:PER_COUNTRY]


if __name__ == "__main__":
    folder = pathlib.Path(__file__).resolve().parent.parent / "resources/catalog"
    folder.mkdir(exist_ok=True)
    for country, rows in candidates(iter(sys.stdin.buffer)).items():
        products = build(country, rows)
        text = "[\n" + ",\n".join(json.dumps(p, ensure_ascii=False) for p in products) + "\n]\n"
        (folder / f"{country}.json").write_text(text, encoding="utf-8")
        print(country, len(products), file=sys.stderr)
