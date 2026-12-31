#pragma once
#include "../../models/Product.h"
#include <QVector>

class QWidget;

// Pregunta cuántas etiquetas de cada producto, qué datos llevan, su tamaño y el de la hoja, y las manda a imprimir
// (PrintDialog). Las opciones se recuerdan por computadora (QSettings labels/...).
// counts: cuántas proponer de cada uno; vacío = una.
void showLabelDialog(const QVector<Product> &products, const QString &storeName, QWidget *parent, const QVector<int> &counts = {});
