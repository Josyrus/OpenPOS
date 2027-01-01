#pragma once
#include "../../models/Product.h"
#include "../../models/Sale.h"
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QVector>

// Lo que exporta Soft Restaurant en Mantenimiento → Exportar / importar datos: un ZIP con un XML por tabla de su base.
// Los catálogos (productos) y las ventas (cheques y cheqdet) salen en ZIP distintos.
namespace SoftRestaurant {
struct Table {
    QSet<QString> columns; // también las que solo nombra el esquema del XML: un valor nulo no aparece en su fila
    QVector<QHash<QString, QString>> rows;
};
using Tables = QHash<QString, Table>; // nombre del XML sin extensión, en minúsculas

// Solo las tablas y columnas que se usan. Devuelve el error, o vacío; si faltan columnas, dice cuáles sí trae.
QString read(const QString &path, Tables &tables);
inline bool hasSales(const Tables &tables) { return tables.contains("cheques"); }
QVector<QStringList> products(const Tables &tables); // como un CSV propio, con cabecera: sigue por la importación de siempre
// Las cuentas pagadas, sin guardar; cada una suma lo que dice su total. products: los de OpenPOS, por código.
// skipped: canceladas, sin pagar o sin fecha. unknown: claves que no están en products (salen con la clave como título).
QVector<Sale> sales(const Tables &tables, const QHash<QString, Product> &products, int *skipped, QSet<QString> *unknown);
}
