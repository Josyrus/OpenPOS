#pragma once
#include "../models/Product.h"
#include <QImage>
#include <QMap>
#include <QRectF>
#include <QSize>
#include <QSizeF>
#include <QVector>

class QPainter;
class QPrinter;

// Etiquetas de productos: varias por hoja, en cuadrícula, o una por hoja (rollo de etiquetas). Medidas en mm.
struct LabelOptions {
    QSizeF label{50, 30};
    QSizeF sheet;       // vacío = una etiqueta por hoja, del tamaño de la etiqueta
    double margin = 10; // de la hoja, por los cuatro lados
    double gap = 2;     // entre etiquetas
    bool image = false, store = false, title = true, price = true, category = false, bars = true, number = true;
    bool picture = false, background = false; // las mismas para todas las etiquetas
    QImage pictureImage;    // un logo o un anuncio: una parte más, se mueve igual
    QImage backgroundImage; // llena la etiqueta, detrás de todo; lo que sobra se recorta
    bool cutLines = true;
    QMap<QString, QRectF> places; // lo que se movió a mano, por LabelPart::key; lo demás se acomoda solo
};
// Una parte de la etiqueta y dónde va, en fracciones (0 a 1) de su espacio útil: sirve para cualquier tamaño.
struct LabelPart {
    QString key; // "picture", "image", "store", "title", "category", "price", "bars", "number"
    QRectF place;
    QString text;
    bool bold = false;
    QImage image;
};
struct LabelJob {
    Product product;
    int count = 1;
};

namespace LabelPrinter {
    // Columnas y renglones que caben en una hoja; 0 si la etiqueta es más grande que el papel sin sus márgenes.
    QSize grid(const LabelOptions &o);
    // Si las barras caben a lo ancho con el grosor mínimo que imprime una térmica (1 punto a 203 ppp).
    bool barcodeFits(const QString &code, double labelWidth);
    QVector<LabelPart> parts(const Product &p, const LabelOptions &o, const QString &storeName); // sin lo que el producto no tiene (foto, categoría)
    QRectF usable(const QRectF &area, double mm); // la etiqueta sin su borde en blanco
    // Una etiqueta dentro de [area], en puntos de [painter]; [mm] = puntos por milímetro.
    void draw(QPainter &painter, const QRectF &area, double mm, const Product &p, const LabelOptions &o, const QString &storeName);
    void draw(QPainter &painter, const QRectF &area, double mm, const QVector<LabelPart> &parts, const QString &barcode, const QImage &background = {});
    bool paint(QPrinter &printer, const QVector<LabelJob> &jobs, const LabelOptions &o, const QString &storeName);
}
