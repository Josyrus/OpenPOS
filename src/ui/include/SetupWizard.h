#pragma once
#include <QString>

// Bienvenida, mientras no haya administrador: una tienda nueva en cinco pasos cortos, o una que ya se tenía (un archivo guardado o la base
// central). Nada se escribe en la base hasta el último paso: cerrarla a medias la deja como estaba.
namespace SetupWizard {
enum class Result {
    Cancelled, // la cerraron: salir
    Ready,     // tienda creada y con la sesión del administrador abierta
    Restart    // cambió la base: hay que volver a abrir OpenPOS
};
Result run(QString *productsCsv); // productsCsv: el archivo que eligió para importar, o vacío; se importa ya con la ventana principal abierta
} // namespace SetupWizard
