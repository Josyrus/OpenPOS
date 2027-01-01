#pragma once
#include "../../models/Product.h"
#include <QStringList>
#include <QVector>
#include <QVariant>
#include <QMap>
#include <optional>

// Importar/exportar productos en CSV, que Excel abre y guarda sin librerías extra.
namespace ProductCsv {
enum Field { Barcode, Title, Description, Category, Price, Cost, SoldByWeight, Stock, TrackStock, MinStock, Active, Wholesale };
// Nombre de cada campo en español: así están en los CSV de antes. El CSV se exporta en el idioma de la pantalla y se
// importa en cualquiera.
inline const QStringList FieldNames = {"Código de barras", "Título", "Descripción", "Categoría", "Precio", "Costo", "Por peso",
                                       "Existencias", "Controlar inventario", "Existencias mínimas", "Activo", "Precio por mayoreo"};
// Los mismos campos en pantalla y al exportar: claves para QObject::tr, en el mismo orden.
inline constexpr const char *FieldKeys[] = {
    QT_TRANSLATE_NOOP("QObject", "common_barcode"), QT_TRANSLATE_NOOP("QObject", "products_title"),
    QT_TRANSLATE_NOOP("QObject", "products_description"), QT_TRANSLATE_NOOP("QObject", "common_category"),
    QT_TRANSLATE_NOOP("QObject", "common_price"), QT_TRANSLATE_NOOP("QObject", "products_cost"),
    QT_TRANSLATE_NOOP("QObject", "products_weight"),
    QT_TRANSLATE_NOOP("QObject", "common_stock"), QT_TRANSLATE_NOOP("QObject", "products_track_stock"),
    QT_TRANSLATE_NOOP("QObject", "products_minimum_stock"), QT_TRANSLATE_NOOP("QObject", "common_active"),
    QT_TRANSLATE_NOOP("QObject", "products_wholesale_price")};

QString decode(const QByteArray &bytes);       // UTF-8, o ANSI si Excel lo guardó así
QVector<QStringList> parse(QString text);      // separador , ; o tabulador, detectado de la cabecera
int headerRow(const QVector<QStringList> &rows); // se salta los títulos sueltos de arriba ("PRECIOS MAYOREO", versión...)
// Campo (Field) de cada columna según su nombre, o -1. names: los nombres de cada campo, en el orden de FieldNames.
// Sin distinguir acentos ni mayúsculas; también reconoce los nombres comunes en listas de proveedores.
// "Por peso" se reconoce además por el contenido de la columna (rows, sin la cabecera), se llame como se llame.
QVector<int> guessFields(const QStringList &headers, const QVector<QStringList> &rows, const QVector<QStringList> &names);
// Interpreta cómo se vende: "A granel", "Peso", "Por kilo" = ByWeight; "Litros", "ml" = ByVolume; "Pieza", "Pza." = ByPiece; sin valor si no se entiende.
std::optional<SaleUnit> saleByWeight(const QString &text);
// Catálogo de eleventa (se reconoce por su cabecera): a granel da las existencias en kg y aquí van en gramos; y un mayoreo
// en 0 o igual al precio de venta es que no tiene. Otros archivos no se tocan. fields: lo que devolvió guessFields.
void adaptEleventa(const QStringList &headers, const QVector<int> &fields, QVector<QStringList> &rows);
QString toCsv(const QVector<QStringList> &rows);
QString clean(QString v);                      // deshace lo que toCsv agrega a una celda para Excel
QStringList fields(const Product &p);          // en el orden de FieldNames; precio y costo por kg o litro a granel; "Por peso" dice Sí, No o Litros; mayoreo "12=9.50; 50=8.00"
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
// Mayoreo calculado: percent menos que el precio de venta desde `from` piezas (o kg), a centavos. Reemplaza el que tenía;
// si con el redondeo no queda más barato, no lo toca.
void applyWholesaleDiscount(Product &p, int from, double percent);
}
