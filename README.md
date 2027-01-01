# OpenPOS

Punto de venta gratuito para tiendas y restaurantes. Funciona en una sola
computadora o en varias cajas que comparten los mismos datos, y se complementa
con una app de Android y un menú con código QR para los clientes.

## Qué puedes hacer

- **Vender** con lector de código de barras, teclado o pantalla: productos por
  pieza o por kilo, descuentos, promociones y clientes con descuento propio.
- **Cobrar** en efectivo, con tarjeta (en tu terminal; una Mercado Pago Point
  recibe el monto sola), por transferencia o QR de CoDi,
  con vales, o combinando varios. El ticket dice el método de pago. Si no es
  solo efectivo, sale además un comprobante corto para el negocio (se apaga en
  Configuración → Pagos).
- **Fiar** a tus clientes: la venta queda a su cuenta, con anticipo o sin él, y
  cada abono baja lo que deben. Lo fiado no cuenta como dinero en el corte.
- **Pantalla del cliente** en un segundo monitor: sus productos y el total, o una
  imagen y el total. Sin productos en el ticket pasa tus imágenes en carrusel (las que
  quieras, con los segundos que elijas), y cada compra termina con una de ellas. Al pagar
  muestra el QR de CoDi y los datos de la transferencia, avisa si el pago falló
  y agradece la visita (Configuración → Pantalla del cliente). Ahí eliges si las imágenes se ven completas
  o llenan la pantalla, si sale el mensaje de bienvenida, y ves cómo queda en la vista previa. No se cierra por accidente: se apaga ahí mismo.
- **Pedidos y cotizaciones** para entregar y cobrar después.
- **Devoluciones, inventario y corte de caja** al final del turno.
- **Reportes en CSV para Excel** (Estadísticas → Exportar CSV): ventas por día, productos y ganancia,
  clientes, tickets, devoluciones, cortes de caja y valor del inventario.
- **Costos y ganancias:** captura lo que te cuesta cada producto y Estadísticas calcula la
  ganancia, el margen y los productos que más dejan.
- **Imprimir** tickets y etiquetas con código de barras.
- **Báscula** conectada a la caja (Torrey y CAS): el peso entra solo al vender por kg.
- **Usuarios con roles:** administrador, gerente y vendedor (y mesero, recepcionista y
  cocinero en restaurantes), con permisos que puedes cambiar (ver "Quién puede hacer qué").
- **Restaurante:** mesas, pedidos desde el teléfono del mesero y un menú con
  código QR para que los clientes pidan desde su mesa.
- **Teléfono:** úsalo como escáner de la caja, o como una caja completa sin
  computadora, con la app de Android.
- **Avisos por Telegram** de devoluciones y cortes de caja. El token del bot y la contraseña
  de la base central se guardan en el llavero del sistema de cada computadora (Administrador de
  credenciales en Windows, GNOME Keyring o KWallet en Linux): el token se captura en cada caja.
- **Idiomas:** español, inglés, portugués, francés y chino.

El instructivo con capturas está en **Configuración → Ayuda** (en español e inglés, sin internet).

## Descargar e instalar

Las versiones listas para instalar están en
[Releases](https://github.com/Josyrus/OpenPOS/releases):

- **Windows:** descarga `OpenPOS-setup.exe`, ábrelo y sigue los pasos. No pide
  permisos de administrador ni necesita internet.
- **Linux:** descarga el archivo `.AppImage`, dale permiso de ejecución (clic
  derecho → Propiedades → Permitir ejecutar) y ábrelo. Funciona en
  distribuciones de 2024 en adelante (Ubuntu 24.04, Fedora 40 o más nuevas).

¿Prefieres compilarlo tú? Mira "Para desarrolladores", al final.

## Primer inicio

Al abrir OpenPOS por primera vez, la bienvenida te deja elegir cómo empezar:

- **Crear una tienda:** tipo de negocio, tu usuario, ticket e impresora, y apariencia. Ese usuario
  será el administrador; no hay usuario ni contraseña de fábrica.
  Al final puedes empezar sin productos, con un CSV o con una **lista precargada** de alimentos reales de México,
  Estados Unidos, Francia, China o todos juntos, con foto y código de barras. Llegan sin precio y desactivados:
  al ponerle precio a uno, ya se puede vender. (Datos de Open Food Facts; se regeneran con `scripts/build_catalog.py`.)
- **Vengo de otro programa:** igual, pero con tus productos de eleventa o Soft Restaurant. Te dice paso a paso
  cómo sacarlos (ver "Migrar de eleventa o Soft Restaurant").
- **Abrir una tienda guardada:** un respaldo o un archivo exportado (`.db`). Entras con los usuarios de esa tienda.
- **Unirme a otras cajas:** conecta esta caja a la base central y entra con los usuarios de siempre.

Tus datos (productos, ventas, usuarios, configuración) se guardan en la
computadora, fuera de la carpeta del programa: actualizar o reinstalar no los
borra. Están en `~/.local/share/OpenPOS/` en Linux y en
`%LOCALAPPDATA%\OpenPOS\` en Windows.

Para que se abra sola al encender la computadora, o para agregarla al menú de
aplicaciones (en Windows, al escritorio), ve a **Configuración →
Sistema**. En Linux el inicio automático lo hace el escritorio (GNOME, KDE, XFCE...);
en gestores de ventanas como Hyprland o i3, agrega OpenPOS a su propia configuración.

## Idiomas

- **OpenPOS:** elige el idioma en **Configuración → Idioma** y vuelve
  a abrir el programa. Cambia las pantallas y el ticket.
- **App de Android:** sale en el idioma del teléfono. Se cambia en
  Ajustes → Idioma (modo solo teléfono) o en Configuración (modo con PC).
- **Menú de los clientes:** sale en el idioma del teléfono de cada cliente, y
  arriba a la derecha hay un selector para cambiarlo.

Lo que escribe la tienda (productos, categorías, platillos, nombre) no se
traduce. Si el teléfono está en un idioma que no es de esos cinco, sale en
español.

## Usar el teléfono

La app de Android **OpenPOS-App** (repo `OpenPOS-App`) es una tienda completa,
y con un código QR también trabaja con la de tu computadora:

- **Su propia tienda:** una tienda completa sin computadora, con ventas,
  corte de caja, productos, usuarios e impresión en impresoras Bluetooth. Los
  datos se quedan solo en ese teléfono.
- **Conectada con el QR:** el teléfono escanea para la caja, suma inventario,
  registra devoluciones, toma fotos de productos y, en restaurantes, toma
  pedidos de las mesas.

Para conectarlo a la computadora: en OpenPOS abre **Configuración →
Escáner de teléfono → Mostrar código QR** (solo el administrador lo ve). En la
app toca **Conectar con QR → Escanear código QR del POS** e inicia sesión con tu
usuario y contraseña de OpenPOS. Teléfono y computadora deben estar en el mismo
wifi. La conexión va cifrada, y el teléfono solo funciona si esa persona tiene
la sesión abierta en la computadora.

## Varias cajas (base central)

Por defecto cada computadora guarda sus datos en su propio `pos.db`. Para que
varias cajas compartan productos, existencias, usuarios, ventas, devoluciones
y cortes, usa una base central **PostgreSQL** en una computadora de la red:

1. En el servidor instala PostgreSQL y crea un usuario y una base:
   ```bash
   sudo -u postgres createuser -P openpos      # pide la contraseña
   sudo -u postgres createdb -O openpos openpos
   ```
2. Activa el cifrado, sin consola (igual en Windows y Linux): instala OpenPOS
   en la computadora del servidor, abre **Datos en esta computadora** → **Base
   central**, pon Servidor `localhost`, la base y el usuario de las cajas, y
   toca **Preparar servidor…**. Pide la contraseña del administrador de
   PostgreSQL (`postgres`) y la red de las cajas (p. ej. `192.168.1.0/24`).
   OpenPOS crea un certificado propio (gratis), activa el cifrado, cambia
   `pg_hba.conf` para que desde la red solo se entre cifrado (guarda una copia
   de antes) y muestra la **huella**: anótala. Si lo pide, reinicia el servicio
   de PostgreSQL (Windows: Servicios → postgresql → Reiniciar). Se puede
   repetir sin cambiar la huella. Permite el puerto 5432 en el firewall solo
   para la red local.
3. (Opcional, si prefieres hacerlo a mano: certificado con `openssl` en la
   carpeta de datos, `ssl = on`, `listen_addresses = '*'` y líneas `hostssl`
   en `pg_hba.conf`.)
4. En cada caja, en la bienvenida toca **Unirme a otras cajas** (o, si ya la usabas, **Datos en esta
   computadora** al iniciar sesión) → **Base central**, escribe IP, base, usuario y contraseña y
   toca **Probar conexión**. OpenPOS muestra la huella del certificado del
   servidor: compárala con la que anotaste y, si coincide, confirma. Toca
   **Guardar** y vuelve a abrir OpenPOS. La primera caja crea las tablas y te pide
   crear el administrador.

Todo lo que viaja entre cajas y servidor va cifrado, y cada caja solo habla
con el servidor cuya huella confirmó: otro equipo en la red no puede hacerse
pasar por él. Si cambias el certificado del servidor, cada caja dejará de
conectar hasta que vuelvas a confirmar la huella nueva en **Probar
conexión** (te avisa que cambió). Las cajas configuradas antes de esta
versión piden confirmar la huella la primera vez que abren.

Notas:
- Para llevar a la central lo que ya tenías en `pos.db`: en esa misma ventana,
  con los datos del servidor escritos, toca **Migrar datos de esta
  computadora** antes de Guardar. Copia todo (usuarios, productos con fotos,
  ventas, devoluciones, cortes, entradas de inventario y la configuración de la
  tienda) en una sola transacción: si algo falla, la central queda como estaba.
  Solo funciona con una base central vacía (a lo más con el admin que crea la
  primera caja, que se reemplaza por tus usuarios). El `pos.db` local no se
  modifica. Para juntar varias cajas que ya tienen datos propios, migra una y
  pasa los productos de las demás con **Exportar/Importar**; su historial se
  queda en cada `pos.db`.
- La contraseña de la base se guarda en el llavero del sistema de cada caja. Si
  no hay llavero (p. ej. Linux sin GNOME Keyring ni KWallet), queda sin cifrar en
  `~/.config/OpenPOS/OpenPOS.conf`, y quien use esa computadora puede leerla.
- **Venta sin conexión.** Cada caja guarda una copia de productos, usuarios y
  configuración (`cache-central.db`, junto a `pos.db`), que se actualiza al
  arrancar, al reconectar y cada 10 minutos. Si la central no responde, la
  caja sigue buscando productos, iniciando sesión y **vendiendo**: cada venta
  queda pendiente en esa copia (con su ticket impreso) y la barra de estado
  dice "Sin conexión con la base central · N ventas pendientes". Cada 5 s se
  revisa en segundo plano si volvió el servidor; al volver se reconecta solo
  y sube las ventas pendientes, una por una y completas. Cada venta lleva un
  identificador único, así que una que ya había llegado no se duplica. Si la
  central rechaza una, las demás suben y el motivo sale en la barra de estado y
  al intentar el corte. Si borraron al usuario que la cobró, queda a cuenta de un
  administrador, con el nombre del cajero.
  Mientras tanto: devoluciones, inventario, productos, usuarios y
  configuración dan error (necesitan la central), y **el corte de caja queda
  bloqueado** hasta que se suban todas las ventas pendientes.
  Límites: las existencias de la copia solo restan lo vendido en esa caja (dos
  cajas sin conexión pueden vender la última pieza y quedar en negativo); un
  precio o contraseña cambiados en la central no llegan hasta reconectar; un
  producto dado de alta en otra caja en los últimos 10 minutos antes de la
  caída no aparece. Si la caja nunca tuvo conexión (no tiene copia), al abrir
  se ofrece reintentar o cambiar la conexión. Si el servidor cae de golpe, la
  acción en curso puede tardar hasta ~10 s en fallar; después la caja ya
  trabaja con la copia sin esperas.
- El logo del ticket es una ruta de archivo: ponlo en la misma ruta en cada
  caja, o esa caja imprime sin logo.
- Cada caja sigue teniendo su propio escáner de teléfono (su IP y su código).

## Actualizar

Como administrador, en **Configuración → Actualizar**, toca *Buscar y
aplicar actualización*. Descarga la última versión de
[Releases](https://github.com/Josyrus/OpenPOS/releases), comprueba que llegó
completa y la instala:

- **Windows:** cierra OpenPOS, corre el instalador y lo vuelve a abrir.
- **Linux (AppImage):** reemplaza el archivo que tienes abierto, en el mismo lugar
  y con el mismo nombre, y ofrece reiniciar.
- **Linux, compilado por ti:** instala el AppImage en `~/.local/bin/OpenPOS.AppImage`
  y el menú abre ese en adelante. Usa los mismos datos. Para seguir compilando, mira
  "Actualizar desde la terminal".

**Actualizaciones automáticas.** Vienen encendidas; se apagan en esa misma página, en
cada computadora. OpenPOS busca una versión nueva un minuto después de entrar y cada 12
horas, la descarga sin interrumpir y la usa la próxima vez que lo abras (en Windows, el
instalador corre en ese momento). Si lo compilaste tú, no se actualiza solo.

Antes de actualizar, OpenPOS guarda un respaldo de tus datos en la carpeta
`backups`, junto a los datos. Se quedan los 10 más recientes. Para conservar uno
para siempre, crea junto a él un archivo con el mismo nombre más `.hold` (por
ejemplo `pos-2026-12-01-093000.db.hold`).

Además, **cada corte de caja respalda todos los datos** y conserva los 5 más
recientes. También hay un **respaldo automático al cerrar OpenPOS**. Va en partes, para no repetir las
fotos de los productos cada día:

| Archivo | Qué lleva | Cuándo se hace | Cuántos se quedan |
|---|---|---|---|
| `productos-….db` | Productos con fotos y existencias | Si cambió algo | El último y el anterior |
| `clientes-….db` | Clientes | Si cambió algo | Los 30 más recientes |
| `ventas-….db` | Ventas, devoluciones, cortes, movimientos de inventario, pedidos, mesas, promociones, bitácoras, usuarios y configuración | En cada cierre; reemplaza al del mismo día, semana o mes | 30 |

Un archivo de ventas por día, semana o mes se elige en **Configuración → Sistema → Respaldos**.
Para recuperarlos, usa **Importar tienda** y elige el de ventas que quieras, con los otros dos en la
misma carpeta. Las existencias pueden quedar más recientes que las ventas si eliges uno viejo. Si se
apagó la computadora sin cerrar OpenPOS, o nunca se cierra, el respaldo se hace con la caja abierta
cuando el último es de antes de ayer.

Al principio los respaldos van a `backups/cortes` y `backups/automaticos`, en esta misma computadora: en **Configuración → Sistema →
Respaldos** elige una USB o una carpeta de red, para
que sobrevivan si falla el disco. Cada caja usa ahí su propia carpeta
(`OpenPOS-<equipo>`). Si no se puede respaldar, el corte se guarda igual y sale un
aviso. La copia lleva clientes, usuarios y la configuración: cuídala como a la base.

## Si OpenPOS falla o se cierra solo

Los errores quedan en `errores.log`, junto a los datos; si el programa se cierra por uno,
también dice en qué parte pasó. Para mandarlo a soporte: **Configuración → Ayuda →
Guardar registro de errores**. OpenPOS no lo envía por su cuenta. Puede llevar mensajes de la
base de datos con algún dato de la tienda: ábrelo antes de mandarlo si te preocupa. Se
conserva cerca de 1 MB; lo más viejo se borra al abrir.

## Migrar de eleventa o Soft Restaurant

En la bienvenida (**Vengo de otro programa**) o en **Configuración → Sistema → Datos de la tienda → Migrar de otro
programa**. De eleventa pasan los productos; de Soft Restaurant, productos y ventas. Clientes y usuarios se quedan en el
otro programa.

**Soft Restaurant** (en ZIP, sin descomprimirlos):

1. Mantenimiento → Exportar / importar datos → Catálogos → Exportar, marca **Productos** y elige ese ZIP en OpenPOS.
2. En el mismo menú exporta las **ventas** y elige ese otro ZIP. Antes de guardar ves cuántas son, las fechas y el total:
   compáralo con el de Soft Restaurant.

Las ventas importadas no cambian existencias ni entran en el corte de caja, y elegir otra vez el mismo ZIP no las
duplica. No pasan las canceladas ni las que no están pagadas, y la propina no se suma. Lo cobrado como "otros" queda
como transferencia.

**eleventa:**

1. F3 Productos → Catálogo → departamento **Todos** → Exportar.
2. Ábrelo en Excel. Si los códigos se ven como `7.5E+12`, pon esa columna en formato Número, sin decimales.
3. Guárdalo como **CSV UTF-8** y elígelo en OpenPOS. Revisa las columnas y el resumen antes de importar.

De eleventa, las existencias a granel vienen en kg y se pasan solas a gramos.

## Exportar, importar o eliminar la tienda

En **Configuración → Sistema → Datos de la tienda**, solo para administradores:

- **Exportar** guarda en un archivo `.db` todo lo de la tienda: productos con sus
  fotos, ventas, clientes, usuarios, configuración y logo. No lleva los tokens
  de Telegram y Mercado Pago ni los ajustes de la computadora (impresora, tema).
- **Importar** cambia la tienda de esta computadora por la de un archivo exportado
  o un respaldo. Entras con los usuarios de esa tienda.
- **Eliminar** borra la tienda de esta computadora y deja OpenPOS como recién instalado.

Importar y eliminar piden tu contraseña, quitan los tokens de Telegram y Mercado Pago
y reinician OpenPOS. Antes guardan la tienda actual en `backups/tiendas`, junto a los
datos: para volver a ella, impórtala. Con base central solo se puede exportar.

Al eliminar puedes marcar **Borrar también los respaldos**: se van esa copia y los
respaldos de cortes, automáticos y de actualizaciones, y la tienda ya no se puede recuperar. Se quedan
los que tengan un archivo `.hold`, las copias anteriores de `backups/tiendas` (pueden
ser de otra tienda) y los archivos que hayas exportado. Antes de marcarla, revisa que ya
no debas conservar las ventas (ver "Retención de datos").

Si vas a pasar la tienda a otra computadora, haz antes el corte de caja: el corte
solo cuenta lo vendido en la misma computadora.

## Quién puede hacer qué

Estos son los permisos iniciales de una tienda. 🔑 = pide que alguien con permiso de autorizar
(gerente o administrador) escriba su usuario y contraseña en ese momento.

| Acción | Vendedor | Gerente | Admin |
|--------|:--------:|:-------:|:-----:|
| Vender, abrir caja y registrar entradas de dinero | ✅ | ✅ | ✅ |
| Ver la Ayuda (instructivo) y Acerca de, en Configuración | ✅ | ✅ | ✅ |
| Elegir cliente al cobrar (aplica su descuento) | ✅ | ✅ | ✅ |
| Recibir abonos de clientes | ✅ | ✅ | ✅ |
| Fiar a un cliente | 🔑 | ✅ | ✅ |
| Dar descuentos manuales | 🔑 | ✅ | ✅ |
| Cancelar el ticket o quitar productos | 🔑 | ✅ | ✅ |
| Reimprimir el ticket de una venta | 🔑 | ✅ | ✅ |
| Registrar devoluciones y cancelar tickets ya cobrados | 🔑 | ✅ | ✅ |
| Registrar salidas de dinero | 🔑 | ✅ | ✅ |
| Hacer corte de caja (contar y comparar) | 🔑 | ✅ | ✅ |
| Autorizar las acciones de otros (🔑) | ❌ | ✅ | ✅ |
| Dar de alta/editar productos, también desde el teléfono | ❌ | ✅ | ✅ |
| Dar de alta/editar/borrar clientes y su descuento | ❌ | ✅ | ✅ |
| Promociones y vales de despensa | ❌ | ✅ | ✅ |
| Ver estadísticas | ❌ | ✅ | ✅ |
| Crear y administrar vendedores | ❌ | ✅ | ✅ |
| Cambiar su propia contraseña | ❌ | ✅ | ✅ |
| Crear y administrar gerentes y administradores | ❌ | ❌ | ✅ |
| Eliminar usuarios sin historial | ❌ | ❌ | ✅ |
| Crear y editar roles | ❌ | ❌ | ✅ |
| Configuración de la tienda, Telegram y actualizaciones | ❌ | ❌ | ✅ |
| Ver los registros | ❌ | ❌ | ✅ |

El administrador puede cambiar los permisos de cada rol, o crear roles nuevos, en **Usuarios →
Roles…**; ahí también se decide qué acciones piden autorización. El administrador siempre los
tiene todos.

En un restaurante hay además tres roles: **Recepcionista** (los mismos permisos iniciales que
Vendedor: asigna mesas y cobra), **Mesero** (atiende sus mesas) y **Cocinero** (ve los pedidos
de cocina en el teléfono; no entra a la computadora).

## Atajos de teclado

Pensados para vender sin soltar el teclado ni el lector. Cada atajo está escrito en su botón.

| Tecla | Dónde | Hace |
|-------|-------|------|
| F1 / F2 / F3 | Siempre | Ventas / Devoluciones / Corte de caja. Si no ves alguna, las demás se recorren: en restaurante, F2 es Corte de caja |
| Enter | Ventas | Agrega el producto escaneado o buscado: siempre 1 pieza (a granel pide el peso) |
| `3*` y escanear (o `3x`) | Ventas | Agrega 3 piezas de una vez (`*` del teclado numérico) |
| Shift+clic | Ventas | Agrega un producto de la cuadrícula pidiendo cuántas piezas |
| ↑ ↓ | Ventas | Elige la línea del ticket |
| F4 | Ventas | Cambia la cantidad de la línea elegida (o la última) |
| F4 | Ventas, al pedir el peso o volumen | Cambia entre kg y g, o entre L y ml |
| Supr | Ventas | Quita la línea elegida (con el buscador vacío) |
| F5 | Ventas | Dejar el ticket en espera y empezar otro; Ctrl+Tab pasa de uno a otro |
| F6 / F7 | Ventas | Descuento de la línea / elegir cliente |
| F8 | Ventas | Crear un pedido o cotización |
| F9 | Ventas | Reimprimir el ticket, o la comanda de barra o de mostrador, de una venta ya cobrada |
| F10 | Ventas | Nombre y notas para la comanda de barra o de mostrador (si el ticket lleva algo que preparar) |
| F12 | Ventas | Cobrar; luego E efectivo (o Enter), T tarjeta, Q transferencia o QR, V vales, F fiado, M mixto, Esc cancela |
| Esc | Ventas | Borra la búsqueda |
| Enter | Devoluciones | Del código pasa a la cantidad, y de ahí al motivo |
| Ctrl+B | Toda la app | Mostrar u ocultar la barra lateral de secciones (si se eligió en Configuración → Apariencia) |
| Ctrl+Enter | Devoluciones | Registra la devolución |
| Shift+clic / Ctrl+clic | Productos | Marca varios productos a la vez; un clic normal marca solo ese y la casilla suma o quita uno. Con varios marcados el formulario se bloquea |
| Esc | Productos | Con el foco en la tabla, quita todas las marcas |
| Supr | Productos | Elimina los marcados o, sin marcas, el que está abierto |

## Retención de datos

Cuánto tiempo se guarda cada cosa. Confirma los plazos con el contador de la tienda.

| Datos | Se guardan | Cómo se borran |
|-------|------------|----------------|
| Ventas, devoluciones, cortes de caja y entradas de inventario | **5 años como mínimo** (contabilidad) | La app nunca los borra. No borres ni edites a mano registros de menos de 5 años, ni corras `scripts/seed_demo.sh` o `seed_restaurant.sh` sobre una base real: borran todo eso. |
| Clientes (nombre, teléfono, correo, RFC) | Hasta que se borran a mano | En **Clientes → Eliminar**, cuando el cliente lo pide o ya no compra. Su nombre sigue en sus ventas viejas (es parte del registro contable), y en las entregas a domicilio también su teléfono, dirección y coordenadas. |
| Usuarios | Mientras tengan historial | Solo se pueden eliminar sin ventas, devoluciones, cortes ni entradas; si no, se desactivan. |
| Bitácora de borrados | Para siempre | No se borra. |
| Respaldos de cada corte (`backups/cortes/` o la carpeta elegida) | Los 5 más recientes de cada caja | Al hacer corte se borran los más viejos, salvo los que tengan un archivo `.hold`. |
| Tiendas eliminadas o reemplazadas (`backups/tiendas/`) | Hasta que se borran a mano | La app nunca las borra. Al eliminar una tienda, la casilla **Borrar también los respaldos** quita su copia y los respaldos de cortes, automáticos y de actualizaciones. |
| Respaldos automáticos (`backups/automaticos/`, o `automaticos` en la carpeta elegida) | De productos, 2; de clientes y de ventas, los 30 más recientes de cada caja | Al hacer uno nuevo se borran los más viejos, salvo los que tengan un archivo `.hold`. |
| Respaldos (`backups/`) | Los 10 más recientes de cada tipo | Al actualizar se borran los más viejos, salvo los que tengan un archivo `.hold` (ver "Actualizar"). |

**Bitácora de borrados.** Cada vez que alguien elimina un usuario, un cliente,
una frase o un personaje del juego, queda anotado qué fue, quién lo borró y
cuándo, en la misma transacción que el borrado: o pasan las dos cosas o
ninguna. Se ve en **Registros → Borrados**. De los clientes solo se anota su
número, no su nombre ni sus datos, porque si pidió que se borraran no deben
quedarse ahí.

---

# Para desarrolladores

## Compilar

Requisitos: Qt6 >= 6.4 (Widgets, Sql, Network, PrintSupport, SerialPort), CMake >= 3.16, un
compilador C++17, el driver de SQLite de Qt (`libqt6sql6-sqlite` en Debian/Ubuntu)
y OpenSSL >= 3 con sus encabezados (`libssl-dev` en Debian/Ubuntu; en Arch viene
con `openssl`; en Windows, el instalador de OpenSSL para desarrolladores), que se
usa para el HTTPS del escáner de teléfono.

En Arch:

```bash
sudo pacman -S qt6-base qt6-svg qt6-serialport qt6-tools cmake gcc
```

En Debian/Ubuntu:

```bash
sudo apt install cmake qt6-base-dev libqt6sql6-sqlite qt6-base-dev-tools qt6-svg-dev qt6-serialport-dev libssl-dev qt6-tools-dev qt6-l10n-tools
```

Compilar:

```bash
mkdir build && cd build
cmake ..
make -j$(nproc)
./OpenPOS
```

En Linux, para tenerlo en el menú con su ícono (en Wayland la ventana también lo
toma de ahí), desde la carpeta del proyecto:

```bash
cmake --install build --prefix ~/.local
```

El acceso abre el programa de `build/`, así que sigue sirviendo después de
recompilar; si mueves la carpeta, vuelve a compilar y a correrlo.

El ejecutable crea automáticamente `pos.db` (SQLite) en `~/.local/share/OpenPOS/`
(Windows: `%LOCALAPPDATA%\OpenPOS\`) la primera vez que se ejecuta. Ahí vive todo (configuración, usuarios,
productos con sus imágenes, ventas), así que borrar `build/` o recompilar no
pierde datos. Si venías de la versión anterior, que se llamaba QtPOS, la
primera vez copia tu base de `~/.local/share/QtPOS/` y la clave del escáner
(lo viejo no se borra). La primera vez, la pantalla de bienvenida pide crear el administrador.

## Publicar una versión

Cambia `VERSION`. Si trae novedades, agrega sus pantallas a la lista `News` de
`src/ui/WhatsNew.cpp`: cada caja las muestra una vez al actualizar, y se pueden volver a ver en
**Configuración → Acerca de → Ver novedades**. También salen, en español, en las notas del
Release (para verlas antes: `node scripts/release_notes.js 1.2.0`).

El instructivo se escribe en el repo `OpenPOS-Page` (`instructivo/*.tex`; la versión está en `estilo.tex`).
Al cambiarlo, corre `pdflatex` dos veces y copia aquí los PDF reducidos (de 4 MB a 1 MB):

```bash
gs -q -dBATCH -dNOPAUSE -sDEVICE=pdfwrite -dPDFSETTINGS=/ebook -sColorConversionStrategy=LeaveColorUnchanged \
  -sOutputFile=resources/instructivo/es.pdf ../OpenPOS-Page/instructivo/instructivo.pdf   # en.pdf ← manual.pdf
```

Luego haz commit y sube un tag con ese número:

```bash
git tag v1.0.4 && git push origin v1.0.4
```

Las dos GitHub Actions (`.github/workflows/`) arman el instalador de Windows y
el AppImage, los prueban y los suben al Release `v1.0.4`. Si alguna falla, ese
archivo no se publica; puedes volver a correrla desde la pestaña *Actions*.
También se pueden correr a mano (*Run workflow*): entonces el archivo queda en
los *Artifacts* de esa corrida y no se publica.

## Instalador de Windows

`OpenPOS-setup.exe` trae OpenPOS ya compilado con todas sus DLLs y lo copia en
`%LOCALAPPDATA%\Programs\OpenPOS` (no pide admin). `packaging/windows/build.sh` lo
compila en MSYS2 y junta las DLLs en `build-win\OpenPOS`; `OpenPOS.iss` lo empaca. Si
corres el instalador sobre una instalación existente, la actualiza (con respaldo de
la base). Las versiones hasta la 1.0.5 se compilaban en la PC destino: al instalar
encima se quita lo compilado y quedan sin uso el clon
(`%LOCALAPPDATA%\Programs\OpenPOS\OpenPOS`) y MSYS2 (`C:\msys64`), que puedes borrar.

Para armar el `setup.exe`:

- **Sin Windows:** en GitHub, pestaña *Actions* → *Instalador Windows* →
  *Run workflow*. Además de armarlo, lo instala y lo prueba. El instalador queda
  en los *Artifacts* (con un tag `v*` se publica en Releases, ver "Publicar una versión").
- **En Windows:** en la consola UCRT64 de MSYS2, `packaging/windows/build.sh`; luego, con
  Inno Setup 6, `iscc packaging\windows\OpenPOS.iss`. Sale en `build-win\`.

Desinstalar no toca los datos
(`%LOCALAPPDATA%\OpenPOS\`).

## Actualizar desde la terminal

Si instalaste clonando el repo, también se actualiza desde una terminal (igual en
Windows, Linux y macOS; solo necesita `git` y `cmake`):

```bash
cmake -P scripts/update.cmake
```

Busca la última versión publicada (el tag `vX.Y.Z` más alto del remoto `origin`,
el mismo de su Release) y, si es más nueva que la de `VERSION`, se pone en ese tag
y recompila. Lo que esté en `main` sin publicar no se baja. Si hay versión nueva,
antes respalda la base en uso en la carpeta `backups` junto a los datos
(`~/.local/share/OpenPOS/backups` o `%LOCALAPPDATA%\OpenPOS\backups`):
`pos-*.db` si es la base local, `central-*.db` si es la base central (PostgreSQL),
copiada a un archivo SQLite. Guarda los 10 más recientes de cada tipo. Para
conservar uno para siempre (p. ej. por una retención legal), crea junto a él un
archivo con el mismo nombre más `.hold` (`pos-2026-12-01-093000.db.hold`): ese
respaldo nunca se borra y no cuenta entre los 10. El
respaldo lo hace la app (`OpenPOS --backup <carpeta>`), así que funciona aunque
esté abierta. Si la base central no responde, no actualiza. No toca tus datos.
Si cambiaste archivos del código, se detiene para que no se pierdan. En Windows
el `.exe` abierto se renombra a `OpenPOS.old.exe` para poder compilar el nuevo,
y si la compilación falla vuelve a su nombre. El ejecutable queda en
`build\Release\OpenPOS.exe` (Visual Studio) o `build\OpenPOS.exe` (MinGW/Ninja).

## Idiomas: textos y traducciones

Los avisos que el POS manda a la app y al menú web llevan una clave fija, por
ejemplo `TABLE_TAKEN`, con sus datos en la cabecera `X-Msg`. El cuerpo de la
respuesta lleva el texto en español (`ScannerServer::message`), así que una app
o una página que no conozca la clave muestra ese texto. Puedes cambiar la redacción
en español sin romper las traducciones. Si agregas un aviso nuevo, dale su clave y
pon su texto en los clientes: en `POS.<CLAVE>` de `resources/web/i18n/*.js` y en
`pos_<clave>` de los `strings.xml` de la app. `WebI18nTest` y el `I18nTest` de la
app fallan si falta alguno.

Los textos del menú web están en `resources/web/i18n/<idioma>.js`, uno por
idioma, con una clave por texto (`ORDER.SEND`, `MENU.ALL`…). En `app.js` y
`games.js` se usan con `t('CLAVE')`; en `index.html`, con `data-i18n="CLAVE"`
(o `data-i18n-placeholder` / `data-i18n-aria-label`). `WebI18nTest` falla si una
clave falta en algún idioma.

En el código del programa no hay textos, sino claves: `QObject::tr("common_cancel")`. Son
como las de los `strings.xml` de la app: `seccion_nombre`, en inglés, minúsculas y `_`
(`common_` para lo que se usa en varias pantallas). Si la app ya tiene ese texto, usa la
misma clave. El texto está en `translations/openpos_<idioma>.ts`, uno por idioma, también el
español (`openpos_es.ts`). `%1`, `%2`… son los datos que se insertan. Para compilar hace
falta Qt Linguist (`qt6-tools` en Arch y MSYS2; `qt6-tools-dev` y `qt6-l10n-tools` en
Debian/Ubuntu).

- **Cambiar un texto:** edítalo en su `.ts` y recompila; el código no se toca.
- **Agregar uno:** usa la clave nueva en el código, corre
  `cmake --build build --target update_translations` y pon su texto en los cinco `.ts`, con
  Qt Linguist o editando el XML. Si a un idioma le falta, se ve en español.
- **Otro idioma:** agrega `translations/openpos_<código>.ts` a `qt_add_translations`
  en `CMakeLists.txt`, corre `update_translations`, tradúcelo y súmalo a la lista
  de la sección Idioma (`StoreConfigWidget.cpp`) y a `tests/translations_test.js`.
- `TranslationsTest` (necesita Node.js) falla si una clave no tiene texto en algún idioma.
- **Sí van en español en el código:** los avisos de consola (`qWarning`), el texto de respaldo
  de los avisos a teléfonos y lo que se guarda en la base.
- **Lo que se guarda no cambia con el idioma:** motivos de devolución y de inventario, roles
  iniciales, `Sí`/`No` y nombres de tema se guardan siempre en español y se traducen al
  mostrarlos (`src/models/StoredText.h`). Para guardar un motivo propio nuevo, agrégalo ahí.
- **CSV de productos:** se exporta en el idioma de la pantalla y se importa en cualquiera. También acepta listas de
  proveedores: se salta los títulos de arriba, reconoce nombres como `codigo`, `Linea` o `Precio Publico`,
  interpreta si se vende por peso (`A granel`/`Pieza`, `Peso`/`Unidad`, `Kg`/`Pza`...; si no
  conoce un texto, pregunta qué es y lo recuerda en esa computadora) y, si el mayoreo viene sin cantidad, la pregunta. Si no trae mayoreo, se puede
  poner un mismo descuento para todos. Antes de guardar muestra un resumen: precios que cambian, nuevos, los que no vienen y errores. Los `.xls` hay que guardarlos antes como CSV.

## Varias cajas: detalles técnicos

- Windows: junto a `OpenPOS.exe` deben ir `sqldrivers/qsqlpsql.dll`
  (`windeployqt` lo copia) y `libpq.dll` con sus DLL (vienen con PostgreSQL).
- Pruebas contra PostgreSQL: `OPENPOS_TEST_PG="host:puerto:base:usuario"
  ./build/DatabaseTest` (y `./build/MigrationTest`), cada una sobre una base
  vacía. Sin la variable, MigrationTest se salta.

## Tienda de prueba

`scripts/seed_demo.sh` **borra los datos de la base** (ventas, productos, clientes,
cortes y usuarios; solo conserva los admin) y la llena con una tienda de ejemplo: nombre, datos
de contacto y leyenda del ticket, 4 usuarios (Pedro desactivado) y sus productos
con imagen, categoría y algunos campos personalizados (uno desactivado y tres
agotados: dos en 0 y uno en negativo que se vendió hoy sin existencias, para ver el
aviso al venderlos), y 5 clientes con descuento. Pregunta antes
de borrar; con `-y` no pregunta. Con
python3 agrega además 14 días de historial: ventas (efectivo, tarjeta o mixto, con
cliente, descuentos y a granel),
devoluciones, entradas de inventario y cortes de caja; hoy queda sin corte para
probar el corte pendiente. Hay siete giros:

| Giro         | Tienda                  | Productos                                   |
|--------------|-------------------------|---------------------------------------------|
| `abarrotes`  | Abarrotes La Esquina    | 20 (5 por kg: jamón, queso, tortilla, …)    |
| `ropa`       | Boutique Valeria        | 14, todos por pieza                         |
| `ferreteria` | Ferretería El Tornillo  | 15 (3 a granel por kg: tornillo, clavo, cemento) |
| `variados`   | Bazar Todo Un Poco      | 15: juguetes, limpieza (escobas), electrónica (bocinas) y 2 a granel por kg |
| `farmacia`   | Farmacia San Rafael     | 15, todos por pieza: medicamentos, curación, bebés |
| `panaderia`  | Panadería La Espiga     | 14 (2 galletas a granel por kg)             |
| `papeleria`  | Papelería El Lápiz      | 14, por pieza; copias e impresiones sin inventario |

```bash
./build/OpenPOS                          # ábrela una vez para que cree/actualice la base
scripts/seed_demo.sh                   # pregunta el giro; usa la base de la app
scripts/seed_demo.sh ferreteria        # ese giro, directo
scripts/seed_demo.sh -y ropa ruta/a/otra/pos.db
```

Cada corrida empieza de cero, así que para cambiar de giro basta con correrlo con
otro. Para agregar productos o un giro nuevo, edita la
tabla del giro en el script: una línea por producto, con categoría, precio y existencias
por kg cuando la unidad es `kg`.

| Usuario   | Contraseña | Rol      |
|-----------|------------|----------|
| `gerente` | `demo123`  | gerente  |
| `carlos`  | `demo123`  | vendedor |
| `ana`     | `demo123`  | vendedor |
| `pedro`   | `demo123`  | vendedor (desactivado: no entra) |

Se puede correr varias veces: no duplica usuarios, productos ni historial, y no reemplaza
imágenes que ya elegiste en la app (pero sí sobrescribe nombre, contacto y
leyenda del ticket de la tienda). Necesita `sqlite3`; para las imágenes, además
`python3` con Pillow y la fuente Noto Color Emoji (sin ellas carga todo lo
demás sin imagen).

## Pruebas

```bash
cmake --build build && ctest --test-dir build
scripts/run_tests.sh   # lo mismo y, si tienes PostgreSQL instalado, también contra una base central desechable
```

Antes de publicar una versión, GitHub corre `scripts/run_tests.sh`
(`.github/workflows/tests.yml`): si una prueba falla, no se publica el instalador ni
el AppImage. Conviene correrlo aquí antes de subir el tag.

Están en `tests/`: base de datos, migración, lo que entra por red desde el
teléfono y el menú web, y que todas las traducciones estén completas. Solo se compilan si está instalado el módulo
Qt6 Test (en Arch viene en `qt6-base`; en Debian/Ubuntu, `qt6-base-dev`).

## Estructura del proyecto

Diagramas de conexiones, casos de uso, secuencias, clases y base de datos: [docs/DOCUMENTACION_TECNICA.md](docs/DOCUMENTACION_TECNICA.md).

```
src/
  models/       Structs simples: User, Product, Sale/SaleItem, ReturnRecord,
                CashCut, StoreConfig.
  database/     DatabaseManager (esquema SQLite) + un Repository por entidad
                (UserRepository, ProductRepository, SaleRepository, ReportRepository,
                StoreConfigRepository). Toda la SQL vive aquí.
  services/     Lógica que no es de UI ni de BD:
                - PasswordUtil: hash PBKDF2-SHA256 + salt por usuario.
                - SessionManager: usuario con sesión activa (singleton).
                - BarcodeGenerator: genera Code39 dibujando barras a mano
                  (sin dependencias externas), para imprimir etiquetas
                  cuando un producto no trae código de barras real.
                - TicketPrinter: arma e imprime/preview el ticket (QPrinter),
                  con logo en blanco y negro.
                - Updater: instala la última versión de GitHub Releases.
                - TelegramService: manda mensajes vía Bot API de Telegram
                  (solo se configura desde la cuenta de Administrador).
                - ScannerServer: recibe códigos de barras desde el teléfono
                  por la red local (ver "Escáner de teléfono").
  ui/           Pantallas: LoginWindow, MainWindow (navegación según permisos),
                SalesWidget (POS), ReturnsWidget, CashCutWidget,
                ProductManagementWidget, UserManagementWidget,
                StoreConfigWidget, AdminLogsWidget.
scripts/        seed_demo.sh: tienda de prueba. update.cmake: actualizar recompilando.
tests/          Pruebas con QtTest (ctest).
docs/           Documentación técnica y sus diagramas (draw.io).
```

## Permisos en el código

Cada acción es un bit de `Perm` (`models/User.h`) y cada rol guarda los suyos en la
tabla `roles`. `MainWindow::buildNavigationForRole()` solo agrega las secciones
permitidas. En el código se revisan con `User::has(Perm::X)`; las acciones con
candado (`needsAuthorization()`) pasan por `Authorization::request()`, que pide el
usuario y la contraseña de quien autoriza. Quién puede administrar a quién está en
`canAssign()`, `canEditRole()` y `canManageUser()`.

## Cómo funciona cada parte clave

**Producto** (`models/Product.h`): id, código de barras (se genera uno único
tipo `750XXXXXXXX` si lo dejas vacío), imagen opcional (se guarda una copia
dentro de la BD, reducida a 400 px como máximo), precio de venta,
`soldByWeight` (por pieza, por peso o por volumen, `models/SaleUnit.h`: a granel se guarda por gramo o
mililitro, se captura y muestra por kg o litro, y al venderlo se ve el total), `trackStock`
opcional, título y descripción opcional.

**Venta**: en `SalesWidget` escaneas o tecleas el código de barras, indicas
cantidad (piezas o gramos), puedes aplicar descuento por línea, y al cobrar se
guarda en `sales` + `sale_items`, se descuenta stock (si se rastrea), y se abre
la vista previa de impresión del ticket con el logo en blanco y negro, nombre
de vendedor, descripción de la tienda y detalle de descuentos.

**Escáner de teléfono** (`services/ScannerServer`): al abrir la app se
levanta un servidor en el puerto **8765** de la red local. La barra de estado
solo dice que está activo y en qué IP; el **código de conexión** no se muestra
ahí. Se ve únicamente en **Configuración → Escáner de teléfono**
(solo administrador), oculto hasta tocar **Mostrar**, junto con la IP local y
el puerto. El código se genera la primera vez y se guarda en
`~/.config/OpenPOS/OpenPOS.conf` (para cambiarlo, borra la línea `key=` de la
sección `[scanner]` y reabre la app).

La app de Android **OpenPOS-App** (repo `OpenPOS-App`) es una tienda completa sin
PC, y con **Conectar con QR** también trabaja con la de esta computadora:

- **Su propia tienda**: al abrirla por primera
  vez se crea la cuenta del administrador (no hay contraseña de fábrica).
  Incluye vender y cobrar (escaneando con la cámara o buscando por nombre,
  productos por pieza o por kilo, cambio), corte de caja (contra lo vendido
  desde el corte anterior), productos (precio, categoría, existencias, foto,
  activo), usuarios con los mismos roles y permisos que en la PC, e impresión
  del ticket en impresoras térmicas Bluetooth (ESC/POS, 58 u 80 mm; se
  emparejan en Ajustes del teléfono y se eligen en **Tienda**). Los datos se
  guardan solo en el teléfono (`tienda.db`): **no** se comparten con la PC ni
  con otros teléfonos, y desinstalar la app puede borrarlos (no hay respaldo propio todavía).
- **Conectada con el QR**, lo que sigue.

Para configurarla, en el POS abre **Configuración → Escáner de teléfono → Mostrar
código QR** (solo el administrador lo ve) y en la app toca **Conectar con QR →
Escanear código QR del POS**: toma la IP, el puerto, el código de conexión y
la **huella** del certificado. También se pueden escribir a mano. Luego
**inicia sesión con tu usuario y contraseña del POS**.

Teléfono y POS hablan por **HTTPS**: todo viaja cifrado, contraseñas
incluidas. No hace falta pagar un certificado: el POS crea el suyo la primera
vez (`scanner-cert.pem` y `scanner-key.pem`, junto a `pos.db`) y el teléfono
solo acepta un POS con esa huella, así que otro equipo en el wifi no puede
hacerse pasar por él. El código de conexión es de 128 bits. Si borras esos
dos archivos o el código, se crean nuevos y hay que volver a escanear el QR
en cada teléfono. El teléfono solo actúa si esa
persona es la que tiene la sesión abierta en esa computadora; si no, muestra
**"No has iniciado sesión en tu lugar de trabajo"** y no deja escanear. Así
nadie escanea, devuelve o suma inventario a nombre de otro. Tras 5 contraseñas
incorrectas seguidas, el POS rechaza intentos durante 30 s. En la computadora
pasa lo mismo al iniciar sesión, autorizar e importar o eliminar la tienda. Si desactivas a alguien que tiene la
sesión abierta en una caja, en unos 30 s esa caja pide que entre otra persona. Las sesiones del
teléfono viven en memoria: al cerrar OpenPOS, los teléfonos vuelven a iniciar
sesión. Ya no se aceptan apps de escáner genéricas ni el modo TCP, porque no
pueden iniciar sesión.

Cada código recibido en modo **Vender** se agrega al ticket abierto en Ventas;
si no existe, se avisa en la barra de estado. Conectada, la app también tiene
(modos arriba de ESCANEAR): **Inventario** (sumar existencias a un
producto que ya existe), **Devolución** (igual que la pantalla Devoluciones,
con aviso por Telegram) y **Foto** (foto del producto, reducida a 400 px).
Todo queda a nombre de la persona con sesión: las devoluciones en su log, y
las entradas de inventario en **Registros → Movimientos de inventario**. **Inventario** y **Foto**
solo aparecen con permiso de editar productos, y el POS los rechaza igual si
alguien los intenta. Si las devoluciones de ese rol piden autorización (como las
del vendedor), se hacen en la caja: en el teléfono no hay quién autorice. En **Vender**, un
código que no existe se avisa en el teléfono como no encontrado. La barra de estado del POS
muestra cada acción hecha desde el teléfono. El flash se prende y apaga con el
botón **Encender flash** dentro de la pantalla de escaneo.

Rutas (ver `services/PhoneApi`), todas con `k=<clave>` y, salvo `/login`,
`t=<token>`: `POST /login` (cuerpo `user=&pass=`), `POST /logout`,
`GET /session`, `GET /search`, `GET /scan`, `GET /product`, `POST /stock`,
`POST /return`, `POST /edit`, `POST /photo` (cuerpo = imagen, máx. 4 MB) y, en
restaurante, `/menu`, `/mesas`, `/mesa…` y `/cocina…`.

Cambiar la contraseña de alguien cierra su sesión en los teléfonos. A las mesas solo entra
quien puede vender, atender o administrar mesas, o cocina. Tras 5 contraseñas malas, nadie
entra desde el teléfono por 30 segundos.

**Menú digital en una tienda** (por ejemplo, una panadería con cafetería que atiende en
mostrador): en **Configuración → Tienda y ticket → Menú digital** marca la casilla,
elige las categorías que salen y escribe el wifi de clientes (o **Usar mi red actual**); se enciende al momento. Si los teléfonos no
entran, usa **Abrir los puertos en el firewall** (abre el 8080 del menú y el 8765 del
escáner y la app; pide la contraseña de administrador). Luego usa **Imprimir QR del menú**. Es el
mismo QR para todas las mesas y solo sirve para consultar: se pide y se paga en caja. El QR lleva la
IP de esa computadora: resérvala en el módem para que no cambie, o habrá que imprimirlo de nuevo.

**Comanda de barra en una tienda**: en **Configuración → Tienda y ticket → Comanda de barra** marca las
categorías que se preparan. Al cobrar, lo de esas categorías sale en un papel aparte con el número de venta; con
**F10** se le pone nombre y notas ("leche de almendra"), y con la casilla **Para llevar** lo dice en grande. Si la barra tiene su propia impresora, elígela en
**Configuración → Impresora**, en cada caja; sin ninguna elegida, sale una vista previa. Si se pierde, **F9** la reimprime: sale marcada como reimpresión.

**Mostrador en un restaurante**: para vender sin mesa, elige **Mostrador** en la lista de mesas de Ventas. Al
cobrar, todo lo del ticket sale en una comanda en la impresora de cocina, para consumir aquí o **Para llevar**.

**A domicilio en un restaurante**: en un ticket de **Mostrador**, usa **Entrega a domicilio** y escribe nombre, teléfono y dirección.
Las coordenadas son opcionales: en Google Maps, clic derecho sobre el lugar y clic en los números para copiarlas. Al cobrar salen el ticket
del cliente y el del repartidor, con los datos de entrega y, si hay coordenadas, un QR que abre el lugar en Maps. La venta se registra
como cobrada al hacerla, también si el repartidor trae el dinero después.

**QR de las mesas**: el enlace sirve mientras no se renueve. En **Mesas → Renovar QR** se
cambian todos a la vez y se imprimen los nuevos; los anteriores dejan de funcionar. El menú
de clientes va por HTTP sin cifrar: usa para ellos un wifi separado del de las cajas, que
solo deje llegar al puerto del menú.

Sin la clave correcta se ignora el código, para que nadie más en el wifi
agregue productos. Los códigos válidos son letras, números, `.`, `_` y `-`
(hasta 64 caracteres). El teléfono y la computadora deben estar en la misma
red; si el puerto está ocupado, la barra de estado lo indica.

**Devoluciones**: `ReturnsWidget` busca la venta por su número y registra lo que
se devuelve: vuelve a inventario o se marca como merma, y **siempre** queda en el
registro de devoluciones (`AdminLogsWidget`). Con Telegram habilitado y
**Devoluciones** marcado en Configuración → Telegram → Qué avisar, además se avisa al chat del
administrador; si el aviso no llega, queda como pendiente y se puede reenviar.
**Cancelar el ticket completo** (botón que sale al encontrar el ticket) devuelve de una vez
todo lo que queda del ticket, también lo cobrado como "Varios": se guarda todo o
nada, con los mismos plazos y permiso que cualquier devolución, y manda un solo aviso.
Al terminar imprime el ticket otra vez, marcado como cancelado y con lo reembolsado;
si después se reimprime, también sale cancelado.

**Telegram** avisa de lo que se marque en Configuración → Telegram → **Qué
avisar**. Al inicio: devoluciones, corte de caja, apertura, entradas y salidas de
efectivo, acciones autorizadas por otro usuario y productos que llegan a su
mínimo o están por caducar. Apagados: cada venta, pedidos nuevos, tickets cancelados y reimpresos, e
inicio de sesión de un administrador (en la computadora o en el teléfono; dice quién, en qué equipo y a qué hora).
Un ticket descartado al cerrar o cambiar de usuario no cuenta como cancelado. El chat puede ser una persona o un grupo: agrega
el bot al grupo y usa su Chat ID, que empieza con `-`. El token se pone en cada
computadora; sin él, esa caja no avisa. Si un aviso falla, el motivo sale en la
barra de estado.

**Corte de caja**: es **por caja (computadora)**, no por usuario. Se abre una
vez contando el fondo y sigue abierta aunque cambie quien cobra. `CashCutWidget`
suma lo de todos desde esa apertura, con lo que vendió cada quien, pide contar
el dinero, muestra la diferencia en tiempo real y guarda el corte en
`cash_cuts` — visible siempre para el administrador en el log global, y
opcionalmente notificado por Telegram. La caja se identifica con `register/id`
de `OpenPOS.conf`; los cortes de versiones anteriores (por usuario) se
conservan. En multi-caja, actualiza todas: lo que cobre una con la versión
anterior no entra en ningún corte nuevo.

**Fiado**: `customers.balance` es lo que debe cada cliente (negativo = a su favor). Lo suben las
ventas con `sales.credit_amount`; lo bajan los renglones de `customer_payments` (abonos,
devoluciones y ajustes), así que el estado de cuenta suma siempre el saldo. Un abono en efectivo
es además una entrada de caja; los de tarjeta y transferencia salen aparte en el corte. Al
devolver una venta fiada, primero baja lo que debe y solo el resto se reembolsa. En las tiendas que
ya existían, el administrador da el permiso **Fiar a clientes** en Usuarios → Roles. En multi-caja,
actualiza todas: una con la versión anterior cuenta lo fiado como efectivo en sus reportes.

**Código de barras / etiquetas**: `BarcodeGenerator::generateCode39()` dibuja
el patrón de barras con `QPainter` sin ninguna librería externa (tabla Code39
completa), así que puedes imprimir etiquetas para productos que no traen
código de barras de fábrica.

**Crear y editar productos**: en Productos, la tabla usa toda la ventana. **Nuevo producto**, o un clic en
uno de la tabla, abre el mismo formulario a la derecha. Lo que pocos productos usan (descripción, compuesto,
mayoreo, garantía y campos personalizados) está en **Más opciones**; el historial, importar y exportar, en **Más**. El buscador deja a la vista los que coinciden
por nombre o código; Enter, o el lector, abre el producto.

**Venta por peso o por volumen:** en Productos, **Tipo de venta** ofrece *Por pieza*, *Por peso (kg)* y *Por volumen (L)*.
Por volumen, el precio, el costo y las existencias se capturan por litro, y al vender se pide la cantidad (en kg o g, en L o ml) o el importe.
En el CSV, la columna **Por peso** dice `Sí`, `No` o `Litros`.

**Báscula:** en **Configuración → Báscula** elige el modelo y el puerto (por computadora) y usa **Probar báscula**. Al vender
por kg, el peso entra solo y se acepta cuando se detiene, con el producto todavía encima; si escribes el peso o el importe, manda lo escrito.
La báscula debe estar en kg. Las CAS llevan el tipo ECR que dice su nombre en la lista (en la PD-II: enciéndela con TARE apretado,
cámbialo con TARE y guárdalo con ZERO). La velocidad normal es 9600; algunas Torrey por USB usan 115200. En Linux, si tu usuario no tiene permiso
para el puerto, ahí mismo sale **Dar permiso**: pide la contraseña de administrador, lo agrega al grupo `uucp` (Arch) o `dialout` (Debian y Ubuntu),
y cuenta al cerrar sesión y volver a entrar.

**Servicios y otros productos sin inventario:** deja sin marcar **Controlar inventario**. Se venden siempre, y ni las ventas
ni las devoluciones mueven sus existencias; no salen en Entrada/Salida de inventario ni en el reporte de inventario. Al
actualizar, la casilla se marca sola en los productos que ya tenían existencias, para que se sigan contando.

**Caducidades y lotes:** marca **Caduca** en el producto (necesita **Controlar inventario**) y con cuántos días de anticipación
avisar. Desde entonces la Entrada de inventario pide su fecha y, si quieres, el número de lote. En **Productos → Más →
Caducidades** está lo vencido, lo que vence pronto y las existencias sin fecha; ahí se corrige un lote o se da de baja. El
aviso sale una vez al día en cada caja, a quien puede editar productos, y por Telegram con la opción de inventario. Al vender no se pregunta el
lote: `LotRepository` calcula lo que queda de cada uno suponiendo que primero sale lo que vence antes. Lo que entra desde el
teléfono, al editar el producto o al importar queda sin fecha hasta que se le ponga. Al agregar al ticket un producto con
piezas vencidas, la caja pide revisar la fecha del empaque: el código de barras es el mismo en todos los lotes.
Si llegan piezas con distintas fechas, **+ fecha** agrega otro renglón del mismo producto en la misma entrada.

**Etiquetas de lote** (opcional, para llevar la cuenta exacta): en Caducidades, elige el lote y **Etiquetas del lote**. Llevan la
fecha y un código propio (`LOTE` y su número) que sirve en Ventas, Devoluciones, Salida de inventario y el teléfono: la caja
descuenta de ese lote y avisa solo si esa pieza ya venció. Lo devuelto regresa a su lote. También funcionan sin conexión.

**Qué resurtir** (en Estadísticas): cuánto pedir de cada producto para cubrir los días que elijas. Es lo vendido por día en las
fechas de arriba × esos días + el mínimo − lo que hay, y se guarda en CSV. Cuenta lo que salió dentro de un compuesto; solo
incluye productos con **Controlar inventario**. Lo ya encargado al proveedor no lo sabe.
Sale agrupado por proveedor, con su teléfono y lo que cuesta surtirse con cada uno.

**Copiar pedido**, en cada uno, lo deja listo para pegarlo en WhatsApp (productos y cantidades, sin costos).

**Proveedores** (sección propia; se puede apagar en Configuración): nombre, teléfono y notas, y **Hacer pedido**. Se elige en el formulario de cada producto, o para
varios a la vez: márcalos en la tabla y usa Más → **Asignar proveedor a los marcados**. Borrar un proveedor no borra sus productos.

**Hacer pedido** abre una ventana con lo que falta de ese proveedor: lo que está en 0, en su mínimo o por acabarse. Propone
cuánto pedir según lo vendido en 30 días y lo cambias por producto; en 0 no se incluye. Se guarda como documento con tabla
(`.odt`, para LibreOffice o Word) o como hoja de cálculo (`.ods`, `.xlsx` de Excel o `.csv`), o se copia para WhatsApp. OpenPOS no lo envía ni recuerda lo ya pedido.

**Lo que incluye un producto compuesto** se ve en Ventas, bajo su nombre en el ticket en pantalla. Para que también salga
impreso, márcalo en Configuración → Impresora (por computadora; viene apagado). Al reimprimir salen los componentes actuales.

**Agradecer a OpenPOS** al final del ticket, con el enlace para descargarlo, también se marca ahí (por computadora; viene apagado).

**Entradas y salidas de inventario**: en Productos, **Entrada de inventario** suma
existencias (busca o escanea cada producto y pon la cantidad) y **Salida de
inventario** arma un ticket con lo que sale sin venderse, con motivo obligatorio y
comprobante impreso opcional. Cada una lleva un folio. Un producto compuesto mueve
también sus componentes, como en una venta. **Historial de inventario**
(también en Registros) muestra quién movió qué, cuánto, cuándo y por qué, e incluye
los cambios de existencias hechos al editar o importar productos. Necesitan el
permiso de editar productos. Las ventas y devoluciones no se repiten ahí, ni las
existencias iniciales de un producto nuevo.

**Registros → Ventas y Devoluciones**: con doble clic, o con **Ver ticket y
comparar**, se abre el ticket original completo y, al lado, cada producto con lo
vendido, lo devuelto, lo pagado y lo reembolsado. En rojo, lo que no cuadra (se
devolvió de más o no está en el ticket).

**Etiquetas en serie**: en Productos, marca la casilla de cada producto y usa
**Imprimir etiquetas**: cuántas de cada uno, qué datos llevan, su tamaño y el de
la hoja. Para exhibición pueden llevar la foto del producto,
una imagen general igual en todas (un logo) y un fondo propio. El producto resaltado en la
lista es el que se ve en **Diseño**; clic en otro para cambiarlo. Ahí arrastras cada
parte para moverla y jalas su esquina para cambiarle el tamaño; se recuerda en esa
computadora. Hay plantillas ya hechas (`Ready`, en `LabelDialog.cpp`) y puedes guardar las
tuyas. `LabelPrinter` las acomoda en cuadrícula, sin pasarse de los márgenes.

**Eliminar varios productos**: márcalos igual y usa **Eliminar marcados**. Los que tienen ventas u otro
historial no se borran: se ofrece desactivarlos.

## Pendientes antes de producción

1. **Impresora térmica**: se elige en **Configuración →
   Impresora**, con el ancho del rollo (80, 58 mm u otro), y el ticket sale directo.
   Se imprime con el controlador del sistema: el corte de papel se activa en las
   opciones de ese controlador. El cajón de dinero conectado a esa impresora se
   abre en cada cobro con efectivo, y en cada entrada, salida o reembolso en efectivo, si se marca
   ahí mismo (son dos casillas; comando ESC/POS). En esos cobros el ticket va junto con la
   orden del cajón, directo a la impresora y sin el controlador, para no hacer esperar: el
   corte lo manda OpenPOS. **Detectar** encuentra el pin del cajón (2 o 5); sin elegirlo, la
   orden va a los dos.
   La comanda de barra (tienda) y la de cocina (restaurante) pueden tener ahí su propia
   impresora y su ancho. La de etiquetas y la de tarjetas
   con QR también se eligen ahí, pero siempre abren la vista previa.
2. **Validación de permisos "en profundidad"**: ahora mismo la navegación
   oculta las secciones no permitidas, pero si quieres blindarlo más (por si
   alguien manipula la UI), conviene revalidar el rol también dentro de cada
   repositorio antes de escribir en la BD.
3. **Backups**: se hacen al actualizar, en cada corte de caja y al cerrar OpenPOS (ver
   "Actualizar").
4. El logo del ticket se guarda como ruta de archivo, no dentro de la base.

# Licencia

Copyright (C) 2026 josyrus

OpenPOS es software libre: puedes redistribuirlo y modificarlo bajo los términos de la
[Licencia Pública General de GNU](LICENSE), versión 3 o (a tu elección) cualquier versión
posterior, publicada por la Free Software Foundation (GPL-3.0-or-later).

Quien distribuya OpenPOS o una versión modificada debe entregar también su código fuente
bajo la misma licencia: no se puede convertir en software cerrado. Se distribuye sin
ninguna garantía. Las tecnologías de terceros y sus licencias están en `CREDITOS.txt`.
