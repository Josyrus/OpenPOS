#include "include/LotRepository.h"
#include "include/DatabaseManager.h"
#include <QRegularExpression>
#include <QSqlQuery>
#include <QVariant>
#include <algorithm>

constexpr double None = 1e-6; // residuo de restar decimales

QVector<ProductLot> LotRepository::all() {
    QVector<ProductLot> result;
    ProductLot undated; // lo que sobra del producto en curso
    const auto closeProduct = [&] { if (undated.quantity > None) result << undated; };
    // Del que vence más tarde al que vence antes: lo que queda se reparte en ese orden, y lo que no alcanza es lo ya vendido.
    QSqlQuery q("SELECT p.id, p.title, p.stock, p.expiry_days, p.sold_by_weight, p.sold_by_volume, l.id, l.code, l.expires, l.quantity "
                "FROM products p LEFT JOIN product_lots l ON l.product_id = p.id AND l.quantity > 0 "
                "WHERE p.active = TRUE AND p.track_stock = TRUE AND p.expiry_days > 0 AND p.stock > 0 "
                "ORDER BY p.id, l.expires DESC, l.id DESC", DatabaseManager::instance().readDb());
    while (q.next()) {
        if (q.value(0).toInt() != undated.productId) {
            closeProduct();
            undated = {-1, q.value(0).toInt(), q.value(1).toString(), saleUnit(q.value(4).toBool(), q.value(5).toBool()), QString(), QDate(),
                       q.value(2).toDouble(), q.value(3).toInt()};
        }
        if (q.value(6).isNull()) continue; // sin lotes
        ProductLot lot = undated;
        lot.id = q.value(6).toInt();
        lot.code = q.value(7).toString();
        lot.expires = QDate::fromString(q.value(8).toString(), Qt::ISODate);
        lot.quantity = qMin(q.value(9).toDouble(), undated.quantity);
        undated.quantity -= lot.quantity;
        if (lot.quantity > None) result << lot;
    }
    closeProduct();
    std::stable_sort(result.begin(), result.end(), [](const ProductLot &a, const ProductLot &b) {
        if (a.expires.isValid() != b.expires.isValid()) return a.expires.isValid();
        return a.expires != b.expires ? a.expires < b.expires : a.productTitle.localeAwareCompare(b.productTitle) < 0;
    });
    return result;
}

QVector<ProductLot> LotRepository::expiring(const QDate &today) {
    QVector<ProductLot> result = all();
    result.removeIf([&](const ProductLot &l) { return !l.expires.isValid() || today.daysTo(l.expires) > l.warnDays; });
    return result;
}

bool LotRepository::settle(QSqlDatabase &db, int productId, std::optional<double> stock) {
    QSqlQuery q(db);
    // Aparta el producto hasta terminar: con dos cajas a la vez, las dos restarían lo mismo de sus lotes.
    q.prepare("UPDATE products SET stock = stock WHERE id = ?");
    q.addBindValue(productId);
    if (!q.exec()) return false;
    q.prepare("SELECT l.id, l.quantity, p.stock FROM product_lots l JOIN products p ON p.id = l.product_id WHERE p.id = ? AND l.quantity > 0 "
              "ORDER BY l.expires DESC, l.id DESC");
    q.addBindValue(productId);
    if (!q.exec()) return false;
    QVector<std::pair<int, double>> sold; // lote y lo que ya no queda de él
    while (q.next()) {
        if (!stock) stock = q.value(2).toDouble();
        const double quantity = q.value(1).toDouble(), left = qBound(0.0, *stock, quantity);
        *stock -= left;
        if (quantity - left > None) sold << std::pair(q.value(0).toInt(), quantity - left);
    }
    q.finish();
    return std::all_of(sold.cbegin(), sold.cend(), [&db](const auto &s) { return take(db, s.first, s.second); });
}

bool LotRepository::add(int productId, const QString &code, const QDate &expires, double quantity) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("INSERT INTO product_lots (product_id, code, expires, quantity) VALUES (?, ?, ?, ?)");
    q.addBindValue(productId);
    q.addBindValue(code.isNull() ? QString("") : code); // QString nula = NULL, y la columna es NOT NULL
    q.addBindValue(expires.toString(Qt::ISODate));
    q.addBindValue(quantity);
    return q.exec();
}

// En 0 se queda: su etiqueta puede seguir pegada en alguna pieza, y así se sabe cuándo venció.
bool LotRepository::take(QSqlDatabase &db, int lotId, double quantity) {
    QSqlQuery q(db);
    q.prepare("UPDATE product_lots SET quantity = CASE WHEN quantity > ? THEN quantity - ? ELSE 0 END WHERE id = ?");
    q.addBindValue(quantity);
    q.addBindValue(quantity);
    q.addBindValue(lotId);
    return q.exec();
}

int LotRepository::fromLabel(const QString &code) {
    static const QRegularExpression label("^LOTE(\\d{1,9})$", QRegularExpression::CaseInsensitiveOption);
    const auto m = label.match(code);
    return m.hasMatch() ? m.captured(1).toInt() : -1;
}

std::optional<ProductLot> LotRepository::find(int id) {
    QSqlQuery q(DatabaseManager::instance().readDb());
    q.prepare("SELECT product_id, code, expires, quantity FROM product_lots WHERE id = ?");
    q.addBindValue(id);
    if (!q.exec() || !q.next()) return std::nullopt;
    ProductLot lot;
    lot.id = id;
    lot.productId = q.value(0).toInt();
    lot.code = q.value(1).toString();
    lot.expires = QDate::fromString(q.value(2).toString(), Qt::ISODate);
    lot.quantity = q.value(3).toDouble();
    return lot;
}

bool LotRepository::save(const ProductLot &lot) {
    auto &mgr = DatabaseManager::instance();
    if (!lot.expires.isValid() || !mgr.begin()) return false;
    bool ok = settle(mgr.db(), lot.productId);
    if (ok && lot.id < 0) {
        ok = lot.quantity <= None || add(lot.productId, lot.code, lot.expires, lot.quantity);
    } else if (ok) {
        QSqlQuery q(mgr.db());
        q.prepare("UPDATE product_lots SET code = :c, expires = :e, quantity = :q WHERE id = :id");
        q.bindValue(":c", lot.code.isNull() ? QString("") : lot.code);
        q.bindValue(":e", lot.expires.toString(Qt::ISODate));
        q.bindValue(":q", lot.quantity);
        q.bindValue(":id", lot.id);
        ok = q.exec() && q.numRowsAffected() == 1; // 0: borraron el producto mientras se corregía
    }
    if (ok) return mgr.commit();
    mgr.rollback();
    return false;
}

bool LotRepository::claimNotice(const QDate &today) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare("UPDATE store_config SET expiry_notified = ? WHERE id = 1 AND expiry_notified <> ?");
    q.addBindValue(today.toString(Qt::ISODate));
    q.addBindValue(today.toString(Qt::ISODate));
    return q.exec() && q.numRowsAffected() == 1;
}
