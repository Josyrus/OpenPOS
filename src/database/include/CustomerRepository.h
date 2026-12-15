#pragma once
#include "../models/Customer.h"
#include "../models/User.h"
#include <QVector>

class CustomerRepository {
public:
    static QVector<Customer> all(); // por nombre
    static QString validate(Customer &c); // normaliza (espacios, RFC en mayúsculas); vacío si es válido, si no el motivo
    static bool save(Customer &c);  // id < 0 = nuevo
    static bool remove(int id, const User &by); // queda en la bitácora de borrados
};
