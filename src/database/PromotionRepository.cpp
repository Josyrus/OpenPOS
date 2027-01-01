#include "include/PromotionRepository.h"
#include "include/DatabaseManager.h"
#include <QObject>
#include <QRandomGenerator>
#include <QSqlQuery>
#include <QVariant>
#include <algorithm>

static Promotion fromRow(const QSqlQuery &q) {
    Promotion p;
    p.id = q.value("id").toInt();
    p.name = q.value("name").toString();
    p.productId = q.value("product_id").isNull() ? -1 : q.value("product_id").toInt();
    p.category = q.value("category").toString();
    p.kind = q.value("kind").toString();
    p.percent = q.value("percent").toDouble();
    p.buy = q.value("buy").toInt();
    p.pay = q.value("pay").toInt();
    p.start = QDate::fromString(q.value("start_date").toString(), Qt::ISODate);
    p.end = QDate::fromString(q.value("end_date").toString(), Qt::ISODate);
    return p;
}

static Voucher voucherFromRow(const QSqlQuery &q) {
    Voucher v;
    v.id = q.value("id").toInt();
    v.code = q.value("code").toString();
    v.percent = q.value("percent").toBool();
    v.value = q.value("value").toDouble();
    v.stackable = q.value("stackable").toBool();
    v.createdAt = QDateTime::fromString(q.value("created_at").toString(), Qt::ISODate);
    v.usedAt = QDateTime::fromString(q.value("used_at").toString(), Qt::ISODate);
    return v;
}

QVector<Promotion> PromotionRepository::all() {
    QVector<Promotion> result;
    QSqlQuery q("SELECT * FROM promotions ORDER BY id DESC", DatabaseManager::instance().readDb());
    while (q.next()) result.append(fromRow(q));
    return result;
}

QVector<Promotion> PromotionRepository::activeOn(const QDate &day) {
    QVector<Promotion> result;
    QSqlQuery q(DatabaseManager::instance().readDb()); // sin conexión: la copia de esta caja
    q.prepare("SELECT * FROM promotions WHERE start_date <= :d AND end_date >= :d");
    q.bindValue(":d", day.toString(Qt::ISODate));
    if (q.exec())
        while (q.next()) result.append(fromRow(q));
    return result;
}

QString PromotionRepository::validate(const Promotion &p) {
    if (p.name.trimmed().isEmpty()) return QObject::tr("promotions_name_required");
    if ((p.productId > 0) == !p.category.isEmpty()) return QObject::tr("promotions_choose_product_or_category");
    if (p.kind == "porcentaje") {
        if (p.percent <= 0 || p.percent > 100) return QObject::tr("promotions_discount_range");
    } else if (p.kind == "nxm") {
        if (p.pay < 1 || p.buy <= p.pay || p.buy > 99) return QObject::tr("promotions_buy_more_than_pay");
    } else {
        return QObject::tr("promotions_unknown_type");
    }
    if (!p.start.isValid() || !p.end.isValid() || p.end < p.start) return QObject::tr("promotions_end_before_start");
    return {};
}

bool PromotionRepository::save(Promotion &p) {
    if (!validate(p).isEmpty()) return false;
    QSqlQuery q(DatabaseManager::instance().db());
    q.prepare(p.id < 0 ? "INSERT INTO promotions (name, product_id, category, kind, percent, buy, pay, start_date, end_date) "
                         "VALUES (:n, :pid, :c, :k, :pc, :b, :p, :s, :e) RETURNING id"
                       : "UPDATE promotions SET name=:n, product_id=:pid, category=:c, kind=:k, percent=:pc, buy=:b, pay=:p, "
                         "start_date=:s, end_date=:e WHERE id=:id");
    q.bindValue(":n", p.name.trimmed());
    q.bindValue(":pid", p.productId > 0 ? QVariant(p.productId) : QVariant());
    q.bindValue(":c", p.category.isEmpty() ? QString("") : p.category); // QString nula sería NULL y la columna es NOT NULL
    q.bindValue(":k", p.kind);
    q.bindValue(":pc", p.kind == "porcentaje" ? p.percent : 0);
    q.bindValue(":b", p.kind == "nxm" ? p.buy : 0);
    q.bindValue(":p", p.kind == "nxm" ? p.pay : 0);
    q.bindValue(":s", p.start.toString(Qt::ISODate));
    q.bindValue(":e", p.end.toString(Qt::ISODate));
    if (p.id >= 0) {
        q.bindValue(":id", p.id);
        return q.exec() && q.numRowsAffected() == 1;
    }
    const int id = DatabaseManager::insertReturningId(q);
    if (id < 0) return false;
    p.id = id;
    return true;
}

bool PromotionRepository::remove(int id, const User &by) {
    return DatabaseManager::instance().removeLogged("promotions", "name", id, by);
}

double PromotionRepository::apply(QVector<SaleItem> &items, const QVector<Promotion> &promos, const std::optional<Voucher> &voucher) {
    auto matches = [](const Promotion &p, const SaleItem &it) {
        return it.productId > 0 && (p.productId > 0 ? p.productId == it.productId : p.category == it.category);
    };
    QVector<double> best(items.size(), 0.0);
    for (SaleItem &it : items) it.promotionId = -1;
    for (const Promotion &p : promos) {
        QVector<double> d(items.size(), 0.0);
        if (p.kind == "porcentaje") {
            for (int i = 0; i < items.size(); ++i)
                if (matches(p, items[i])) d[i] = qRound64(items[i].quantity * items[i].unitPrice * p.percent) / 100.0;
        } else if (p.buy > p.pay) {
            // Se cuentan las piezas de todas las líneas que entran (en categoría pueden ser productos distintos);
            // de cada "buy" se regalan buy - pay, empezando por las más baratas. Lo pesado a granel no entra.
            QVector<int> lines;
            int units = 0;
            for (int i = 0; i < items.size(); ++i)
                if (matches(p, items[i]) && !items[i].byWeight && items[i].manualDiscount < 0) {
                    lines << i;
                    units += qRound(items[i].quantity);
                }
            int free = units / p.buy * (p.buy - p.pay);
            if (free > 0) // las que se pagan también son parte de la promoción: al devolver, van juntas
                for (int i : lines) items[i].promotionId = p.id;
            std::stable_sort(lines.begin(), lines.end(), [&](int a, int b) { return items[a].unitPrice < items[b].unitPrice; });
            for (int i : lines) {
                const int n = qMin(free, int(qRound(items[i].quantity)));
                d[i] = n * items[i].unitPrice;
                free -= n;
            }
        }
        for (int i = 0; i < items.size(); ++i) best[i] = qMax(best[i], d[i]); // dos promociones en una línea: la mejor
    }
    for (int i = 0; i < items.size(); ++i)
        if (items[i].manualDiscount < 0) items[i].discount = qMax(items[i].discount, best[i]);

    if (!voucher) return 0;
    QVector<int> lines;
    double base = 0;
    for (int i = 0; i < items.size(); ++i)
        if (voucher->stackable || items[i].discount < 0.005) {
            lines << i;
            base += items[i].subtotal();
        }
    if (base < 0.005) return 0;
    // Monto fijo: no da cambio, como un vale de despensa. Se reparte en proporción al importe de cada línea.
    const double amount = qMin(base, voucher->percent ? qRound64(base * voucher->value) / 100.0 : voucher->value);
    double left = amount;
    for (int k = 0; k < lines.size(); ++k) {
        SaleItem &it = items[lines[k]];
        const double share = k == lines.size() - 1 ? left : qRound64(amount * it.subtotal() / base * 100) / 100.0;
        const double part = qBound(0.0, share, it.subtotal());
        it.discount += part;
        left -= part;
    }
    return amount - left;
}

QVector<Voucher> PromotionRepository::createVouchers(int count, bool percent, double value, bool stackable) {
    if (count < 1 || count > 500 || value <= 0 || (percent && value > 100)) return {};
    static const QString alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"; // sin 0/O ni 1/I: se leen igual a mano
    auto &mgr = DatabaseManager::instance();
    QVector<Voucher> result;
    if (!mgr.begin()) return {};
    for (int n = 0; n < count; ++n) {
        Voucher v;
        v.code = "VALE"; // sin guion: un lector con otra distribución de teclado lo cambia por otra tecla
        for (int i = 0; i < 8; ++i) v.code += alphabet[QRandomGenerator::system()->bounded(int(alphabet.size()))];
        v.percent = percent;
        v.value = value;
        v.stackable = stackable;
        v.createdAt = QDateTime::currentDateTime();
        QSqlQuery q(mgr.db());
        q.prepare("INSERT INTO vouchers (code, percent, value, stackable, created_at) VALUES (:c, :p, :v, :s, :t) RETURNING id");
        q.bindValue(":c", v.code);
        q.bindValue(":p", v.percent);
        q.bindValue(":v", v.value);
        q.bindValue(":s", v.stackable);
        q.bindValue(":t", v.createdAt.toString(Qt::ISODate));
        v.id = DatabaseManager::insertReturningId(q);
        if (v.id < 0) { // código repetido (casi imposible) u otra falla: todo o nada
            mgr.rollback();
            return {};
        }
        result << v;
    }
    return mgr.commit() ? result : QVector<Voucher>{};
}

QVector<Voucher> PromotionRepository::allVouchers() {
    QVector<Voucher> result;
    QSqlQuery q("SELECT * FROM vouchers ORDER BY id DESC", DatabaseManager::instance().db());
    while (q.next()) result.append(voucherFromRow(q));
    return result;
}

std::optional<Voucher> PromotionRepository::findVoucher(const QString &code) {
    QSqlQuery q(DatabaseManager::instance().db()); // la central, nunca la copia: ahí se sabe si otra caja ya lo usó
    q.prepare("SELECT * FROM vouchers WHERE code = :c");
    q.bindValue(":c", code.trimmed().toUpper());
    if (!q.exec() || !q.next()) return std::nullopt;
    return voucherFromRow(q);
}
