#pragma once
#include "../models/Product.h"
#include <QSize>
#include <QSizeF>
#include <QVector>

class QPainter;
class QPrinter;
class QRectF;

// Etiquetas de productos: varias por hoja, en cuadrícula, o una por hoja (rollo de etiquetas). Medidas en mm.
struct LabelOptions {
    QSizeF label{50, 30};
    QSizeF sheet;       // vacío = una etiqueta por hoja, del tamaño de la etiqueta
    double margin = 10; // de la hoja, por los cuatro lados
    double gap = 2;     // entre etiquetas
    bool store = false, title = true, price = true, category = false, bars = true, number = true;
    bool cutLines = true;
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
    // Una etiqueta dentro de [area], en puntos de [painter]; [mm] = puntos por milímetro.
    void draw(QPainter &painter, const QRectF &area, double mm, const Product &p, const LabelOptions &o, const QString &storeName);
    bool paint(QPrinter &printer, const QVector<LabelJob> &jobs, const LabelOptions &o, const QString &storeName);
}
