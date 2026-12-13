# Actualiza OpenPOS desde el repo público (el remoto "origin" de este clon) y recompila.
# Uso, igual en Windows, Linux y macOS (desde cualquier carpeta):
#     cmake -P scripts/update.cmake
# Cierra OpenPOS antes: la base se respalda copiando el archivo, y Windows no deja
# reemplazar OpenPOS.exe mientras está abierto.
# Los datos no se tocan; el respaldo queda en <carpeta de datos>/OpenPOS/backups (los 10 más recientes).
cmake_minimum_required(VERSION 3.19)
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

git(_ fetch --quiet)
git(head rev-parse HEAD)
git(upstream rev-parse "@{u}")
if(head STREQUAL upstream AND EXISTS "${ROOT}/build/CMakeCache.txt")
    message("Ya estás en la última versión.")
    return()
endif()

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

if(EXISTS "${DATA}/pos.db")
    string(TIMESTAMP stamp "%Y-%m-%d-%H%M%S")
    set(backup "${DATA}/backups/pos-${stamp}.db")
    configure_file("${DATA}/pos.db" "${backup}" COPYONLY)
    message("Respaldo: ${backup}")
    file(GLOB backups "${DATA}/backups/pos-*.db")
    list(SORT backups) # el nombre lleva fecha y hora: el orden es cronológico
    list(LENGTH backups n)
    while(n GREATER 10)
        list(POP_FRONT backups oldest)
        file(REMOVE "${oldest}")
        math(EXPR n "${n} - 1")
    endwhile()
endif()

git(_ merge --ff-only "@{u}")
execute_process(COMMAND "${CMAKE_COMMAND}" -S "${ROOT}" -B "${ROOT}/build" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_COMMAND}" --build "${ROOT}/build" --config Release --parallel COMMAND_ERROR_IS_FATAL ANY)
git(version log -1 "--format=%h %s")
message("Actualizado a: ${version}. Vuelve a abrir OpenPOS.")
