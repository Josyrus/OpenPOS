#pragma once
#include <QColor>
#include <QIcon>
#include <QStringList>

// Tema global: style.qss trae fichas (@accent@, @surface@…) y aquí se cambian por los colores del tema elegido.
namespace Theme {
QStringList names();                    // en el orden del menú de Configuración
QString current();                      // el guardado en esta computadora
void apply(const QString &name);        // paleta + hoja de estilo de toda la app; lo guarda
bool dark();                            // modo oscuro, aparte del color; por computadora
void setDark(bool on);                  // lo guarda y vuelve a aplicar el tema
QColor color(const QString &token, const QString &theme = current()); // lo que se dibuja a mano (tarjetas, barras)
QIcon icon(const QString &name);        // ícono de resources/icons; se vuelve a pintar con el tema vigente al cambiarlo
} // namespace Theme
