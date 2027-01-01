#pragma once
#include "SaleUnit.h"
#include <QString>
#include <QByteArray>
#include <QVariantMap>
#include <QDateTime>
#include <QMap>

struct Product {
    int id = -1;
    QString barcode;        // código de barras, generado si está vacío
    QString title;          // título del producto
    QString description;    // opcional
    QString category;       // vacío = sin categoría; se elige de las existentes o se crea una nueva
    QByteArray image;       // opcional, bytes PNG/JPEG guardados en la BD
    int imageSize = 0;      // solo en los listados, que no traen image: 0 = sin foto
    double price = 0.0;     // precio de venta por pieza o POR GRAMO o mililitro (en pantalla se muestra y captura por kg o litro)
    double cost = 0.0;      // lo que le cuesta a la tienda, por pieza o por gramo como price; 0 = sin capturar. En un compuesto se calcula
    SaleUnit soldByWeight = ByPiece; // por pieza, o a granel: por peso o por volumen
    double stock = 0.0;     // piezas o gramos disponibles; solo cuenta con trackStock
    bool trackStock = false; // lleva inventario; si no (un servicio), se vende siempre y nada suma ni resta en stock
    double minStock = 0.0;   // mínimo crítico: al bajar a este valor (o menos) se avisa; mismas unidades que stock
    bool active = true;
    QVariantMap custom;     // campos personalizados: nombre -> texto
    QMap<double, double> wholesale; // mayoreo: desde cuántas piezas (o gramos) -> precio por pieza (o por gramo)
    // Garantía en días naturales desde la venta; 0 = sin garantía. Por ley no puede ser menor a MinWarrantyDays.
    // Con garantía, la devolución por falla se acepta hasta esos días (si son más que el plazo general).
    static constexpr int MinWarrantyDays = 90;
    int warrantyDays = 0;
    int supplierId = -1; // Supplier; -1 = sin proveedor
    int scannedLot = -1; // solo en memoria: se encontró por la etiqueta de este lote (LotRepository::labelCode)
    int expiryDays = 0; // caduca: con cuántos días de anticipación se avisa; 0 = no caduca. Solo con trackStock
    // Cantidad para mostrar: "3", "2.5" o, a granel, en kg o litros: "1.250 kg".
    static QString quantityText(double quantity, SaleUnit unit) {
        return unit ? QString::number(quantity / 1000, 'f', 3) + " " + unitName(unit) : QString::number(quantity, 'g', 10);
    }
    double compositeExtra = 0.0; // compuesto: lo que se suma al costo de sus componentes (ver ProductRepository::setComposite)
};

// Componente de un producto compuesto: piezas, o gramos si el componente se vende por peso.
struct ProductComponent {
    int productId = -1;
    double quantity = 0.0;
};

// Movimiento de existencias (entrada, salida o ajuste): quién, cuánto, por qué y cuándo.
struct StockEntry {
    int folio = -1;         // el mismo en todos los productos registrados juntos
    int productId = -1;
    QDateTime timestamp;
    QString productTitle;
    double quantity = 0.0;  // piezas, o gramos si se vende por peso; negativa = salida
    SaleUnit byWeight = ByPiece;
    QString reason;
    QString userName;
    // Solo al registrarlo (moveStock), no se guarda aquí sino en product_lots.
    QDate expires;          // entrada: caducidad de lo que llega; sin fecha = no se sabe
    QString lot;            // y su número de lote, opcional
    int lotId = -1;         // salida: de este lote y no del que vence antes
};

// Lo que llegó de un producto con una misma fecha de caducidad.
struct ProductLot {
    int id = -1;            // -1 = existencias sin fecha
    int productId = -1;
    QString productTitle;
    SaleUnit byWeight = ByPiece;
    QString code;
    QDate expires;
    double quantity = 0.0;  // lo que queda, en piezas o gramos
    int warnDays = 0;       // Product::expiryDays
};
