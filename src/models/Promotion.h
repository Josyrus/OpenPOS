#pragma once
#include <QString>
#include <QDate>
#include <QDateTime>

// Promoción automática: se aplica sola en Ventas a un producto o a una categoría mientras esté vigente.
struct Promotion {
    int id = -1;
    QString name;
    int productId = -1;   // a un producto, o
    QString category;     // a toda una categoría (una de las dos)
    QString kind = "porcentaje"; // "porcentaje" o "nxm" (2x1, 3x2...)
    double percent = 0.0; // porcentaje: % de descuento
    int buy = 2;          // nxm: de cada "buy" piezas
    int pay = 1;          //      se cobran "pay"; las gratis son las más baratas
    QDate start;          // vigencia, ambos días incluidos
    QDate end;
};

// Vale impreso de un solo uso: descuenta $ o % del ticket. Se valida contra la base (central si hay varias cajas).
struct Voucher {
    int id = -1;
    QString code;          // "VALE" + 8 letras/dígitos al azar: no se adivina; una copia ya no pasa tras el primer uso
    bool percent = false;  // value es % del ticket; si no, monto en pesos
    double value = 0.0;
    bool stackable = false; // también sobre productos que ya tienen oferta; si no, solo sobre los que no tienen
    QDateTime createdAt;
    QDateTime usedAt;      // inválido = sin usar
};
