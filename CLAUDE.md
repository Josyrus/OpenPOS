# OpenPOS

Punto de venta de escritorio en Qt6 / C++17. Un solo ejecutable (`OpenPOS`); los datos viven en
`~/.local/share/OpenPOS` (Linux) o `%LOCALAPPDATA%/OpenPOS` (Windows), no en `build/`.

## Arquitectura (capas, en `src/`)
- `ui/` — widgets Qt (MainWindow, SalesWidget, CashCutWidget, TablesWidget...). `Theme` + `resources/style.qss`.
- `services/` — lógica e integraciones: SessionManager (sesión/permisos), TicketPrinter, TelegramService,
  ProductCsv, BarcodeGenerator, ScannerServer (QSslServer HTTPS, teléfono como escáner), MenuServer
  (QTcpServer, menú del restaurante), PhoneApi/CustomerApi (endpoints de esos servidores), TlsIdentity, ServerEncryption.
- `database/` — un Repository por entidad + `DatabaseManager` (singleton de conexión y migraciones).
- `models/` — structs simples (Product, Sale, User, Customer, Restaurant, StoreConfig).
- La UI llama a los repositorios directamente; las capas no son estrictas.
- Frontend web para teléfonos: `resources/web/` (app.js, games.js, i18n.js, i18n/*.js), embebido vía `resources/resources.qrc`.

## Base de datos
- Local: SQLite (`pos.db`). Multi-caja: PostgreSQL central con TLS (certificado fijado).
- Offline-first: cada caja guarda copia de productos/usuarios/config; las ventas quedan pendientes y se sincronizan.
- Todo SQL debe correr igual en SQLite y PostgreSQL.
- Cambios de esquema: subir `SchemaVersion` y agregar un bloque `if (version < N)` al final de `DatabaseManager::migrate()`;
  no editar los pasos anteriores. Solo agregar: puede haber cajas con la versión anterior.

## Comandos
- Compilar: `cmake -S . -B build && cmake --build build`
- Pruebas: `ctest --test-dir build` (tests en `tests/`; `OPENPOS_TEST_PG="host:puerto:base:usuario"` para PostgreSQL)
- Traducciones tras cambiar textos: `cmake --build build --target update_translations`
- Datos demo: `scripts/seed_demo.sh`, `scripts/seed_restaurant.sh`
- Empaquetado: `.github/workflows/` (AppImage, instalador Windows), `packaging/windows/OpenPOS.iss`

## Convenciones
- Código y comentarios en español. Los textos de UI no van en el código: van claves `seccion_nombre` en inglés, como en la app
  de Android (`QObject::tr("common_cancel")`), y su texto en `translations/openpos_{es,en,pt,fr,zh_CN}.ts`; los del menú web, en `resources/web/i18n/`.
- Toda tecnología de terceros nueva se agrega a `CREDITOS.txt`.
- Versión en `VERSION` (la leen CMake y el instalador).

## No leer (generado, vendor o binario)
`resources/web/vendor/`, `src/third_party/`, `build/`, `resources/icons/`.
