#pragma once
#include <QDateTime>
#include <QString>

struct Customer {
    int id = -1;
    QString number;         // número de cliente (no es el id): opcional, único; con él se identifica en el menú web
    QString name;
    QString phone;
    QString email;          // opcional
    QString rfc;            // opcional, para facturar
    double discount = 0.0;  // porcentaje 0-100 que se aplica a cada línea del ticket al elegirlo
    double balance = 0.0;   // lo que debe; negativo = saldo a su favor. Solo cambia con ventas fiadas, abonos, devoluciones y ajustes
};

// Un renglón del estado de cuenta.
struct AccountEntry {
    QDateTime timestamp;
    QString kind;        // "fiado"; o customer_payments.method: "efectivo", "tarjeta", "transferencia", "devolucion" o "ajuste"
    double amount = 0.0; // positivo = debe más
    int saleId = -1;
    QString userName;
    QString note;
};
