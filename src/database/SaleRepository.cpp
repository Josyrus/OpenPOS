#include "include/SaleRepository.h"
#include "include/DatabaseManager.h"
#include "include/ProductRepository.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QVariant>
#include <QUuid>

static Sale fromSaleQuery(QSqlQuery &q);

// Inserta la venta con sus renglones y descuenta existencias, dentro de la transacción del que llama.
// 1 = insertada, 0 = ya estaba (mismo uuid: se subió antes), -1 = error.
static int insertSale(QSqlDatabase &db, Sale &sale, QString *error) {
    // La parte con tarjeta manda: todo, nada o una parte (mixto). Nunca más que el total.
    if (sale.paymentMethod == "tarjeta") sale.cardAmount = sale.total();
    else if (sale.paymentMethod == "efectivo") sale.cardAmount = 0;
    else if (sale.cardAmount <= 0 || sale.cardAmount > sale.total()) {
        *error = "El pago mixto necesita una parte con tarjeta entre $0 y el total.";
        return -1;
    }
    QSqlQuery q(db);
    q.prepare(R"(
        INSERT INTO sales (timestamp, user_id, seller_name, store_description, total_discount, total, uuid,
                           customer_name, payment_method, card_amount)
        VALUES (:ts, :uid, :sn, :sd, :td, :total, :uuid, :cn, :pm, :card) ON CONFLICT (uuid) DO NOTHING RETURNING id
    )");
    q.bindValue(":ts", sale.timestamp.toString(Qt::ISODate));
    q.bindValue(":uid", sale.userId);
    q.bindValue(":sn", sale.sellerName);
    q.bindValue(":sd", sale.storeDescription);
    q.bindValue(":td", sale.totalDiscount);
    q.bindValue(":total", sale.total());
    q.bindValue(":uuid", sale.uuid);
    q.bindValue(":cn", sale.customerName.isEmpty() ? QVariant() : QVariant(sale.customerName));
    q.bindValue(":pm", sale.paymentMethod);
    q.bindValue(":card", sale.cardAmount);
    if (!q.exec()) {
        *error = q.lastError().text();
        return -1;
    }
    if (!q.next()) return 0;
    const int saleId = q.value(0).toInt();
    q.finish(); // SQLite no deja cerrar la transacción con la sentencia abierta

    for (const auto &item : sale.items) {
        QSqlQuery iq(db);
        iq.prepare(R"(
            INSERT INTO sale_items (sale_id, product_id, title, quantity, unit_price, discount)
            VALUES (:sid, :pid, :t, :q, :up, :d)
        )");
        iq.bindValue(":sid", saleId);
        iq.bindValue(":pid", item.productId > 0 ? QVariant(item.productId) : QVariant());
        iq.bindValue(":t", item.title);
        iq.bindValue(":q", item.quantity);
        iq.bindValue(":up", item.unitPrice);
        iq.bindValue(":d", item.discount);
        if (!iq.exec()) {
            *error = iq.lastError().text();
            return -1;
        }
        if (item.productId > 0) {
            QSqlQuery stock(db);
            stock.prepare("UPDATE products SET stock = stock - :q WHERE id = :id");
            stock.bindValue(":q", item.quantity);
            stock.bindValue(":id", item.productId);
            if (!stock.exec()) {
                *error = stock.lastError().text();
                return -1;
            }
        }
    }
    sale.id = saleId;
    return 1;
}

bool SaleRepository::create(Sale &sale) {
    if (sale.uuid.isEmpty()) sale.uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto &mgr = DatabaseManager::instance();
    QString error;
    mgr.db(); // detecta si se cayó la central
    if (mgr.isOffline()) {
        // Queda en la copia de esta caja (también descuenta ahí las existencias) y se sube al reconectar.
        QSqlDatabase &cache = mgr.cache();
        cache.transaction();
        if (insertSale(cache, sale, &error) < 0) {
            cache.rollback();
            return false;
        }
        return cache.commit();
    }
    mgr.begin();
    if (insertSale(mgr.db(), sale, &error) < 0) {
        mgr.rollback();
        return false;
    }
    return mgr.commit();
}

int SaleRepository::uploadPending(QString *error) {
    auto &mgr = DatabaseManager::instance();
    QSqlDatabase &cache = mgr.cache();
    QVector<Sale> pending;
    QSqlQuery sel("SELECT * FROM sales ORDER BY id", cache);
    while (sel.next()) {
        Sale s = fromSaleQuery(sel);
        s.uuid = sel.value("uuid").toString();
        pending << s;
    }
    for (Sale &s : pending) {
        QSqlQuery items(cache);
        items.prepare("SELECT * FROM sale_items WHERE sale_id = :id");
        items.bindValue(":id", s.id);
        items.exec();
        while (items.next()) {
            SaleItem it;
            it.productId = items.value("product_id").isNull() ? -1 : items.value("product_id").toInt();
            it.title = items.value("title").toString();
            it.quantity = items.value("quantity").toDouble();
            it.unitPrice = items.value("unit_price").toDouble();
            it.discount = items.value("discount").toDouble();
            s.items << it;
        }
    }

    int sent = 0;
    for (Sale &s : pending) {
        const int localId = s.id;
        mgr.begin();
        if (insertSale(mgr.db(), s, error) < 0) {
            mgr.rollback();
            return sent; // se reintenta en la próxima sincronización
        }
        if (!mgr.commit()) {
            *error = mgr.db().lastError().text();
            return sent;
        }
        // Ya está en la central. Si la app se cierra antes de borrarla aquí, el uuid evita duplicarla al reintentar.
        QSqlQuery del(cache);
        del.prepare("DELETE FROM sale_items WHERE sale_id = :id");
        del.bindValue(":id", localId);
        del.exec();
        del.prepare("DELETE FROM sales WHERE id = :id");
        del.bindValue(":id", localId);
        del.exec();
        ++sent;
    }
    return sent;
}

static Sale fromSaleQuery(QSqlQuery &q) {
    Sale s;
    s.id = q.value("id").toInt();
    s.timestamp = QDateTime::fromString(q.value("timestamp").toString(), Qt::ISODate);
    s.userId = q.value("user_id").toInt();
    s.sellerName = q.value("seller_name").toString();
    s.storeDescription = q.value("store_description").toString();
    s.totalDiscount = q.value("total_discount").toDouble();
    s.customerName = q.value("customer_name").toString();
    s.paymentMethod = q.value("payment_method").toString();
    s.cardAmount = q.value("card_amount").toDouble();
    return s;
}

QVector<Sale> SaleRepository::salesForDay(const QDate &day, int userId) {
    QVector<Sale> result;
    QSqlQuery q(DatabaseManager::instance().db());
    QString sql = "SELECT * FROM sales WHERE substr(timestamp, 1, 10) = :d";
    if (userId > 0) sql += " AND user_id = :uid";
    q.prepare(sql);
    q.bindValue(":d", day.toString(Qt::ISODate));
    if (userId > 0) q.bindValue(":uid", userId);
    if (q.exec()) {
        while (q.next()) result.append(fromSaleQuery(q));
    }
    return result;
}

double SaleRepository::totalSalesSince(int userId, const QDateTime &since, const QString &paymentMethod) {
    QSqlQuery q(DatabaseManager::instance().db());
    // Un pago mixto suma su parte en efectivo a uno y su parte con tarjeta al otro.
    q.prepare(QString("SELECT COALESCE(SUM(%1),0) FROM sales WHERE user_id = :uid AND timestamp >= :since")
                  .arg(paymentMethod == "tarjeta" ? "card_amount" : "total - card_amount"));
    q.bindValue(":uid", userId);
    q.bindValue(":since", since.toString(Qt::ISODate));
    if (q.exec() && q.next()) return q.value(0).toDouble();
    return 0.0;
}

bool SaleRepository::createReturn(ReturnRecord &ret) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(R"(
        INSERT INTO returns (sale_id, product_id, product_title, quantity, reason, user_id, seller_name, timestamp, admin_notified)
        VALUES (:sid, :pid, :pt, :q, :r, :uid, :sn, :ts, FALSE) RETURNING id
    )");
    q.bindValue(":sid", ret.saleId > 0 ? QVariant(ret.saleId) : QVariant());
    q.bindValue(":pid", ret.productId > 0 ? QVariant(ret.productId) : QVariant());
    q.bindValue(":pt", ret.productTitle);
    q.bindValue(":q", ret.quantity);
    q.bindValue(":r", ret.reason);
    q.bindValue(":uid", ret.userId);
    q.bindValue(":sn", ret.sellerName);
    q.bindValue(":ts", ret.timestamp.toString(Qt::ISODate));

    const int newId = DatabaseManager::insertReturningId(q);
    if (newId < 0) return false;
    ret.id = newId;

    // Regresa el producto a stock si se rastrea inventario
    if (ret.productId > 0) {
        ProductRepository::adjustStock(ret.productId, ret.quantity);
    }
    return true;
}

QVector<ReturnRecord> SaleRepository::allReturns(bool onlyUnnotified) {
    QVector<ReturnRecord> result;
    QString sql = "SELECT * FROM returns";
    if (onlyUnnotified) sql += " WHERE admin_notified = FALSE";
    sql += " ORDER BY timestamp DESC";
    QSqlQuery q(sql, DatabaseManager::instance().db());
    while (q.next()) {
        ReturnRecord r;
        r.id = q.value("id").toInt();
        r.saleId = q.value("sale_id").toInt();
        r.productId = q.value("product_id").toInt();
        r.productTitle = q.value("product_title").toString();
        r.quantity = q.value("quantity").toDouble();
        r.reason = q.value("reason").toString();
        r.userId = q.value("user_id").toInt();
        r.sellerName = q.value("seller_name").toString();
        r.timestamp = QDateTime::fromString(q.value("timestamp").toString(), Qt::ISODate);
        r.adminNotified = q.value("admin_notified").toBool();
        result.append(r);
    }
    return result;
}

bool SaleRepository::markReturnNotified(int returnId) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE returns SET admin_notified = TRUE WHERE id = :id");
    q.bindValue(":id", returnId);
    return q.exec();
}

bool SaleRepository::createCashCut(CashCut &cut) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(R"(
        INSERT INTO cash_cuts (user_id, seller_name, timestamp, system_total, counted_total, difference, notes, card_total)
        VALUES (:uid, :sn, :ts, :st, :ct, :diff, :notes, :card) RETURNING id
    )");
    q.bindValue(":uid", cut.userId);
    q.bindValue(":sn", cut.sellerName);
    q.bindValue(":ts", cut.timestamp.toString(Qt::ISODate));
    q.bindValue(":st", cut.systemTotal);
    q.bindValue(":ct", cut.countedTotal);
    q.bindValue(":diff", cut.difference);
    q.bindValue(":notes", cut.notes);
    q.bindValue(":card", cut.cardTotal);

    const int newId = DatabaseManager::insertReturningId(q);
    if (newId < 0) return false;
    cut.id = newId;
    return true;
}

QVector<CashCut> SaleRepository::allCashCuts() {
    QVector<CashCut> result;
    QSqlQuery q("SELECT * FROM cash_cuts ORDER BY timestamp DESC", DatabaseManager::instance().db());
    while (q.next()) {
        CashCut c;
        c.id = q.value("id").toInt();
        c.userId = q.value("user_id").toInt();
        c.sellerName = q.value("seller_name").toString();
        c.timestamp = QDateTime::fromString(q.value("timestamp").toString(), Qt::ISODate);
        c.systemTotal = q.value("system_total").toDouble();
        c.countedTotal = q.value("counted_total").toDouble();
        c.difference = q.value("difference").toDouble();
        c.notes = q.value("notes").toString();
        c.cardTotal = q.value("card_total").toDouble();
        result.append(c);
    }
    return result;
}

QDateTime SaleRepository::lastCutTimestamp(int userId) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT MAX(timestamp) FROM cash_cuts WHERE user_id = :uid");
    q.bindValue(":uid", userId);
    if (q.exec() && q.next() && !q.value(0).isNull()) {
        return QDateTime::fromString(q.value(0).toString(), Qt::ISODate);
    }
    // Si no hay corte previo, se toma desde el inicio del día actual
    return QDateTime(QDate::currentDate(), QTime(0, 0, 0));
}
