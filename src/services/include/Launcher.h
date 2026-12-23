#pragma once
#include <QString>

// Cómo se abre OpenPOS en esta computadora: acceso directo e inicio automático. Linux y Windows.
namespace Launcher {
QString runningAppImage(); // el AppImage abierto; vacío si no se abrió desde uno
QString program();         // lo que hay que abrir: el AppImage o el ejecutable
// Linux: OpenPOS.desktop en el menú de aplicaciones. Windows: acceso directo en el escritorio. false si no se pudo.
bool createShortcut(const QString &program);
bool autostart(); // solo si abre este programa: si se movió, sale apagado y al encenderlo se corrige
bool setAutostart(bool on, const QString &program);
}
