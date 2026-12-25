#pragma once
#include <QColor>
#include <QString>
#include <optional>

// Colores de un modo (claro u oscuro). Un QColor inválido = el archivo no lo trae: se usa el del tema base.
struct ThemeColors {
    QColor accent, window, surface, text, muted, border;
    QColor success, warning, danger; // botones de Ventas: cantidad, descuento y quitar/eliminar (rojo)
    QColor customer, order;          // botones de Ventas: cliente y crear pedido
};

// Tema personalizado (.opostema): JSON que solo trae colores de una lista fija; nada de código, hojas de estilo,
// imágenes ni direcciones. Mismo formato y mismas reglas que la app del teléfono (ThemeFile.kt).
//   {"openpos_tema": 1, "nombre": "Mi tema", "acento": "#d84315",
//    "claro":  {"fondo": "#fff8f5", "superficie": "#ffffff", "texto": "#2b1a12", "texto_secundario": "#6d5a50", "borde": "#ecd9cf"},
//    "oscuro": {"acento": "#ff8a50", "fondo": "#1a1210"}}
// Opcionales, en la raíz (los dos modos) o en "claro"/"oscuro": "cantidad", "descuento", "cliente", "pedido" y
// "eliminar" (también el rojo de los avisos de error). Los cuatro primeros botones no llevan color si el archivo no lo trae.
// Con texto blanco encima, salvo "descuento", que lleva texto oscuro.
// Ojo: la app del teléfono aún no los conoce y rechaza el archivo que los traiga.
struct ThemeFile {
    static constexpr qsizetype MaxBytes = 16 * 1024;
    static constexpr const char *WarningText = "#1f2a24"; // texto del botón de descuento, en claro y oscuro
    QString name;
    ThemeColors light, dark; // solo lo que trae el archivo

    // nullopt y *error si no es un tema válido, o si con él no se leería el texto (contraste) en claro u oscuro.
    // lightBase/darkBase: los colores de siempre, para lo que el archivo no trae.
    static std::optional<ThemeFile> parse(const QByteArray &json, const ThemeColors &lightBase, const ThemeColors &darkBase, QString *error);
    static ThemeColors resolve(const ThemeColors &given, const ThemeColors &base);
    static double contrast(const QColor &a, const QColor &b); // 1 … 21, como WCAG
};
