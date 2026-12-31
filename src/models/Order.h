#pragma once
#include "SaleUnit.h"
#include <QString>
#include <QDateTime>
#include <QVector>

// Línea de un pedido: del catálogo, o personalizada (productId -1): algo que el cliente quiere y no está registrado.
struct OrderItem {
    int id = -1;
    int productId = -1;     // -1 = producto personalizado
    QString title;
    QString details;        // requerimientos del cliente (en los personalizados)
    double quantity = 0.0;  // piezas o gramos
    double unitPrice = 0.0; // 0 = precio por acordar
    double discount = 0.0;  // el del ticket al crear el pedido
    SaleUnit byWeight = ByPiece;
    int lotId = -1;         // SaleItem::lotId
    double subtotal() const { return quantity * unitPrice - discount; }
    bool pricePending() const { return unitPrice < 0.005; }
};

// Pedido de un cliente, hecho desde Ventas; se cobra después pasándolo otra vez a Ventas.
struct Order {
    int id = -1;            // folio
    QDateTime createdAt;
    int userId = -1;
    QString sellerName;     // snapshot
    int customerId = -1;
    QString customerName;   // snapshot
    QString customerPhone;  // snapshot
    QString status = "pendiente"; // "pendiente", "completado" (cobrado) o "cancelado"
    int saleId = -1;        // venta con la que se cobró
    QVector<OrderItem> items;

    double total() const {
        double t = 0.0;
        for (const auto &it : items) t += it.subtotal();
        return t;
    }
    // Cotización mientras algún precio sigue por acordar; con todos puestos, pedido.
    bool isQuote() const {
        for (const auto &it : items)
            if (it.pricePending()) return true;
        return false;
    }
};
