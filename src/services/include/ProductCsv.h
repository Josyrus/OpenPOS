#pragma once
#include "../../models/Product.h"
#include <QStringList>
#include <QVector>
#include <QVariant>

// Importar/exportar productos en CSV, que Excel abre y guarda sin librerías extra.
namespace ProductCsv {
enum Field { Barcode, Title, Description, Category, Price, SoldByWeight, Stock, TrackStock, Active };
inline const QStringList FieldNames = {"Código de barras", "Título", "Descripción", "Categoría", "Precio",
                                       "Por peso", "Existencias", "Controlar inventario", "Activo"};

QString decode(const QByteArray &bytes);       // UTF-8, o ANSI si Excel lo guardó así
QVector<QStringList> parse(QString text);      // separador , ; o tabulador, detectado de la cabecera
QString toCsv(const QVector<QStringList> &rows);
QStringList fields(const Product &p);          // en el orden de FieldNames; precio por kg si es por peso
double parseNumber(QString v, bool *ok);
// targets[c]: int = Field, QString = campo personalizado, inválido = ignorar la columna.
// Celdas vacías conservan el valor actual. Devuelve el error de la fila, o vacío.
QString applyRow(Product &p, const QStringList &row, const QVector<QVariant> &targets);
}
