#pragma once
#include <QColor>
#include <QIcon>
#include <QStringList>

class QCompleter;
class QPainter;
class QPushButton;
class QRect;
class QStyle;
class QWidget;

// Tema global: style.qss trae fichas (@accent@, @surface@…) y aquí se cambian por los colores del tema elegido.
namespace Theme {
QStringList names();                    // en el orden del menú de Configuración
QString label(const QString &name);     // el nombre en el idioma de la pantalla
QString current();                      // el guardado en esta computadora
void apply(const QString &name);        // paleta + hoja de estilo de toda la app; lo guarda
bool dark();                            // modo oscuro, aparte del color; por computadora
void setDark(bool on);                  // lo guarda y vuelve a aplicar el tema
// Diseño: la forma (esquinas, bordes, color de la barra superior), aparte del color. Los cambios van en resources/designs/.
QStringList designs();                  // en el orden del menú de Configuración; el primero es el de fábrica
QString designLabel(const QString &name);
QString design();                       // el guardado en esta computadora
void setDesign(const QString &name);    // lo guarda y vuelve a aplicar el tema
QStyle *createStyle();                  // Fusion con los íconos y el marco de foco de la app; lo demás lo da style.qss
// Fondo del diseño Glassmorfismo: una foto de esta computadora; sin ella, la de fábrica.
bool hasGlassPhoto();
bool setGlassPhoto(const QString &path); // vacío = quitarla; false: no se pudo leer o guardar
// Vidrio esmerilado (Glassmorfismo): al mostrarse un diálogo, menú o lista desplegable guarda lo que tiene detrás, desenfocado, y lo pinta de fondo.
// En los demás diseños, o sin ventana detrás, no hace nada.
void frost(QWidget *window);
void paintFrost(QWidget *window);       // antes de que se dibuje la ventana
int cardRadius();                       // esquinas de las tarjetas de producto, que se dibujan a mano
// Tarjeta con relieve (diseño Neumorfismo): ocupa rect con todo y sombra, 4 px por lado. false: ese diseño no lo lleva.
bool drawRelief(QPainter *painter, const QRect &rect, bool hot);
QColor color(const QString &token, const QString &theme = current()); // lo que se dibuja a mano (tarjetas, barras)
QIcon icon(const QString &name);        // ícono de resources/icons; se vuelve a pintar con el tema vigente al cambiarlo
QIcon barIcon(const QString &name);     // lo mismo, del color del texto de la barra superior
// Botón que puede llevar color: "danger" (rojo) siempre; "success" (cantidad), "warning" (descuento), "customer" (cliente)
// y "order" (pedido) solo si lo trae el tema personalizado; si no, se ven como un botón normal. El ícono sigue al texto.
void tint(QPushButton *button, const char *kind, const QString &iconName);
void makeDanger(QPushButton *button);   // rojo con el bote de basura blanco
void makeDelete(QPushButton *button, QWidget *scope); // rojo, y Supr lo pulsa con el foco dentro de scope
// Texto corto con un botón ⓘ que muestra la explicación completa: al pasar el mouse, con clic o con el teclado.
QWidget *help(const QString &brief, const QString &full);
QWidget *filterMark();                  // embudo que señala los filtros que van a su lado; no se pulsa
void stylePopup(QCompleter *completer); // la lista de sugerencias, con el diseño elegido (#popupList)
// Advertencia antes de borrar: mismo tamaño y forma en toda la app. Esc o Cancelar: false. action: texto del botón rojo.
bool confirmDelete(QWidget *parent, const QString &title, const QString &text, const QString &action = QString());

// Tema personalizado: un archivo .opostema (ver ThemeFile) que solo cambia colores. Se guarda una copia por computadora.
extern const char *const Custom;        // su nombre en names()/current(): "Personalizado"
QString loadCustom(const QString &path); // lo revisa, lo guarda y lo aplica; devuelve el error, o vacío
QString customName();                   // el "nombre" del archivo cargado; vacío si no hay
// Lo que manda cada respuesta al teléfono: "#acento 0|1", y con tema personalizado "#fondo #superficie #texto #secundario #borde".
QByteArray posHeader();
} // namespace Theme
