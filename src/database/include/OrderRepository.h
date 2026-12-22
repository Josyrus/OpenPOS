#pragma once
#include <optional>
#include <QVector>
#include "../models/Order.h"

// Pedidos y cotizaciones. Necesitan la base central (como las devoluciones): sin conexión, todo devuelve false/vacío.
class OrderRepository {
public:
    static bool create(Order &order); // con sus líneas, todo o nada; pone id y los id de las líneas
    static QVector<Order> all();      // con sus líneas; el más reciente primero
    static std::optional<Order> find(int id);
    // Precio de una línea personalizada de un pedido pendiente (0 = vuelve a quedar por acordar).
    static bool setItemPrice(int orderId, int itemId, double price);
    static bool cancel(int id);               // solo si está pendiente
    static bool complete(int id, int saleId); // cobrado con esa venta; solo si está pendiente
};
