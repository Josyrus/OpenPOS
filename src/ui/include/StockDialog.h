#pragma once
#include "../../models/Product.h"
#include <QStringList>

class QWidget;

// Entrada o salida de inventario: se arma una lista de productos con su cantidad y se registra con un folio.
// true si se registró.
bool showStockDialog(bool out, QWidget *parent);
// Todo lo que movió existencias aparte de ventas y devoluciones, con filtro y reimpresión del comprobante.
void showStockHistory(QWidget *parent);

// Columnas del historial, las mismas aquí y en Registros.
QStringList stockEntryHeaders();
QStringList stockEntryCells(const StockEntry &e);
