#!/usr/bin/env bash
# Corre todas las pruebas ya compiladas en build/ (o en la carpeta indicada): ctest y, si PostgreSQL está instalado,
# DatabaseTest y MigrationTest contra un servidor desechable. No toca tus datos ni tu PostgreSQL. REQUIRE_PG=1: sin él, falla.
#   cmake -S . -B build && cmake --build build && scripts/run_tests.sh
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
BUILD=${1:-build}
TMP=$(mktemp -d)
PGBIN=
stop() { [[ -z "$PGBIN" ]] || "$PGBIN/pg_ctl" -D "$TMP/pg" -m immediate stop >/dev/null 2>&1 || true; rm -rf "$TMP"; }
trap stop EXIT
# Carpetas propias: contra PostgreSQL, las pruebas usan la copia local y la configuración de la app.
export XDG_DATA_HOME=$TMP/data XDG_CONFIG_HOME=$TMP/config QT_QPA_PLATFORM=offscreen
mkdir -p "$XDG_DATA_HOME" "$XDG_CONFIG_HOME"

ctest --test-dir "$BUILD" --output-on-failure

# Debian y Ubuntu no ponen initdb en el PATH.
initdb=$(command -v initdb || ls /usr/lib/postgresql/*/bin/initdb 2>/dev/null | sort -V | tail -1 || true)
if [[ -z "$initdb" ]]; then
    echo "PostgreSQL no está instalado: no se probó la base central." >&2
    [[ -z "${REQUIRE_PG:-}" ]]
    exit
fi
PGBIN=$(dirname "$initdb")
PORT=${PGTEST_PORT:-54329}
"$PGBIN/initdb" -D "$TMP/pg" -U openpos -A trust -E UTF8 --locale=C >/dev/null
openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj /CN=openpos-pruebas -keyout "$TMP/pg/server.key" -out "$TMP/pg/server.crt" 2>/dev/null
chmod 600 "$TMP/pg/server.key"
printf 'hostssl all all 127.0.0.1/32 trust\n' > "$TMP/pg/pg_hba.conf" # MigrationTest revisa que sin cifrar no se entre
"$PGBIN/pg_ctl" -D "$TMP/pg" -l "$TMP/pg.log" -w -o "-p $PORT -c ssl=on -c listen_addresses=127.0.0.1 -c unix_socket_directories=''" start >/dev/null \
    || { cat "$TMP/pg.log" >&2; exit 1; }
for t in DatabaseTest MigrationTest; do # cada una en una base vacía
    db=$(tr '[:upper:]' '[:lower:]' <<< "$t")
    "$PGBIN/createdb" -h 127.0.0.1 -p "$PORT" -U openpos "$db"
    echo "== $t contra PostgreSQL"
    OPENPOS_TEST_PG="127.0.0.1:$PORT:$db:openpos" "$BUILD/$t"
done
