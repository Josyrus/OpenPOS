#pragma once
#include <QString>
#include <QByteArray>
#include <QVariantMap>
#include <QDateTime>

struct Product {
    int id = -1;
    QString barcode;        // código de barras, generado si está vacío
    QString title;          // título del producto
    QString description;    // opcional
    QString category;       // vacío = sin categoría; se elige de las existentes o se crea una nueva
    QByteArray image;       // opcional, bytes PNG/JPEG guardados en la BD
    double price = 0.0;     // precio de venta por pieza o POR GRAMO (en pantalla se muestra y captura por kg)
    bool soldByWeight = false; // true = se vende por gramos, false = por unidades/piezas
    double stock = 0.0;     // unidades o gramos disponibles (opcional, puede ser ilimitado si <0)
    bool trackStock = false; // si se lleva control de inventario
    bool active = true;
    QVariantMap custom;     // campos personalizados: nombre -> texto
};

// Registro de existencias agregadas (desde el teléfono): quién, cuánto y cuándo.
struct StockEntry {
    QDateTime timestamp;
    QString productTitle;
    double quantity = 0.0;  // piezas, o gramos si se vende por peso
    QString userName;
};
