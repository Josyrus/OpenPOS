#include "include/SaleRepository.h"
#include "include/DatabaseManager.h"
#include "include/CustomerRepository.h"
#include "include/OrderRepository.h"
#include "include/ProductRepository.h"
#include "include/LotRepository.h"
#include "include/RestaurantRepository.h"
#include "include/StoreConfigRepository.h"
#include "../models/StoredText.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QVariant>
#include <QUuid>
#include <QSet>
#include <QDebug>
#include <algorithm>
#include <tuple>

static Sale fromSaleQuery(QSqlQuery &q);

// Inserta la venta con sus renglones y descuenta existencias, dentro de la transacción del que llama.
// 1 = insertada, 0 = ya estaba (mismo uuid: se subió antes), -1 = error.
// history: viene de otro programa; no es de ninguna caja (no entra en cortes) ni mueve existencias.
static int insertSale(QSqlDatabase &db, Sale &sale, QString *error, bool history = false) {
    // Cada medio paga todo, nada o una parte (mixto); el resto es efectivo. Entre todos, nunca más que el total.
    const QString &pm = sale.paymentMethod;
    const double total = sale.total();
    if (pm != "mixto" && pm != "vales") sale.valeAmount = 0;
    if (pm != "mixto") sale.cardAmount = pm == "tarjeta" ? total : 0;
    if (pm != "mixto") sale.transferAmount = pm == "transferencia" ? total : 0;
    if (pm == "vales" && (sale.valeAmount <= 0 || sale.valeAmount > total + 0.005)) {
        *error = QObject::tr("sell_vouchers_amount_range");
        return -1;
    }
    if (pm != "fiado") sale.creditAmount = 0;
    else if (sale.customerId < 0 || sale.creditAmount <= 0 || sale.creditAmount > total + 0.005) {
        *error = QObject::tr("sell_credit_amount_range");
        return -1;
    }
    const double parts = sale.cardAmount + sale.valeAmount + sale.transferAmount;
    if (pm == "mixto" && (sale.cardAmount < 0 || sale.valeAmount < 0 || sale.transferAmount < 0 || parts <= 0 || parts > total + 0.005)) {
        *error = QObject::tr("sell_mixed_amount_range");
        return -1;
    }
    QSqlQuery q(db);
    q.prepare(R"(
        INSERT INTO sales (timestamp, user_id, seller_name, store_description, total_discount, total, uuid,
                           customer_name, payment_method, card_amount, voucher_code, vale_amount, transfer_amount, register_id, order_name, card_reference, takeaway,
                           customer_id, credit_amount, delivery_address, delivery_phone, delivery_coords)
        VALUES (:ts, :uid, :sn, :sd, :td, :total, :uuid, :cn, :pm, :card, :vc, :vale, :transfer, :reg, :oname, :cref, :takeaway, :cid, :credit, :daddr, :dphone, :dcoords) ON CONFLICT (uuid) DO NOTHING RETURNING id
    )");
    q.bindValue(":ts", sale.timestamp.toString(Qt::ISODate));
    q.bindValue(":uid", sale.userId);
    q.bindValue(":sn", sale.sellerName);
    q.bindValue(":sd", sale.storeDescription);
    q.bindValue(":td", sale.totalDiscount);
    q.bindValue(":total", sale.total());
    q.bindValue(":uuid", sale.uuid);
    q.bindValue(":cn", sale.customerName.isEmpty() ? QVariant() : QVariant(sale.customerName));
    q.bindValue(":cid", sale.customerId >= 0 ? QVariant(sale.customerId) : QVariant(QMetaType::fromType<int>()));
    q.bindValue(":credit", sale.creditAmount);
    q.bindValue(":pm", sale.paymentMethod);
    q.bindValue(":card", sale.cardAmount);
    q.bindValue(":vc", sale.voucherCode.isEmpty() ? QVariant() : QVariant(sale.voucherCode));
    q.bindValue(":vale", sale.valeAmount);
    q.bindValue(":transfer", sale.transferAmount);
    q.bindValue(":oname", sale.orderName.isEmpty() ? QVariant() : QVariant(sale.orderName));
    q.bindValue(":takeaway", sale.takeaway);
    for (const auto &[name, value] : {std::pair(":daddr", sale.delivery.address), std::pair(":dphone", sale.delivery.phone), std::pair(":dcoords", sale.delivery.coords)})
        q.bindValue(name, value.isEmpty() ? QVariant() : QVariant(value));
    q.bindValue(":cref", sale.cardReference.isEmpty() ? QVariant() : QVariant(sale.cardReference));
    q.bindValue(":reg", history ? QVariant(QMetaType::fromType<QString>()) : QVariant(DatabaseManager::registerId())); // también al subir las hechas sin conexión: la copia es de esta caja
    if (!q.exec()) {
        *error = q.lastError().text();
        return -1;
    }
    if (!q.next()) return 0;
    const int saleId = q.value(0).toInt();
    q.finish(); // SQLite no deja cerrar la transacción con la sentencia abierta

    if (sale.creditAmount > 0) {
        // Sin exigir que el cliente exista: lo pudieron borrar en otra caja antes de subir esta, y la venta no debe quedarse atorada.
        QSqlQuery debt(db);
        debt.prepare("UPDATE customers SET balance = balance + :a WHERE id = :id");
        debt.bindValue(":a", sale.creditAmount);
        debt.bindValue(":id", sale.customerId);
        if (!debt.exec()) {
            *error = debt.lastError().text();
            return -1;
        }
        if (debt.numRowsAffected() == 0) qWarning() << "Venta fiada a un cliente que ya no existe:" << sale.uuid;
    }

    if (!sale.voucherCode.isEmpty()) {
        // Solo si nadie lo ha usado: con dos cajas a la vez, la segunda ya no encuentra la fila libre.
        QSqlQuery v(db);
        v.prepare("UPDATE vouchers SET used_sale = :uuid, used_at = :ts WHERE code = :c AND used_sale IS NULL");
        v.bindValue(":uuid", sale.uuid);
        v.bindValue(":ts", sale.timestamp.toString(Qt::ISODate));
        v.bindValue(":c", sale.voucherCode);
        if (!v.exec() || v.numRowsAffected() != 1) {
            *error = QObject::tr("sell_voucher_missing_or_used");
            return -1;
        }
    }

    for (const auto &item : sale.items) {
        QSqlQuery iq(db);
        // Producto ya eliminado (p. ej. en otra caja, con esta venta hecha sin conexión): queda sin producto, con su título.
        iq.prepare(R"(
            INSERT INTO sale_items (sale_id, product_id, title, quantity, unit_price, discount, promotion_id, note, lot_id, unit_cost)
            VALUES (:sid, (SELECT id FROM products WHERE id = :pid), :t, :q, :up, :d, :promo, :note, :lot,
                    COALESCE(:cost, (SELECT NULLIF(cost, 0) FROM products WHERE id = :pid2)))
        )");
        iq.bindValue(":sid", saleId);
        iq.bindValue(":pid", item.productId > 0 ? QVariant(item.productId) : QVariant());
        iq.bindValue(":pid2", item.productId > 0 ? QVariant(item.productId) : QVariant());
        iq.bindValue(":cost", item.unitCost > 0 ? QVariant(item.unitCost) : QVariant()); // ya lo trae la hecha sin conexión
        iq.bindValue(":t", item.title);
        iq.bindValue(":q", item.quantity);
        iq.bindValue(":up", item.unitPrice);
        iq.bindValue(":d", item.discount);
        iq.bindValue(":note", item.note.isEmpty() ? QVariant() : QVariant(item.note));
        iq.bindValue(":lot", item.lotId > 0 ? QVariant(item.lotId) : QVariant());
        iq.bindValue(":promo", item.promotionId > 0 ? QVariant(item.promotionId) : QVariant());
        if (!iq.exec()) {
            *error = iq.lastError().text();
            return -1;
        }
        if (item.productId > 0 && !history) {
            if (item.lotId > 0 && (!LotRepository::settle(db, item.productId) || !LotRepository::take(db, item.lotId, item.quantity))) {
                *error = db.lastError().text();
                return -1;
            }
            QSqlQuery stock(db);
            stock.prepare("UPDATE products SET stock = stock - :q WHERE id = :id AND track_stock = TRUE");
            stock.bindValue(":q", item.quantity);
            stock.bindValue(":id", item.productId);
            if (!stock.exec() || !ProductRepository::adjustComponentStock(db, item.productId, -item.quantity)) { // compuesto: sus componentes
                *error = stock.lastError().text();
                return -1;
            }
        }
    }
    sale.id = saleId;
    return 1;
}

// Cierra lo que se cobró con la venta, en la transacción del que llama.
static bool closeCharged(const Sale &sale) {
    if (sale.orderId >= 0 && !OrderRepository::complete(sale.orderId, sale.id)) return false;
    if (sale.tableSession < 0) return true;
    QVector<int> paid;
    QVector<TableItem> extra; // agregado en caja: se suma a la cuenta de la mesa, ya pagado con esta venta
    for (const SaleItem &it : sale.items)
        if (it.tableItemId >= 0) paid.append(it.tableItemId);
        else extra.append({-1, it.productId, it.title, it.quantity, it.unitPrice, QString()});
    return RestaurantRepository::pay(sale.tableSession, paid, sale.id, extra);
}

// unconfirmed: falló el COMMIT, así que la central pudo haberla guardado.
static bool createOnce(Sale &sale, bool *closeFailed, bool *unconfirmed) {
    auto &mgr = DatabaseManager::instance();
    QString error;
    mgr.db(); // detecta si se cayó la central
    if (mgr.isOffline()) {
        if (!sale.voucherCode.isEmpty()) return false; // sin la central no se sabe si otra caja ya usó el vale
        // Queda en la copia de esta caja (también descuenta ahí las existencias) y se sube al reconectar.
        QSqlDatabase &cache = mgr.cache();
        cache.transaction();
        if (insertSale(cache, sale, &error) < 0) {
            cache.rollback();
            return false;
        }
        sale.pending = true;
        if (cache.commit()) return true;
        cache.rollback();
        return false;
    }
    if (!mgr.begin()) return false;
    const int inserted = insertSale(mgr.db(), sale, &error);
    const bool closed = inserted <= 0 || closeCharged(sale); // 0: ya estaba, con lo suyo cerrado
    if (inserted < 0 || !closed) {
        if (closeFailed) *closeFailed = !closed;
        mgr.rollback();
        return false;
    }
    *unconfirmed = !mgr.commit();
    return !*unconfirmed;
}

bool SaleRepository::create(Sale &sale, bool *closeFailed) {
    if (sale.uuid.isEmpty()) sale.uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool unconfirmed = false;
    if (createOnce(sale, closeFailed, &unconfirmed)) return true;
    auto &mgr = DatabaseManager::instance();
    if (!unconfirmed || !mgr.isCentral()) return false;
    // Se repite con el mismo uuid, en la central o en la copia: si sí se había guardado, no se duplica.
    // Un pedido o una mesa solo se cierran en la central: sin ella no se repite, y al volver ya no se pueden cobrar dos veces.
    mgr.db();
    if (mgr.isOffline() && (sale.orderId >= 0 || sale.tableSession >= 0)) return false;
    return createOnce(sale, closeFailed, &unconfirmed);
}

int SaleRepository::importHistory(QVector<Sale> &sales, QString *error) {
    auto &mgr = DatabaseManager::instance();
    mgr.db(); // detecta si se cayó la central
    if (mgr.isOffline() || !mgr.begin()) {
        *error = QObject::tr("common_could_not_save");
        return -1;
    }
    int added = 0;
    for (Sale &sale : sales) {
        const int inserted = insertSale(mgr.db(), sale, error, true);
        if (inserted < 0) {
            mgr.rollback();
            return -1;
        }
        added += inserted;
    }
    if (mgr.commit()) return added;
    *error = QObject::tr("common_could_not_save");
    return -1;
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
        if (items.exec()) while (items.next()) {
            SaleItem it;
            it.productId = items.value("product_id").isNull() ? -1 : items.value("product_id").toInt();
            it.title = items.value("title").toString();
            it.quantity = items.value("quantity").toDouble();
            it.unitPrice = items.value("unit_price").toDouble();
            it.discount = items.value("discount").toDouble();
            it.unitCost = items.value("unit_cost").toDouble();
            it.note = items.value("note").toString();
            it.lotId = items.value("lot_id").isNull() ? -1 : items.value("lot_id").toInt();
            it.promotionId = items.value("promotion_id").isNull() ? -1 : items.value("promotion_id").toInt();
            s.items << it;
        }
        if (items.lastError().isValid()) { // subirla sin sus renglones la dejaría en $0 y borraría la buena de aquí
            *error = items.lastError().text();
            return 0;
        }
    }

    int sent = 0;
    for (Sale &s : pending) {
        const int localId = s.id;
        if (!mgr.begin()) return sent; // se cayó la central: se reintenta en la próxima sincronización
        // Quien la cobró ya no existe (lo borraron antes de que subiera): queda a cuenta de un administrador, con el nombre del cajero.
        QSqlQuery user(mgr.db());
        user.prepare("SELECT id FROM users WHERE id = ? OR role = 'admin' ORDER BY CASE WHEN id = ? THEN 0 ELSE 1 END, id LIMIT 1");
        user.addBindValue(s.userId);
        user.addBindValue(s.userId);
        if (user.exec() && user.next()) s.userId = user.value(0).toInt();
        user.finish();
        if (insertSale(mgr.db(), s, error) < 0) {
            mgr.rollback();
            if (!QSqlQuery(mgr.db()).exec("SELECT 1")) return sent; // sin conexión fallarían todas
            continue; // solo esta: las demás no esperan por ella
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
    s.customerId = q.value("customer_id").isNull() ? -1 : q.value("customer_id").toInt();
    s.customerName = q.value("customer_name").toString();
    s.creditAmount = q.value("credit_amount").toDouble();
    s.orderName = q.value("order_name").toString();
    s.takeaway = q.value("takeaway").toBool();
    s.delivery = {q.value("delivery_address").toString(), q.value("delivery_phone").toString(), q.value("delivery_coords").toString()};
    s.cardReference = q.value("card_reference").toString();
    s.paymentMethod = q.value("payment_method").toString();
    s.cardAmount = q.value("card_amount").toDouble();
    s.valeAmount = q.value("vale_amount").toDouble();
    s.transferAmount = q.value("transfer_amount").toDouble();
    s.voucherCode = q.value("voucher_code").toString();
    s.pending = DatabaseManager::instance().isOffline();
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

QVector<SellerTotals> SaleRepository::salesBySeller(const QDateTime &since) {
    QVector<SellerTotals> result;
    QSqlQuery q(DatabaseManager::instance().db());
    // Un pago mixto suma cada parte a su medio; lo que no es tarjeta, vales, transferencia ni fiado es efectivo.
    // Las transferencias completas se cuentan por payment_method: las de versiones viejas tienen transfer_amount en 0.
    q.prepare(R"(
        SELECT MAX(seller_name),
               SUM(CASE WHEN payment_method = 'transferencia' THEN 0 ELSE total - card_amount - vale_amount - transfer_amount - credit_amount END),
               SUM(card_amount), SUM(CASE WHEN payment_method = 'transferencia' THEN total ELSE transfer_amount END), SUM(vale_amount), SUM(credit_amount)
        FROM sales WHERE register_id = :reg AND timestamp >= :since GROUP BY user_id ORDER BY 1
    )");
    q.bindValue(":reg", DatabaseManager::registerId());
    q.bindValue(":since", since.toString(Qt::ISODate));
    if (!q.exec()) return result;
    while (q.next())
        result.append({q.value(0).toString(), q.value(1).toDouble(), q.value(2).toDouble(), q.value(3).toDouble(), q.value(4).toDouble(),
                       q.value(5).toDouble()});
    return result;
}

QVector<ProductProfit> SaleRepository::profits(const QDate &from, const QDate &to) {
    QVector<ProductProfit> result;
    QSqlQuery q(DatabaseManager::instance().db());
    // Lo vendido antes de capturar el costo se calcula con el actual. Lo devuelto se resta el día en que se devolvió; si fue
    // merma no regresa el costo: se perdió. CAST: PostgreSQL solo redondea a centavos los NUMERIC.
    q.prepare(R"(
        SELECT product_id, MAX(title), SUM(CASE WHEN cost IS NULL THEN 0 ELSE amount END), SUM(COALESCE(pieces * cost, 0)),
               SUM(CASE WHEN cost IS NULL THEN amount ELSE 0 END), SUM(units)
        FROM (
            SELECT si.product_id AS product_id, si.title AS title, si.quantity AS pieces, si.quantity AS units,
                   ROUND(CAST(si.quantity * si.unit_price - si.discount AS NUMERIC), 2) AS amount,
                   COALESCE(si.unit_cost, NULLIF(p.cost, 0)) AS cost
            FROM sale_items si JOIN sales s ON s.id = si.sale_id LEFT JOIN products p ON p.id = si.product_id
            WHERE s.timestamp >= :from1 AND s.timestamp < :to1
            UNION ALL
            SELECT r.product_id, r.product_title, CASE WHEN r.restock THEN -r.quantity ELSE 0 END, -r.quantity, CAST(-r.refund AS NUMERIC),
                   COALESCE((SELECT MAX(i.unit_cost) FROM sale_items i WHERE i.sale_id = r.sale_id AND i.product_id = r.product_id),
                            NULLIF(p.cost, 0))
            FROM returns r LEFT JOIN products p ON p.id = r.product_id
            WHERE r.timestamp >= :from2 AND r.timestamp < :to2
        ) moves GROUP BY product_id
    )");
    for (const char *name : {":from1", ":from2"}) q.bindValue(name, from.toString(Qt::ISODate));
    for (const char *name : {":to1", ":to2"}) q.bindValue(name, to.addDays(1).toString(Qt::ISODate));
    if (!q.exec()) {
        qWarning() << "ganancias:" << q.lastError().text();
        return result;
    }
    while (q.next())
        result.append({q.value(0).isNull() ? -1 : q.value(0).toInt(), q.value(1).toString(), q.value(2).toDouble(),
                       q.value(3).toDouble(), q.value(4).toDouble(), q.value(5).toDouble()});
    std::sort(result.begin(), result.end(), [](const ProductProfit &a, const ProductProfit &b) { return a.profit() > b.profit(); });
    return result;
}

// Si la venta de ret existe y sigue en plazo para devolver su producto. false y el motivo si no.
static bool withinDeadline(QSqlDatabase &db, const ReturnRecord &ret, QString *error) {
    // Plazo en días naturales desde el día de la venta: por falla el de ley; sin falla, el de la política de la tienda.
    int days = ret.defect ? StoreConfig::DefectReturnDays : StoreConfigRepository::load().returnDays;
    if (ret.defect) { // con garantía, por falla hasta sus días si son más
        QSqlQuery w(db);
        w.prepare("SELECT warranty_days FROM products WHERE id = :p");
        w.bindValue(":p", ret.productId);
        if (w.exec() && w.next()) days = qMax(days, w.value(0).toInt());
    }
    if (!ret.defect && days <= 0) {
        *error = QObject::tr("returns_no_store_policy");
        return false;
    }
    QSqlQuery sold(db);
    sold.prepare("SELECT timestamp FROM sales WHERE id = :s");
    sold.bindValue(":s", ret.saleId);
    if (!sold.exec() || !sold.next()) {
        *error = QObject::tr("returns_sale_not_found").arg(ret.saleId);
        return false;
    }
    const QDate soldOn = QDateTime::fromString(sold.value(0).toString(), Qt::ISODate).date();
    if (soldOn.daysTo(ret.timestamp.date()) > days) {
        *error = (ret.defect ? QObject::tr("returns_deadline_defect")
                             : QObject::tr("returns_deadline_policy"))
                     .arg(ret.saleId).arg(soldOn.toString("dd/MM/yyyy")).arg(days);
        return false;
    }
    return true;
}

// Qué se registra al devolver ret (el escaneado primero, con su reembolso): ese producto, o la promoción NxM completa
// en la que entró, que en categoría puede tener varios productos. false y el motivo si no se puede.
static bool planReturn(QSqlDatabase &db, const ReturnRecord &ret, QVector<ReturnRecord> &rows, QString *error) {
    if (ret.saleId <= 0 || ret.productId <= 0 || ret.quantity <= 0) {
        *error = QObject::tr("returns_enter_sale_product_quantity");
        return false;
    }
    if (!withinDeadline(db, ret, error)) return false;
    struct Line { int productId; QString title; double quantity, paid; int promo; };
    QVector<Line> lines;
    QSqlQuery q(db);
    q.prepare("SELECT product_id, title, quantity, quantity * unit_price - discount, promotion_id FROM sale_items "
              "WHERE sale_id = :s AND product_id IS NOT NULL");
    q.bindValue(":s", ret.saleId);
    if (!q.exec()) {
        *error = QObject::tr("returns_could_not_query_sale");
        return false;
    }
    while (q.next())
        lines.append({q.value(0).toInt(), q.value(1).toString(), q.value(2).toDouble(), q.value(3).toDouble(),
                      q.value(4).isNull() ? -1 : q.value(4).toInt()});

    // El producto, y si entró en un NxM, todos los de esa promoción (y los de otra en la que entren esos).
    QList<int> products{ret.productId};
    QSet<int> promos;
    for (bool grew = true; grew;) {
        grew = false;
        for (const Line &l : lines)
            if (l.promo > 0 && products.contains(l.productId) && !promos.contains(l.promo)) promos.insert(l.promo), grew = true;
        for (const Line &l : lines)
            if (l.promo > 0 && promos.contains(l.promo) && !products.contains(l.productId)) products << l.productId, grew = true;
    }
    rows.clear();
    for (int productId : products) {
        ReturnRecord r = ret;
        r.productId = productId;
        r.quantity = 0;
        double paid = 0;
        for (const Line &l : lines)
            if (l.productId == productId) {
                r.productTitle = l.title;
                r.quantity += l.quantity;
                paid += l.paid;
            }
        QSqlQuery back(db);
        back.prepare("SELECT COALESCE(SUM(quantity),0) FROM returns WHERE sale_id = :s AND product_id = :p");
        back.bindValue(":s", ret.saleId);
        back.bindValue(":p", productId);
        if (!back.exec() || !back.next()) {
            *error = QObject::tr("returns_could_not_query_sale");
            return false;
        }
        const double returned = back.value(0).toDouble();
        if (productId == ret.productId) {
            if (r.quantity <= 0) {
                *error = QObject::tr("returns_product_not_in_sale").arg(ret.saleId);
                return false;
            }
            if (promos.isEmpty()) { // sin NxM: las piezas que se quieran, a lo pagado por pieza
                const double left = r.quantity - returned;
                if (ret.quantity > left + 1e-6) {
                    *error = left <= 1e-6 ? QObject::tr("returns_product_already_returned").arg(ret.saleId)
                                          : QObject::tr("returns_only_left").arg(ret.saleId).arg(left);
                    return false;
                }
                // Precio pagado por pieza, promediado (descuento de cliente, F6, vale).
                // shortcut: cada devolución redondea a centavos por su cuenta; si se devuelve en partes puede variar un centavo.
                r.refund = qRound64(paid / r.quantity * ret.quantity * 100) / 100.0;
                r.quantity = ret.quantity;
                rows.prepend(r);
                return true;
            }
        }
        if (returned > 1e-6) {
            *error = QObject::tr("returns_promotion_partly_returned").arg(ret.saleId);
            return false;
        }
        r.refund = qRound64(paid * 100) / 100.0;
        if (productId == ret.productId) rows.prepend(r);
        else rows.append(r);
    }
    // NxM: todo o nada; si no, el cliente se queda con piezas a precio de promoción sin haberla cumplido.
    if (qAbs(rows.first().quantity - ret.quantity) > 1e-6) {
        QStringList all;
        for (const ReturnRecord &r : rows) all << QString("%1 ×%2").arg(r.productTitle).arg(r.quantity, 0, 'g', 6);
        *error = QObject::tr("returns_promotion_whole")
                     .arg(rows.first().productTitle, all.join(", "));
        return false;
    }
    return true;
}

// Qué se registra al cancelar el ticket de ret: lo que queda por devolver de cada producto, con las reglas de
// planReturn, y de lo cobrado sin producto ("Varios"), que se distingue por su nombre.
static bool planCancel(QSqlDatabase &db, const ReturnRecord &ret, QVector<ReturnRecord> &rows, QString *error) {
    struct Line { int productId; QString title; double quantity, paid; };
    QVector<Line> lines;
    const auto lineOf = [&lines](int productId, const QString &title) -> Line * {
        for (Line &l : lines)
            if (l.productId == productId && (productId > 0 || l.title == title)) return &l;
        return nullptr;
    };
    QSqlQuery q(db);
    q.prepare("SELECT product_id, title, quantity, quantity * unit_price - discount FROM sale_items WHERE sale_id = :s ORDER BY id");
    q.bindValue(":s", ret.saleId);
    QSqlQuery back(db);
    back.prepare("SELECT product_id, product_title, quantity, refund FROM returns WHERE sale_id = :s");
    back.bindValue(":s", ret.saleId);
    QSqlQuery sale(db);
    sale.prepare("SELECT total FROM sales WHERE id = :s");
    sale.bindValue(":s", ret.saleId);
    if (!q.exec() || !back.exec() || !sale.exec() || !sale.next()) {
        *error = QObject::tr("returns_could_not_query_sale");
        return false;
    }
    double owed = sale.value(0).toDouble(); // lo que falta por reembolsar
    while (q.next()) {
        const int productId = q.value(0).isNull() ? -1 : q.value(0).toInt();
        if (!lineOf(productId, q.value(1).toString())) lines.append({productId, q.value(1).toString(), 0, 0});
        Line *l = lineOf(productId, q.value(1).toString());
        l->quantity += q.value(2).toDouble();
        l->paid += q.value(3).toDouble();
    }
    QVector<double> left;
    for (const Line &l : std::as_const(lines)) left << l.quantity;
    while (back.next()) {
        owed -= back.value(3).toDouble();
        if (const Line *l = lineOf(back.value(0).isNull() ? -1 : back.value(0).toInt(), back.value(1).toString()))
            left[l - lines.constData()] -= back.value(2).toDouble();
    }

    rows.clear();
    QSet<int> covered; // ya entran por la promoción NxM de uno anterior
    for (int i = 0; i < lines.size(); ++i) {
        const Line &l = lines[i];
        if (left[i] <= 1e-6 || covered.contains(l.productId)) continue;
        ReturnRecord r = ret;
        r.productId = l.productId;
        r.productTitle = l.title;
        r.quantity = left[i];
        if (l.productId <= 0) {
            if (!withinDeadline(db, r, error)) return false;
            r.refund = qRound64(l.paid / l.quantity * r.quantity * 100) / 100.0;
            rows << r;
            continue;
        }
        QVector<ReturnRecord> planned;
        if (!planReturn(db, r, planned, error)) return false;
        for (const ReturnRecord &p : std::as_const(planned)) covered.insert(p.productId);
        rows += planned;
    }
    if (rows.isEmpty()) {
        *error = QObject::tr("returns_sale_already_returned").arg(ret.saleId);
        return false;
    }
    // Cada producto redondea por su cuenta: el centavo que sobre o falte va al de mayor reembolso, para regresar justo
    // lo pagado. Una diferencia grande es de devoluciones de antes, que no guardaban el reembolso: no se toca.
    auto biggest = std::max_element(rows.begin(), rows.end(), [](const ReturnRecord &a, const ReturnRecord &b) { return a.refund < b.refund; });
    for (const ReturnRecord &r : std::as_const(rows)) owed -= r.refund;
    if (qAbs(owed) < 0.05) biggest->refund = qRound64((biggest->refund + owed) * 100) / 100.0;
    return true;
}

static SaleItem itemFromQuery(QSqlQuery &q) { // columnas: product_id, title, quantity, unit_price, discount, promotion_id; y sold_by_weight, sold_by_volume, note, category
    SaleItem it;
    it.productId = q.value(0).isNull() ? -1 : q.value(0).toInt();
    it.title = q.value(1).toString();
    it.quantity = q.value(2).toDouble();
    it.unitPrice = q.value(3).toDouble();
    it.discount = q.value(4).toDouble();
    it.promotionId = q.value(5).isNull() ? -1 : q.value(5).toInt();
    it.byWeight = saleUnit(q.value("sold_by_weight").toBool(), q.value("sold_by_volume").toBool());
    it.note = q.value("note").toString();
    it.category = q.value("category").toString();
    return it;
}

bool SaleRepository::exists(const QString &uuid) {
    auto &mgr = DatabaseManager::instance();
    QVector<QSqlDatabase> places{mgr.db()};
    if (mgr.isCentral()) places << mgr.cache(); // hecha sin conexión y sin subir
    for (const QSqlDatabase &db : places) {
        QSqlQuery q(db);
        q.prepare("SELECT 1 FROM sales WHERE uuid = ?");
        q.addBindValue(uuid);
        if (q.exec() && q.next()) return true;
    }
    return false;
}

std::optional<Sale> SaleRepository::findSale(int saleId) {
    QSqlDatabase &db = DatabaseManager::instance().readDb(); // sin conexión: las de esta caja sin subir
    QSqlQuery q(db);
    q.prepare("SELECT * FROM sales WHERE id = :id");
    q.bindValue(":id", saleId);
    if (!q.exec() || !q.next()) return std::nullopt;
    Sale s = fromSaleQuery(q);
    QSqlQuery items(db);
    items.prepare("SELECT si.product_id, si.title, si.quantity, si.unit_price, si.discount, si.promotion_id, p.sold_by_weight, p.sold_by_volume, si.note, p.category "
                  "FROM sale_items si LEFT JOIN products p ON p.id = si.product_id WHERE si.sale_id = :id ORDER BY si.id");
    items.bindValue(":id", saleId);
    if (!items.exec()) return std::nullopt;
    while (items.next()) s.items << itemFromQuery(items);
    loadComponents(s.items);
    return s;
}

void SaleRepository::loadComponents(QVector<SaleItem> &items) {
    QSqlQuery q(DatabaseManager::instance().readDb());
    q.prepare("SELECT c.title, pc.quantity, c.sold_by_weight, c.sold_by_volume FROM product_components pc JOIN products c ON c.id = pc.component_id "
              "WHERE pc.product_id = :p ORDER BY pc.id");
    for (SaleItem &it : items) {
        if (!it.components.isNull()) continue;
        it.components = QStringLiteral(""); // ya buscado, aunque no sea compuesto
        if (it.productId <= 0) continue;
        q.bindValue(":p", it.productId);
        if (!q.exec()) continue;
        QStringList parts;
        while (q.next()) parts << Product::quantityText(q.value(1).toDouble(), saleUnit(q.value(2).toBool(), q.value(3).toBool())) + " " + q.value(0).toString();
        it.components += parts.join(", ");
    }
}

QVector<Sale> SaleRepository::salesSince(const QDateTime &since, const QDateTime &until) {
    QSqlDatabase &db = DatabaseManager::instance().readDb(); // sin conexión: las de esta caja sin subir
    QVector<Sale> result;
    QHash<int, int> at; // id de venta -> posición en result
    QSqlQuery q(db);
    const auto before = [&](const char *alias) { return until.isValid() ? QString(" AND %1timestamp < :until").arg(alias) : QString(); };
    // shortcut: tope de MaxSales ventas por búsqueda; con más en el periodo, acortar las fechas o paginar.
    q.prepare("SELECT * FROM sales WHERE timestamp >= :since" + before("") + QString(" ORDER BY timestamp DESC LIMIT %1").arg(MaxSales));
    q.bindValue(":since", since.toString(Qt::ISODate));
    if (until.isValid()) q.bindValue(":until", until.toString(Qt::ISODate));
    if (!q.exec()) return result;
    while (q.next()) {
        at.insert(q.value("id").toInt(), result.size());
        result << fromSaleQuery(q);
    }
    QSqlQuery items(db);
    items.prepare("SELECT si.product_id, si.title, si.quantity, si.unit_price, si.discount, si.promotion_id, si.sale_id, p.sold_by_weight, p.sold_by_volume, si.note, p.category "
                  "FROM sale_items si JOIN sales s ON s.id = si.sale_id LEFT JOIN products p ON p.id = si.product_id "
                  "WHERE s.timestamp >= :since" + before("s.") + " ORDER BY si.id");
    items.bindValue(":since", since.toString(Qt::ISODate));
    if (until.isValid()) items.bindValue(":until", until.toString(Qt::ISODate));
    if (items.exec())
        while (items.next())
            if (const auto it = at.constFind(items.value(6).toInt()); it != at.cend()) result[*it].items << itemFromQuery(items);
    return result;
}

QHash<int, double> SaleRepository::returnedQuantities(int saleId) {
    QHash<int, double> result;
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT product_id, SUM(quantity) FROM returns WHERE sale_id = :s GROUP BY product_id");
    q.bindValue(":s", saleId);
    if (q.exec())
        while (q.next()) result.insert(q.value(0).toInt(), q.value(1).toDouble());
    return result;
}

bool SaleRepository::previewReturn(const ReturnRecord &ret, QVector<ReturnRecord> *rows, QString *error) {
    return planReturn(DatabaseManager::instance().db(), ret, *rows, error);
}

bool SaleRepository::previewCancel(const ReturnRecord &ret, QVector<ReturnRecord> *rows, QString *error) {
    return planCancel(DatabaseManager::instance().db(), ret, *rows, error);
}

// Lo devuelto con etiqueta de lote: regresa al suyo (salvo la merma) y queda anotado en su línea. Primero el lote escaneado, y si
// no se escaneó, los de la venta. Antes de que suban las existencias.
static bool returnToLots(QSqlDatabase &db, const ReturnRecord &r, int scannedLot) {
    QSqlQuery q(db);
    q.prepare("SELECT id, lot_id, quantity - lot_returned FROM sale_items WHERE sale_id = ? AND product_id = ? AND lot_id IS NOT NULL "
              "ORDER BY CASE WHEN lot_id = ? THEN 0 ELSE 1 END, id");
    q.addBindValue(r.saleId);
    q.addBindValue(r.productId);
    q.addBindValue(scannedLot);
    if (!q.exec()) return false;
    double left = r.quantity;
    QVector<std::pair<int, double>> lines; // línea de la venta y cuánto regresa de ella
    QMap<int, double> lots;
    while (q.next() && left > 1e-6) {
        const double back = qMin(left, q.value(2).toDouble());
        if (back <= 1e-6) continue;
        lines << std::pair(q.value(0).toInt(), back);
        lots[q.value(1).toInt()] += back;
        left -= back;
    }
    q.finish();
    if (scannedLot > 0 && left > 1e-6) lots[scannedLot] += left; // se vendió sin escanear su etiqueta
    for (const auto &[line, back] : std::as_const(lines)) {
        q.prepare("UPDATE sale_items SET lot_returned = lot_returned + ? WHERE id = ?");
        q.addBindValue(back);
        q.addBindValue(line);
        if (!q.exec()) return false;
    }
    if (!r.restock || lots.isEmpty()) return true;
    if (!LotRepository::settle(db, r.productId)) return false;
    for (auto it = lots.cbegin(); it != lots.cend(); ++it)
        if (!LotRepository::take(db, it.key(), -it.value())) return false;
    return true;
}

// Registra en una transacción lo que diga plan (planReturn o planCancel) para ret.
static bool saveReturns(const ReturnRecord &ret, QVector<ReturnRecord> &rows, QString *error, decltype(planReturn) *plan) {
    auto &mgr = DatabaseManager::instance();
    if (!mgr.begin()) {
        *error = QObject::tr("returns_could_not_save");
        return false;
    }
    // Aparta la venta: otra caja que devuelva lo mismo a la vez espera aquí y ya ve esta devolución.
    QSqlQuery lock(mgr.db());
    lock.prepare("UPDATE sales SET total = total WHERE id = ?");
    lock.addBindValue(ret.saleId);
    if (!lock.exec()) {
        mgr.rollback();
        *error = QObject::tr("returns_could_not_save");
        return false;
    }
    if (!plan(mgr.db(), ret, rows, error)) {
        mgr.rollback();
        return false;
    }
    double refund = 0;
    for (ReturnRecord &r : rows) {
        QSqlQuery q(mgr.db());
        q.prepare(R"(
            INSERT INTO returns (sale_id, product_id, product_title, quantity, reason, user_id, seller_name, timestamp, admin_notified, refund, restock)
            VALUES (:sid, :pid, :pt, :q, :r, :uid, :sn, :ts, FALSE, :rf, :rs) RETURNING id
        )");
        q.bindValue(":sid", r.saleId);
        q.bindValue(":pid", r.productId > 0 ? QVariant(r.productId) : QVariant(QMetaType::fromType<int>())); // "Varios": sin producto
        q.bindValue(":pt", r.productTitle);
        q.bindValue(":q", r.quantity);
        q.bindValue(":r", QString(r.defect ? StoredText::Defect : StoredText::Policy) + r.reason);
        q.bindValue(":uid", r.userId);
        q.bindValue(":sn", r.sellerName);
        q.bindValue(":ts", r.timestamp.toString(Qt::ISODate));
        q.bindValue(":rf", r.refund);
        q.bindValue(":rs", r.restock);
        r.id = DatabaseManager::insertReturningId(q);
        const bool lotsOk = r.productId <= 0 || returnToLots(mgr.db(), r, r.productId == ret.productId ? ret.lotId : -1);
        if (r.id < 0 || !lotsOk || (r.restock && r.productId > 0 && (!ProductRepository::adjustStock(r.productId, r.quantity) // vuelve al inventario; la merma no
                                       || !ProductRepository::adjustComponentStock(mgr.db(), r.productId, r.quantity)))) {
            mgr.rollback();
            *error = QObject::tr("returns_could_not_save");
            return false;
        }
        refund += r.refund;
    }
    // Lo fiado se descuenta primero de lo que debe: si no, se le entregaría dinero que nunca pagó.
    double credited = 0;
    if (!CustomerRepository::creditReturn(ret, refund, &credited)) {
        mgr.rollback();
        *error = QObject::tr("returns_could_not_save");
        return false;
    }
    if (!rows.isEmpty()) rows.first().credited = credited;
    refund = qMax(0.0, refund - credited);
    // Lo que se pagó en efectivo sale de la caja: el corte lo resta como salida. Lo de tarjeta, vales o transferencia, no.
    QSqlQuery paid(mgr.db());
    paid.prepare("SELECT total - credit_amount, CASE WHEN payment_method = 'transferencia' THEN total ELSE card_amount + vale_amount + transfer_amount END "
                 "FROM sales WHERE id = :id");
    paid.bindValue(":id", ret.saleId);
    const double total = paid.exec() && paid.next() ? paid.value(0).toDouble() : 0;
    const double cash = !ret.refundMethod.isEmpty() ? (ret.refundMethod == "efectivo" ? refund : 0)
                        : total > 0 ? qRound64(refund * (total - paid.value(1).toDouble()) / total * 100) / 100.0 : 0;
    paid.finish();
    if (cash > 0) {
        CashMovement out{-1, ret.userId, ret.sellerName, ret.timestamp, "salida", cash, StoredText::ReturnOfSale + QString::number(ret.saleId)};
        if (!SaleRepository::addCashMovement(out)) {
            mgr.rollback();
            *error = QObject::tr("returns_could_not_save");
            return false;
        }
    }
    if (!mgr.commit()) {
        *error = QObject::tr("returns_could_not_save");
        return false;
    }
    return true;
}

bool SaleRepository::createReturn(ReturnRecord &ret, QString *error, QVector<ReturnRecord> *all) {
    QString ignored;
    QVector<ReturnRecord> rows;
    if (!saveReturns(ret, rows, error ? error : &ignored, planReturn)) return false;
    ret = rows.first();
    if (all) *all = rows;
    return true;
}

bool SaleRepository::cancelSale(const ReturnRecord &ret, QVector<ReturnRecord> *rows, QString *error) {
    return saveReturns(ret, *rows, error, planCancel);
}

QVector<ReturnRecord> SaleRepository::allReturns(bool onlyUnnotified, int saleId) {
    QVector<ReturnRecord> result;
    QString sql = "SELECT * FROM returns WHERE TRUE";
    if (onlyUnnotified) sql += " AND admin_notified = FALSE";
    if (saleId != 0) sql += QString(" AND sale_id = %1").arg(saleId);
    sql += " ORDER BY timestamp DESC";
    QSqlQuery q(sql, DatabaseManager::instance().db());
    while (q.next()) {
        ReturnRecord r;
        r.id = q.value("id").toInt();
        r.saleId = q.value("sale_id").toInt();
        r.productId = q.value("product_id").isNull() ? -1 : q.value("product_id").toInt();
        r.productTitle = q.value("product_title").toString();
        r.quantity = q.value("quantity").toDouble();
        r.reason = q.value("reason").toString();
        r.userId = q.value("user_id").toInt();
        r.sellerName = q.value("seller_name").toString();
        r.timestamp = QDateTime::fromString(q.value("timestamp").toString(), Qt::ISODate);
        r.adminNotified = q.value("admin_notified").toBool();
        r.refund = q.value("refund").toDouble();
        r.restock = q.value("restock").toBool();
        result.append(r);
    }
    return result;
}

QVector<TicketLine> SaleRepository::compareWithReturns(const Sale &sale, const QVector<ReturnRecord> &returns) {
    QVector<TicketLine> lines;
    const auto lineOf = [&](int productId, const QString &title, SaleUnit byWeight) -> TicketLine & {
        for (TicketLine &l : lines) // los "Varios" no tienen producto: se distinguen por su nombre
            if (l.productId == productId && (productId > 0 || l.title == title)) return l;
        lines.append({productId, title, byWeight});
        return lines.last();
    };
    for (const SaleItem &it : sale.items) {
        TicketLine &l = lineOf(it.productId, it.title, it.byWeight);
        l.sold += it.quantity;
        l.paid += it.subtotal();
    }
    for (const ReturnRecord &r : returns) {
        TicketLine &l = lineOf(r.productId, r.productTitle, ByPiece);
        l.returned += r.quantity;
        l.refunded += r.refund;
    }
    return lines;
}

void SaleRepository::loadCancellation(Sale &sale) {
    const QVector<ReturnRecord> returns = allReturns(false, sale.id);
    if (returns.isEmpty()) return;
    double refunded = 0;
    for (const TicketLine &l : compareWithReturns(sale, returns)) {
        if (l.returned < l.sold - 1e-6) return;
        refunded += l.refunded;
    }
    sale.cancelledAt = returns.first().timestamp; // la más reciente: la que completó el ticket
    sale.cancelledBy = returns.first().sellerName;
    sale.refunded = refunded;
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
        INSERT INTO cash_cuts (user_id, seller_name, timestamp, system_total, counted_total, difference, notes, card_total, transfer_total, vale_total, credit_total,
                               opening_total, cash_in, cash_out, register_id, register_name, sellers)
        VALUES (:uid, :sn, :ts, :st, :ct, :diff, :notes, :card, :transfer, :vale, :credit, :opening, :cin, :cout, :reg, :regname, :sellers) RETURNING id
    )");
    q.bindValue(":uid", cut.userId);
    q.bindValue(":sn", cut.sellerName);
    q.bindValue(":ts", cut.timestamp.toString(Qt::ISODate));
    q.bindValue(":st", cut.systemTotal);
    q.bindValue(":ct", cut.countedTotal);
    q.bindValue(":diff", cut.difference);
    q.bindValue(":notes", cut.notes);
    q.bindValue(":card", cut.cardTotal);
    q.bindValue(":transfer", cut.transferTotal);
    q.bindValue(":vale", cut.valeTotal);
    q.bindValue(":credit", cut.creditTotal);
    q.bindValue(":opening", cut.openingTotal);
    q.bindValue(":cin", cut.cashIn);
    q.bindValue(":cout", cut.cashOut);
    q.bindValue(":reg", DatabaseManager::registerId());
    q.bindValue(":regname", cut.registerName);
    q.bindValue(":sellers", cut.sellers);

    const int newId = DatabaseManager::insertReturningId(q);
    if (newId < 0) return false;
    cut.id = newId;
    return true;
}

void SaleRepository::loadShift(CashCut &cut) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT MAX(c.register_id), MAX(m.timestamp), MAX(c.timestamp) FROM cash_cuts c JOIN cash_movements m ON m.register_id = c.register_id "
              "WHERE c.id = :id AND m.kind = 'apertura' AND m.timestamp <= c.timestamp");
    q.bindValue(":id", cut.id);
    if (!q.exec() || !q.next() || q.value(0).isNull()) return;
    const QString reg = q.value(0).toString(), since = q.value(1).toString(), until = q.value(2).toString();
    q.prepare("SELECT COUNT(*), MIN(id), MAX(id), COALESCE(SUM(total_discount), 0) FROM sales "
              "WHERE register_id = :reg AND timestamp >= :since AND timestamp <= :until");
    q.bindValue(":reg", reg);
    q.bindValue(":since", since);
    q.bindValue(":until", until);
    if (!q.exec() || !q.next()) return;
    cut.openedAt = QDateTime::fromString(since, Qt::ISODate);
    cut.salesCount = q.value(0).toInt();
    if (cut.salesCount > 0) {
        cut.firstSale = q.value(1).toInt();
        cut.lastSale = q.value(2).toInt();
    }
    cut.discounts = q.value(3).toDouble();
    std::tie(cut.paidCard, cut.paidTransfer) = CustomerRepository::nonCashPayments(reg, since, until);
}

int SaleRepository::cashCutCount() {
    QSqlQuery q("SELECT COUNT(*) FROM cash_cuts", DatabaseManager::instance().db());
    return q.next() ? q.value(0).toInt() : 0;
}

QVector<CashCut> SaleRepository::allCashCuts(int limit, int offset) {
    QVector<CashCut> result;
    // El id desempata: con la misma hora, un corte podría salir en dos partes o en ninguna.
    QSqlQuery q("SELECT * FROM cash_cuts ORDER BY timestamp DESC, id DESC"
                    + (limit < 0 ? QString() : QString(" LIMIT %1 OFFSET %2").arg(limit).arg(offset)),
                DatabaseManager::instance().db());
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
        c.transferTotal = q.value("transfer_total").toDouble();
        c.valeTotal = q.value("vale_total").toDouble();
        c.creditTotal = q.value("credit_total").toDouble();
        c.openingTotal = q.value("opening_total").toDouble();
        c.cashIn = q.value("cash_in").toDouble();
        c.cashOut = q.value("cash_out").toDouble();
        c.registerName = q.value("register_name").toString();
        c.sellers = q.value("sellers").toString();
        result.append(c);
    }
    return result;
}

bool SaleRepository::addCashMovement(CashMovement &m) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("INSERT INTO cash_movements (user_id, seller_name, timestamp, kind, amount, reason, register_id) "
              "VALUES (:uid, :sn, :ts, :kind, :amount, :reason, :reg) RETURNING id");
    q.bindValue(":uid", m.userId);
    q.bindValue(":sn", m.sellerName);
    q.bindValue(":ts", m.timestamp.toString(Qt::ISODate));
    q.bindValue(":kind", m.kind);
    q.bindValue(":amount", m.amount);
    q.bindValue(":reason", m.reason);
    q.bindValue(":reg", DatabaseManager::registerId());
    m.id = DatabaseManager::insertReturningId(q);
    return m.id >= 0;
}

static QVector<CashMovement> readMovements(QSqlQuery &q) {
    QVector<CashMovement> result;
    if (!q.exec()) return result;
    while (q.next()) {
        CashMovement m;
        m.id = q.value("id").toInt();
        m.userId = q.value("user_id").toInt();
        m.sellerName = q.value("seller_name").toString();
        m.timestamp = QDateTime::fromString(q.value("timestamp").toString(), Qt::ISODate);
        m.kind = q.value("kind").toString();
        m.amount = q.value("amount").toDouble();
        m.reason = q.value("reason").toString();
        result.append(m);
    }
    return result;
}

QVector<CashMovement> SaleRepository::cashMovementsSince(const QDateTime &since) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT * FROM cash_movements WHERE register_id = :reg AND timestamp >= :since ORDER BY timestamp, id");
    q.bindValue(":reg", DatabaseManager::registerId());
    q.bindValue(":since", since.toString(Qt::ISODate));
    return readMovements(q);
}

QVector<CashMovement> SaleRepository::allCashMovements() {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("SELECT * FROM cash_movements ORDER BY timestamp DESC, id DESC");
    return readMovements(q);
}

std::optional<QDateTime> SaleRepository::drawerOpenedAt() {
    QSqlQuery q(DatabaseManager::instance().db());
    // >=: la marca de tiempo es al segundo; una apertura en el mismo segundo del corte ya es posterior a él.
    q.prepare(R"(
        SELECT MAX(timestamp) FROM cash_movements WHERE register_id = :r1 AND kind = 'apertura'
            AND timestamp >= COALESCE((SELECT MAX(timestamp) FROM cash_cuts WHERE register_id = :r2), '')
    )");
    q.bindValue(":r1", DatabaseManager::registerId());
    q.bindValue(":r2", DatabaseManager::registerId());
    if (!q.exec() || !q.next() || q.value(0).isNull()) return std::nullopt;
    return QDateTime::fromString(q.value(0).toString(), Qt::ISODate);
}

bool SaleRepository::isDrawerOpen() {
    auto &mgr = DatabaseManager::instance();
    mgr.db(); // detecta si se cayó la central
    // shortcut: sin conexión con la central no se sabe si hubo corte; se deja vender (offline-first). Si se requiere, guardar el estado en la copia local.
    return mgr.isOffline() || drawerOpenedAt().has_value();
}
