#pragma once
#include <QString>

struct Customer {
    int id = -1;
    QString name;
    QString phone;
    QString email;          // opcional
    QString rfc;            // opcional, para facturar
    double discount = 0.0;  // porcentaje 0-100 que se aplica a cada línea del ticket al elegirlo
};
