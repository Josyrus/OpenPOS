#pragma once
#include <QColor>
#include <QIcon>
#include <QStringList>

class QPushButton;
class QWidget;

// Tema global: style.qss trae fichas (@accent@, @surface@…) y aquí se cambian por los colores del tema elegido.
namespace Theme {
QStringList names();                    // en el orden del menú de Configuración
QString label(const QString &name);     // el nombre en el idioma de la pantalla
QString current();                      // el guardado en esta computadora
void apply(const QString &name);        // paleta + hoja de estilo de toda la app; lo guarda
bool dark();                            // modo oscuro, aparte del color; por computadora
void setDark(bool on);                  // lo guarda y vuelve a aplicar el tema
QColor color(const QString &token, const QString &theme = current()); // lo que se dibuja a mano (tarjetas, barras)
QIcon icon(const QString &name);        // ícono de resources/icons; se vuelve a pintar con el tema vigente al cambiarlo
// Botón que puede llevar color: "danger" (rojo) siempre; "success" (cantidad), "warning" (descuento), "customer" (cliente)
// y "order" (pedido) solo si lo trae el tema personalizado; si no, se ven como un botón normal. El ícono sigue al texto.
void tint(QPushButton *button, const char *kind, const QString &iconName);
void makeDanger(QPushButton *button);   // rojo con el bote de basura blanco
void makeDelete(QPushButton *button, QWidget *scope); // rojo, y Supr lo pulsa con el foco dentro de scope
// Texto corto con un botón ⓘ que muestra la explicación completa: al pasar el mouse, con clic o con el teclado.
QWidget *help(const QString &brief, const QString &full);
QWidget *filterMark();                  // embudo que señala los filtros que van a su lado; no se pulsa
// Advertencia antes de borrar: mismo tamaño y forma en toda la app. Esc o Cancelar: false. action: texto del botón rojo.
bool confirmDelete(QWidget *parent, const QString &title, const QString &text, const QString &action = QString());

// Tema personalizado: un archivo .opostema (ver ThemeFile) que solo cambia colores. Se guarda una copia por computadora.
extern const char *const Custom;        // su nombre en names()/current(): "Personalizado"
QString loadCustom(const QString &path); // lo revisa, lo guarda y lo aplica; devuelve el error, o vacío
QString customName();                   // el "nombre" del archivo cargado; vacío si no hay
// Lo que manda cada respuesta al teléfono: "#acento 0|1", y con tema personalizado "#fondo #superficie #texto #secundario #borde".
QByteArray posHeader();
} // namespace Theme
