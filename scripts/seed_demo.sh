#!/usr/bin/env bash
# BORRA los datos de una base pos.db y la llena con una tienda de ejemplo: config, usuarios (uno desactivado), productos con
# categoría, imagen y campos personalizados (uno desactivado y uno agotado), clientes con descuento, y con python3 un historial
# de 14 días de ventas, devoluciones, entradas de inventario y cortes de caja, y pedidos (cotización, pendiente, cobrado, cancelado).
# Uso: scripts/seed_demo.sh [-y] [giro] [ruta/pos.db]   (en cualquier orden)
#   -y: no pregunta antes de borrar
#   giro: abarrotes | ropa | ferreteria | variados | farmacia | panaderia | papeleria; sin giro pregunta cuál (o abarrotes si no hay terminal)
#   base: por defecto ~/.local/share/OpenPOS/pos.db, la que usa la app
# Solo se conservan los usuarios admin (para poder entrar). Correrlo otra vez, o con otro giro, empieza de cero.
set -euo pipefail
GIROS=(abarrotes ropa ferreteria variados farmacia panaderia papeleria)
YES=0; GIRO=""; DB="${XDG_DATA_HOME:-$HOME/.local/share}/OpenPOS/pos.db"
for arg in "$@"; do
    case "$arg" in
    -y) YES=1 ;;
    */*|*.db) DB="$arg" ;;
    *) GIRO="${arg,,}" ;;  # "Ropa" = "ropa"
    esac
done
if [ -z "$GIRO" ]; then
    if [ -t 0 ]; then
        PS3="¿Qué giro? "
        select GIRO in "${GIROS[@]}"; do [ -n "$GIRO" ] && break; done
    else
        GIRO=abarrotes
    fi
fi
command -v sqlite3 >/dev/null || { echo "Falta sqlite3"; exit 1; }
[ -f "$DB" ] || { echo "No existe $DB (abre la app una vez para crearla)"; exit 1; }
sqlite3 "$DB" "SELECT image FROM products LIMIT 0; SELECT 1 FROM customers LIMIT 0; SELECT card_amount FROM sales LIMIT 0; SELECT card_total FROM cash_cuts LIMIT 0; SELECT register_id FROM sales LIMIT 0; SELECT 1 FROM orders LIMIT 0; SELECT address FROM store_config LIMIT 0" 2>/dev/null || { echo "$DB es de una versión vieja: abre la app nueva una vez para actualizarla"; exit 1; }

# Productos: código | nombre | descripción | categoría | precio | unidad (pz o kg) | existencias | controlar inventario | emoji | color
# Agotados de muestra: dos con existencias 0 y uno en negativo (se vendió hoy sin existencias, como permite la app).
# Con unidad kg el precio y las existencias van por kg, como se ven en la app (la BD guarda gramos).
TYPES="" # tipos de campos personalizados del giro: "nombre|tipo" (sin tipo = texto)
case "$GIRO" in
abarrotes)
    STORE="Abarrotes La Esquina"
    CONTACT="Av. Juárez 128, Col. Centro · Tel. 555 123 4567"
    TICKET="¡Gracias por su compra! Cambios y devoluciones con ticket en 7 días."
    PRODUCTS="
7501000000011 | Coca-Cola 600 ml         | Refresco de cola    | Bebidas            | 18.00 | pz | 48 | 1 | 🥤 | #ef5350
7501000000028 | Agua natural 1 L         | Agua purificada     | Bebidas            | 12.00 | pz | 60 | 1 | 💧 | #42a5f5
7501000000035 | Jugo de naranja 1 L      | Jugo 100% natural   | Bebidas            | 32.00 | pz | 20 | 1 | 🍊 | #ffa726
7501000000042 | Leche entera 1 L         | Leche pasteurizada  | Lácteos y huevo    | 27.50 | pz | -2 | 1 | 🥛 | #90caf9
7501000000059 | Huevo blanco 12 pzas     | Docena de huevo     | Lácteos y huevo    | 42.00 | pz |  0 | 1 | 🥚 | #ffcc80
7501000000066 | Pan de caja grande       | Pan blanco 680 g    | Despensa           | 49.00 | pz | 15 | 1 | 🍞 | #d7a86e
7501000000073 | Café soluble 200 g       | Café clásico        | Despensa           | 89.00 | pz |  0 | 1 | ☕ | #8d6e63
7501000000080 | Galletas de chocolate    | Paquete 6 pzas      | Botanas y dulces   | 24.00 | pz | 40 | 1 | 🍪 | #a1887f
7501000000097 | Papas fritas 45 g        | Sal de mar          | Botanas y dulces   | 19.00 | pz | 50 | 1 | 🥔 | #ffd54f
7501000000103 | Arroz 1 kg               | Grano largo         | Despensa           | 31.00 | pz | 30 | 1 | 🍚 | #b0bec5
7501000000110 | Frijol negro 1 kg        | Frijol seleccionado | Despensa           | 38.00 | pz | 30 | 1 | 🫘 | #6d4c41
7501000000127 | Aceite vegetal 1 L       | Aceite comestible   | Despensa           | 46.00 | pz | 18 | 1 | 🫒 | #9ccc65
7501000000134 | Jabón de tocador         | Barra 150 g         | Limpieza           | 16.00 | pz | 35 | 1 | 🧼 | #80deea
7501000000141 | Papel higiénico 4 rollos | Doble hoja          | Limpieza           | 36.00 | pz | 22 | 1 | 🧻 | #cfd8dc
7501000000158 | Detergente 1 kg          | Polvo multiusos     | Limpieza           | 41.00 | pz | 16 | 1 | 🧺 | #4dd0e1
2000000000015 | Jamón de pavo            | Rebanado            | Salchichonería     | 180   | kg |  5 | 1 | 🍖 | #f48fb1
2000000000022 | Queso manchego           | Rebanado            | Lácteos y huevo    | 240   | kg |  4 | 1 | 🧀 | #ffe082
2000000000039 | Tortilla de maíz         | Recién hecha        | Tortillería        |  24   | kg | 20 | 0 | 🫓 | #e6c07b
2000000000046 | Plátano                  | Tabasco             | Frutas y verduras  |  28   | kg | 15 | 0 | 🍌 | #fff176
2000000000053 | Jitomate                 | Saladet             | Frutas y verduras  |  32   | kg | 12 | 0 | 🍅 | #e57373"
    # Campos personalizados (JSON) y un producto dado de baja, para ver esas partes de la app con datos.
    CUSTOM='
7501000000011 | {"Proveedor":"Embotelladora del Valle","Caducidad":"{{+6 months}}"}
7501000000042 | {"Proveedor":"Lácteos San Juan","Caducidad":"{{+10 days}}"}
2000000000022 | {"Proveedor":"Quesería La Vaquita","Refrigerar":"Sí"}'
    TYPES='Caducidad|fecha Refrigerar|sino'
    INACTIVE=7501000000035
    # Pedidos: título | requerimientos del cliente | precio (0 = por acordar, sale como cotización)
    ORDER_CUSTOM='
Despensa para regalo|Caja con arroz, frijol, aceite, azúcar y café; envuelta, para recoger el viernes|0
Pedido semanal de la fonda|20 kg de tortilla y 5 cajas de refresco, entrega a domicilio el lunes 8 am|1150'
    ;;
ropa)
    STORE="Boutique Valeria"
    CONTACT="Calle Morelos 45, Local 3 · Tel. 555 234 5678"
    TICKET="Cambios en 15 días con ticket y etiqueta. Ropa interior y trajes de baño sin cambio."
    PRODUCTS="
7502000000014 | Playera básica algodón | Talla M, varios colores | Caballero          | 149 | pz | 40 | 1 | 👕 | #42a5f5
7502000000021 | Jeans corte recto      | Mezclilla, talla 30-36  | Caballero          | 459 | pz | 25 | 1 | 👖 | #3f51b5
7502000000038 | Vestido casual         | Estampado floral        | Dama               | 389 | pz | 15 | 1 | 👗 | #ec407a
7502000000045 | Chamarra de mezclilla  | Unisex                  | Unisex             | 699 | pz | 10 | 1 | 🧥 | #5c6bc0
7502000000052 | Calcetines 3 pares     | Algodón                 | Unisex             |  99 | pz | 60 | 1 | 🧦 | #ab47bc
7502000000069 | Gorra ajustable        | Bordada                 | Accesorios         | 179 | pz | -1 | 1 | 🧢 | #ef5350
7502000000076 | Tenis deportivos       | Talla 23-28             | Calzado            | 899 | pz |  0 | 1 | 👟 | #26a69a
7502000000083 | Short deportivo        | Secado rápido           | Unisex             | 199 | pz | 30 | 1 | 🩳 | #66bb6a
7502000000090 | Blusa manga corta      | Talla CH-G              | Dama               | 249 | pz | 28 | 1 | 👚 | #f48fb1
7502000000106 | Camisa de vestir       | Manga larga             | Caballero          | 329 | pz | 22 | 1 | 👔 | #90caf9
7502000000113 | Bufanda tejida         | Invierno                | Accesorios         | 159 | pz | 14 | 1 | 🧣 | #e57373
7502000000120 | Sandalias              | Playa                   | Calzado            | 129 | pz | 35 | 1 | 🩴 | #ffb74d
7502000000137 | Bolsa de mano          | Vinipiel                | Dama               | 549 | pz |  0 | 1 | 👜 | #8d6e63
7502000000144 | Traje de baño          | Una pieza               | Dama               | 379 | pz | 12 | 1 | 🩱 | #4dd0e1"
    CUSTOM='
7502000000014 | {"Talla":"M","Color":"Blanco","Material":"100% algodón"}
7502000000021 | {"Talla":"32","Color":"Azul índigo","Material":"Mezclilla"}
7502000000076 | {"Talla":"26","Color":"Negro"}'
    INACTIVE=7502000000113
    # Pedidos: título | requerimientos del cliente | precio (0 = por acordar, sale como cotización)
    ORDER_CUSTOM='
Uniforme bordado|Playera polo azul marino con el logo del taller bordado al frente, 6 tallas M y 4 G|0
Ajuste de vestido|Subir dobladillo 4 cm y entallar cintura; prueba el jueves|180'
    ;;
ferreteria)
    STORE="Ferretería El Tornillo"
    CONTACT="Carretera Nacional km 4 · Tel. 555 345 6789"
    TICKET="Garantía de herramientas según fabricante. Material a granel no tiene devolución."
    PRODUCTS="
7503000000017 | Martillo de uña 16 oz       | Mango de fibra    | Herramienta manual |  189 | pz |  -1 | 1 | 🔨 | #ff8a65
7503000000024 | Desarmador plano 1/4\"      | Punta imantada    | Herramienta manual |   65 | pz |  30 | 1 | 🪛 | #ffd54f
7503000000031 | Llave ajustable 10\"        | Cromada           | Herramienta manual |  159 | pz |  12 | 1 | 🔧 | #90a4ae
7503000000048 | Serrucho 20\"               | Corte fino        | Herramienta manual |  239 | pz |   8 | 1 | 🪚 | #a1887f
7503000000055 | Cinta métrica 5 m           | Con freno         | Herramienta manual |   89 | pz |  25 | 1 | 📏 | #ffca28
7503000000062 | Escalera de tijera 5 esc.   | Aluminio          | Construcción       | 1290 | pz |   4 | 1 | 🪜 | #bcaaa4
7503000000079 | Foco LED 9 W                | Luz blanca        | Eléctrico          |   45 | pz |   0 | 1 | 💡 | #fff176
7503000000086 | Extensión eléctrica 3 m     | 3 contactos       | Eléctrico          |  119 | pz |  20 | 1 | 🔌 | #b0bec5
7503000000093 | Caja de herramientas 19\"   | Plástico          | Herramienta manual |  349 | pz |   6 | 1 | 🧰 | #e53935
7503000000109 | Cubeta 19 L                 | Plástico reforzado| Construcción       |   79 | pz |  30 | 1 | 🪣 | #4fc3f7
7503000000116 | Block de concreto 15x20x40  | Pieza             | Construcción       |   18 | pz | 500 | 1 | 🧱 | #bf8a6b
7503000000123 | Candado 40 mm               | Latón, 3 llaves   | Seguridad          |  129 | pz |   0 | 1 | 🔒 | #ffb300
2001000000012 | Tornillo para madera        | A granel          | Tornillería        |  120 | kg |  10 | 1 | 🔩 | #9e9e9e
2001000000029 | Clavo 2\"                   | A granel          | Tornillería        |   60 | kg |  25 | 1 | 📌 | #78909c
2001000000036 | Cemento gris                | A granel          | Construcción       |    6 | kg | 200 | 1 | 🪨 | #a1a1a1"
    CUSTOM='
7503000000017 | {"Marca":"Herramientas del Norte","Garantía":"De por vida"}
7503000000079 | {"Marca":"Luminaria MX","Garantía":"1 año"}
2001000000036 | {"Presentación":"Bulto de 50 kg"}'
    INACTIVE=7503000000062
    # Pedidos: título | requerimientos del cliente | precio (0 = por acordar, sale como cotización)
    ORDER_CUSTOM='
Lámina cortada a medida|Galvanizada calibre 26, 8 piezas de 1.20 x 2.40 m, entregar en obra|0
Copias de llave|5 copias de llave de seguridad tipo puntos|250'
    ;;
variados)
    STORE="Bazar Todo Un Poco"
    CONTACT="Mercado Central, Pasillo 2 · Tel. 555 456 7890"
    TICKET="¡Gracias por su visita! Electrónicos con garantía de 30 días con ticket y empaque."
    PRODUCTS="
7504000000010 | Bocina Bluetooth          | Portátil, 10 W       | Electrónica        |  499 | pz |  8 | 1 | 🔊 | #5c6bc0
7504000000027 | Audífonos inalámbricos    | Con micrófono        | Electrónica        |  349 | pz |  0 | 1 | 🎧 | #26a69a
7504000000034 | Ventilador de mesa        | 3 velocidades        | Electrodomésticos  |  589 | pz |  6 | 1 | 🌀 | #4fc3f7
7504000000041 | Radio AM/FM               | De pilas             | Electrónica        |  259 | pz | 10 | 1 | 📻 | #8d6e63
7504000000058 | Pilas AA 4 pzas           | Alcalinas            | Electrónica        |   89 | pz | 40 | 1 | 🔋 | #66bb6a
7504000000065 | Peluche osito             | 30 cm                | Juguetes           |  199 | pz |  0 | 1 | 🧸 | #a1887f
7504000000072 | Carrito a control remoto  | Escala 1:24          | Juguetes           |  399 | pz |  5 | 1 | 🚗 | #ef5350
7504000000089 | Pelota de fútbol          | Número 5             | Juguetes           |  179 | pz | -1 | 1 | ⚽ | #b0bec5
7504000000096 | Yoyo                      | Colores surtidos     | Juguetes           |   35 | pz | 30 | 1 | 🪀 | #ffca28
7504000000102 | Papalote                  | Con cordel           | Juguetes           |   69 | pz | 12 | 1 | 🪁 | #ec407a
7504000000119 | Escoba de plástico        | Cerdas abiertas      | Limpieza           |   75 | pz | 20 | 1 | 🧹 | #ffb74d
7504000000126 | Cubeta 12 L               | Con asa              | Limpieza           |   59 | pz | 15 | 1 | 🪣 | #42a5f5
7504000000133 | Esponjas 3 pzas           | Doble uso            | Limpieza           |   29 | pz | 45 | 1 | 🧽 | #fff176
2002000000015 | Dulces surtidos           | A granel             | Dulcería           |  120 | kg |  8 | 1 | 🍬 | #f06292
2002000000022 | Cacahuates japoneses      | A granel             | Dulcería           |  140 | kg |  6 | 1 | 🥜 | #ffb74d"
    CUSTOM='
7504000000010 | {"Marca":"SonoMax","Garantía":"30 días","Conexión":"Bluetooth 5.0"}
7504000000034 | {"Marca":"AireFresco","Garantía":"6 meses","Voltaje":"127 V"}
7504000000072 | {"Edad":"6+ años","Pilas":"4 AA (no incluidas)"}'
    INACTIVE=7504000000102
    # Pedidos: título | requerimientos del cliente | precio (0 = por acordar, sale como cotización)
    ORDER_CUSTOM='
Canasta de dulces|Dulces surtidos, peluche y globo de cumpleaños con el nombre Sofía|0
Bocina con grabado|Bocina Bluetooth con grabado láser “Feliz aniversario”|620'
    ;;
farmacia)
    STORE="Farmacia San Rafael"
    CONTACT="Av. Hidalgo 310, Col. Del Carmen · Tel. 555 567 8901"
    TICKET="Medicamentos sin cambio ni devolución. Consulte a su médico."
    PRODUCTS="
7505000000013 | Paracetamol 500 mg        | Caja 20 tabletas     | Medicamentos       |   45 | pz | 60 | 1 | 💊 | #ef5350
7505000000020 | Ibuprofeno 400 mg         | Caja 10 tabletas     | Medicamentos       |   59 | pz | 40 | 1 | 💊 | #ffa726
7505000000037 | Amoxicilina 500 mg        | Caja 12 cápsulas     | Antibióticos       |  135 | pz | 15 | 1 | 💊 | #7e57c2
7505000000044 | Loratadina 10 mg          | Caja 10 tabletas     | Medicamentos       |   68 | pz |  0 | 1 | 💊 | #66bb6a
7505000000051 | Jarabe para la tos        | 120 ml               | Medicamentos       |   98 | pz | -1 | 1 | 🧪 | #8d6e63
7505000000068 | Suero oral                | 625 ml, sabor coco   | Medicamentos       |   32 | pz | 36 | 1 | 🥤 | #4dd0e1
7505000000075 | Vitamina C 1 g            | 10 tabletas efervescentes | Vitaminas     |   79 | pz | 25 | 1 | 🍊 | #ffb74d
7505000000082 | Curitas 20 pzas           | Tela flexible        | Curación           |   38 | pz | 50 | 1 | 🩹 | #f48fb1
7505000000099 | Alcohol 250 ml            | Etílico 70%          | Curación           |   29 | pz | 30 | 1 | 🧴 | #90caf9
7505000000105 | Termómetro digital        | Punta flexible       | Equipo médico      |  149 | pz |  8 | 1 | 🌡️ | #b0bec5
7505000000112 | Cubrebocas 10 pzas        | Tricapa              | Curación           |   35 | pz | 80 | 1 | 😷 | #80cbc4
7505000000129 | Jeringa 5 ml              | Desechable           | Equipo médico      |    8 | pz |  0 | 1 | 💉 | #cfd8dc
7505000000136 | Pañales etapa 3 40 pzas   | Para bebé            | Bebés              |  289 | pz | 12 | 1 | 👶 | #fff176
7505000000143 | Biberón 250 ml            | Libre de BPA         | Bebés              |  119 | pz | 10 | 1 | 🍼 | #ce93d8
7505000000150 | Pasta dental 100 ml       | Con flúor            | Cuidado personal   |   42 | pz | 35 | 1 | 🪥 | #4fc3f7"
    CUSTOM='
7505000000013 | {"Sustancia activa":"Paracetamol","Laboratorio":"Genéricos del Centro","Receta":"No"}
7505000000037 | {"Sustancia activa":"Amoxicilina","Laboratorio":"Farma Norte","Receta":"Sí, retener"}
7505000000051 | {"Sustancia activa":"Dextrometorfano","Caducidad":"{{+8 months}}"}'
    TYPES='Caducidad|fecha'
    INACTIVE=7505000000068
    # Pedidos: título | requerimientos del cliente | precio (0 = por acordar, sale como cotización)
    ORDER_CUSTOM='
Fórmula magistral|Crema preparada según receta del Dr. Ruiz, 60 g; receta retenida|0
Medicamento bajo pedido|Insulina glargina 100 UI/ml, 2 plumas; recoger con receta|1340'
    ;;
panaderia)
    STORE="Panadería La Espiga"
    CONTACT="Calle Allende 77, Col. San Miguel · Tel. 555 678 9012"
    TICKET="Pan hecho cada mañana. Pasteles por encargo con 2 días de anticipación."
    PRODUCTS="
7506000000016 | Bolillo                   | Recién horneado      | Pan salado         |    3 | pz | 120 | 1 | 🥖 | #d7a86e
7506000000023 | Concha de vainilla        | Pieza                | Pan dulce          |   12 | pz |  40 | 1 | 🍞 | #ffe0b2
7506000000030 | Cuernito                  | Mantequilla          | Pan dulce          |   14 | pz |  30 | 1 | 🥐 | #ffcc80
7506000000047 | Dona glaseada             | Chocolate o azúcar   | Pan dulce          |   15 | pz |   0 | 1 | 🍩 | #f48fb1
7506000000054 | Panqué de nuez            | 500 g                | Repostería         |   85 | pz |  10 | 1 | 🍰 | #a1887f
7506000000061 | Pastel tres leches        | Mediano, 10 rebanadas| Pasteles           |  380 | pz |   3 | 1 | 🎂 | #fff59d
7506000000078 | Cupcake                   | Betún de fresa       | Repostería         |   25 | pz |  -2 | 1 | 🧁 | #f8bbd0
7506000000085 | Pay de queso              | Individual           | Repostería         |   45 | pz |  12 | 1 | 🥧 | #ffe082
7506000000092 | Pan de caja integral      | 680 g                | Pan salado         |   55 | pz |  15 | 1 | 🍞 | #bcaaa4
7506000000108 | Pretzel                   | Con sal              | Pan salado         |   18 | pz |  20 | 1 | 🥨 | #8d6e63
7506000000115 | Café americano            | Vaso 12 oz           | Bebidas            |   30 | pz |   0 | 0 | ☕ | #6d4c41
7506000000122 | Leche con chocolate       | 250 ml               | Bebidas            |   22 | pz |  24 | 1 | 🥛 | #90caf9
2003000000018 | Galletas de mantequilla   | A granel             | Galletas           |  160 | kg |   5 | 1 | 🍪 | #ffb74d
2003000000025 | Polvorones                | A granel             | Galletas           |  150 | kg |   0 | 1 | 🍪 | #f06292"
    CUSTOM='
7506000000061 | {"Sabor":"Tres leches","Porciones":"10","Refrigerar":"Sí"}
7506000000054 | {"Contiene":"Nuez, huevo, gluten","Caducidad":"{{+5 days}}"}'
    TYPES='Caducidad|fecha Porciones|numero Refrigerar|sino'
    INACTIVE=7506000000108
    # Pedidos: título | requerimientos del cliente | precio (0 = por acordar, sale como cotización)
    ORDER_CUSTOM='
Pastel de boda|Tres pisos, chocolate con fresa, flores de betún y la leyenda “Ana & Luis”|0
Pastel de cumpleaños|Tres leches grande, 20 porciones, “Feliz cumpleaños Mateo” en azul|520'
    ;;
papeleria)
    STORE="Papelería El Lápiz"
    CONTACT="Av. Universidad 512, frente a la secundaria · Tel. 555 789 0123"
    TICKET="Útiles con cambio en 7 días con ticket. Copias e impresiones sin devolución."
    PRODUCTS="
7507000000019 | Cuaderno profesional      | 100 hojas raya       | Cuadernos          |   59 | pz |  50 | 1 | 📓 | #42a5f5
7507000000026 | Libreta francesa          | 100 hojas cuadro     | Cuadernos          |   42 | pz |  35 | 1 | 📒 | #ffca28
7507000000033 | Lápiz del 2               | Con goma             | Escritura          |    7 | pz | 200 | 1 | ✏️ | #ffd54f
7507000000040 | Pluma azul                | Punto mediano        | Escritura          |    9 | pz |  -3 | 1 | 🖊️ | #1e88e5
7507000000057 | Crayones 12 colores       | Jumbo                | Arte               |   45 | pz |  20 | 1 | 🖍️ | #ef5350
7507000000064 | Acuarelas 12 colores      | Con pincel           | Arte               |   79 | pz |   0 | 1 | 🎨 | #ffb74d
7507000000071 | Regla 30 cm               | Plástico             | Geometría          |   15 | pz |  40 | 1 | 📏 | #b0bec5
7507000000088 | Juego de geometría        | 4 piezas             | Geometría          |   49 | pz |  18 | 1 | 📐 | #80cbc4
7507000000095 | Tijeras escolares         | Punta roma           | Escolar            |   28 | pz |  25 | 1 | ✂️ | #e57373
7507000000101 | Clips 100 pzas            | Metálicos            | Oficina            |   25 | pz |  30 | 1 | 📎 | #90a4ae
7507000000118 | Carpeta tamaño carta      | Con broche           | Oficina            |   22 | pz |  60 | 1 | 📁 | #fff176
7507000000125 | Calculadora básica        | 8 dígitos            | Oficina            |  129 | pz |   0 | 1 | 🧮 | #8d6e63
7507000000132 | Copia blanco y negro      | Tamaño carta         | Servicios          |    2 | pz |   0 | 0 | 📄 | #eceff1
7507000000149 | Impresión a color         | Tamaño carta         | Servicios          |    8 | pz |   0 | 0 | 🖨️ | #ce93d8"
    CUSTOM='
7507000000019 | {"Marca":"Escribe","Hojas":"100","Tipo":"Raya"}
7507000000125 | {"Marca":"CalcuMax","Garantía":"6 meses"}'
    TYPES='Hojas|numero'
    INACTIVE=7507000000088
    # Pedidos: título | requerimientos del cliente | precio (0 = por acordar, sale como cotización)
    ORDER_CUSTOM='
Engargolado de tesis|80 hojas a color, pasta dura negra y letras doradas en la portada|0
Impresión de invitaciones|50 invitaciones en cartulina opalina con el diseño enviado por correo|450'
    ;;
*)
    echo "Giro desconocido: $GIRO (usa abarrotes, ropa, ferreteria, variados, farmacia, panaderia o papeleria)"; exit 1 ;;
esac

if [ "$YES" = 0 ]; then
    read -r -p "Se borrarán ventas, productos, clientes, cortes y usuarios (menos admin) de $DB. ¿Continuar? [s/N] " ok
    [[ "$ok" =~ ^[sS]$ ]] || { echo "Cancelado."; exit 1; }
fi

PRODUCTS=$(printf '%s\n' "$PRODUCTS" | sed '/^$/d')
sqlq() { printf "'%s'" "${1//\'/\'\'}"; }  # texto -> literal SQL

NOW=$(date -Iseconds)
user() { # usuario contraseña "Nombre completo" rol
    local salt hash
    salt=$(cat /proc/sys/kernel/random/uuid)
    hash=$(printf '%s' "$2$salt" | sha256sum | cut -d' ' -f1)  # igual que PasswordUtil::hashPassword
    echo "INSERT OR IGNORE INTO users (username,password_hash,salt,full_name,role,active,created_at)
          VALUES ('$1','$hash','$salt','$3','$4',1,'$NOW');"
}

# Filas SQL desde la tabla: con kg, precio por gramo y existencias en gramos (así los guarda la app).
VALUES=$(printf '%s\n' "$PRODUCTS" | awk -F'|' -v q="'" '
    function t(x) { gsub(/^ +| +$/, "", x); return x }
    function s(x) { x = t(x); gsub(q, q q, x); return q x q }
    { kg = (t($6) == "kg")
      printf "%s(%s,%s,%s,%s,%s,%d,%s,%s)", (NR > 1 ? ",\n" : ""), s($1), s($2), s($3), s($4),
             (kg ? t($5) / 1000 : t($5)), kg, (kg ? t($7) * 1000 : t($7)), t($8) }')

sqlite3 "$DB" <<SQL
BEGIN;
-- Empieza de cero: hijos antes que padres. Los admin se quedan para poder entrar.
DELETE FROM order_items; DELETE FROM orders; DELETE FROM vouchers; DELETE FROM promotions; DELETE FROM product_components;
DELETE FROM authorization_log; DELETE FROM deletion_log;
DELETE FROM sale_items; DELETE FROM returns; DELETE FROM stock_entries; DELETE FROM cash_cuts; DELETE FROM cash_movements;
DELETE FROM sales; DELETE FROM customers; DELETE FROM products;
DELETE FROM users WHERE role <> 'admin';
DELETE FROM custom_fields; -- tipos de campos personalizados: los de otro giro no deben aparecer
DELETE FROM sqlite_sequence WHERE name IN ('order_items','orders','vouchers','promotions','product_components','authorization_log','deletion_log',
    'sale_items','returns','stock_entries','cash_cuts','cash_movements','sales','customers','products');

UPDATE store_config SET
    store_name = $(sqlq "$STORE"),
    tax_id = '',
    address = $(sqlq "${CONTACT% · *}"),
    contact_info = $(sqlq "${CONTACT##* · }"),
    ticket_description = $(sqlq "$TICKET")
WHERE id = 1;

$(user gerente  demo123 'María López'     gerente)
$(user carlos   demo123 'Carlos Ramírez'  vendedor)
$(user ana      demo123 'Ana Torres'      vendedor)
$(user pedro    demo123 'Pedro Sánchez'   vendedor)
UPDATE users SET active = 0 WHERE username = 'pedro'; -- ya no trabaja aquí: se ve como desactivado

INSERT OR IGNORE INTO products (barcode,title,description,category,price,sold_by_weight,stock,track_stock) VALUES
$VALUES;
$(for t in $TYPES; do echo "INSERT INTO custom_fields (name, type) VALUES ($(sqlq "${t%|*}"), '${t#*|}');"; done)
$(printf '%s\n' "$CUSTOM" | sed '/^$/d' | while IFS='|' read -r code json; do
    # {{+6 months}} -> fecha relativa a hoy en aaaa-mm-dd, el formato del tipo "fecha": el demo no caduca
    while [[ "$json" =~ \{\{([^}]*)\}\} ]]; do json=${json/"${BASH_REMATCH[0]}"/$(date -d "${BASH_REMATCH[1]}" +%F)}; done
    echo "UPDATE products SET custom_fields = $(sqlq "${json# }") WHERE barcode = '${code// /}' AND COALESCE(custom_fields,'') IN ('','{}');"
done)
UPDATE products SET active = 0 WHERE barcode = '$INACTIVE';

-- Clientes: con y sin correo/RFC, y distintos descuentos.
INSERT INTO customers (name, phone, email, rfc, discount)
SELECT * FROM (VALUES
    ('Lucía Hernández',      '555 987 6543', 'lucia.hdz@correo.com', 'HELL850312AB1', 10),
    ('Taller Mecánico Ruiz', '555 111 2233', 'contacto@tallerruiz.mx', 'TMR150820KJ4', 5),
    ('Jorge Castillo',       '(555) 222-3344', '', '', 0),
    ('Doña Rosa (fonda)',    '555 444 5566', '', '', 7.5),
    ('Escuela Primaria Benito Juárez', '555 666 7788', 'direccion@primariabj.edu.mx', 'EPB900101AA0', 12))
WHERE NOT EXISTS (SELECT 1 FROM customers);
COMMIT;
SQL

# Imágenes: un emoji sobre fondo de color, guardadas dentro de la base (columna image).
EMOJI_FONT=$(fc-match -f '%{file}' 'Noto Color Emoji' 2>/dev/null || true)
if python3 -c 'import PIL' 2>/dev/null && [[ "$EMOJI_FONT" == *ColorEmoji* ]]; then
    IMG_DIR=$(mktemp -d)
    trap 'rm -rf "$IMG_DIR"' EXIT
    python3 - "$IMG_DIR" "$EMOJI_FONT" "$PRODUCTS" <<'PY'
import sys
from PIL import Image, ImageDraw, ImageFont
out, font_path, products = sys.argv[1], sys.argv[2], sys.argv[3]
font = ImageFont.truetype(font_path, 109)  # Noto Color Emoji solo trae tamaño 109
for line in products.splitlines():
    cols = [c.strip() for c in line.split("|")]
    code, emoji, color = cols[0], cols[8], cols[9]
    img = Image.new("RGBA", (256, 256), (0, 0, 0, 0))
    ImageDraw.Draw(img).rounded_rectangle((0, 0, 255, 255), 32, fill=color)
    glyph = Image.new("RGBA", (160, 160), (0, 0, 0, 0))
    ImageDraw.Draw(glyph).text((80, 80), emoji, font=font, embedded_color=True, anchor="mm")
    glyph = glyph.resize((176, 176), Image.LANCZOS)
    img.alpha_composite(glyph, (40, 40))
    img.save(f"{out}/{code}.png")
PY
    # readfile() es de la consola sqlite3; no pisa imágenes ya elegidas en la app.
    sqlite3 "$DB" "UPDATE products SET image = readfile('$IMG_DIR/' || barcode || '.png')
                   WHERE barcode IN ($(ls "$IMG_DIR" | sed -n "s/^\([0-9]*\)\.png$/'\1'/p" | paste -sd,))
                     AND (image IS NULL OR length(image) = 0);"
else
    echo "Sin imágenes: hace falta python3 con Pillow y la fuente Noto Color Emoji."
fi

# Historial de 14 días: ventas (efectivo, tarjeta, transferencia o mixto, con cliente y descuento, y a granel), devoluciones,
# entradas de inventario y cortes de caja; hoy queda sin corte para ver el corte pendiente. Y pedidos en todos los estados.
if command -v python3 >/dev/null; then
    python3 - "$DB" "$TICKET" "$ORDER_CUSTOM" <<'PY'
import configparser, os, random, sqlite3, sys
from datetime import datetime, timedelta
db = sqlite3.connect(sys.argv[1])
rnd = random.Random(7)  # siempre el mismo historial
users = {u: (i, n) for i, u, n in db.execute(
    "SELECT id, username, full_name FROM users WHERE username IN ('gerente','carlos','ana','pedro')")}
products = db.execute("SELECT id, title, price, sold_by_weight FROM products WHERE active").fetchall()
customers = db.execute("SELECT name, discount FROM customers").fetchall()
ts = lambda d: d.isoformat(timespec="seconds")  # como Qt::ISODate, hora local
today = datetime.now().replace(hour=0, minute=0, second=0, microsecond=0)
reasons = ["Producto dañado", "El cliente se equivocó de producto", "Caducado", "No le quedó", "Cobro duplicado"]
sold, n = [], 0
for back in range(13, -1, -1):
    day = today - timedelta(days=back)
    # Pedro trabajó solo la primera semana; hoy es antes del cierre.
    staff = ["carlos", "ana", "gerente"] + (["pedro"] if back > 7 else [])
    for user in staff:
        uid, name = users[user]
        total_user = card_user = transfer_user = 0.0
        for h in sorted(rnd.uniform(9, 20) for _ in range(rnd.randint(3, 7))):
            when = day + timedelta(hours=h)
            if when > datetime.now(): continue  # hoy: solo lo que ya pasó
            items = []
            # 1 de cada 4 ventas es a un cliente registrado (con su descuento); ~30% con tarjeta, ~10% transferencia y ~8% mixtas.
            customer = rnd.choice(customers) if customers and rnd.random() < 0.25 else None
            r = rnd.random()
            method = "tarjeta" if r < 0.3 else "transferencia" if r < 0.4 else "mixto" if r < 0.48 else "efectivo"
            for pid, title, price, by_weight in rnd.sample(products, rnd.randint(1, 4)):
                qty = rnd.randrange(250, 1550, 50) if by_weight else rnd.randint(1, 3)
                pct = customer[1] if customer else (10 if rnd.random() < 0.08 else 0)
                disc = round(qty * price * pct / 100, 2)
                items.append((pid, title, qty, price, disc))
            total = round(sum(q * p - d for _, _, q, p, d in items), 2)
            card = total if method == "tarjeta" else round(total * rnd.choice([0.3, 0.5, 0.7]), 2) if method == "mixto" else 0.0
            # mixto: tarjeta y el resto en efectivo, o una parte por transferencia (como en la ventana de pago)
            transfer = total if method == "transferencia" else round((total - card) / 2, 2) if method == "mixto" and rnd.random() < 0.4 else 0.0
            if method == "mixto" and not 0 < card < total: method, card, transfer = "efectivo", 0.0, 0.0
            n += 1
            cur = db.execute("INSERT INTO sales (timestamp,user_id,seller_name,store_description,total_discount,total,uuid,"
                             "customer_name,payment_method,card_amount,transfer_amount) VALUES (?,?,?,?,?,?,?,?,?,?,?)", (ts(when), uid, name,
                             sys.argv[2], round(sum(i[4] for i in items), 2), total, f"demo-{n}", customer[0] if customer else None, method, card,
                             transfer))
            for it in items:
                db.execute("INSERT INTO sale_items (sale_id,product_id,title,quantity,unit_price,discount)"
                           " VALUES (?,?,?,?,?,?)", (cur.lastrowid, *it))
                sold.append((cur.lastrowid, when, *it))
            total_user += total - card - transfer  # en caja; tarjeta y transferencia van aparte en el corte
            card_user += card
            transfer_user += transfer
        if back:  # corte al cierre; a veces falta o sobra algo de efectivo
            diff = rnd.choice([0, 0, 0, 0, -10, -20.5, 5, 15])
            db.execute("INSERT INTO cash_cuts (user_id,seller_name,timestamp,system_total,counted_total,difference,notes,card_total,"
                       "transfer_total) VALUES (?,?,?,?,?,?,?,?,?)", (uid, name, ts(day + timedelta(hours=21)), round(total_user, 2),
                       round(total_user + diff, 2), diff,
                       "" if diff == 0 else ("Faltó cambio en caja" if diff < 0 else "Sobró: propina sin registrar"), round(card_user, 2),
                       round(transfer_user, 2)))
for sale_id, when, pid, title, qty, price, disc in rnd.sample(sold, 10):
    uid, name = users[rnd.choice(["gerente", "carlos", "ana"])]
    back = when + timedelta(hours=rnd.uniform(1, 30))
    if back > datetime.now(): back = datetime.now() - timedelta(minutes=5)
    db.execute("INSERT INTO returns (sale_id,product_id,product_title,quantity,reason,user_id,seller_name,timestamp,admin_notified)"
               " VALUES (?,?,?,?,?,?,?,?,?)", (sale_id, pid, title, qty if qty < 100 else qty // 2, rnd.choice(reasons),
               uid, name, ts(back), back < today))
uid, name = users["gerente"]
for pid, title, price, by_weight in rnd.sample(products, 8):  # solo el registro: las existencias ya son las actuales
    db.execute("INSERT INTO stock_entries (product_id,product_title,quantity,user_id,user_name,timestamp) VALUES (?,?,?,?,?,?)",
               (pid, title, rnd.randrange(2000, 10001, 500) if by_weight else rnd.randint(6, 48), uid, name,
                ts(today - timedelta(days=rnd.randint(1, 12), hours=-8.5))))
# Los que quedaron en negativo: una venta de hoy se llevó las piezas que ya no había.
uid, name = users["carlos"]
short = db.execute("SELECT id, title, price, -stock FROM products WHERE active AND track_stock AND stock < 0").fetchall()
for k, (pid, title, price, qty) in enumerate(short):
    when = max(today + timedelta(hours=9), datetime.now() - timedelta(minutes=40 - 10 * k))
    n += 1
    cur = db.execute("INSERT INTO sales (timestamp,user_id,seller_name,store_description,total_discount,total,uuid,"
                     "customer_name,payment_method,card_amount) VALUES (?,?,?,?,0,?,?,NULL,'efectivo',0)",
                     (ts(when), uid, name, sys.argv[2], round(qty * price, 2), f"demo-{n}"))
    db.execute("INSERT INTO sale_items (sale_id,product_id,title,quantity,unit_price,discount) VALUES (?,?,?,?,?,0)",
               (cur.lastrowid, pid, title, qty, price))
# Pedidos (pestaña Pedidos): una cotización con precio por acordar, un pedido listo para cobrar, uno cobrado hoy y uno cancelado.
custom = [l.split("|") for l in sys.argv[3].strip().splitlines()]  # título, requerimientos, precio
clients = db.execute("SELECT id, name, phone, discount FROM customers ORDER BY id").fetchall()
def order(days_ago, user, client, lines, status="pendiente"):
    """lines: (product_id o None, título, requerimientos, cantidad, precio). El descuento del cliente solo va al catálogo."""
    uid, name = users[user]
    cid, cname, phone, pct = client
    when = today - timedelta(days=days_ago, hours=-rnd.uniform(10, 18))
    oid = db.execute("INSERT INTO orders (created_at,user_id,seller_name,customer_id,customer_name,customer_phone,status)"
                     " VALUES (?,?,?,?,?,?,?)", (ts(when), uid, name, cid, cname, phone, status)).lastrowid
    rows = [(pid, title, det, q, p, round(q * p * pct / 100, 2) if pid else 0.0) for pid, title, det, q, p in lines]
    for r in rows:
        db.execute("INSERT INTO order_items (order_id,product_id,title,details,quantity,unit_price,discount) VALUES (?,?,?,?,?,?,?)",
                   (oid, *r))
    return oid, rows
pieces = [p for p in products if not p[3]]  # pedidos por pieza: más claros en el ticket
pick = lambda k: [(pid, title, "", rnd.randint(2, 6), price) for pid, title, price, _ in rnd.sample(pieces, k)]
order(2, "ana", clients[0], pick(2) + [(None, custom[0][0], custom[0][1], 1, 0.0)])
order(1, "carlos", clients[1 % len(clients)], pick(1) + [(None, custom[1][0], custom[1][1], 1, float(custom[1][2]))])
order(8, "gerente", clients[3 % len(clients)], pick(2), "cancelado")
oid, rows = order(5, "carlos", clients[4 % len(clients)], pick(2) + [(None, custom[1][0], custom[1][1], 1, float(custom[1][2]))],
                  "completado")
# Se cobró hoy en Ventas (como "Cobrar en Ventas"): lo personalizado va con sus requerimientos entre paréntesis.
uid, name = users["carlos"]
n += 1
total = round(sum(q * p - d for _, _, _, q, p, d in rows), 2)
sale = db.execute("INSERT INTO sales (timestamp,user_id,seller_name,store_description,total_discount,total,uuid,customer_name,"
                  "payment_method,card_amount) VALUES (?,?,?,?,?,?,?,?,'tarjeta',?)",
                  (ts(max(today + timedelta(hours=9), datetime.now() - timedelta(hours=1))), uid, name, sys.argv[2],
                   round(sum(r[5] for r in rows), 2), total, f"demo-{n}", clients[4 % len(clients)][1], total)).lastrowid
for pid, title, det, q, p, d in rows:
    db.execute("INSERT INTO sale_items (sale_id,product_id,title,quantity,unit_price,discount) VALUES (?,?,?,?,?,?)",
               (sale, pid, f"{title} ({det})" if det else title, q, p, d))
db.execute("UPDATE orders SET sale_id = ? WHERE id = ?", (sale, oid))
# El corte es por caja: lo de hoy se cobró en esta, abierta temprano con $500 de fondo.
conf = configparser.ConfigParser(interpolation=None, strict=False)
conf.read(os.path.join(os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config"), "OpenPOS", "OpenPOS.conf"), encoding="utf-8")
register = conf.get("register", "id", fallback=None)
if register:
    uid, name = users["carlos"]
    db.execute("UPDATE sales SET register_id = ? WHERE timestamp >= ?", (register, ts(today)))
    db.execute("INSERT INTO cash_movements (user_id,seller_name,timestamp,kind,amount,reason,register_id) VALUES (?,?,?,'apertura',500,'',?)",
               (uid, name, ts(today), register))
else:
    print("  caja: sin abrir (abre Corte de caja una vez y repite para tener un turno de hoy)")
db.commit()
out = db.execute("SELECT group_concat(title, ', ') FROM products WHERE active AND track_stock AND stock <= 0").fetchone()[0]
print(f"  historial: {n} ventas, 10 devoluciones, 8 entradas de inventario, cortes de caja de 13 días")
print("  pedidos: 1 cotización y 1 pedido pendientes, 1 completado (cobrado hoy) y 1 cancelado")
print(f"  agotados: {out}")
PY
else
    echo "Sin historial de ventas: hace falta python3."
fi

echo "Listo: $STORE en $DB"
sqlite3 "$DB" "SELECT '  ' || username || ' (' || role || ')' FROM users;"
sqlite3 "$DB" "SELECT '  productos: ' || COUNT(*) FROM products;"
sqlite3 "$DB" "SELECT '  clientes: ' || COUNT(*) FROM customers;"
