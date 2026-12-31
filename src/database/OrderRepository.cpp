#include "include/OrderRepository.h"
#include "include/DatabaseManager.h"
#include <QHash>
#include <QSqlQuery>
#include <QVariant>

static OrderItem itemFromRow(const QSqlQuery &q) {
    OrderItem it;
    it.id = q.value("id").toInt();
    it.productId = q.value("product_id").isNull() ? -1 : q.value("product_id").toInt();
    it.title = q.value("title").toString();
    it.details = q.value("details").toString();
    it.quantity = q.value("quantity").toDouble();
    it.unitPrice = q.value("unit_price").toDouble();
    it.discount = q.value("discount").toDouble();
    it.lotId = q.value("lot_id").isNull() ? -1 : q.value("lot_id").toInt();
    it.byWeight = saleUnit(q.value("by_weight").toBool(), q.value("by_volume").toBool());
    return it;
}

// Pedidos de where (vacío = todos), con sus líneas: dos consultas, no una por pedido.
static QVector<Order> load(const QString &where = {}, const QVariant &arg = {}) {
    QSqlDatabase &db = DatabaseManager::instance().db();
    QVector<Order> result;
    QHash<int, int> index; // id -> posición en result
    QSqlQuery q(db);
    q.prepare("SELECT * FROM orders " + where + " ORDER BY id DESC");
    if (!where.isEmpty()) q.addBindValue(arg);
    if (!q.exec()) return result;
    while (q.next()) {
        Order o;
        o.id = q.value("id").toInt();
        o.createdAt = QDateTime::fromString(q.value("created_at").toString(), Qt::ISODate);
        o.userId = q.value("user_id").toInt();
        o.sellerName = q.value("seller_name").toString();
        o.customerId = q.value("customer_id").isNull() ? -1 : q.value("customer_id").toInt();
        o.customerName = q.value("customer_name").toString();
        o.customerPhone = q.value("customer_phone").toString();
        o.status = q.value("status").toString();
        o.saleId = q.value("sale_id").isNull() ? -1 : q.value("sale_id").toInt();
        index.insert(o.id, result.size());
        result.append(o);
    }
    if (result.isEmpty()) return result;
    QSqlQuery iq(db);
    iq.prepare("SELECT * FROM order_items " + QString(where.isEmpty() ? "" : "WHERE order_id = ?") + " ORDER BY id");
    if (!where.isEmpty()) iq.addBindValue(arg);
    if (!iq.exec()) return {};
    while (iq.next())
        if (const auto at = index.find(iq.value("order_id").toInt()); at != index.end()) result[*at].items.append(itemFromRow(iq));
    return result;
}

bool OrderRepository::create(Order &order) {
    if (order.items.isEmpty() || order.customerName.isEmpty()) return false;
    for (const OrderItem &it : order.items)
        if (it.title.trimmed().isEmpty() || it.quantity <= 0 || it.unitPrice < 0) return false;
    auto &mgr = DatabaseManager::instance();
    mgr.db(); // detecta si se cayó la central
    if (mgr.isOffline() || !mgr.begin()) return false;
    QSqlQuery q(mgr.db());
    q.prepare("INSERT INTO orders (created_at, user_id, seller_name, customer_id, customer_name, customer_phone, status) "
              "VALUES (?, ?, ?, ?, ?, ?, 'pendiente') RETURNING id");
    q.addBindValue(order.createdAt.toString(Qt::ISODate));
    q.addBindValue(order.userId);
    q.addBindValue(order.sellerName);
    q.addBindValue(order.customerId >= 0 ? QVariant(order.customerId) : QVariant());
    q.addBindValue(order.customerName);
    q.addBindValue(order.customerPhone.isNull() ? QString("") : order.customerPhone);
    const int id = DatabaseManager::insertReturningId(q);
    if (id < 0) return mgr.rollback(), false;
    for (OrderItem &it : order.items) {
        QSqlQuery iq(mgr.db());
        iq.prepare("INSERT INTO order_items (order_id, product_id, title, details, quantity, unit_price, discount, by_weight, by_volume, lot_id) "
                   "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?) RETURNING id");
        iq.addBindValue(id);
        iq.addBindValue(it.productId > 0 ? QVariant(it.productId) : QVariant());
        iq.addBindValue(it.title.trimmed());
        iq.addBindValue(it.details.trimmed().isNull() ? QString("") : it.details.trimmed()); // un QString nulo iría como NULL
        iq.addBindValue(it.quantity);
        iq.addBindValue(it.unitPrice);
        iq.addBindValue(it.discount);
        iq.addBindValue(it.byWeight != ByPiece);
        iq.addBindValue(it.byWeight == ByVolume);
        iq.addBindValue(it.lotId > 0 ? QVariant(it.lotId) : QVariant());
        it.id = DatabaseManager::insertReturningId(iq);
        if (it.id < 0) return mgr.rollback(), false;
    }
    if (!mgr.commit()) return false;
    order.id = id;
    order.status = "pendiente";
    return true;
}

QVector<Order> OrderRepository::all() { return load(); }

std::optional<Order> OrderRepository::find(int id) {
    const QVector<Order> found = load("WHERE id = ?", id);
    if (found.isEmpty()) return std::nullopt;
    return found.first();
}

bool OrderRepository::setItemPrice(int orderId, int itemId, double price) {
    if (price < 0) return false;
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE order_items SET unit_price = ? WHERE id = ? AND order_id = ? AND product_id IS NULL "
              "AND order_id IN (SELECT id FROM orders WHERE status = 'pendiente')");
    q.addBindValue(price);
    q.addBindValue(itemId);
    q.addBindValue(orderId);
    return q.exec() && q.numRowsAffected() == 1;
}

static bool closeOrder(int id, const char *status, const QVariant &saleId) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE orders SET status = ?, sale_id = ? WHERE id = ? AND status = 'pendiente'");
    q.addBindValue(status);
    q.addBindValue(saleId);
    q.addBindValue(id);
    return q.exec() && q.numRowsAffected() == 1;
}

bool OrderRepository::cancel(int id) { return closeOrder(id, "cancelado", QVariant()); }

bool OrderRepository::complete(int id, int saleId) { return saleId > 0 && closeOrder(id, "completado", saleId); }
