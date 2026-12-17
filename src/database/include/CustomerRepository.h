#pragma once
#include <optional>
#include "../models/Customer.h"
#include "../models/User.h"
#include <QVector>

class CustomerRepository {
public:
    static QVector<Customer> all(); // por nombre
    static QString validate(Customer &c); // normaliza (espacios, RFC en mayúsculas); vacío si es válido, si no el motivo
    static bool save(Customer &c);  // id < 0 = nuevo; sin número de cliente le asigna uno (newNumber)
    static QString newNumber();     // segundos UNIX de ahora, o el siguiente libre
    static bool phoneEndsWith(const Customer &c, const QString &last4); // verificación del menú web: últimos 4 dígitos del teléfono
    static std::optional<Customer> find(int id);
    static std::optional<Customer> findByNumber(const QString &number); // número de cliente, no el id
    static bool remove(int id, const User &by); // queda en la bitácora de borrados
};
