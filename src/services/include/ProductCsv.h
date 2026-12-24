#pragma once
#include "../../models/Product.h"
#include <QStringList>
#include <QVector>
#include <QVariant>
#include <QMap>

// Importar/exportar productos en CSV, que Excel abre y guarda sin librerías extra.
namespace ProductCsv {
enum Field { Barcode, Title, Description, Category, Price, SoldByWeight, Stock, TrackStock, MinStock, Active };
// En español en el CSV; en pantalla se traducen con QObject::tr.
inline const QStringList FieldNames = {
    QT_TRANSLATE_NOOP("QObject", "Código de barras"), QT_TRANSLATE_NOOP("QObject", "Título"),
    QT_TRANSLATE_NOOP("QObject", "Descripción"), QT_TRANSLATE_NOOP("QObject", "Categoría"),
    QT_TRANSLATE_NOOP("QObject", "Precio"), QT_TRANSLATE_NOOP("QObject", "Por peso"),
    QT_TRANSLATE_NOOP("QObject", "Existencias"), QT_TRANSLATE_NOOP("QObject", "Controlar inventario"),
    QT_TRANSLATE_NOOP("QObject", "Existencias mínimas"), QT_TRANSLATE_NOOP("QObject", "Activo")};

QString decode(const QByteArray &bytes);       // UTF-8, o ANSI si Excel lo guardó así
QVector<QStringList> parse(QString text);      // separador , ; o tabulador, detectado de la cabecera
QString toCsv(const QVector<QStringList> &rows);
QStringList fields(const Product &p);          // en el orden de FieldNames; precio por kg si es por peso
double parseNumber(QString v, bool *ok);
// Tipos de campo personalizado. El valor siempre se guarda como texto, en forma canónica:
// número "12.5", fecha "aaaa-mm-dd", sí/no "Sí" o "No". Un campo sin tipo guardado es texto.
inline const QStringList CustomTypes = {"texto", "numero", "fecha", "sino"};
QString normalizeCustom(const QString &type, const QString &value, QString *error); // vacío es válido
QString guessType(const QStringList &values); // el tipo más específico que aceptan todos los valores no vacíos
// targets[c]: int = Field, QString = campo personalizado, inválido = ignorar la columna.
// Celdas vacías conservan el valor actual. Devuelve el error de la fila, o vacío.
// types: tipo de cada campo personalizado (los que falten son texto).
// Un valor de campo personalizado que no es de su tipo no detiene la fila: no se asigna (nuevo = vacío,
// existente = conserva el suyo) y su aviso se agrega a warnings.
QString applyRow(Product &p, const QStringList &row, const QVector<QVariant> &targets, const QMap<QString, QString> &types = {},
                 QStringList *warnings = nullptr);
}
