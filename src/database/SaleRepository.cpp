#include "include/SaleRepository.h"
#include "include/DatabaseManager.h"
#include "include/ProductRepository.h"
#include "include/StoreConfigRepository.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QVariant>
#include <QUuid>
#include <QSet>

static Sale fromSaleQuery(QSqlQuery &q);

// Inserta la venta con sus renglones y descuenta existencias, dentro de la transacción del que llama.
// 1 = insertada, 0 = ya estaba (mismo uuid: se subió antes), -1 = error.
static int insertSale(QSqlDatabase &db, Sale &sale, QString *error) {
    // Cada medio paga todo, nada o una parte (mixto); el resto es efectivo. Entre todos, nunca más que el total.
    const QString &pm = sale.paymentMethod;
    const double total = sale.total();
    if (pm != "mixto" && pm != "vales") sale.valeAmount = 0;
    if (pm != "mixto") sale.cardAmount = pm == "tarjeta" ? total : 0;
    if (pm != "mixto") sale.transferAmount = pm == "transferencia" ? total : 0;
    if (pm == "vales" && (sale.valeAmount <= 0 || sale.valeAmount > total + 0.005)) {
        *error = "El pago con vales necesita un monto entre $0 y el total.";
        return -1;
    }
    const double parts = sale.cardAmount + sale.valeAmount + sale.transferAmount;
    if (pm == "mixto" && (sale.cardAmount < 0 || sale.valeAmount < 0 || sale.transferAmount < 0 || parts <= 0 || parts > total + 0.005)) {
        *error = "El pago mixto necesita montos con tarjeta, transferencia o vales entre $0 y el total.";
        return -1;
    }
    QSqlQuery q(db);
    q.prepare(R"(
        INSERT INTO sales (timestamp, user_id, seller_name, store_description, total_discount, total, uuid,
                           customer_name, payment_method, card_amount, voucher_code, vale_amount, transfer_amount, register_id)
        VALUES (:ts, :uid, :sn, :sd, :td, :total, :uuid, :cn, :pm, :card, :vc, :vale, :transfer, :reg) ON CONFLICT (uuid) DO NOTHING RETURNING id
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
    q.bindValue(":vc", sale.voucherCode.isEmpty() ? QVariant() : QVariant(sale.voucherCode));
    q.bindValue(":vale", sale.valeAmount);
    q.bindValue(":transfer", sale.transferAmount);
    q.bindValue(":reg", DatabaseManager::registerId()); // también al subir las hechas sin conexión: la copia es de esta caja
    if (!q.exec()) {
        *error = q.lastError().text();
        return -1;
    }
    if (!q.next()) return 0;
    const int saleId = q.value(0).toInt();
    q.finish(); // SQLite no deja cerrar la transacción con la sentencia abierta

    if (!sale.voucherCode.isEmpty()) {
        // Solo si nadie lo ha usado: con dos cajas a la vez, la segunda ya no encuentra la fila libre.
        QSqlQuery v(db);
        v.prepare("UPDATE vouchers SET used_sale = :uuid, used_at = :ts WHERE code = :c AND used_sale IS NULL");
        v.bindValue(":uuid", sale.uuid);
        v.bindValue(":ts", sale.timestamp.toString(Qt::ISODate));
        v.bindValue(":c", sale.voucherCode);
        if (!v.exec() || v.numRowsAffected() != 1) {
            *error = "El vale no existe o ya se usó.";
            return -1;
        }
    }

    for (const auto &item : sale.items) {
        QSqlQuery iq(db);
        // Producto ya eliminado (p. ej. en otra caja, con esta venta hecha sin conexión): queda sin producto, con su título.
        iq.prepare(R"(
            INSERT INTO sale_items (sale_id, product_id, title, quantity, unit_price, discount, promotion_id)
            VALUES (:sid, (SELECT id FROM products WHERE id = :pid), :t, :q, :up, :d, :promo)
        )");
        iq.bindValue(":sid", saleId);
        iq.bindValue(":pid", item.productId > 0 ? QVariant(item.productId) : QVariant());
        iq.bindValue(":t", item.title);
        iq.bindValue(":q", item.quantity);
        iq.bindValue(":up", item.unitPrice);
        iq.bindValue(":d", item.discount);
        iq.bindValue(":promo", item.promotionId > 0 ? QVariant(item.promotionId) : QVariant());
        if (!iq.exec()) {
            *error = iq.lastError().text();
            return -1;
        }
        if (item.productId > 0) {
            QSqlQuery stock(db);
            stock.prepare("UPDATE products SET stock = stock - :q WHERE id = :id");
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

bool SaleRepository::create(Sale &sale) {
    if (sale.uuid.isEmpty()) sale.uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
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
            it.promotionId = items.value("promotion_id").isNull() ? -1 : items.value("promotion_id").toInt();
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
    // Un pago mixto suma cada parte a su medio; lo que no es tarjeta, vales ni transferencia es efectivo.
    // Las transferencias completas se cuentan por payment_method: las de versiones viejas tienen transfer_amount en 0.
    q.prepare(R"(
        SELECT MAX(seller_name),
               SUM(CASE WHEN payment_method = 'transferencia' THEN 0 ELSE total - card_amount - vale_amount - transfer_amount END),
               SUM(card_amount), SUM(CASE WHEN payment_method = 'transferencia' THEN total ELSE transfer_amount END), SUM(vale_amount)
        FROM sales WHERE register_id = :reg AND timestamp >= :since GROUP BY user_id ORDER BY 1
    )");
    q.bindValue(":reg", DatabaseManager::registerId());
    q.bindValue(":since", since.toString(Qt::ISODate));
    if (!q.exec()) return result;
    while (q.next())
        result.append({q.value(0).toString(), q.value(1).toDouble(), q.value(2).toDouble(), q.value(3).toDouble(), q.value(4).toDouble()});
    return result;
}

// Qué se registra al devolver ret (el escaneado primero, con su reembolso): ese producto, o la promoción NxM completa
// en la que entró, que en categoría puede tener varios productos. false y el motivo si no se puede.
static bool planReturn(QSqlDatabase &db, const ReturnRecord &ret, QVector<ReturnRecord> &rows, QString *error) {
    if (ret.saleId <= 0 || ret.productId <= 0 || ret.quantity <= 0) {
        *error = "Indica el número de venta, el producto y la cantidad.";
        return false;
    }
    // Plazo en días naturales desde el día de la venta: por falla el de ley; sin falla, el de la política de la tienda.
    int days = ret.defect ? StoreConfig::DefectReturnDays : StoreConfigRepository::load().returnDays;
    if (ret.defect) { // con garantía, por falla hasta sus días si son más
        QSqlQuery w(db);
        w.prepare("SELECT warranty_days FROM products WHERE id = :p");
        w.bindValue(":p", ret.productId);
        if (w.exec() && w.next()) days = qMax(days, w.value(0).toInt());
    }
    if (!ret.defect && days <= 0) {
        *error = "La tienda no tiene política de devoluciones: solo se aceptan por falla del producto.";
        return false;
    }
    QSqlQuery sold(db);
    sold.prepare("SELECT timestamp FROM sales WHERE id = :s");
    sold.bindValue(":s", ret.saleId);
    if (!sold.exec() || !sold.next()) {
        *error = QString("No existe la venta #%1.").arg(ret.saleId);
        return false;
    }
    const QDate soldOn = QDateTime::fromString(sold.value(0).toString(), Qt::ISODate).date();
    if (soldOn.daysTo(ret.timestamp.date()) > days) {
        *error = QString("La venta #%1 fue el %2: pasaron más de %3 días naturales, el plazo %4.")
                     .arg(ret.saleId).arg(soldOn.toString("dd/MM/yyyy")).arg(days)
                     .arg(ret.defect ? "por falla o garantía" : "de la política de la tienda");
        return false;
    }
    struct Line { int productId; QString title; double quantity, paid; int promo; };
    QVector<Line> lines;
    QSqlQuery q(db);
    q.prepare("SELECT product_id, title, quantity, quantity * unit_price - discount, promotion_id FROM sale_items "
              "WHERE sale_id = :s AND product_id IS NOT NULL");
    q.bindValue(":s", ret.saleId);
    if (!q.exec()) {
        *error = "No se pudo consultar la venta.";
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
            *error = "No se pudo consultar la venta.";
            return false;
        }
        const double returned = back.value(0).toDouble();
        if (productId == ret.productId) {
            if (r.quantity <= 0) {
                *error = QString("Ese producto no está en la venta #%1.").arg(ret.saleId);
                return false;
            }
            if (promos.isEmpty()) { // sin NxM: las piezas que se quieran, a lo pagado por pieza
                const double left = r.quantity - returned;
                if (ret.quantity > left + 1e-6) {
                    *error = left <= 1e-6 ? QString("De la venta #%1 ya se devolvió todo ese producto.").arg(ret.saleId)
                                          : QString("De la venta #%1 solo quedan %2 por devolver.").arg(ret.saleId).arg(left);
                    return false;
                }
                // Precio pagado por pieza, promediado (descuento de cliente, F6, vale).
                // shortcut: cada devolución redondea a centavos por su cuenta; si se devuelve en partes puede variar un centavo.
                r.refund = qRound(paid / r.quantity * ret.quantity * 100) / 100.0;
                r.quantity = ret.quantity;
                rows.prepend(r);
                return true;
            }
        }
        if (returned > 1e-6) {
            *error = QString("De la venta #%1 ya se devolvió parte de esa promoción; no se puede devolver otra vez.").arg(ret.saleId);
            return false;
        }
        r.refund = qRound(paid * 100) / 100.0;
        if (productId == ret.productId) rows.prepend(r);
        else rows.append(r);
    }
    // NxM: todo o nada; si no, el cliente se queda con piezas a precio de promoción sin haberla cumplido.
    if (qAbs(rows.first().quantity - ret.quantity) > 1e-6) {
        QStringList all;
        for (const ReturnRecord &r : rows) all << QString("%1 ×%2").arg(r.productTitle).arg(r.quantity, 0, 'g', 6);
        *error = QString("\"%1\" entró en una promoción (2x1, 3x2…) y se devuelve completa. Regresa todo esto: %2.")
                     .arg(rows.first().productTitle, all.join(", "));
        return false;
    }
    return true;
}

static SaleItem itemFromQuery(QSqlQuery &q) { // columnas: product_id, title, quantity, unit_price, discount, promotion_id; y sold_by_weight
    SaleItem it;
    it.productId = q.value(0).isNull() ? -1 : q.value(0).toInt();
    it.title = q.value(1).toString();
    it.quantity = q.value(2).toDouble();
    it.unitPrice = q.value(3).toDouble();
    it.discount = q.value(4).toDouble();
    it.promotionId = q.value(5).isNull() ? -1 : q.value(5).toInt();
    it.byWeight = q.value("sold_by_weight").toBool();
    return it;
}

std::optional<Sale> SaleRepository::findSale(int saleId) {
    QSqlDatabase &db = DatabaseManager::instance().db();
    QSqlQuery q(db);
    q.prepare("SELECT * FROM sales WHERE id = :id");
    q.bindValue(":id", saleId);
    if (!q.exec() || !q.next()) return std::nullopt;
    Sale s = fromSaleQuery(q);
    QSqlQuery items(db);
    items.prepare("SELECT si.product_id, si.title, si.quantity, si.unit_price, si.discount, si.promotion_id, p.sold_by_weight "
                  "FROM sale_items si LEFT JOIN products p ON p.id = si.product_id WHERE si.sale_id = :id ORDER BY si.id");
    items.bindValue(":id", saleId);
    if (!items.exec()) return std::nullopt;
    while (items.next()) s.items << itemFromQuery(items);
    return s;
}

QVector<Sale> SaleRepository::salesSince(const QDateTime &since, const QDateTime &until) {
    QSqlDatabase &db = DatabaseManager::instance().db();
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
    items.prepare("SELECT si.product_id, si.title, si.quantity, si.unit_price, si.discount, si.promotion_id, si.sale_id, p.sold_by_weight "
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

bool SaleRepository::createReturn(ReturnRecord &ret, QString *error, QVector<ReturnRecord> *all) {
    QString ignored;
    if (!error) error = &ignored;
    auto &mgr = DatabaseManager::instance();
    QVector<ReturnRecord> rows;
    if (!mgr.begin()) {
        *error = "No se pudo guardar la devolución.";
        return false;
    }
    // Dentro de la transacción: otra caja que devuelva lo mismo a la vez ya ve esta devolución.
    if (!planReturn(mgr.db(), ret, rows, error)) {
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
        q.bindValue(":pid", r.productId);
        q.bindValue(":pt", r.productTitle);
        q.bindValue(":q", r.quantity);
        q.bindValue(":r", (r.defect ? "Falla: " : "Política de la tienda: ") + r.reason);
        q.bindValue(":uid", r.userId);
        q.bindValue(":sn", r.sellerName);
        q.bindValue(":ts", r.timestamp.toString(Qt::ISODate));
        q.bindValue(":rf", r.refund);
        q.bindValue(":rs", r.restock);
        r.id = DatabaseManager::insertReturningId(q);
        if (r.id < 0 || (r.restock && (!ProductRepository::adjustStock(r.productId, r.quantity) // vuelve al inventario; la merma no
                                       || !ProductRepository::adjustComponentStock(mgr.db(), r.productId, r.quantity)))) {
            mgr.rollback();
            *error = "No se pudo guardar la devolución.";
            return false;
        }
        refund += r.refund;
    }
    // Lo que se pagó en efectivo sale de la caja: el corte lo resta como salida. Lo de tarjeta, vales o transferencia, no.
    QSqlQuery paid(mgr.db());
    paid.prepare("SELECT total, CASE WHEN payment_method = 'transferencia' THEN total ELSE card_amount + vale_amount + transfer_amount END "
                 "FROM sales WHERE id = :id");
    paid.bindValue(":id", ret.saleId);
    const double total = paid.exec() && paid.next() ? paid.value(0).toDouble() : 0;
    const double cash = !ret.refundMethod.isEmpty() ? (ret.refundMethod == "efectivo" ? refund : 0)
                        : total > 0 ? qRound(refund * (total - paid.value(1).toDouble()) / total * 100) / 100.0 : 0;
    paid.finish();
    if (cash > 0) {
        CashMovement out{-1, ret.userId, ret.sellerName, ret.timestamp, "salida", cash, QString("Devolución de la venta #%1").arg(ret.saleId)};
        if (!addCashMovement(out)) {
            mgr.rollback();
            *error = "No se pudo guardar la devolución.";
            return false;
        }
    }
    if (!mgr.commit()) {
        *error = "No se pudo guardar la devolución.";
        return false;
    }
    ret = rows.first();
    if (all) *all = rows;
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
        r.refund = q.value("refund").toDouble();
        r.restock = q.value("restock").toBool();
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
        INSERT INTO cash_cuts (user_id, seller_name, timestamp, system_total, counted_total, difference, notes, card_total, transfer_total, vale_total,
                               opening_total, cash_in, cash_out, register_id, register_name, sellers)
        VALUES (:uid, :sn, :ts, :st, :ct, :diff, :notes, :card, :transfer, :vale, :opening, :cin, :cout, :reg, :regname, :sellers) RETURNING id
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
        c.transferTotal = q.value("transfer_total").toDouble();
        c.valeTotal = q.value("vale_total").toDouble();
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
