#!/usr/bin/env bash
# BORRA los datos de una base pos.db y la llena con un restaurante de ejemplo: config en modo restaurante (wifi de clientes,
# juegos), personal con roles de restaurante (gerente, meseros con foto, recepcionista, cocinero), carta con categorías e
# imagen, 10 mesas, personajes con foto para "Adivina el personaje", y con python3 un historial de 14 días de visitas cobradas
# (algunas con cuenta separada o mesas juntadas) y calificaciones de meseros, para ver Estadísticas con datos.
# Hoy quedan mesas en todos los estados: libres, ocupadas, una pidiendo la cuenta, una con solicitudes del cliente
# (amarilla) y una cadena de mesas juntadas.
# Uso: scripts/seed_restaurant.sh [-y] [ruta/pos.db]
#   -y: no pregunta antes de borrar
#   base: por defecto ~/.local/share/OpenPOS/pos.db, la que usa la app
# Solo se conservan los usuarios admin (para poder entrar). Correrlo otra vez empieza de cero.
# Modelos 3D de ejemplo (generados aquí, de pocos polígonos): tacos al pastor y flan napolitano. Los de verdad se suben
# en Productos → "Modelo 3D…" (.glb).
set -euo pipefail
YES=0; DB="${XDG_DATA_HOME:-$HOME/.local/share}/OpenPOS/pos.db"
for arg in "$@"; do
    case "$arg" in
    -y) YES=1 ;;
    *) DB="$arg" ;;
    esac
done
command -v sqlite3 >/dev/null || { echo "Falta sqlite3"; exit 1; }
command -v python3 >/dev/null || { echo "Falta python3"; exit 1; }
[ -f "$DB" ] || { echo "No existe $DB (abre la app una vez para crearla)"; exit 1; }
sqlite3 "$DB" "SELECT 1 FROM dining_tables LIMIT 0; SELECT paid_sale_id FROM table_items LIMIT 0; SELECT 1 FROM table_requests LIMIT 0;
               SELECT 1 FROM game_characters LIMIT 0; SELECT menu_3d, address FROM store_config LIMIT 0; SELECT photo FROM users LIMIT 0" 2>/dev/null \
    || { echo "$DB es de una versión vieja: abre la app nueva una vez para actualizarla"; exit 1; }
sqlite3 "$DB" "SELECT sql FROM sqlite_master WHERE name = 'users'" | grep -q "'cocinero'" \
    || { echo "$DB no acepta los roles de restaurante todavía: abre la app nueva una vez para actualizarla"; exit 1; }

STORE="La Cocina de Doña Chela"
CONTACT="Av. Hidalgo 210, Col. Centro · Tel. 555 765 4321"
TICKET="¡Gracias por su visita! La propina no está incluida."
WIFI="LaCocina-Clientes"
WIFI_PASS="tacos2026"

# Carta: código | platillo | descripción | categoría | precio | emoji | color
MENU="
8000000000011 | Tacos al pastor (3)      | Con piña, cebolla y cilantro      | Tacos     |  75 | 🌮 | #ef6c00
8000000000028 | Tacos de bistec (3)      | Con guacamole                      | Tacos     |  85 | 🌮 | #8d6e63
8000000000035 | Quesadilla de flor       | Tortilla de maíz hecha a mano      | Antojitos |  55 | 🫓 | #ffca28
8000000000042 | Sopes de chorizo (2)     | Con frijoles, crema y queso        | Antojitos |  65 | 🥙 | #d84315
8000000000059 | Enchiladas verdes        | De pollo, con crema y queso        | Platos    | 129 | 🌯 | #43a047
8000000000066 | Pozole rojo              | Con tostadas y su guarnición       | Platos    | 145 | 🍲 | #c62828
8000000000073 | Chiles en nogada         | Temporada; receta de la casa       | Platos    | 189 | 🌶️ | #2e7d32
8000000000080 | Hamburguesa de la casa   | Con papas a la francesa            | Platos    | 139 | 🍔 | #6d4c41
8000000000097 | Ensalada de nopales      | Con jitomate, cebolla y queso      | Platos    |  89 | 🥗 | #7cb342
8000000000103 | Guacamole con totopos    | Para compartir                     | Entradas  |  95 | 🥑 | #558b2f
8000000000110 | Agua de horchata         | Vaso de 500 ml                     | Bebidas   |  35 | 🥛 | #efebe9
8000000000127 | Agua de jamaica          | Vaso de 500 ml                     | Bebidas   |  35 | 🍹 | #ad1457
8000000000134 | Refresco                 | Lata 355 ml                        | Bebidas   |  30 | 🥤 | #e53935
8000000000141 | Cerveza nacional         | Botella 355 ml                     | Bebidas   |  49 | 🍺 | #f9a825
8000000000158 | Café de olla             | Con canela y piloncillo            | Bebidas   |  32 | ☕ | #5d4037
8000000000165 | Flan napolitano          | Rebanada                           | Postres   |  55 | 🍮 | #ffb300
8000000000172 | Churros con chocolate    | 4 piezas                           | Postres   |  65 | 🍫 | #4e342e"

# Personajes de "Adivina el personaje": nombre | emoji (un solo carácter: Pillow sin raqm no une emojis compuestos) | color
CHARACTERS="
Abuela Lupe     | 👵 | #ce93d8
Don Chuy        | 👴 | #90caf9
El Barbas       | 🧔 | #a5d6a7
Güero           | 👱 | #fff59d
Don Wen         | 👲 | #ffcc80
Señor Raj       | 👳 | #80cbc4
Fátima          | 🧕 | #f48fb1
Oficial Toño    | 👮 | #9fa8da
Ingeniero Beto  | 👷 | #ffe082
Guardia Pepe    | 💂 | #ef9a9a
El Vaquero      | 🤠 | #bcaaa4
Mago Merlín     | 🧙 | #b39ddb
Santa           | 🎅 | #e57373
Señora Claus    | 🤶 | #81c784
La Princesa     | 👸 | #f8bbd0
El Príncipe     | 🤴 | #b3e5fc"

if [ "$YES" != 1 ]; then
    read -r -p "Se BORRARÁN productos, ventas, mesas, clientes y usuarios (salvo admin) de $DB. ¿Continuar? [s/N] " ok
    [[ "$ok" =~ ^[sS]$ ]] || { echo "Cancelado."; exit 1; }
fi

MENU=$(printf '%s\n' "$MENU" | sed '/^$/d')
CHARACTERS=$(printf '%s\n' "$CHARACTERS" | sed '/^$/d')
sqlq() { printf "'%s'" "${1//\'/\'\'}"; }  # texto -> literal SQL

NOW=$(date -Iseconds)
user() { # usuario contraseña "Nombre completo" rol
    local salt hash
    salt=$(cat /proc/sys/kernel/random/uuid)
    hash=$(printf '%s' "$2$salt" | sha256sum | cut -d' ' -f1)  # igual que PasswordUtil::hashPassword
    echo "INSERT OR IGNORE INTO users (username,password_hash,salt,full_name,role,active,created_at)
          VALUES ('$1','$hash','$salt','$3','$4',1,'$NOW');"
}

VALUES=$(printf '%s\n' "$MENU" | awk -F'|' -v q="'" '
    function t(x) { gsub(/^ +| +$/, "", x); return x }
    function s(x) { x = t(x); gsub(q, q q, x); return q x q }
    { printf "%s(%s,%s,%s,%s,%s,0,0,0)", (NR > 1 ? ",\n" : ""), s($1), s($2), s($3), s($4), t($5) }')

sqlite3 "$DB" <<SQL
PRAGMA foreign_keys = ON;
BEGIN;
-- Empieza de cero: hijos antes que padres. Los admin se quedan para poder entrar.
DELETE FROM table_requests; DELETE FROM waiter_ratings; DELETE FROM table_items; DELETE FROM table_sessions; DELETE FROM dining_tables;
DELETE FROM product_models; DELETE FROM game_characters;
DELETE FROM order_items; DELETE FROM orders; DELETE FROM vouchers; DELETE FROM promotions; DELETE FROM product_components;
DELETE FROM authorization_log; DELETE FROM deletion_log;
DELETE FROM sale_items; DELETE FROM returns; DELETE FROM stock_entries; DELETE FROM cash_cuts; DELETE FROM cash_movements;
DELETE FROM sales; DELETE FROM customers; DELETE FROM products;
DELETE FROM users WHERE role <> 'admin';
DELETE FROM sqlite_sequence WHERE name IN ('table_requests','waiter_ratings','table_items','table_sessions','dining_tables',
    'game_characters','sale_items','returns','stock_entries','cash_cuts','cash_movements','sales','customers','products',
    'order_items','orders','vouchers','promotions','product_components','authorization_log','deletion_log');

UPDATE store_config SET
    store_name = $(sqlq "$STORE"),
    tax_id = '',
    address = $(sqlq "${CONTACT% · *}"),
    contact_info = $(sqlq "${CONTACT##* · }"),
    ticket_description = $(sqlq "$TICKET"),
    business_type = 'restaurante',
    wifi_ssid = $(sqlq "$WIFI"),
    wifi_password = $(sqlq "$WIFI_PASS"),
    menu_3d = 1, game_truth = 1, game_guess = 1
WHERE id = 1;

$(user gerente  demo123 'María López'     gerente)
$(user lupita   demo123 'Lupita Morales'  mesero)
$(user raul     demo123 'Raúl Gómez'      mesero)
$(user sofia    demo123 'Sofía Reyes'     mesero)
$(user memo     demo123 'Memo Castro'     mesero)
$(user carmen   demo123 'Carmen Díaz'     recepcionista)
$(user chela    demo123 'Chela Martínez'  cocinero)
UPDATE users SET active = 0 WHERE username = 'memo'; -- ya no trabaja aquí: se ve como desactivado

INSERT INTO products (barcode,title,description,category,price,sold_by_weight,stock,track_stock) VALUES
$VALUES;

-- Mesas: 2, 4 y 6 sillas; la terraza para grupos.
INSERT INTO dining_tables (name, seats, active) VALUES
    ('Mesa 01', 2, 1), ('Mesa 02', 2, 1), ('Mesa 03', 4, 1), ('Mesa 04', 4, 1), ('Mesa 05', 4, 1),
    ('Mesa 06', 4, 1), ('Mesa 07', 6, 1), ('Mesa 08', 6, 1), ('Barra', 2, 1), ('Terraza', 8, 1);

-- Clientes frecuentes (con descuento), como en un comercio.
INSERT INTO customers (name, phone, email, rfc, discount) VALUES
    ('Familia Hernández', '555 987 6543', 'hernandez@correo.com', '', 5),
    ('Oficinas Grupo Sol', '555 111 2233', 'compras@gruposol.mx', 'GSO150820KJ4', 10),
    ('Jorge Castillo', '(555) 222-3344', '', '', 0);
COMMIT;
SQL

# Imágenes: emoji sobre fondo de color, guardadas dentro de la base (platillos, meseros y personajes del juego).
EMOJI_FONT=$(fc-match -f '%{file}' 'Noto Color Emoji' 2>/dev/null || true)
if python3 -c 'import PIL' 2>/dev/null && [[ "$EMOJI_FONT" == *ColorEmoji* ]]; then
    IMG_DIR=$(mktemp -d)
    trap 'rm -rf "$IMG_DIR"' EXIT
    python3 - "$IMG_DIR" "$EMOJI_FONT" "$MENU" "$CHARACTERS" <<'PY'
import sys
from PIL import Image, ImageDraw, ImageFont
out, font_path, menu, characters = sys.argv[1:5]
font = ImageFont.truetype(font_path, 109)  # Noto Color Emoji solo trae tamaño 109
def tile(emoji, color, path):
    # Cuadrada: JPEG no tiene transparencia (esquinas redondeadas saldrían negras); las apps ya redondean al dibujar.
    img = Image.new("RGBA", (256, 256), color)
    glyph = Image.new("RGBA", (160, 160), (0, 0, 0, 0))
    ImageDraw.Draw(glyph).text((80, 80), emoji, font=font, embedded_color=True, anchor="mm")
    img.alpha_composite(glyph.resize((176, 176), Image.LANCZOS), (40, 40))
    img.convert("RGB").save(path, "JPEG", quality=85)  # JPEG, como guarda la app las fotos sin transparencia
for line in menu.splitlines():
    c = [x.strip() for x in line.split("|")]
    tile(c[5], c[6], f"{out}/p-{c[0]}.jpg")
for i, line in enumerate(characters.splitlines()):
    c = [x.strip() for x in line.split("|")]
    tile(c[1], c[2], f"{out}/c-{i}.jpg")
for user, emoji, color in [("lupita", "👩", "#ffccbc"), ("raul", "👨", "#c5e1a5"), ("sofia", "👧", "#b3e5fc")]:
    tile(emoji, color, f"{out}/u-{user}.jpg")
PY
    # readfile() es de la consola sqlite3.
    sqlite3 "$DB" "UPDATE products SET image = readfile('$IMG_DIR/p-' || barcode || '.jpg');
                   UPDATE users SET photo = readfile('$IMG_DIR/u-' || username || '.jpg') WHERE username IN ('lupita','raul','sofia');"
    i=0
    while IFS='|' read -r name _; do
        sqlite3 "$DB" "INSERT INTO game_characters (name, photo) VALUES ($(sqlq "$(echo "$name" | xargs)"), readfile('$IMG_DIR/c-$i.jpg'));"
        i=$((i + 1))
    done <<< "$CHARACTERS"
else
    echo "Sin imágenes ni personajes con foto: hace falta python3 con Pillow y la fuente Noto Color Emoji (el juego usará los dibujados)."
fi

# Modelos 3D de ejemplo: glTF binario (.glb) armado aquí con figuras simples, sin descargar nada.
MODEL_DIR=$(mktemp -d)
python3 - "$MODEL_DIR" <<'PY'
import json, math, struct, sys
out = sys.argv[1]

def glb(path, parts):
    """parts: [(triángulos [(p1,p2,p3)...], color RGB)]. Normales planas: cada cara con su propio vértice (se ve low-poly)."""
    bin_, views, accessors, meshes, materials = bytearray(), [], [], [], []
    def push(data, target):
        while len(bin_) % 4: bin_.append(0)
        views.append({"buffer": 0, "byteOffset": len(bin_), "byteLength": len(data), "target": target})
        bin_.extend(data)
        return len(views) - 1
    for tris, color in parts:
        pos, nor = [], []
        for a, b, c in tris:
            u = [b[i] - a[i] for i in range(3)]; v = [c[i] - a[i] for i in range(3)]
            n = [u[1]*v[2] - u[2]*v[1], u[2]*v[0] - u[0]*v[2], u[0]*v[1] - u[1]*v[0]]
            l = math.sqrt(sum(x * x for x in n)) or 1
            n = [x / l for x in n]
            for p in (a, b, c): pos.append(p); nor.append(n)
        pv = push(b"".join(struct.pack("<3f", *p) for p in pos), 34962)
        nv = push(b"".join(struct.pack("<3f", *n) for n in nor), 34962)
        lo = [min(p[i] for p in pos) for i in range(3)]; hi = [max(p[i] for p in pos) for i in range(3)]
        accessors += [{"bufferView": pv, "componentType": 5126, "count": len(pos), "type": "VEC3", "min": lo, "max": hi},
                      {"bufferView": nv, "componentType": 5126, "count": len(nor), "type": "VEC3"}]
        materials.append({"pbrMetallicRoughness": {"baseColorFactor": [*color, 1], "metallicFactor": 0, "roughnessFactor": 0.8},
                          "doubleSided": True})
        meshes.append({"primitives": [{"attributes": {"POSITION": len(accessors) - 2, "NORMAL": len(accessors) - 1},
                                       "material": len(materials) - 1}]})
    while len(bin_) % 4: bin_.append(0)
    doc = {"asset": {"version": "2.0", "generator": "OpenPOS seed_restaurant.sh"}, "scene": 0,
           "scenes": [{"nodes": list(range(len(meshes)))}], "nodes": [{"mesh": i} for i in range(len(meshes))],
           "meshes": meshes, "materials": materials, "accessors": accessors, "bufferViews": views,
           "buffers": [{"byteLength": len(bin_)}]}
    js = json.dumps(doc, separators=(",", ":")).encode()
    js += b" " * (-len(js) % 4)
    with open(path, "wb") as f:
        f.write(struct.pack("<4sII", b"glTF", 2, 12 + 8 + len(js) + 8 + len(bin_)))
        f.write(struct.pack("<I4s", len(js), b"JSON") + js)
        f.write(struct.pack("<I4s", len(bin_), b"BIN\0") + bytes(bin_))

def frustum(r0, r1, y0, y1, seg=32, cx=0.0, cz=0.0):
    """Cilindro (o cono truncado) cerrado, de pie: radio r0 abajo en y0, r1 arriba en y1."""
    t = []
    for i in range(seg):
        a, b = 2 * math.pi * i / seg, 2 * math.pi * (i + 1) / seg
        p = lambda r, y, ang: (cx + r * math.cos(ang), y, cz + r * math.sin(ang))
        t += [(p(r0, y0, a), p(r1, y1, b), p(r0, y0, b)), (p(r0, y0, a), p(r1, y1, a), p(r1, y1, b)),
              ((cx, y1, cz), p(r1, y1, b), p(r1, y1, a)), ((cx, y0, cz), p(r0, y0, a), p(r0, y0, b))]
    return t

def tube(r, x0, x1, y, z, a0, a1, seg=16, squash=1.0):
    """Medio tubo acostado a lo largo de x (la tortilla doblada en U), del ángulo a0 al a1."""
    t = []
    for i in range(seg):
        a, b = a0 + (a1 - a0) * i / seg, a0 + (a1 - a0) * (i + 1) / seg
        p = lambda x, ang: (x, y + r * math.sin(ang) * squash, z + r * math.cos(ang))
        t += [(p(x0, a), p(x1, a), p(x1, b)), (p(x0, a), p(x1, b), p(x0, b))]
    return t

def box(cx, cy, cz, s):
    v = [(cx + dx * s, cy + dy * s, cz + dz * s) for dx in (-1, 1) for dy in (-1, 1) for dz in (-1, 1)]
    f = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
    return [t for a, b, c, d in f for t in ((v[a], v[b], v[c]), (v[a], v[c], v[d]))]

plate = (frustum(1.0, 1.25, 0.0, 0.08, 48), (0.95, 0.95, 0.93))
# Tres tacos al pastor: tortilla en U, carne, piña y cilantro.
shell, meat, pineapple, cilantro = [], [], [], []
for k, z in enumerate((-0.55, 0.0, 0.55)):
    shell += tube(0.24, -0.6, 0.6, 0.34, z, math.pi * 0.05, math.pi * 0.95, squash=-1)
    meat += tube(0.17, -0.55, 0.55, 0.30, z, math.pi * 1.05, math.pi * 1.95, squash=-0.6)
    for j, x in enumerate((-0.4, -0.1, 0.2, 0.45)):
        (pineapple if j % 2 else cilantro).append(box(x, 0.36, z + (0.05 if j % 2 else -0.05), 0.045))
tacos = [plate, (shell, (0.93, 0.80, 0.45)), (meat, (0.72, 0.22, 0.10)),
         ([t for b in pineapple for t in b], (0.98, 0.84, 0.20)), ([t for b in cilantro for t in b], (0.25, 0.60, 0.20))]
glb(f"{out}/tacos.glb", tacos)
# Flan napolitano: flan amarillo con caramelo arriba.
glb(f"{out}/flan.glb", [plate, (frustum(0.62, 0.5, 0.08, 0.5, 48), (0.97, 0.80, 0.35)),
                        (frustum(0.5, 0.48, 0.5, 0.56, 48), (0.55, 0.25, 0.05))])
PY
sqlite3 "$DB" "INSERT OR REPLACE INTO product_models (product_id, glb) SELECT id, readfile('$MODEL_DIR/tacos.glb') FROM products WHERE barcode = '8000000000011';
               INSERT OR REPLACE INTO product_models (product_id, glb) SELECT id, readfile('$MODEL_DIR/flan.glb') FROM products WHERE barcode = '8000000000165';"
rm -rf "$MODEL_DIR"

# Historial de 14 días y el estado de hoy. Siempre el mismo (semilla fija).
python3 - "$DB" "$TICKET" <<'PY'
import json, random, sqlite3, sys
from datetime import datetime, timedelta
db = sqlite3.connect(sys.argv[1])
rnd = random.Random(11)
ts = lambda d: d.isoformat(timespec="seconds")  # como Qt::ISODate, hora local
now = datetime.now()
today = now.replace(hour=0, minute=0, second=0, microsecond=0)
users = {u: (i, n) for i, u, n in db.execute("SELECT id, username, full_name FROM users")}
tables = db.execute("SELECT id, name, seats FROM dining_tables ORDER BY name").fetchall()
menu = db.execute("SELECT id, barcode, title, price, category FROM products").fetchall()
by_cat = {}
for p in menu: by_cat.setdefault(p[4], []).append(p)
notes = ["", "", "", "", "sin cebolla", "sin picante", "bien dorado", "salsa aparte", "sin hielo"]
comments = ["", "", "Muy amable y rápido", "Excelente servicio", "Tardó un poco en traer la cuenta", "Nos recomendó muy bien",
            "Atento todo el tiempo", "Olvidó las bebidas", "¡Volveremos!", "Muy buena atención con los niños"]
# Lupita es la más rápida y mejor calificada; Raúl atiende mucho pero con prisas; Sofía entró hace una semana; Memo se fue.
skill = {"lupita": (4.7, 1.0), "raul": (4.0, 1.2), "sofia": (4.4, 0.6), "memo": (3.6, 0.8)}
cashier = users["carmen"]
n_sales = n_visits = n_ratings = 0

def order(guests):
    """Lo que pide una mesa: platos fuertes o antojitos por persona, bebidas, y a veces entrada y postre."""
    items = []
    for _ in range(guests):
        items.append(rnd.choice(by_cat["Platos"] + by_cat["Tacos"] + by_cat["Antojitos"]))
        items.append(rnd.choice(by_cat["Bebidas"]))
    if guests > 2 and rnd.random() < 0.5: items.append(rnd.choice(by_cat["Entradas"]))
    if rnd.random() < 0.4: items += rnd.sample(by_cat["Postres"], 1)
    lines = {}
    for p in items:  # mismo platillo sin nota: una línea con cantidad
        note = rnd.choice(notes) if p[4] != "Bebidas" else ""
        lines[(p, note)] = lines.get((p, note), 0) + 1
    return [(p, q, note) for (p, note), q in lines.items()]

def visit(table, waiter, guests, opened, merged_into=None):
    uid, name = users[waiter]
    cur = db.execute("INSERT INTO table_sessions (table_id,waiter_id,waiter_name,guests,status,opened_at,merged_into)"
                     " VALUES (?,?,?,?,'ocupada',?,?)", (table[0], uid, name, guests, ts(opened), merged_into))
    return cur.lastrowid

def add_items(session, lines, when):
    ids = []
    for p, q, note in lines:
        cur = db.execute("INSERT INTO table_items (session_id,product_id,title,quantity,unit_price,note,created_at)"
                         " VALUES (?,?,?,?,?,?,?)", (session, p[0], p[2], q, p[3], note, ts(when)))
        ids.append((cur.lastrowid, p, q))
    return ids

def charge(items, when):
    """Una venta del recepcionista por esas líneas de la cuenta, como Cobrar en Ventas."""
    global n_sales
    n_sales += 1
    total = round(sum(q * p[3] for _, p, q in items), 2)
    r = rnd.random()
    method = "tarjeta" if r < 0.45 else "transferencia" if r < 0.55 else "mixto" if r < 0.6 else "efectivo"
    card = total if method == "tarjeta" else round(total / 2, 2) if method == "mixto" else 0.0
    transfer = total if method == "transferencia" else 0.0
    sale = db.execute("INSERT INTO sales (timestamp,user_id,seller_name,store_description,total_discount,total,uuid,"
                      "customer_name,payment_method,card_amount,transfer_amount) VALUES (?,?,?,?,0,?,?,NULL,?,?,?)",
                      (ts(when), cashier[0], cashier[1], sys.argv[2], total, f"resto-{n_sales}", method, card, transfer)).lastrowid
    for item_id, p, q in items:
        db.execute("INSERT INTO sale_items (sale_id,product_id,title,quantity,unit_price,discount) VALUES (?,?,?,?,?,0)",
                   (sale, p[0], p[2], q, p[3]))
        db.execute("UPDATE table_items SET paid_sale_id = ? WHERE id = ?", (sale, item_id))
    return sale

# Historial: de 13 días atrás a ayer, servicio de 13 a 22 h. La terraza y las mesas de 4 son las más pedidas (mapa de calor).
popularity = {"Mesa 01": 3, "Mesa 02": 2, "Mesa 03": 5, "Mesa 04": 6, "Mesa 05": 4, "Mesa 06": 2, "Mesa 07": 3,
              "Mesa 08": 1, "Barra": 4, "Terraza": 5}
for back in range(13, 0, -1):
    day = today - timedelta(days=back)
    waiters = [w for w in ("lupita", "raul", "memo") if w != "memo" or back > 9] + (["sofia"] if back <= 7 else [])
    weights = [skill[w][1] for w in waiters]
    for _ in range(rnd.randint(14, 22)):
        table = rnd.choices(tables, [popularity[t[1]] for t in tables])[0]
        waiter = rnd.choices(waiters, weights)[0]
        guests = rnd.randint(1, table[2])
        opened = day + timedelta(hours=rnd.uniform(13, 21))
        n_visits += 1
        session = visit(table, waiter, guests, opened)
        if table[1] == "Terraza" and rnd.random() < 0.3:  # grupo grande: se le junta la Mesa 08
            joined = visit(next(t for t in tables if t[1] == "Mesa 08"), waiter, 0, opened, merged_into=session)
            db.execute("UPDATE table_sessions SET status='cerrada', closed_at=? WHERE id=?", (ts(opened + timedelta(hours=2)), joined))
        items = add_items(session, order(guests), opened + timedelta(minutes=8))
        closed = opened + timedelta(minutes=rnd.randint(45, 110))
        if guests >= 3 and rnd.random() < 0.25:  # cuenta separada: cada quien paga lo suyo
            half = len(items) // 2
            charge(items[:half], closed - timedelta(minutes=2))
            sale = charge(items[half:], closed)
        else:
            sale = charge(items, closed)
        db.execute("UPDATE table_sessions SET status='cerrada', closed_at=?, sale_id=? WHERE id=?", (ts(closed), sale, session))
        if rnd.random() < 0.45:  # no todos califican
            mean, _ = skill[waiter]
            stars = max(1, min(5, round(rnd.gauss(mean, 0.7))))
            n_ratings += 1
            db.execute("INSERT INTO waiter_ratings (session_id,waiter_id,stars,comment,created_at) VALUES (?,?,?,?,?)",
                       (session, users[waiter][0], stars, rnd.choice(comments if stars >= 4 else ["", "Tardó un poco en traer la cuenta",
                        "Olvidó las bebidas", "Se equivocó en un platillo"]), ts(closed + timedelta(minutes=1))))

# Hoy: mesas en todos los estados, abiertas hace un rato.
named = {t[1]: t for t in tables}
def today_visit(name, waiter, guests, minutes_ago, status="ocupada"):
    opened = max(today + timedelta(hours=8), now - timedelta(minutes=minutes_ago))
    session = visit(named[name], waiter, guests, opened)
    add_items(session, order(guests), opened + timedelta(minutes=5))
    db.execute("UPDATE table_sessions SET status=? WHERE id=?", (status, session))
    return session, opened
today_visit("Mesa 03", "lupita", 3, 40)                      # rojo: comiendo
today_visit("Mesa 05", "raul", 4, 70, status="cuenta")       # verde: pidieron la cuenta
s, opened = today_visit("Mesa 04", "sofia", 2, 25)           # amarillo: el cliente pidió desde su teléfono
first = by_cat["Postres"][0][1]
db.execute("INSERT INTO table_requests (session_id,kind,payload,created_at) VALUES (?,?,?,?)",
           (s, "preorden", json.dumps([{"code": first, "qty": 2, "note": "con dos cucharas"}]), ts(opened + timedelta(minutes=20))))
db.execute("INSERT INTO table_requests (session_id,kind,payload,created_at) VALUES (?,?,?,?)",
           (s, "complementos", "más salsa verde y servilletas", ts(opened + timedelta(minutes=21))))
s, opened = today_visit("Terraza", "lupita", 7, 55)          # cadena: Mesa 07 y Mesa 08 juntadas a la Terraza
for extra in ("Mesa 07", "Mesa 08"):
    visit(named[extra], "lupita", 0, opened + timedelta(minutes=3), merged_into=s)
today_visit("Barra", "raul", 1, 15)
db.commit()
print(f"  historial: {n_visits} visitas, {n_sales} ventas, {n_ratings} calificaciones en 13 días")
print("  hoy: Mesa 03 ocupada, Mesa 05 pide la cuenta, Mesa 04 con solicitudes del cliente,")
print("       Terraza + Mesa 07 + Mesa 08 juntadas, Barra ocupada; las demás libres")
PY

echo "Listo: $STORE en $DB"
sqlite3 "$DB" "SELECT '  ' || username || ' (' || role || CASE WHEN active THEN '' ELSE ', desactivado' END || ')' FROM users;"
echo "  contraseña de todos (salvo admin): demo123"
sqlite3 "$DB" "SELECT '  carta: ' || COUNT(*) || ' platillos' FROM products;"
sqlite3 "$DB" "SELECT '  personajes del juego: ' || COUNT(*) FROM game_characters;"
sqlite3 "$DB" "SELECT '  modelos 3D: ' || group_concat(p.title, ', ') FROM product_models m JOIN products p ON p.id = m.product_id;"
echo "  wifi de clientes: $WIFI / $WIFI_PASS (imprime los QR en Mesas → Imprimir QR de mesas)"
