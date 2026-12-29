#pragma once
#include <QString>

// Registro de errores: un archivo de texto con los avisos del programa y, si se cierra por un error, dónde pasó.
// Se guarda desde Configuración → Ayuda para mandarlo a soporte; no sale solo de la computadora.
namespace ErrorLog {
void install(const QString &file, const QString &version); // una vez, al arrancar
QString path();
}
