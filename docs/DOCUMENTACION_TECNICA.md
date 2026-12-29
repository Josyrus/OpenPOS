# Documentación técnica de OpenPOS

Describe la versión 1.2.0 (esquema de base de datos 8). Los diagramas se editan en
[`OpenPOS.drawio`](OpenPOS.drawio), una página por diagrama; las imágenes de `diagramas/` se exportan de ahí
(ver [Actualizar los diagramas](#actualizar-los-diagramas)). Instalación y uso: [README](../README.md).

- [Vista general](#vista-general)
- [1. Contexto](#1-contexto)
- [2. Conexiones entre sistemas](#2-conexiones-entre-sistemas)
- [3. Componentes](#3-componentes)
- [4. Despliegue](#4-despliegue)
- [5. Casos de uso](#5-casos-de-uso)
- [6. Diagramas de secuencia del sistema (SSD)](#6-diagramas-de-secuencia-del-sistema-ssd)
- [7. Clases de diseño (SDC)](#7-clases-de-diseño-sdc)
- [8. Datos y entidad-relación](#8-datos-y-entidad-relación)
- [Actualizar los diagramas](#actualizar-los-diagramas)

## Vista general

Reúne los equipos, los componentes y sus conexiones; los números se explican al pie del diagrama.
Las secciones siguientes detallan cada parte.

![Vista general de OpenPOS](diagramas/vista-general.svg)

## 1. Contexto

OpenPOS es un ejecutable por caja. Funciona solo, con su base SQLite, o con otras cajas sobre una base PostgreSQL.

![Contexto del sistema](diagramas/contexto.svg)

## 2. Conexiones entre sistemas

| Origen → destino | Protocolo y puerto | Autenticación y protección | Si falla |
|---|---|---|---|
| App Android → caja (`ScannerServer`) | HTTPS, TCP 8765 | Certificado propio (EC P-256) que la app reconoce por su huella; clave de enlace `k` de 128 bits; sesión `t` | La caja sigue vendiendo |
| Navegador del cliente → caja (`MenuServer`) | HTTP sin cifrar, TCP 8080 | Clave de cada mesa en su QR; en modo tienda es solo consulta y sin clave | La caja sigue vendiendo |
| Caja → PostgreSQL central | SQL, TCP 5432 | TLS `verify-ca` contra el certificado cuya huella se confirmó; usuario y contraseña | Vende con su copia y sincroniza después |
| Caja → Telegram | HTTPS a `api.telegram.org` | Token del bot | Avisa en la barra de estado; no detiene la venta |
| Caja → Mercado Pago (terminal Point) | HTTPS a `api.mercadopago.com` | Access Token del negocio | Reintenta con la misma clave; sin confirmar, el cobro queda pendiente de revisar |
| Caja → GitHub Releases | HTTPS | Compara el SHA-256 publicado | No actualiza |
| Caja → impresora y cajón | Cola de impresión del sistema; pulso `ESC p` | — | La venta ya quedó guardada |
| Caja → llavero del sistema | QtKeychain | Sesión del sistema operativo | Al guardar, usa `QSettings` sin cifrar |

El banco y las demás terminales no se integran: el cajero cobra o confirma el pago por su cuenta.

**Cobro en Mercado Pago Point** (`PointPayment`): el intento se guarda en `QSettings` antes de enviarse y se borra al registrar
la venta. La misma clave es la de idempotencia, la referencia externa y el `uuid` de la venta, así que repetir una petición sin
respuesta no cobra dos veces. El resultado se consulta cada 3 s mientras hay un cobro abierto, porque la caja no puede recibir webhooks.

### API para la app (HTTPS :8765)

Todas las rutas llevan `k`; todas menos `/login` y `/logout` exigen además una sesión `t` válida.

| Rutas | Quién puede usarlas |
|---|---|
| `/login`, `/logout` | Usuarios activos |
| `/scan`, `/product`, `/ticket` | La misma persona que tiene la sesión abierta en la computadora |
| `/stock`, `/edit`, `/photo`, `/return` | Igual, y con el permiso sin candado |
| `/session`, `/search` | Igual en tienda; en restaurante basta la sesión del teléfono |
| `/menu`, `/mesas`, `/mesa`, `/mesa/…` | Restaurante: quien vende, atiende o administra mesas |
| `/cocina`, `/cocina/listo` | Restaurante: cocina, o quien administra mesas |

Errores comunes: `403` clave o permiso, `401` sesión, `409` otra persona en la computadora o estado que ya cambió,
`429` demasiados intentos. Parámetros de cada ruta: `src/services/include/PhoneApi.h`.

### API del menú web (HTTP :8080)

En restaurante, las rutas `/api/…` llevan `mesa` y `k`.

| Rutas | Uso |
|---|---|
| `GET /api/menu`, `/img`, `/modelo` | Productos, fotos y modelos 3D |
| `GET /api/mesa`, `/api/mesero-foto` | Cuenta, solicitudes y mesero |
| `POST /api/preorden`, `/api/cancelar` | Pedido que el mesero confirma; nunca va directo a cocina |
| `POST /api/servicio`, `/api/calificar` | Pedir servicio o la cuenta, y calificar |
| `POST /api/cliente`, `/api/nombre` | Identificarse y separar la cuenta por persona |
| `GET /api/retos`, `/api/personajes`, `/personaje-foto` | Juegos |
| `GET /api/local` | Modo tienda: nombre y diseño del menú |

Parámetros: `src/services/include/CustomerApi.h`.

## 3. Componentes

La interfaz llama directamente a los repositorios; las capas no son estrictas. Todo el SQL está en `database/` y
debe correr igual en SQLite y PostgreSQL.

![Componentes](diagramas/componentes.svg)

## 4. Despliegue

![Despliegue con varias cajas](diagramas/despliegue.svg)

## 5. Casos de uso

Los roles muestran sus permisos iniciales. El administrador puede cambiarlos y decidir cuáles llevan candado, es decir,
cuáles necesitan que un supervisor autorice cada vez. La matriz completa está en
[Quién puede hacer qué](../README.md#quién-puede-hacer-qué).

### Tienda

![Casos de uso de tienda](diagramas/casos-de-uso-tienda.svg)

### Restaurante

![Casos de uso de restaurante](diagramas/casos-de-uso-restaurante.svg)

## 6. Diagramas de secuencia del sistema (SSD)

OpenPOS aparece como una caja negra: solo se ven los mensajes con las personas y los sistemas externos, y lo que guarda.

### Cobrar una venta

![SSD de cobrar una venta](diagramas/ssd-cobrar-venta.svg)

### Vender sin conexión y sincronizar

![SSD de venta sin conexión](diagramas/ssd-sin-conexion.svg)

### Enlazar el teléfono y escanear

![SSD de enlazar el teléfono](diagramas/ssd-telefono.svg)

### Pedido en mesa

![SSD de pedido en mesa](diagramas/ssd-mesa.svg)

### Corte de caja

![SSD de corte de caja](diagramas/ssd-corte.svg)

### Devolución

![SSD de devolución](diagramas/ssd-devolucion.svg)

## 7. Clases de diseño (SDC)

Muestran los atributos y métodos principales; la lista completa está en los encabezados de `src/`.
El signo `-` indica privado; los demás miembros son públicos.

### Modelo

![Clases del modelo](diagramas/clases-modelo.svg)

### Acceso a datos

![Clases de acceso a datos](diagramas/clases-datos.svg)

### Interfaz y servicios

![Clases de interfaz y servicios](diagramas/clases-interfaz-servicios.svg)

## 8. Datos y entidad-relación

| Dónde | Qué guarda |
|---|---|
| `pos.db` (SQLite) | Todos los datos, cuando hay una sola caja |
| PostgreSQL | Todos los datos compartidos, cuando hay varias cajas |
| `cache-central.db` (SQLite) | Copia de roles, usuarios, productos, clientes, promociones y configuración, más las ventas sin subir |
| Llavero del sistema | Contraseña de la base central, token de Telegram y de Mercado Pago |
| `QSettings` | Conexión, idioma, id de la caja, clave del escáner, terminal Point y su cobro sin registrar, pantalla del cliente (`display/…`), actualizaciones automáticas (`update/…`) |
| `errores.log` | Avisos del programa y, si se cerró por un error, dónde pasó (`ErrorLog`) |

`pos.db`, `cache-central.db` y `errores.log` están en `~/.local/share/OpenPOS` (Linux) o `%LOCALAPPDATA%\OpenPOS` (Windows).

| Grupo | Tablas |
|---|---|
| Ventas y caja | `sales`, `sale_items`, `returns`, `cash_cuts`, `cash_movements`, `orders`, `order_items` |
| Catálogo | `products`, `product_components`, `product_models`, `custom_fields`, `stock_entries`, `promotions`, `vouchers`, `customers` |
| Restaurante | `dining_tables`, `table_sessions`, `table_items`, `table_requests`, `waiter_ratings`, `game_prompts`, `game_characters` |
| Administración | `users`, `roles`, `store_config`, `deletion_log`, `authorization_log`, `schema_version` |

Los diagramas incluyen todas las columnas de las 28 tablas, con los tipos de SQLite. En PostgreSQL, `REAL` es
`DOUBLE PRECISION`, `BLOB` es `BYTEA` y los `id` automáticos son `SERIAL`.

### Ventas y caja

![Entidad-relación de ventas y caja](diagramas/er-ventas-caja.svg)

### Catálogo

![Entidad-relación del catálogo](diagramas/er-catalogo.svg)

### Restaurante

![Entidad-relación del restaurante](diagramas/er-restaurante.svg)

### Administración

![Entidad-relación de administración](diagramas/er-administracion.svg)

### Migraciones y contraseñas

El esquema se crea y migra en `DatabaseManager::migrate()`. Las contraseñas de los usuarios se guardan con
PBKDF2-SHA256, 100 000 iteraciones y sal por usuario.

## Actualizar los diagramas

Edita `docs/OpenPOS.drawio` con draw.io y, desde la raíz del repositorio, exporta la página que cambiaste.
`-p` es su posición en el archivo: el número de su nombre más 1 (`1 Contexto` es la 2):

```bash
drawio -x -f svg --theme light -b 10 -p 2 -o docs/diagramas/contexto.svg docs/OpenPOS.drawio
```
