#include "include/RestaurantRepository.h"
#include "include/DatabaseManager.h"
#include "include/UserRepository.h"
#include "../models/Sale.h"
#include <QObject>
#include <QSet>
#include <QDate>
#include <QDateTime>
#include <algorithm>
#include "include/ProductRepository.h"
#include "include/CustomerRepository.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSqlQuery>
#include <QRegularExpression>

static const char *TablesSql = R"(
    SELECT t.id, t.name, t.seats, s.id, s.status, s.waiter_id, s.waiter_name, s.guests,
           (SELECT COALESCE(SUM(i.quantity * i.unit_price), 0) FROM table_items i
            WHERE i.session_id = s.id AND i.paid_sale_id IS NULL),
           rt.id, rt.name,
           (SELECT COUNT(*) FROM table_requests q WHERE q.session_id = s.id AND q.resolved_at IS NULL)
             + CASE WHEN s.pending_customer IS NULL THEN 0 ELSE 1 END,
           t.waiting_since,
           (SELECT COALESCE(SUM(LENGTH(q.payload)), 0) FROM table_requests q WHERE q.session_id = s.id AND q.resolved_at IS NULL),
           s.customer_id, s.customer_diner, t.waiting_customer,
           (SELECT COUNT(*) FROM table_items k WHERE k.session_id = s.id AND k.done_at IS NULL)
    FROM dining_tables t
    LEFT JOIN table_sessions s ON s.table_id = t.id AND s.status <> 'cerrada'
    LEFT JOIN table_sessions r ON r.id = s.merged_into
    LEFT JOIN dining_tables rt ON rt.id = r.table_id
    WHERE t.active = TRUE )";

// Pedido en espera de hace más de 2 h: ese cliente ya se fue; no se pinta azul ni pasa al siguiente que ocupe la mesa.
static bool waitingFresh(const QVariant &since) {
    return !since.isNull() && QDateTime::fromString(since.toString(), Qt::ISODate).secsTo(QDateTime::currentDateTime()) < 2 * 3600;
}

// Lo que suman unas líneas [{code, qty}] a precio de hoy; un producto que ya no se vende no suma.
static double amount(const QString &payload) {
    double sum = 0;
    for (const QJsonValue &v : QJsonDocument::fromJson(payload.toUtf8()).array())
        if (const auto p = ProductRepository::findByBarcode(v.toObject().value("code").toString()); p && p->active)
            sum += v.toObject().value("qty").toInt() * p->price;
    return sum;
}

static DiningTable fromRow(const QSqlQuery &q) {
    DiningTable t;
    t.id = q.value(0).toInt();
    t.name = q.value(1).toString();
    t.seats = q.value(2).toInt();
    if (!q.isNull(3)) {
        t.sessionId = q.value(3).toInt();
        t.status = q.value(4).toString();
        t.waiterId = q.value(5).toInt();
        t.waiterName = q.value(6).toString();
        t.guests = q.value(7).toInt();
        t.total = q.value(8).toDouble();
        if (!q.isNull(9)) {
            t.joinedToId = q.value(9).toInt();
            t.joinedToName = q.value(10).toString();
        }
        t.pendingRequests = q.value(11).toInt();
        t.requestsVersion = t.pendingRequests * 100000 + q.value(13).toInt();
        if (!q.isNull(14)) t.customerId = q.value(14).toInt();
        t.customerDiner = q.value(15).toString();
        t.kitchenPending = q.value(17).toInt();
        if (t.pendingRequests > 0) {
            QSqlQuery p(DatabaseManager::instance().db());
            p.prepare("SELECT payload FROM table_requests WHERE session_id = ? AND kind = 'preorden' AND resolved_at IS NULL");
            p.addBindValue(t.sessionId);
            p.exec();
            while (p.next()) t.pendingTotal += amount(p.value(0).toString());
        }
    } else {
        t.waiting = waitingFresh(q.value(12));
        if (t.waiting) t.pendingTotal = amount(RestaurantRepository::waitingOrder(t.id));
        // Cliente que se identificó antes de tener mesero: se ve como si ya estuviera en la visita.
        const QJsonObject c = QJsonDocument::fromJson(q.value(16).toString().toUtf8()).object();
        if (!c.isEmpty() && waitingFresh(c.value("at").toString())) {
            t.customerId = c.value("id").toInt(-1);
            t.customerDiner = c.value("diner").toString();
        }
    }
    return t;
}

QVector<DiningTable> RestaurantRepository::tables() {
    QVector<DiningTable> result;
    QSqlQuery q(DatabaseManager::instance().db());
    q.exec(QString(TablesSql) + "ORDER BY t.name");
    while (q.next()) result.append(fromRow(q));
    return result;
}

std::optional<DiningTable> RestaurantRepository::table(int id) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(QString(TablesSql) + "AND t.id = :id");
    q.bindValue(":id", id);
    if (!q.exec() || !q.next()) return std::nullopt;
    return fromRow(q);
}

std::optional<DiningTable> RestaurantRepository::billTable(int id) {
    const auto t = table(id);
    return t && t->joinedToId >= 0 ? table(t->joinedToId) : t;
}

bool RestaurantRepository::addTable(const QString &name, int seats) {
    if (name.trimmed().isEmpty() || seats < 1) return false;
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("INSERT INTO dining_tables (name, seats, active) VALUES (:n, :s, TRUE)");
    q.bindValue(":n", name.trimmed());
    q.bindValue(":s", seats);
    return q.exec();
}

bool RestaurantRepository::removeTable(int id) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE dining_tables SET active = FALSE WHERE id = :id AND NOT EXISTS "
              "(SELECT 1 FROM table_sessions WHERE table_id = :id2 AND status <> 'cerrada')");
    q.bindValue(":id", id);
    q.bindValue(":id2", id);
    return q.exec() && q.numRowsAffected() == 1;
}

int RestaurantRepository::open(int tableId, const User &waiter, int guests) {
    const auto t = table(tableId);
    if (!t || t->sessionId >= 0 || guests < 1) return -1;
    const QString waiting = t->waiting ? waitingOrder(tableId) : QString();
    // Dos personas abriendo la misma mesa a la vez: el índice único table_open (ver DatabaseManager) rechaza la segunda.
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("INSERT INTO table_sessions (table_id, waiter_id, waiter_name, guests, status, opened_at) "
              "VALUES (:t, :w, :wn, :g, 'ocupada', :at) RETURNING id");
    q.bindValue(":t", tableId);
    q.bindValue(":w", waiter.id);
    q.bindValue(":wn", waiter.fullName);
    q.bindValue(":g", guests);
    q.bindValue(":at", QDateTime::currentDateTime().toString(Qt::ISODate));
    const int id = DatabaseManager::insertReturningId(q);
    if (id < 0) return id;
    // Lo que el cliente pidió antes de tener mesero llega como preorden: el mesero la confirma con él.
    if (!waiting.isEmpty()) addRequest(id, "preorden", waiting);
    // Se identificó antes de tener mesero: solo si ese teléfono dejó pedido, y llega al mesero para que lo confirme
    // (un registro suelto puede ser de quien ya se fue, o hecho desde fuera con un QR viejo).
    const QJsonArray lines = QJsonDocument::fromJson(waiting.toUtf8()).array();
    const bool ordered = std::any_of(lines.begin(), lines.end(), [&](const QJsonValue &v) {
        return v.toObject().value("diner").toString() == t->customerDiner;
    });
    if (t->customerId >= 0 && ordered) setPendingCustomer(id, QJsonObject{{"id", t->customerId}, {"diner", t->customerDiner}});
    QSqlQuery clear(DatabaseManager::instance().db());
    clear.prepare("UPDATE dining_tables SET waiting_since = NULL, waiting_order = NULL, waiting_customer = NULL WHERE id = ?");
    clear.addBindValue(tableId);
    clear.exec();
    return id;
}

QString RestaurantRepository::waitingOrder(int tableId) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT waiting_order, waiting_since FROM dining_tables WHERE id = ?");
    q.addBindValue(tableId);
    return q.exec() && q.next() && waitingFresh(q.value(1)) ? q.value(0).toString() : QString();
}

bool RestaurantRepository::addWaitingOrder(int tableId, const QJsonArray &lines) {
    QJsonArray all = QJsonDocument::fromJson(waitingOrder(tableId).toUtf8()).array(); // vencido: empieza de cero
    for (const QJsonValue &v : lines) all.append(v);
    if (all.size() > 50) return false; // no llenan la pantalla del mesero
    return setWaitingOrder(tableId, all);
}

bool RestaurantRepository::setWaitingOrder(int tableId, const QJsonArray &lines) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE dining_tables SET waiting_order = :o, waiting_since = :at WHERE id = :id");
    const QVariant null(QMetaType::fromType<QString>()); // vacío: ya no hay pedido en espera, deja de estar azul
    q.bindValue(":o", lines.isEmpty() ? null : QString::fromUtf8(QJsonDocument(lines).toJson(QJsonDocument::Compact)));
    q.bindValue(":at", lines.isEmpty() ? null : QDateTime::currentDateTime().toString(Qt::ISODate));
    q.bindValue(":id", tableId);
    return q.exec();
}

// Agrega líneas a una visita abierta, en la transacción del que llama; saleId >= 0: ya cobradas en esa venta.
static bool insertItems(int sessionId, const QVector<TableItem> &items, int saleId) {
    const QString now = QDateTime::currentDateTime().toString(Qt::ISODate);
    for (const TableItem &it : items) {
        QSqlQuery q(DatabaseManager::instance().db());
        q.prepare("INSERT INTO table_items (session_id, product_id, title, quantity, unit_price, note, diner, created_at, paid_sale_id) "
                  "SELECT :s, :p, :t, :q, :u, :n, :d, :at, :paid WHERE EXISTS "
                  "(SELECT 1 FROM table_sessions WHERE id = :s2 AND status <> 'cerrada')");
        q.bindValue(":s", sessionId);
        q.bindValue(":p", it.productId > 0 ? QVariant(it.productId) : QVariant(QMetaType::fromType<int>()));
        q.bindValue(":t", it.title);
        q.bindValue(":q", it.quantity);
        q.bindValue(":u", it.unitPrice);
        q.bindValue(":n", it.note);
        q.bindValue(":d", it.diner.isEmpty() ? QVariant(QMetaType::fromType<QString>()) : QVariant(it.diner));
        q.bindValue(":at", now);
        q.bindValue(":paid", saleId >= 0 ? QVariant(saleId) : QVariant(QMetaType::fromType<int>()));
        q.bindValue(":s2", sessionId);
        if (!q.exec() || q.numRowsAffected() != 1) return false;
    }
    return true;
}

bool RestaurantRepository::addItems(int sessionId, const QVector<TableItem> &items, int requestId, int userId) {
    auto &mgr = DatabaseManager::instance();
    if (items.isEmpty() || !mgr.begin()) return false;
    if ((requestId == 0 || resolveRequest(sessionId, requestId, userId)) && insertItems(sessionId, items, -1)) return mgr.commit();
    mgr.rollback();
    return false;
}

QVector<TableItem> RestaurantRepository::kitchenItems(int sessionId) {
    QVector<TableItem> result;
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT id, title, quantity, note, done_at IS NOT NULL FROM table_items WHERE session_id = ? ORDER BY id");
    q.addBindValue(sessionId);
    q.exec();
    while (q.next()) {
        TableItem it;
        it.id = q.value(0).toInt();
        it.title = q.value(1).toString();
        it.quantity = q.value(2).toDouble();
        it.note = q.value(3).toString();
        it.done = q.value(4).toBool();
        result.append(it);
    }
    return result;
}

int RestaurantRepository::orderCount(int sessionId) {
    QSqlQuery q(DatabaseManager::instance().db());
    // shortcut: los renglones de un pedido comparten hora, al segundo; dos de la misma mesa en el mismo segundo llevarían el
    // mismo número. Si llega a pasar, guardar el número en table_items.
    q.prepare("SELECT COUNT(DISTINCT created_at) FROM table_items WHERE session_id = ?");
    q.addBindValue(sessionId);
    return q.exec() && q.next() ? q.value(0).toInt() : 0;
}

bool RestaurantRepository::markDone(int sessionId, int itemId) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE table_items SET done_at = ? WHERE id = ? AND session_id = ? AND done_at IS NULL");
    q.addBindValue(QDateTime::currentDateTime().toString(Qt::ISODate));
    q.addBindValue(itemId);
    q.addBindValue(sessionId);
    return q.exec() && q.numRowsAffected() == 1;
}

QVector<TableItem> RestaurantRepository::items(int sessionId) {
    QVector<TableItem> result;
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT product_id, title, quantity, unit_price, note, id, diner FROM table_items "
              "WHERE session_id = :s AND paid_sale_id IS NULL ORDER BY id");
    q.bindValue(":s", sessionId);
    q.exec();
    while (q.next()) {
        TableItem it;
        it.productId = q.isNull(0) ? -1 : q.value(0).toInt();
        it.title = q.value(1).toString();
        it.quantity = q.value(2).toDouble();
        it.unitPrice = q.value(3).toDouble();
        it.note = q.value(4).toString();
        it.id = q.value(5).toInt();
        it.diner = q.value(6).toString();
        result.append(it);
    }
    return result;
}

bool RestaurantRepository::anyPaid(int sessionId) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT 1 FROM table_items WHERE session_id = ? AND paid_sale_id IS NOT NULL");
    q.addBindValue(sessionId);
    return q.exec() && q.next();
}

bool RestaurantRepository::setCustomer(int sessionId, int customerId, const QString &diner) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE table_sessions SET customer_id = :c, customer_diner = :d WHERE id = :s AND status <> 'cerrada'");
    q.bindValue(":c", customerId);
    q.bindValue(":d", diner.isEmpty() ? QVariant(QMetaType::fromType<QString>()) : QVariant(diner));
    q.bindValue(":s", sessionId);
    return q.exec() && q.numRowsAffected() == 1;
}

bool RestaurantRepository::setWaitingCustomer(int tableId, int customerId, const QString &diner) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE dining_tables SET waiting_customer = :c WHERE id = :id AND NOT EXISTS "
              "(SELECT 1 FROM table_sessions WHERE table_id = :id2 AND status <> 'cerrada')");
    const QJsonObject c{{"id", customerId}, {"diner", diner}, {"at", QDateTime::currentDateTime().toString(Qt::ISODate)}};
    q.bindValue(":c", QString::fromUtf8(QJsonDocument(c).toJson(QJsonDocument::Compact)));
    q.bindValue(":id", tableId);
    q.bindValue(":id2", tableId);
    return q.exec() && q.numRowsAffected() == 1;
}

bool RestaurantRepository::requestBill(int sessionId) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE table_sessions SET status = 'cuenta', bill_at = :at WHERE id = :s AND status = 'ocupada'");
    q.bindValue(":at", QDateTime::currentDateTime().toString(Qt::ISODate));
    q.bindValue(":s", sessionId);
    return q.exec() && q.numRowsAffected() == 1;
}

// Ejecuta sql con sus valores; false si falla.
static bool run(const QString &sql, const QVariantList &values) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(sql);
    for (const QVariant &v : values) q.addBindValue(v);
    return q.exec();
}

// Renglones [{code, qty, note, diner}] con el nombre cambiado; changed dice si había alguno.
static QJsonArray renamed(QJsonArray lines, const QString &from, const QString &to, bool *changed) {
    for (int i = 0; i < lines.size(); ++i) {
        QJsonObject o = lines[i].toObject();
        if (o.value("diner").toString() != from) continue;
        o["diner"] = to;
        lines[i] = o;
        *changed = true;
    }
    return lines;
}

bool RestaurantRepository::renameDiner(int tableId, int sessionId, const QString &from, const QString &to) {
    auto &mgr = DatabaseManager::instance();
    if (from.isEmpty() || to.isEmpty() || !mgr.begin()) return false;
    bool ok = true, changed = false;
    if (sessionId < 0) {
        const QJsonArray lines = renamed(QJsonDocument::fromJson(waitingOrder(tableId).toUtf8()).array(), from, to, &changed);
        if (changed) ok = setWaitingOrder(tableId, lines);
        if (const auto t = table(tableId); ok && t && t->customerId >= 0 && t->customerDiner == from)
            ok = setWaitingCustomer(tableId, t->customerId, to);
    } else {
        ok = run("UPDATE table_items SET diner = ? WHERE session_id = ? AND diner = ? AND paid_sale_id IS NULL", {to, sessionId, from})
             && run("UPDATE table_sessions SET customer_diner = ? WHERE id = ? AND customer_diner = ?", {to, sessionId, from});
        for (const TableRequest &r : requests(sessionId)) {
            bool mine = false;
            const QJsonArray lines = r.kind == "preorden" || r.kind == "cliente" ? renamed(r.raw, from, to, &mine) : QJsonArray();
            if (mine && r.kind == "cliente") ok = ok && setPendingCustomer(sessionId, lines.first().toObject()); // sin confirmar: sigue a su nombre
            else if (mine) ok = ok && setPreorder(sessionId, r.id, lines);
        }
    }
    if (!ok) {
        mgr.rollback();
        return false;
    }
    return mgr.commit();
}

bool RestaurantRepository::join(int tableId, int otherId) {
    const auto t = table(tableId), other = table(otherId);
    if (!t || !other || t->id == other->id || t->sessionId < 0 || t->joinedToId >= 0 || other->joinedToId >= 0) return false;
    auto &mgr = DatabaseManager::instance();
    if (!mgr.begin()) return false;
    bool ok;
    if (other->sessionId < 0) { // libre: queda ocupada, sin comensales propios
        ok = run("INSERT INTO table_sessions (table_id, waiter_id, waiter_name, guests, status, opened_at, merged_into) "
                 "VALUES (?, ?, ?, 0, 'ocupada', ?, ?)",
                 {other->id, t->waiterId, t->waiterName, QDateTime::currentDateTime().toString(Qt::ISODate), t->sessionId});
    } else {
        ok = run("UPDATE table_items SET session_id = ? WHERE session_id = ?", {t->sessionId, other->sessionId}) &&
             run("UPDATE table_sessions SET guests = guests + ? WHERE id = ?", {other->guests, t->sessionId}) &&
             run("UPDATE table_sessions SET merged_into = ? WHERE id = ? OR merged_into = ?",
                 {t->sessionId, other->sessionId, other->sessionId});
    }
    if (!ok) {
        mgr.rollback();
        return false;
    }
    return mgr.commit();
}

bool RestaurantRepository::unjoin(int tableId) {
    const auto t = table(tableId);
    if (!t || t->joinedToId < 0) return false;
    const auto root = table(t->joinedToId);
    auto &mgr = DatabaseManager::instance();
    if (!root || !mgr.begin()) return false;
    const bool ok = run("UPDATE table_sessions SET guests = ? WHERE id = ?", {qMax(0, root->guests - t->guests), root->sessionId}) &&
                    run("UPDATE table_sessions SET status = 'cerrada', closed_at = ? WHERE id = ?",
                        {QDateTime::currentDateTime().toString(Qt::ISODate), t->sessionId});
    if (!ok) {
        mgr.rollback();
        return false;
    }
    return mgr.commit();
}

bool RestaurantRepository::pay(int sessionId, const QVector<int> &itemIds, int saleId, const QVector<TableItem> &extra) {
    QSqlQuery q(DatabaseManager::instance().db());
    for (int id : itemIds) {
        q.prepare("UPDATE table_items SET paid_sale_id = ? WHERE id = ? AND session_id = ? AND paid_sale_id IS NULL");
        for (int v : {saleId, id, sessionId}) q.addBindValue(v);
        if (!q.exec() || q.numRowsAffected() != 1) return false; // otra caja ya cobró esa línea
    }
    if (!insertItems(sessionId, extra, saleId)) return false;
    return !items(sessionId).isEmpty() || close(sessionId, saleId);
}

void RestaurantRepository::loadTable(Sale &sale) {
    if (sale.pending || sale.id < 0) return; // su número es de la copia local: en la central sería otra venta
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT t.name, s.waiter_name, s.guests FROM table_items i JOIN table_sessions s ON s.id = i.session_id "
              "JOIN dining_tables t ON t.id = s.table_id WHERE i.paid_sale_id = ? LIMIT 1");
    q.addBindValue(sale.id);
    if (!q.exec() || !q.next()) return;
    sale.tableName = q.value(0).toString();
    sale.waiterName = q.value(1).toString();
    sale.guests = q.value(2).toInt();
}

bool RestaurantRepository::close(int sessionId, int saleId) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE table_sessions SET status = 'cerrada', closed_at = :at, sale_id = :sale "
              "WHERE (id = :s OR merged_into = :s2) AND status <> 'cerrada'");
    q.bindValue(":at", QDateTime::currentDateTime().toString(Qt::ISODate));
    q.bindValue(":sale", saleId < 0 ? QVariant() : QVariant(saleId));
    q.bindValue(":s", sessionId);
    q.bindValue(":s2", sessionId);
    return q.exec() && q.numRowsAffected() >= 1;
}

std::optional<RestaurantRepository::OrderProblem> RestaurantRepository::parseOrder(const QJsonArray &lines, QVector<TableItem> *items) {
    static const QRegularExpression codeRe("^[A-Za-z0-9._-]{1,64}$");
    if (lines.isEmpty() || lines.size() > 50) return OrderProblem{"ORDER_SIZE", "El pedido debe tener de 1 a 50 líneas", {}};
    items->clear();
    for (const QJsonValue &v : lines) {
        const QJsonObject o = v.toObject();
        const QString code = o.value("code").toString();
        const int qty = o.value("qty").toInt();
        const QString note = o.value("note").toString().simplified();
        const QString diner = o.value("diner").toString().simplified();
        if (diner.size() > 20) return OrderProblem{"DINER_NAME_TOO_LONG", "El nombre para la cuenta es muy largo (máximo 20 letras)", {}};
        if (!codeRe.match(code).hasMatch()) return OrderProblem{"INVALID_PRODUCT_CODE", "Código no válido: %1", {code.left(40)}};
        const auto product = ProductRepository::findByBarcode(code);
        if (!product || !product->active) return OrderProblem{"PRODUCT_UNAVAILABLE", "Ya no está disponible el producto %1", {code}};
        if (product->soldByWeight) return OrderProblem{"SOLD_BY_WEIGHT", "%1 se vende a granel: no se puede pedir en mesa", {product->title}};
        if (qty < 1 || qty > 99) return OrderProblem{"INVALID_QUANTITY_FOR", "Cantidad no válida para %1", {product->title}};
        if (note.size() > 100) return OrderProblem{"NOTE_TOO_LONG", "La nota es muy larga (máximo 100 letras)", {}};
        items->append({-1, product->id, product->title, double(qty), product->price, note, diner});
    }
    return std::nullopt;
}

static QString randomKey() {
    quint32 bytes[3];
    QRandomGenerator::system()->fillRange(bytes); // 96 bits: no se adivina
    return QByteArray(reinterpret_cast<const char *>(bytes), sizeof bytes).toHex();
}

QString RestaurantRepository::rateKey(int sessionId) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT rate_key FROM table_sessions WHERE id = ?");
    q.addBindValue(sessionId);
    if (!q.exec() || !q.next()) return {};
    if (q.value(0).toString().size() >= 16) return q.value(0).toString();
    const QString key = randomKey();
    // Dos teléfonos a la vez: solo se guarda el primero, y los dos leen ese.
    run("UPDATE table_sessions SET rate_key = ? WHERE id = ? AND rate_key IS NULL", {key, sessionId});
    q.exec();
    return q.next() ? q.value(0).toString() : QString();
}

QString RestaurantRepository::qrKey(int tableId) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT qr_key FROM dining_tables WHERE id = ?");
    q.addBindValue(tableId);
    if (q.exec() && q.next() && q.value(0).toString().size() >= 16) return q.value(0).toString();
    const QString key = randomKey();
    return run("UPDATE dining_tables SET qr_key = ? WHERE id = ?", {key, tableId}) ? key : QString();
}

bool RestaurantRepository::renewQrKeys() { return run("UPDATE dining_tables SET qr_key = NULL", {}); }

bool RestaurantRepository::checkKey(int tableId, const QString &key) {
    if (key.size() < 16) return false;
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT qr_key FROM dining_tables WHERE id = ? AND active = TRUE");
    q.addBindValue(tableId);
    return q.exec() && q.next() && q.value(0).toString() == key;
}

static TableRequest requestFromRow(const QSqlQuery &q) {
    TableRequest r;
    r.id = q.value(0).toInt();
    r.kind = q.value(1).toString();
    const QString payload = q.value(2).toString();
    if (r.kind == "preorden") {
        r.raw = QJsonDocument::fromJson(payload.toUtf8()).array();
        // Con uno que ya no se vende, ninguno: confirmar solo los anteriores perdería el resto sin que nadie lo note.
        if (RestaurantRepository::parseOrder(r.raw, &r.lines)) r.lines.clear();
    }
    else r.note = payload;
    return r;
}

QVector<TableRequest> RestaurantRepository::requests(int sessionId) {
    QVector<TableRequest> result;
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT id, kind, payload FROM table_requests WHERE session_id = ? AND resolved_at IS NULL ORDER BY id");
    q.addBindValue(sessionId);
    q.exec();
    while (q.next()) result.append(requestFromRow(q));
    // Cliente que se identificó sin mesero: hasta que el mesero lo confirme, al final de la lista.
    QSqlQuery c(DatabaseManager::instance().db());
    c.prepare("SELECT pending_customer FROM table_sessions WHERE id = ? AND pending_customer IS NOT NULL");
    c.addBindValue(sessionId);
    if (c.exec() && c.next()) {
        TableRequest r;
        r.id = 0;
        r.kind = "cliente";
        const QJsonObject o = QJsonDocument::fromJson(c.value(0).toString().toUtf8()).object();
        r.raw = QJsonArray{o};
        if (const auto found = CustomerRepository::find(o.value("id").toInt(-1))) r.note = found->name + " (" + found->number + ")";
        result.append(r);
    }
    return result;
}

bool RestaurantRepository::setPendingCustomer(int sessionId, const QJsonObject &customer) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE table_sessions SET pending_customer = ? WHERE id = ? AND status <> 'cerrada'");
    q.addBindValue(customer.isEmpty() ? QVariant(QMetaType::fromType<QString>()) : QString::fromUtf8(QJsonDocument(customer).toJson(QJsonDocument::Compact)));
    q.addBindValue(sessionId);
    return q.exec() && q.numRowsAffected() == 1;
}

std::optional<TableRequest> RestaurantRepository::request(int sessionId, int requestId) {
    if (requestId == 0) // el cliente por confirmar
        for (const TableRequest &r : requests(sessionId))
            if (r.kind == "cliente") return r;
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT id, kind, payload FROM table_requests WHERE id = ? AND session_id = ? AND resolved_at IS NULL");
    q.addBindValue(requestId);
    q.addBindValue(sessionId);
    if (!q.exec() || !q.next()) return std::nullopt;
    return requestFromRow(q);
}

bool RestaurantRepository::addRequest(int sessionId, const QString &kind, const QString &payload) {
    if (kind != "preorden" && kind != "complementos" && kind != "platos") return false;
    const QVector<TableRequest> pending = requests(sessionId);
    int same = 0;
    for (const TableRequest &r : pending) same += r.kind == kind;
    // Volver a tocar el botón no repite el aviso. Preórdenes sin confirmar: una por comensal (mínimo 3, máximo 20),
    // para que en una mesa de 8 cada quien pida desde su teléfono.
    QSqlQuery g(DatabaseManager::instance().db());
    g.prepare("SELECT guests FROM table_sessions WHERE id = ?");
    g.addBindValue(sessionId);
    const int preorders = std::clamp(g.exec() && g.next() ? g.value(0).toInt() : 0, 3, 20);
    if (pending.size() >= preorders + 2 || same >= (kind == "preorden" ? preorders : 1)) return false;
    return run("INSERT INTO table_requests (session_id, kind, payload, created_at) VALUES (?, ?, ?, ?)",
               {sessionId, kind, payload, QDateTime::currentDateTime().toString(Qt::ISODate)});
}

bool RestaurantRepository::setPreorder(int sessionId, int requestId, const QJsonArray &lines) {
    if (lines.isEmpty()) return resolveRequest(sessionId, requestId, -1); // -1: la canceló el cliente
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE table_requests SET payload = ? WHERE id = ? AND session_id = ? AND kind = 'preorden' AND resolved_at IS NULL");
    q.addBindValue(QString::fromUtf8(QJsonDocument(lines).toJson(QJsonDocument::Compact)));
    q.addBindValue(requestId);
    q.addBindValue(sessionId);
    return q.exec() && q.numRowsAffected() == 1;
}

bool RestaurantRepository::resolveRequest(int sessionId, int requestId, int userId) {
    if (requestId == 0) return setPendingCustomer(sessionId, {}); // el cliente por confirmar: confirmado o descartado
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE table_requests SET resolved_at = ?, resolved_by = ? WHERE id = ? AND session_id = ? AND resolved_at IS NULL");
    q.addBindValue(QDateTime::currentDateTime().toString(Qt::ISODate));
    q.addBindValue(userId);
    q.addBindValue(requestId);
    q.addBindValue(sessionId);
    return q.exec() && q.numRowsAffected() == 1;
}

bool RestaurantRepository::rate(int sessionId, int waiterId, int stars, const QString &comment) {
    if (stars < 1 || stars > 5 || comment.size() >= 255 || rated(sessionId)) return false;
    return run("INSERT INTO waiter_ratings (session_id, waiter_id, stars, comment, created_at) VALUES (?, ?, ?, ?, ?)",
               {sessionId, waiterId, stars, comment, QDateTime::currentDateTime().toString(Qt::ISODate)});
}

bool RestaurantRepository::rated(int sessionId) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT 1 FROM waiter_ratings WHERE session_id = ?");
    q.addBindValue(sessionId);
    return q.exec() && q.next();
}

std::optional<RateableVisit> RestaurantRepository::lastVisitToRate(int tableId) {
    // Fechas en texto ISO: se comparan como texto.
    const QString since = QDateTime::currentDateTime().addSecs(-RateGraceMinutes * 60).toString(Qt::ISODate);
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT id, waiter_id, waiter_name, rate_key FROM table_sessions WHERE table_id = ? AND status = 'cerrada' "
              "AND COALESCE(bill_at, closed_at) >= ? ORDER BY closed_at DESC LIMIT 1");
    q.addBindValue(tableId);
    q.addBindValue(since);
    if (!q.exec() || !q.next()) return std::nullopt;
    return RateableVisit{q.value(0).toInt(), q.value(1).toInt(), q.value(2).toString(), q.value(3).toString()};
}

// opened_at es texto ISO: el rango se compara como texto ("2026-12-01" <= x < "2026-12-15").
static QVariantList range(const QDate &from, const QDate &to) {
    return {from.toString(Qt::ISODate), to.addDays(1).toString(Qt::ISODate)};
}

static QSqlQuery select(const QString &sql, const QVariantList &values) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(sql);
    for (const QVariant &v : values) q.addBindValue(v);
    q.exec();
    return q;
}

QVector<TableUsage> RestaurantRepository::tableUsage(const QDate &from, const QDate &to) {
    QVector<TableUsage> result;
    QSqlQuery q = select("SELECT t.id, t.name, COUNT(s.id), COALESCE(SUM(s.guests), 0) FROM dining_tables t "
                         "LEFT JOIN table_sessions s ON s.table_id = t.id AND s.opened_at >= ? AND s.opened_at < ? "
                         "WHERE t.active = TRUE GROUP BY t.id, t.name ORDER BY t.name", range(from, to));
    while (q.next()) result.append({q.value(0).toInt(), q.value(1).toString(), q.value(2).toInt(), q.value(3).toInt()});
    return result;
}

QVector<DishStat> RestaurantRepository::topDishes(const QDate &from, const QDate &to, int limit) {
    QVector<DishStat> result;
    QSqlQuery q = select("SELECT i.title, SUM(i.quantity), SUM(i.quantity * i.unit_price) FROM table_items i "
                         "JOIN table_sessions s ON s.id = i.session_id WHERE s.opened_at >= ? AND s.opened_at < ? "
                         "GROUP BY i.title ORDER BY 2 DESC, 3 DESC LIMIT " + QString::number(limit), range(from, to));
    while (q.next()) result.append({q.value(0).toString(), q.value(1).toDouble(), q.value(2).toDouble()});
    return result;
}

QVector<WaiterStat> RestaurantRepository::waiterStats(const QDate &from, const QDate &to) {
    QVector<WaiterStat> result;
    // Meseros activos aunque no hayan atendido, y quien haya atendido en el periodo (un gerente, un mesero ya dado de baja).
    QSqlQuery q = select(
        "SELECT u.id, u.full_name, "
        " (SELECT COUNT(*) FROM table_sessions s WHERE s.waiter_id = u.id AND s.merged_into IS NULL AND s.opened_at >= ? AND s.opened_at < ?), "
        " (SELECT COALESCE(SUM(s.guests), 0) FROM table_sessions s WHERE s.waiter_id = u.id AND s.opened_at >= ? AND s.opened_at < ?), "
        " (SELECT COUNT(*) FROM waiter_ratings r WHERE r.waiter_id = u.id AND r.created_at >= ? AND r.created_at < ?), "
        " (SELECT COALESCE(SUM(r.stars), 0) FROM waiter_ratings r WHERE r.waiter_id = u.id AND r.created_at >= ? AND r.created_at < ?), "
        " u.active "
        "FROM users u", range(from, to) + range(from, to) + range(from, to) + range(from, to));
    QSet<int> waiters; // los que atienden mesas, según su rol
    for (const User &u : UserRepository::all()) if (u.servesTables()) waiters.insert(u.id);
    while (q.next()) {
        WaiterStat w;
        w.id = q.value(0).toInt();
        w.name = q.value(1).toString();
        w.tables = q.value(2).toInt();
        w.guests = q.value(3).toInt();
        w.ratings = q.value(4).toInt();
        w.avgStars = w.ratings ? q.value(5).toDouble() / w.ratings : 0.0;
        const bool activeWaiter = waiters.contains(w.id) && q.value(6).toBool();
        if (w.tables || w.ratings || activeWaiter) result.append(w);
    }
    scoreWaiters(result);
    return result;
}

QVector<WaiterRating> RestaurantRepository::ratings(const QDate &from, const QDate &to) {
    QVector<WaiterRating> result;
    QSqlQuery q = select("SELECT u.full_name, r.stars, r.comment, r.created_at FROM waiter_ratings r JOIN users u ON u.id = r.waiter_id "
                         "WHERE r.created_at >= ? AND r.created_at < ? ORDER BY r.created_at DESC", range(from, to));
    while (q.next())
        result.append({q.value(0).toString(), q.value(1).toInt(), q.value(2).toString(),
                       QDateTime::fromString(q.value(3).toString(), Qt::ISODate).toString("dd/MM/yyyy HH:mm")});
    return result;
}

void RestaurantRepository::scoreWaiters(QVector<WaiterStat> &waiters) {
    // Cada mesero empieza con 5 calificaciones "de relleno" de 3 estrellas (neutral): subir exige varias buenas.
    // (Con el promedio del restaurante como relleno, una sola de 5 seguía ganándole a cincuenta de 4.8.)
    constexpr double Prior = 5, Neutral = 3;
    int maxTables = 0, maxGuests = 0;
    for (const WaiterStat &w : waiters) {
        maxTables = qMax(maxTables, w.tables);
        maxGuests = qMax(maxGuests, w.guests);
    }
    for (WaiterStat &w : waiters) {
        const double adjusted = (Prior * Neutral + w.avgStars * w.ratings) / (Prior + w.ratings);
        w.score = 100 * (0.5 * adjusted / 5 + 0.25 * (maxTables ? double(w.tables) / maxTables : 0)
                         + 0.25 * (maxGuests ? double(w.guests) / maxGuests : 0));
    }
    std::stable_sort(waiters.begin(), waiters.end(), [](const WaiterStat &a, const WaiterStat &b) { return a.score > b.score; });
}

QVector<GameCharacter> RestaurantRepository::characters() {
    QVector<GameCharacter> result;
    QSqlQuery q("SELECT id, name FROM game_characters ORDER BY name", DatabaseManager::instance().db());
    while (q.next()) result.append({q.value(0).toInt(), q.value(1).toString()});
    return result;
}

QByteArray RestaurantRepository::characterPhoto(int id) {
    QSqlQuery q = select("SELECT photo FROM game_characters WHERE id = ?", {id});
    return q.next() ? q.value(0).toByteArray() : QByteArray();
}

QString RestaurantRepository::saveCharacter(int id, const QString &name, const QByteArray &photo) {
    const QString clean = name.simplified();
    if (clean.isEmpty() || clean.size() > 30) return QObject::tr("characters_name_length");
    if (id < 0) {
        if (photo.isEmpty()) return QObject::tr("characters_photo_required");
        if (characters().size() >= MaxCharacters) return QObject::tr("characters_maximum").arg(MaxCharacters);
        return run("INSERT INTO game_characters (name, photo) VALUES (?, ?)", {clean, photo}) ? QString() : QObject::tr("common_could_not_save");
    }
    const bool ok = photo.isEmpty() ? run("UPDATE game_characters SET name = ? WHERE id = ?", {clean, id})
                                    : run("UPDATE game_characters SET name = ?, photo = ? WHERE id = ?", {clean, photo, id});
    return ok ? QString() : QObject::tr("common_could_not_save");
}

bool RestaurantRepository::removeCharacter(int id, const User &by) {
    return DatabaseManager::instance().removeLogged("game_characters", "name", id, by);
}

QVector<GamePrompt> RestaurantRepository::prompts() {
    QVector<GamePrompt> result;
    QSqlQuery q("SELECT id, kind, text FROM game_prompts ORDER BY kind, id", DatabaseManager::instance().db());
    while (q.next()) result.append({q.value(0).toInt(), q.value(1).toString(), q.value(2).toString()});
    return result;
}

QString RestaurantRepository::savePrompt(int id, const QString &kind, const QString &text) {
    const QString clean = text.simplified();
    if (kind != "verdad" && kind != "reto") return QObject::tr("prompts_invalid_type");
    if (clean.isEmpty() || clean.size() > 200) return QObject::tr("prompts_length");
    if (id >= 0) return run("UPDATE game_prompts SET text = ? WHERE id = ?", {clean, id}) ? QString() : QObject::tr("common_could_not_save");
    int count = 0;
    for (const GamePrompt &p : prompts()) count += p.kind == kind;
    if (count >= MaxPrompts) return QObject::tr("prompts_maximum").arg(MaxPrompts);
    return run("INSERT INTO game_prompts (kind, text) VALUES (?, ?)", {kind, clean}) ? QString() : QObject::tr("common_could_not_save");
}

bool RestaurantRepository::removePrompt(int id, const User &by) {
    return DatabaseManager::instance().removeLogged("game_prompts", "text", id, by);
}
