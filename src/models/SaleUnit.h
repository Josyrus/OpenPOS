#pragma once
#include <QObject>
#include <QString>

// Cómo se vende un producto. Como condición, "¿es a granel?": lo que no es por pieza se guarda en gramos o mililitros, y se
// muestra, captura y cobra por kg o litro (÷ 1000 los dos). Los valores se guardan en QSettings import/saleTypes: no cambiarlos.
enum SaleUnit { ByPiece = 0, ByWeight = 1, ByVolume = 2 };

// En la base son dos columnas: una caja sin actualizar solo conoce la primera y cobra igual, aunque diga kg.
inline SaleUnit saleUnit(bool bulk, bool volume) { return !bulk ? ByPiece : volume ? ByVolume : ByWeight; }
inline QString unitName(SaleUnit unit) { return unit == ByVolume ? QStringLiteral("L") : unit == ByWeight ? QStringLiteral("kg") : QString(); }
// Tras una cantidad (" kg") y tras un precio (" /kg"), en el idioma de la pantalla. Por pieza, vacíos.
inline QString unitSuffix(SaleUnit unit) { return unit == ByVolume ? QObject::tr("common_l") : unit == ByWeight ? QObject::tr("common_kg") : QString(); }
inline QString perUnitSuffix(SaleUnit unit) { return unit == ByVolume ? QObject::tr("common_per_l") : unit == ByWeight ? QObject::tr("common_per_kg") : QString(); }
