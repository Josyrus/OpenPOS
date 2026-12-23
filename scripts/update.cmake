# Actualiza OpenPOS a la última versión publicada (el tag vX.Y.Z más alto del remoto "origin", el mismo de
# su Release en GitHub) y recompila. Lo que esté en main sin publicar no se baja.
# Uso, igual en Windows, Linux y macOS (desde cualquier carpeta):
#     cmake -P scripts/update.cmake
# Es para quien compila su copia: el botón Configuración de tienda → Actualizar instala lo ya compilado de Releases.
# Sirve con la app abierta: el respaldo lo hace la app misma (OpenPOS --backup) y en Windows el .exe abierto se
# renombra para poder reemplazarlo.
# Los datos no se tocan. Antes se respalda la base en uso (la central si está configurada) en
# <carpeta de datos>/OpenPOS/backups: pos-*.db o central-*.db, los 10 más recientes de cada uno
# (más los que tengan un archivo <respaldo>.hold al lado, que nunca se borran).
cmake_minimum_required(VERSION 3.21)
get_filename_component(ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

find_program(GIT git)
if(NOT GIT)
    message(FATAL_ERROR "Falta git: instálalo para poder actualizar.")
endif()

# git <args> en la carpeta del proyecto; si falla, se detiene todo. La salida queda en <out>.
function(git out)
    execute_process(COMMAND "${GIT}" ${ARGN} WORKING_DIRECTORY "${ROOT}"
                    OUTPUT_VARIABLE o OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
    set(${out} "${o}" PARENT_SCOPE)
endfunction()

execute_process(COMMAND "${GIT}" rev-parse --git-dir WORKING_DIRECTORY "${ROOT}"
                RESULT_VARIABLE notRepo OUTPUT_QUIET ERROR_QUIET)
if(notRepo)
    message(FATAL_ERROR "Esta carpeta no es un clon de git: clona el repo público primero.")
endif()
git(dirty status --porcelain --untracked-files=no)
if(dirty)
    message(FATAL_ERROR "Hay cambios locales sin guardar: haz commit o 'git stash' antes de actualizar.\n${dirty}")
endif()

git(_ fetch --tags --force --quiet)
file(STRINGS "${ROOT}/VERSION" before LIMIT_COUNT 1)
git(tags tag --list "v*" --sort=-v:refname)
string(REPLACE "\n" ";" tags "${tags}")
list(FILTER tags INCLUDE REGEX "^v[0-9]+\\.[0-9]+\\.[0-9]+$") # sin preliminares (v1.2.0-beta)
if(NOT tags)
    message(FATAL_ERROR "El repo no tiene versiones publicadas (tags vX.Y.Z).")
endif()
list(GET tags 0 tag)
string(SUBSTRING "${tag}" 1 -1 latest)
# Igual o más nueva (p. ej. un clon de desarrollo adelante de la última publicada): no se baja de versión.
if(NOT latest VERSION_GREATER before AND EXISTS "${ROOT}/build/CMakeCache.txt")
    message("Ya estás en la última versión (${before}; la última publicada es ${latest}).")
    return()
endif()
message("Versión nueva publicada: ${latest} (instalada: ${before}).")

# Misma carpeta que usa la app (QStandardPaths::GenericDataLocation + /OpenPOS).
if(CMAKE_HOST_WIN32)
    file(TO_CMAKE_PATH "$ENV{LOCALAPPDATA}/OpenPOS" DATA)
elseif(CMAKE_HOST_APPLE)
    set(DATA "$ENV{HOME}/Library/Application Support/OpenPOS")
elseif(NOT "$ENV{XDG_DATA_HOME}" STREQUAL "")
    set(DATA "$ENV{XDG_DATA_HOME}/OpenPOS")
else()
    set(DATA "$ENV{HOME}/.local/share/OpenPOS")
endif()

# El ejecutable actual (aún sin actualizar): MSVC lo deja en build/Release, MinGW/Ninja, Linux y macOS en build/.
foreach(exe "${ROOT}/build/Release/OpenPOS.exe" "${ROOT}/build/OpenPOS.exe" "${ROOT}/build/OpenPOS")
    if(EXISTS "${exe}")
        set(EXE "${exe}")
        break()
    endif()
endforeach()

if(EXE)
    # La app sabe respaldar la base central y copiar pos.db de forma segura aunque esté abierta.
    execute_process(COMMAND "${EXE}" --backup "${DATA}/backups" COMMAND_ERROR_IS_FATAL ANY)
elseif(EXISTS "${DATA}/pos.db") # todavía no compilada: sin la app no hay base central configurada que respaldar
    string(TIMESTAMP stamp "%Y-%m-%d-%H%M%S")
    configure_file("${DATA}/pos.db" "${DATA}/backups/pos-${stamp}.db" COPYONLY)
    message("Respaldo: ${DATA}/backups/pos-${stamp}.db")
endif()
foreach(kind pos central)
    file(GLOB backups "${DATA}/backups/${kind}-*.db")
    list(SORT backups) # el nombre lleva fecha y hora: el orden es cronológico
    # Retención legal: un respaldo con <archivo>.hold al lado nunca se borra ni cuenta entre los 10.
    foreach(b IN LISTS backups)
        if(EXISTS "${b}.hold")
            list(REMOVE_ITEM backups "${b}")
        endif()
    endforeach()
    list(LENGTH backups n)
    while(n GREATER 10)
        list(POP_FRONT backups oldest)
        file(REMOVE "${oldest}")
        math(EXPR n "${n} - 1")
    endwhile()
endforeach()

git(_ checkout --quiet "${tag}") # queda en el tag (detached HEAD): la siguiente vez se pasa al siguiente
# Windows no deja reemplazar un .exe abierto pero sí renombrarlo: así se compila aunque OpenPOS siga abierto.
set(renamed "")
if(CMAKE_HOST_WIN32 AND EXE)
    string(REGEX REPLACE "\\.exe$" ".old.exe" old "${EXE}")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E rm -f "${old}" RESULT_VARIABLE _) # el de la vez pasada, si ya se cerró
    file(RENAME "${EXE}" "${old}" RESULT r) # si falla, la compilación dirá que el archivo está en uso
    if(r EQUAL 0)
        set(renamed "${old}")
    endif()
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -S "${ROOT}" -B "${ROOT}/build" RESULT_VARIABLE failed)
if(NOT failed)
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${ROOT}/build" --config Release --parallel 2 RESULT_VARIABLE failed) # sin número, make abre trabajos sin límite y agota la memoria
endif()
if(failed)
    if(renamed AND NOT EXISTS "${EXE}")
        file(RENAME "${renamed}" "${EXE}") # que OpenPOS siga abriendo con la versión anterior
    endif()
    message(FATAL_ERROR "No se pudo compilar la versión nueva. El código ya se actualizó: corrige el error y vuelve a correr este script.")
endif()
file(STRINGS "${ROOT}/VERSION" version LIMIT_COUNT 1)
message("Actualizado a: versión ${version} (antes ${before}). Vuelve a abrir OpenPOS.")
