#include "include/CustomerRepository.h"
#include "include/DatabaseManager.h"
#include "include/SaleRepository.h"
#include "../models/StoredText.h"
#include <QObject>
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
    c.balance = q.value("balance").toDouble();
    if (qAbs(c.balance) < 0.005) c.balance = 0; // residuo de sumar y restar centavos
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
    if (c.name.isEmpty()) return QObject::tr("customers_name_required");
    if (c.phone.count(QRegularExpression("\\d")) < 7 || c.phone.contains(QRegularExpression("[^\\d +()-]")))
        return QObject::tr("customers_phone_invalid");
    if (!c.email.isEmpty() && !QRegularExpression("^[^@\\s]+@[^@\\s]+\\.[^@\\s]+$").match(c.email).hasMatch())
        return QObject::tr("customers_email_invalid");
    // RFC del SAT: 3 letras (empresa) o 4 (persona), fecha AAMMDD y homoclave de 3.
    if (!c.rfc.isEmpty() && !QRegularExpression("^[A-ZÑ&]{3,4}\\d{6}[A-Z0-9]{3}$").match(c.rfc).hasMatch())
        return QObject::tr("customers_rfc_invalid");
    if (!c.number.isEmpty() && !QRegularExpression("^\\d{1,20}$").match(c.number).hasMatch())
        return QObject::tr("customers_number_only_digits");
    if (const auto other = findByNumber(c.number); other && other->id != c.id)
        return QObject::tr("customers_number_taken").arg(other->name);
    if (c.discount < 0 || c.discount > 100) return QObject::tr("customers_discount_range");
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
    const auto c = find(id);
    if (!c || c->balance != 0) return false; // se perdería la cuenta
    // Sin nombre en la bitácora: si el cliente pidió que se borraran sus datos, no deben quedarse ahí.
    return DatabaseManager::instance().removeLogged("customers", "NULL", id, by);
}

QVector<AccountEntry> CustomerRepository::account(int customerId) {
    QVector<AccountEntry> result;
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT timestamp, 'fiado' AS kind, credit_amount AS amount, id AS sale_id, seller_name AS user_name, '' AS note "
              "FROM sales WHERE customer_id = ? AND credit_amount > 0 "
              "UNION ALL SELECT timestamp, method, -amount, sale_id, user_name, note FROM customer_payments WHERE customer_id = ? "
              "ORDER BY timestamp DESC");
    q.addBindValue(customerId);
    q.addBindValue(customerId);
    if (!q.exec()) return result;
    while (q.next())
        result.append({QDateTime::fromString(q.value(0).toString(), Qt::ISODate), q.value(1).toString(), q.value(2).toDouble(),
                       q.value(3).isNull() ? -1 : q.value(3).toInt(), q.value(4).toString(), q.value(5).toString()});
    return result;
}

static bool addPayment(int customerId, const QDateTime &when, const QString &method, double amount, int saleId, const QString &note,
                       int userId, const QString &userName) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("INSERT INTO customer_payments (customer_id, timestamp, method, amount, sale_id, note, user_id, user_name, register_id) "
              "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)");
    for (const QVariant &v : {QVariant(customerId), QVariant(when.toString(Qt::ISODate)), QVariant(method), QVariant(amount),
                              saleId > 0 ? QVariant(saleId) : QVariant(QMetaType::fromType<int>()), QVariant(note.isNull() ? QString("") : note),
                              QVariant(userId), QVariant(userName), QVariant(DatabaseManager::registerId())})
        q.addBindValue(v);
    return q.exec();
}

bool CustomerRepository::pay(int customerId, double amount, const QString &method, const User &by, CashMovement *cash) {
    auto &mgr = DatabaseManager::instance();
    const auto c = find(customerId);
    if (!c || amount < 0.005 || !mgr.begin()) return false;
    const QDateTime now = QDateTime::currentDateTime();
    QSqlQuery q(mgr.db());
    q.prepare("UPDATE customers SET balance = balance - ? WHERE id = ? AND balance >= ?"); // otra caja pudo cobrarle a la vez
    q.addBindValue(amount);
    q.addBindValue(customerId);
    q.addBindValue(amount - 0.005);
    bool ok = q.exec() && q.numRowsAffected() == 1 && addPayment(customerId, now, method, amount, -1, QString(), by.id, by.fullName);
    if (ok && method == "efectivo") {
        *cash = {-1, by.id, by.fullName, now, "entrada", amount, StoredText::PaymentOf + c->name};
        ok = SaleRepository::addCashMovement(*cash);
    }
    if (ok) return mgr.commit();
    mgr.rollback();
    return false;
}

bool CustomerRepository::adjust(int customerId, double was, double balance, const QString &note, const User &by) {
    auto &mgr = DatabaseManager::instance();
    if (!mgr.begin()) return false;
    QSqlQuery q(mgr.db());
    q.prepare("UPDATE customers SET balance = ? WHERE id = ? AND ABS(balance - ?) < 0.005");
    q.addBindValue(balance);
    q.addBindValue(customerId);
    q.addBindValue(was);
    if (q.exec() && q.numRowsAffected() == 1
        && addPayment(customerId, QDateTime::currentDateTime(), "ajuste", was - balance, -1, note, by.id, by.fullName))
        return mgr.commit();
    mgr.rollback();
    return false;
}

bool CustomerRepository::creditReturn(const ReturnRecord &ret, double refund, double *credited) {
    *credited = 0;
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT customer_id, credit_amount, (SELECT COALESCE(SUM(p.amount), 0) FROM customer_payments p WHERE p.sale_id = s.id) "
              "FROM sales s WHERE s.id = ? AND credit_amount > 0");
    q.addBindValue(ret.saleId);
    if (!q.exec()) return false;
    if (!q.next()) return true;
    const int customerId = q.value(0).toInt();
    const double amount = qRound64(qMin(refund, q.value(1).toDouble() - q.value(2).toDouble()) * 100) / 100.0;
    q.finish();
    if (amount < 0.005) return true;
    q.prepare("UPDATE customers SET balance = balance - ? WHERE id = ?");
    q.addBindValue(amount);
    q.addBindValue(customerId);
    if (!q.exec()) return false;
    if (q.numRowsAffected() == 0) return true; // cliente borrado: solo se puede sin deuda, así que ya la había pagado
    *credited = amount;
    return addPayment(customerId, ret.timestamp, "devolucion", amount, ret.saleId, QString(), ret.userId, ret.sellerName);
}

std::pair<double, double> CustomerRepository::nonCashPayments(const QString &registerId, const QString &since, const QString &until) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT COALESCE(SUM(CASE WHEN method = 'tarjeta' THEN amount ELSE 0 END), 0), "
              "COALESCE(SUM(CASE WHEN method = 'transferencia' THEN amount ELSE 0 END), 0) "
              "FROM customer_payments WHERE register_id = ? AND timestamp >= ? AND timestamp <= ?");
    for (const QString &v : {registerId, since, until}) q.addBindValue(v);
    if (!q.exec() || !q.next()) return {0, 0};
    return {q.value(0).toDouble(), q.value(1).toDouble()};
}
