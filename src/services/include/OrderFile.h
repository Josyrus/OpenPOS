#pragma once
#include <QStringList>
#include <QVector>

// Guarda el pedido a un proveedor según la extensión: .ods, .xlsx (Excel), .csv (solo la tabla) o, con cualquier otra, .odt (documento de texto).
// heading: renglones de arriba; el primero es el título. rows: la primera fila son los títulos de la tabla.
// numbers: la columna que en las hojas de cálculo va como número; las demás, como texto (un código de barras no es una cantidad).
bool saveOrderFile(const QString &path, const QStringList &heading, const QVector<QStringList> &rows, int numbers);
