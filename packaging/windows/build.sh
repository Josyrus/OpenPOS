#!/usr/bin/env bash
# Lo corre .github/workflows/windows-installer.yml dentro de MSYS2 UCRT64: compila este código y deja en
# build-win/OpenPOS el programa con todas sus DLLs, listo para que OpenPOS.iss lo empaque.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.."
B=build-win/OpenPOS

# qt6-svg: los íconos son SVG. qt6-serialport: báscula. qt6-tools: traducciones (Idioma). postgresql: trae libpq.dll para el driver QPSQL (base central).
pacman -S --needed --noconfirm mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,qt6-base,qt6-svg,qt6-serialport,qt6-tools,openssl,zlib,postgresql,qtkeychain,zxing-cpp}
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target OpenPOS --parallel
rm -rf "$B" && mkdir -p "$B"
cp build/OpenPOS.exe "$B/"

# La PC destino no tiene MSYS2: copiar las DLLs y los plugins junto al .exe.
WINDEPLOYQT=$(command -v windeployqt6 windeployqt-qt6 windeployqt /ucrt64/share/qt6/bin/windeployqt.exe 2>/dev/null | head -1)
[[ -n "$WINDEPLOYQT" ]] || { echo "No se encontró windeployqt." >&2; exit 1; }
"$WINDEPLOYQT" --release --no-translations --no-system-d3d-compiler --no-opengl-sw "$B/OpenPOS.exe"
# Solo SQLite y PostgreSQL: los otros drivers arrastrarían DLLs (MySQL, ODBC...) que la app no usa.
find "$B/sqldrivers" -name '*.dll' ! -name qsqlite.dll ! -name qsqlpsql.dll -delete
# Qt carga libssl en tiempo de ejecución (HTTPS del escáner): ldd no la ve.
# Glob: el número cambia con la versión mayor de OpenSSL (3 → 4 en MSYS2).
cp /ucrt64/bin/libssl-*-x64.dll "$B/"

# windeployqt no copia el runtime de MinGW, OpenSSL ni libpq: copiar cada DLL de /ucrt64 que pida
# el .exe o un plugin, hasta que no falte ninguna. maxdepth 2: el .exe y los plugins.
while :; do
    missing=$( { find "$B" -maxdepth 2 \( -name '*.exe' -o -name '*.dll' \) -print0 | xargs -0 ldd || true; } \
        | awk 'tolower($3) ~ /^\/ucrt64\// {print $3}' | sort -u \
        | while read -r dll; do [[ -e "$B/$(basename "$dll")" ]] || echo "$dll"; done)
    [[ -z "$missing" ]] && break
    cp $missing "$B/"
done

for f in OpenPOS.exe sqldrivers/qsqlite.dll sqldrivers/qsqlpsql.dll libpq.dll imageformats/qsvg.dll imageformats/qjpeg.dll; do
    [[ -e "$B/$f" ]] || { echo "Falta $f en $B: no se puede empacar." >&2; exit 1; }
done
compgen -G "$B/libcrypto-*-x64.dll" >/dev/null || { echo "Falta libcrypto en $B." >&2; exit 1; }
echo "OpenPOS compilado en $B"
