#include "include/CustomerRepository.h"
#include "include/DatabaseManager.h"
#include <QDateTime>
#include <QRegularExpression>
#include <QSqlQuery>

static Customer fromRow(const QSqlQuery &q) {
    Customer c;
    c.id = q.value("id").toInt();
    c.number = q.value("number").toString();
    c.name = q.value("name").toString();
    c.phone = q.value("phone").toString();
    c.email = q.value("email").toString();
    c.rfc = q.value("rfc").toString();
    c.discount = q.value("discount").toDouble();
    return c;
}

static std::optional<Customer> findBy(const char *column, const QVariant &value) {
    QSqlQuery q(DatabaseManager::instance().readDb());
    q.prepare(QString("SELECT * FROM customers WHERE %1 = ?").arg(column));
    q.addBindValue(value);
    if (!q.exec() || !q.next()) return std::nullopt;
    return fromRow(q);
}

std::optional<Customer> CustomerRepository::find(int id) { return findBy("id", id); }

std::optional<Customer> CustomerRepository::findByNumber(const QString &number) {
    if (number.trimmed().isEmpty()) return std::nullopt;
    return findBy("number", number.trimmed().toUpper());
}

QVector<Customer> CustomerRepository::all() {
    QVector<Customer> result;
    QSqlQuery q("SELECT * FROM customers ORDER BY name", DatabaseManager::instance().readDb());
    while (q.next()) result.append(fromRow(q));
    return result;
}

QString CustomerRepository::validate(Customer &c) {
    c.number = c.number.trimmed().toUpper();
    c.name = c.name.simplified();
    c.phone = c.phone.trimmed();
    c.email = c.email.trimmed();
    c.rfc = c.rfc.trimmed().toUpper();
    if (c.name.isEmpty()) return "Escribe el nombre del cliente.";
    if (c.phone.count(QRegularExpression("\\d")) < 7 || c.phone.contains(QRegularExpression("[^\\d +()-]")))
        return "El teléfono debe tener al menos 7 dígitos (se permiten espacios, +, guiones y paréntesis).";
    if (!c.email.isEmpty() && !QRegularExpression("^[^@\\s]+@[^@\\s]+\\.[^@\\s]+$").match(c.email).hasMatch())
        return "El correo no parece válido (ejemplo: nombre@correo.com).";
    // RFC del SAT: 3 letras (empresa) o 4 (persona), fecha AAMMDD y homoclave de 3.
    if (!c.rfc.isEmpty() && !QRegularExpression("^[A-ZÑ&]{3,4}\\d{6}[A-Z0-9]{3}$").match(c.rfc).hasMatch())
        return "El RFC no es válido: 12 o 13 caracteres, como XAXX010101000.";
    if (!c.number.isEmpty() && !QRegularExpression("^\\d{1,20}$").match(c.number).hasMatch())
        return "El número de cliente solo lleva dígitos.";
    if (const auto other = findByNumber(c.number); other && other->id != c.id)
        return "Ese número de cliente ya lo tiene " + other->name + ".";
    if (c.discount < 0 || c.discount > 100) return "El descuento debe estar entre 0 y 100 %.";
    return {};
}

QString CustomerRepository::newNumber() {
    // Segundos UNIX del alta (10 dígitos); dos altas en el mismo segundo: el siguiente libre.
    qint64 n = QDateTime::currentSecsSinceEpoch();
    while (findByNumber(QString::number(n))) ++n;
    return QString::number(n);
}

bool CustomerRepository::phoneEndsWith(const Customer &c, const QString &last4) {
    static const QRegularExpression fourDigits("^\\d{4}$");
    return fourDigits.match(last4).hasMatch() && QString(c.phone).remove(QRegularExpression("\\D")).endsWith(last4);
}

bool CustomerRepository::save(Customer &c) {
    if (c.number.trimmed().isEmpty()) c.number = newNumber(); // también a los dados de alta antes de que existiera
    if (!validate(c).isEmpty()) return false;
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(c.id < 0 ? "INSERT INTO customers (number, name, phone, email, rfc, discount) VALUES (:num, :n, :p, :e, :r, :d) RETURNING id"
                       : "UPDATE customers SET number=:num, name=:n, phone=:p, email=:e, rfc=:r, discount=:d WHERE id=:id");
    q.bindValue(":num", c.number.isEmpty() ? QVariant() : QVariant(c.number)); // NULL: el índice único no choca entre clientes sin número
    q.bindValue(":n", c.name);
    q.bindValue(":p", c.phone);
    q.bindValue(":e", c.email);
    q.bindValue(":r", c.rfc);
    q.bindValue(":d", c.discount);
    if (c.id >= 0) {
        q.bindValue(":id", c.id);
        return q.exec() && q.numRowsAffected() == 1;
    }
    const int id = DatabaseManager::insertReturningId(q);
    if (id < 0) return false;
    c.id = id;
    return true;
}

bool CustomerRepository::remove(int id, const User &by) {
    // Sin nombre en la bitácora: si el cliente pidió que se borraran sus datos, no deben quedarse ahí.
    return DatabaseManager::instance().removeLogged("customers", "NULL", id, by);
}
