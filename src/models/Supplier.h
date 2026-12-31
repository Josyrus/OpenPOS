#pragma once
#include <QString>

// Quien surte los productos (Product::supplierId).
struct Supplier {
    int id = -1;
    QString name;
    QString phone;
    QString notes;    // qué día pasa, pedido mínimo...
    int products = 0; // no se guarda: cuántos productos activos surte
};
