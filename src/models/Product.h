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
    bool trackStock = false; // si avisa al llegar a minStock
    double minStock = 0.0;   // mínimo crítico: al bajar a este valor (o menos) se avisa; mismas unidades que stock
    bool active = true;
    QVariantMap custom;     // campos personalizados: nombre -> texto
    // Garantía en días naturales desde la venta; 0 = sin garantía. Por ley no puede ser menor a MinWarrantyDays.
    // Con garantía, la devolución por falla se acepta hasta esos días (si son más que el plazo general).
    static constexpr int MinWarrantyDays = 90;
    int warrantyDays = 0;
    double compositeExtra = 0.0; // compuesto: lo que se suma al costo de sus componentes (ver ProductRepository::setComposite)
};

// Componente de un producto compuesto: piezas, o gramos si el componente se vende por peso.
struct ProductComponent {
    int productId = -1;
    double quantity = 0.0;
};

// Registro de existencias agregadas (desde el teléfono): quién, cuánto y cuándo.
struct StockEntry {
    QDateTime timestamp;
    QString productTitle;
    double quantity = 0.0;  // piezas, o gramos si se vende por peso
    QString userName;
};
