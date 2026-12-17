#pragma once
#include <QString>

struct Customer {
    int id = -1;
    QString number;         // número de cliente (no es el id): opcional, único; con él se identifica en el menú web
    QString name;
    QString phone;
    QString email;          // opcional
    QString rfc;            // opcional, para facturar
    double discount = 0.0;  // porcentaje 0-100 que se aplica a cada línea del ticket al elegirlo
};
