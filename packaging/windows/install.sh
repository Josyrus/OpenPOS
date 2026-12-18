#!/usr/bin/env bash
# Lo corre el instalador de Windows (OpenPOS.iss) dentro de MSYS2 UCRT64, en la PC destino:
# instala compilador, Qt, OpenSSL, libpq y git; clona el repo en <carpeta>/OpenPOS y lo compila
# en <carpeta>/OpenPOS/build. Si ya estaba clonado, actualiza con scripts/update.cmake (respalda la base).
# Uso: install.sh <carpeta> <url del repo>
set -euo pipefail
# Copia de la salida en C:\msys64\tmp\openpos-install.log: la consola se cierra y en CI no se ve.
exec > >(tee /tmp/openpos-install.log) 2>&1
# La consola se cierra al terminar: si algo falla, esperar a que se lea el error (en CI no hay quien presione Enter).
trap 'echo; echo "ERROR: la instalación falló (ver arriba)."; [[ -n "${CI:-}" ]] || read -rp "Presiona Enter para cerrar."' ERR
DIR="$(cygpath -u "$1")/OpenPOS"
B="$DIR/build"

# qt6-svg: los íconos son SVG. qt6-tools: traducciones (Idioma). postgresql: trae libpq.dll para el driver QPSQL (base central).
pacman -S --needed --noconfirm git mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,qt6-base,qt6-svg,qt6-tools,openssl,postgresql,qtkeychain,zxing-cpp}

if [[ -d "$DIR/.git" ]]; then
    cmake -P "$DIR/scripts/update.cmake"
else
    git clone "$2" "$DIR"
    # La última versión publicada (tag vX.Y.Z más alto), no lo que esté en main: igual que scripts/update.cmake.
    TAG=$(git -C "$DIR" tag --list 'v*' --sort=-v:refname | grep -E '^v[0-9]+\.[0-9]+\.[0-9]+$' | head -1 || true)
    [[ -z "$TAG" ]] || git -C "$DIR" checkout --quiet "$TAG"
    cmake -S "$DIR" -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build "$B" --target OpenPOS --parallel 2
fi

# Que build/OpenPOS.exe abra desde un acceso directo, sin MSYS2 en el PATH: copiar ahí sus DLLs y plugins.
WINDEPLOYQT=$(command -v windeployqt6 windeployqt-qt6 windeployqt /ucrt64/share/qt6/bin/windeployqt.exe 2>/dev/null | head -1)
[[ -n "$WINDEPLOYQT" ]] || { echo "No se encontró windeployqt." >&2; exit 1; }
"$WINDEPLOYQT" --release --no-translations --no-system-d3d-compiler --no-opengl-sw "$B/OpenPOS.exe"
# Solo SQLite y PostgreSQL: los otros drivers arrastrarían DLLs (MySQL, ODBC...) que la app no usa.
find "$B/sqldrivers" -name '*.dll' ! -name qsqlite.dll ! -name qsqlpsql.dll -delete
# Qt carga libssl en tiempo de ejecución (HTTPS del escáner): ldd no la ve.
# Glob: el número cambia con la versión mayor de OpenSSL (3 → 4 en MSYS2).
cp /ucrt64/bin/libssl-*-x64.dll "$B/"

# windeployqt no copia el runtime de MinGW, OpenSSL ni libpq: copiar cada DLL de /ucrt64 que pida
# el .exe o un plugin, hasta que no falte ninguna. maxdepth 2: el .exe y los plugins, no CMakeFiles.
while :; do
    missing=$( { find "$B" -maxdepth 2 \( -name '*.exe' -o -name '*.dll' \) -print0 | xargs -0 ldd || true; } \
        | awk 'tolower($3) ~ /^\/ucrt64\// {print $3}' | sort -u \
        | while read -r dll; do [[ -e "$B/$(basename "$dll")" ]] || echo "$dll"; done)
    [[ -z "$missing" ]] && break
    cp $missing "$B/"
done

for f in OpenPOS.exe sqldrivers/qsqlite.dll sqldrivers/qsqlpsql.dll libpq.dll imageformats/qsvg.dll; do
    [[ -e "$B/$f" ]] || { echo "Falta $f en $B: la instalación quedó incompleta." >&2; exit 1; }
done
compgen -G "$B/libcrypto-*-x64.dll" >/dev/null || { echo "Falta libcrypto en $B." >&2; exit 1; }
echo "OpenPOS compilado en $B"
