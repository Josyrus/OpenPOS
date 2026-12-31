#pragma once
#include <optional>
#include "../models/Customer.h"
#include "../models/Sale.h"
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
    static bool remove(int id, const User &by); // queda en la bitácora de borrados; false si debe o tiene saldo a favor

    // Saldo (Customer::balance). Todo queda en customer_payments; sin conexión con la central no se puede.
    static QVector<AccountEntry> account(int customerId); // ventas fiadas y lo que bajó el saldo, lo más reciente primero
    // Abono: nunca más de lo que debe. method: "efectivo" (entra a la caja; el movimiento queda en *cash), "tarjeta" o "transferencia".
    static bool pay(int customerId, double amount, const QString &method, const User &by, CashMovement *cash);
    // Corrige lo que debe (libreta anterior, un abono mal capturado). was: el saldo que se vio; si ya cambió, false.
    static bool adjust(int customerId, double was, double balance, const QString &note, const User &by);
    // En la transacción de una devolución: de refund, lo que aún quedaba fiado de esa venta baja del saldo y sale en *credited.
    static bool creditReturn(const ReturnRecord &ret, double refund, double *credited);
    // Abonos con tarjeta y por transferencia en una caja, de since a until (ISO).
    static std::pair<double, double> nonCashPayments(const QString &registerId, const QString &since, const QString &until);
};
