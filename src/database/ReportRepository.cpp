#include "include/ReportRepository.h"
#include "include/DatabaseManager.h"
#include "include/SaleRepository.h"
#include "../models/StoredText.h"
#include "../models/Product.h"
#include "../models/User.h"
#include <QHash>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <algorithm>
#include <cmath>

static QString money(double v) { return QString::number(std::round(v * 100) / 100 + 0.0, 'f', 2); } // + 0.0: sin "-0.00"
static QString amount(double v) { return QString::number(v, 'g', 12); }
static QString yesNo(bool on) { return on ? QObject::tr("common_yes") : QObject::tr("common_no"); }
static QString unit(SaleUnit byWeight) { return byWeight ? unitName(byWeight) : QObject::tr("report_piece"); }
static QString day(const QString &timestamp) { return timestamp.left(10); }
static QString hour(const QString &timestamp) { return timestamp.mid(11, 8); }

QString ReportRepository::title(Report report) {
    switch (report) {
    case Daily: return QObject::tr("report_daily");
    case Products: return QObject::tr("report_products");
    case Customers: return QObject::tr("report_customers");
    case Sales: return QObject::tr("report_sales");
    case Returns: return QObject::tr("report_returns");
    case Cuts: return QObject::tr("report_cuts");
    case Inventory: return QObject::tr("report_inventory");
    }
    return {};
}

qint64 ReportRepository::permission(Report report) {
    if (report == Customers) return Perm::Clientes;
    if (report == Sales || report == Cuts) return Perm::Registros; // ahí es donde se ven en pantalla
    return Perm::Estadisticas;
}

QVector<QStringList> ReportRepository::rows(Report report, const QDate &from, const QDate &to, QString *error) {
    QSqlQuery q(DatabaseManager::instance().db());
    q.setForwardOnly(true);
    // Cada par de "?" es un periodo: desde, y antes del día siguiente al último.
    const auto run = [&](const QString &sql) {
        bool ok = q.prepare(sql);
        for (int i = 0; ok && i < sql.count('?') / 2; ++i) {
            q.addBindValue(from.toString(Qt::ISODate));
            q.addBindValue(to.addDays(1).toString(Qt::ISODate));
        }
        ok = ok && q.exec();
        if (!ok) *error = q.lastError().text();
        return ok;
    };
    const auto text = [&](int i) { return q.value(i).toString(); };
    const auto number = [&](int i) { return q.value(i).toDouble(); };
    // Como en el corte: lo que no es tarjeta, vales, transferencia ni fiado es efectivo; las transferencias de versiones viejas traen transfer_amount en 0.
    const QString paid = "CASE WHEN payment_method = 'transferencia' THEN 0 ELSE total - card_amount - vale_amount - transfer_amount - credit_amount END AS cash, "
                         "card_amount AS card, CASE WHEN payment_method = 'transferencia' THEN total ELSE transfer_amount END AS transfer, vale_amount AS vale, credit_amount AS credit";
    QVector<QStringList> out;

    switch (report) {
    case Daily:
        if (!run("SELECT day, SUM(n), SUM(total), SUM(cash), SUM(card), SUM(transfer), SUM(vale), SUM(credit), SUM(refund) FROM ("
                 "SELECT substr(timestamp, 1, 10) AS day, 1 AS n, total, " + paid + ", 0 AS refund FROM sales WHERE timestamp >= ? AND timestamp < ? "
                 "UNION ALL SELECT substr(timestamp, 1, 10), 0, 0, 0, 0, 0, 0, 0, refund FROM returns WHERE timestamp >= ? AND timestamp < ?"
                 ") moves GROUP BY day ORDER BY day")) return {};
        out << QStringList{QObject::tr("common_date"), QObject::tr("report_tickets"), QObject::tr("stats_sold"), QObject::tr("report_cash"), QObject::tr("common_card"),
                           QObject::tr("report_transfer"), QObject::tr("report_vouchers"), QObject::tr("common_credit"), QObject::tr("report_refunded"), QObject::tr("report_net")};
        while (q.next())
            out << QStringList{text(0), QString::number(q.value(1).toInt()), money(number(2)), money(number(3)), money(number(4)), money(number(5)),
                               money(number(6)), money(number(7)), money(number(8)), money(number(2) - number(8))};
        break;
    case Products: {
        struct Info { QString barcode, category; SaleUnit byWeight = ByPiece; };
        QHash<int, Info> info;
        if (!run("SELECT id, barcode, category, sold_by_weight, sold_by_volume FROM products")) return {};
        while (q.next()) info.insert(q.value(0).toInt(), {text(1), text(2), saleUnit(q.value(3).toBool(), q.value(4).toBool())});
        out << QStringList{QObject::tr("report_barcode"), QObject::tr("common_product"), QObject::tr("common_category"), QObject::tr("common_quantity"),
                           QObject::tr("report_unit"), QObject::tr("stats_sold"), QObject::tr("report_cost"), QObject::tr("stats_profit"),
                           QObject::tr("report_margin"), QObject::tr("report_uncosted")};
        for (const ProductProfit &p : SaleRepository::profits(from, to)) { // el que más dejó, primero
            const Info i = info.value(p.productId);
            const bool costed = p.sold != 0 || p.cost != 0; // sin costo capturado la ganancia va vacía, no en cero
            out << QStringList{i.barcode, p.title, i.category, amount(i.byWeight ? p.quantity / 1000 : p.quantity), unit(i.byWeight),
                               money(p.sold + p.uncosted), costed ? money(p.cost) : QString(), costed ? money(p.profit()) : QString(),
                               p.sold > 0 ? QString::number(p.profit() / p.sold * 100, 'f', 1) : QString(), money(p.uncosted)};
        }
        break;
    }
    case Customers:
        if (!run("SELECT name, SUM(n), SUM(total), SUM(refund), MAX(last) FROM ("
                 "SELECT customer_name AS name, 1 AS n, total, 0 AS refund, timestamp AS last FROM sales "
                 "WHERE timestamp >= ? AND timestamp < ? AND customer_name <> '' "
                 "UNION ALL SELECT s.customer_name, 0, 0, r.refund, NULL FROM returns r JOIN sales s ON s.id = r.sale_id "
                 "WHERE r.timestamp >= ? AND r.timestamp < ? AND s.customer_name <> ''"
                 ") moves GROUP BY name ORDER BY SUM(total) - SUM(refund) DESC, name")) return {};
        out << QStringList{QObject::tr("common_customer"), QObject::tr("report_tickets"), QObject::tr("report_bought"), QObject::tr("report_refunded"),
                           QObject::tr("report_net"), QObject::tr("report_average"), QObject::tr("report_last_purchase")};
        while (q.next()) {
            const int tickets = q.value(1).toInt();
            out << QStringList{text(0), QString::number(tickets), money(number(2)), money(number(3)), money(number(2) - number(3)),
                               tickets > 0 ? money(number(2) / tickets) : QString(), day(text(4))};
        }
        break;
    case Sales:
        if (!run("SELECT id, timestamp, seller_name, customer_name, total, " + paid + " FROM sales WHERE timestamp >= ? AND timestamp < ? ORDER BY timestamp, id")) return {};
        out << QStringList{QObject::tr("common_ticket"), QObject::tr("common_date"), QObject::tr("report_time"), QObject::tr("common_cashier"),
                           QObject::tr("common_customer"), QObject::tr("common_total"), QObject::tr("report_cash"), QObject::tr("common_card"),
                           QObject::tr("report_transfer"), QObject::tr("report_vouchers"), QObject::tr("common_credit")};
        while (q.next())
            out << QStringList{text(0), day(text(1)), hour(text(1)), text(2), text(3), money(number(4)), money(number(5)), money(number(6)),
                               money(number(7)), money(number(8)), money(number(9))};
        break;
    case Returns:
        if (!run("SELECT r.timestamp, r.sale_id, r.product_title, r.quantity, p.sold_by_weight, r.reason, r.refund, r.restock, r.seller_name, p.sold_by_volume "
                 "FROM returns r LEFT JOIN products p ON p.id = r.product_id WHERE r.timestamp >= ? AND r.timestamp < ? ORDER BY r.timestamp, r.id")) return {};
        out << QStringList{QObject::tr("common_date"), QObject::tr("report_time"), QObject::tr("common_ticket"), QObject::tr("common_product"),
                           QObject::tr("common_quantity"), QObject::tr("report_unit"), QObject::tr("report_reason"), QObject::tr("report_refunded"),
                           QObject::tr("report_waste"), QObject::tr("common_cashier")};
        while (q.next()) {
            const SaleUnit byWeight = saleUnit(q.value(4).toBool(), q.value(9).toBool());
            out << QStringList{day(text(0)), hour(text(0)), text(1), text(2), amount(byWeight ? number(3) / 1000 : number(3)), unit(byWeight),
                               StoredText::showReason(text(5)), money(number(6)), yesNo(!q.value(7).toBool()), text(8)};
        }
        break;
    case Cuts:
        if (!run("SELECT timestamp, register_name, seller_name, opening_total, system_total, cash_in, cash_out, counted_total, difference, "
                 "card_total, transfer_total, vale_total, credit_total, notes FROM cash_cuts WHERE timestamp >= ? AND timestamp < ? ORDER BY timestamp, id")) return {};
        out << QStringList{QObject::tr("common_date"), QObject::tr("report_time"), QObject::tr("report_register"), QObject::tr("common_cashier"),
                           QObject::tr("report_opening"), QObject::tr("report_cash_sales"), QObject::tr("report_cash_in"), QObject::tr("report_cash_out"),
                           QObject::tr("report_expected"), QObject::tr("report_counted"), QObject::tr("report_difference"), QObject::tr("common_card"),
                           QObject::tr("report_transfer"), QObject::tr("report_vouchers"), QObject::tr("common_credit"), QObject::tr("report_notes")};
        while (q.next())
            out << QStringList{day(text(0)), hour(text(0)), text(1), text(2), money(number(3)), money(number(4)), money(number(5)), money(number(6)),
                               money(number(3) + number(4) + number(5) - number(6)), money(number(7)), money(number(8)), money(number(9)),
                               money(number(10)), money(number(11)), money(number(12)), text(13)};
        break;
    case Inventory:
        // Solo lo que lleva inventario, y sin los compuestos: sus existencias son las de sus componentes, y se contarían dos veces.
        if (!run("SELECT barcode, title, category, sold_by_weight, stock, track_stock, min_stock, cost, price, sold_by_volume FROM products "
                 "WHERE active = TRUE AND track_stock = TRUE AND id NOT IN (SELECT product_id FROM product_components) ORDER BY title")) return {};
        out << QStringList{QObject::tr("report_barcode"), QObject::tr("common_product"), QObject::tr("common_category"), QObject::tr("report_stock"),
                           QObject::tr("report_unit"), QObject::tr("report_minimum"), QObject::tr("report_restock"), QObject::tr("report_unit_cost"),
                           QObject::tr("report_unit_price"), QObject::tr("report_value_cost"), QObject::tr("report_value_price")};
        while (q.next()) {
            const SaleUnit byWeight = saleUnit(q.value(3).toBool(), q.value(9).toBool());
            const double scale = byWeight ? 1000 : 1, stock = number(4), have = qMax(0.0, stock), cost = number(7);
            out << QStringList{text(0), text(1), text(2), amount(stock / scale), unit(byWeight), amount(number(6) / scale),
                               yesNo(stock <= number(6)), cost > 0 ? money(cost * scale) : QString(), money(number(8) * scale),
                               cost > 0 ? money(have * cost) : QString(), money(have * number(8))};
        }
        break;
    }
    return out;
}

QVector<RestockItem> ReportRepository::restock(const QDate &from, const QDate &to, int days, bool missing) {
    QSqlDatabase &db = DatabaseManager::instance().db();
    // Los días que de verdad se vendió: una tienda con una semana de uso no reparte lo vendido entre 30 días.
    QDate start = from;
    QSqlQuery q("SELECT MIN(timestamp) FROM sales", db);
    if (q.next()) start = qMax(start, QDate::fromString(day(q.value(0).toString()), Qt::ISODate));
    const double period = qMax<qint64>(1, start.daysTo(qMin(to, QDate::currentDate())) + 1);

    QHash<int, double> sold;
    for (const ProductProfit &p : SaleRepository::profits(from, to))
        if (p.productId > 0) sold[p.productId] += p.quantity;
    const QHash<int, double> direct = sold; // los compuestos no se anidan
    QSet<int> composites;
    q.exec("SELECT product_id, component_id, quantity FROM product_components");
    while (q.next()) {
        composites.insert(q.value(0).toInt());
        sold[q.value(1).toInt()] += direct.value(q.value(0).toInt()) * q.value(2).toDouble();
    }

    QVector<RestockItem> result;
    q.exec("SELECT p.id, p.barcode, p.title, p.category, p.sold_by_weight, p.sold_by_volume, p.stock, p.min_stock, p.cost, s.id, s.name, s.phone, s.notes "
           "FROM products p LEFT JOIN suppliers s ON s.id = p.supplier_id WHERE p.active = TRUE AND p.track_stock = TRUE ORDER BY p.title");
    while (q.next()) {
        const int id = q.value(0).toInt();
        if (composites.contains(id)) continue; // se resurten sus componentes
        RestockItem r{q.value(1).toString(), q.value(2).toString(), q.value(3).toString(), saleUnit(q.value(4).toBool(), q.value(5).toBool()),
                      q.value(6).toDouble(), q.value(7).toDouble(), qMax(0.0, sold.value(id)) / period, 0, q.value(8).toDouble(),
                      q.value(9).isNull() ? -1 : q.value(9).toInt(), q.value(10).toString(), q.value(11).toString(), q.value(12).toString()};
        // Existencias negativas = se vendió sin registrar su entrada: no se deben, solo no hay.
        const double need = r.perDay * days + r.minStock - qMax(0.0, r.stock), step = r.byWeight ? 100 : 1; // a granel, de 100 en 100 g o ml
        r.suggested = std::ceil(need / step - 1e-6) * step;
        if (r.suggested > 0 || (missing && r.stock <= r.minStock)) result << r;
    }
    std::stable_sort(result.begin(), result.end(), [](const RestockItem &a, const RestockItem &b) {
        const double x = a.daysLeft(), y = b.daysLeft();
        return x >= 0 && (y < 0 || x < y); // los que no se vendieron, al final
    });
    QHash<int, int> place; // proveedor -> dónde aparece por primera vez
    for (int i = 0; i < result.size(); ++i)
        if (!place.contains(result[i].supplierId)) place.insert(result[i].supplierId, result[i].supplierId < 0 ? int(result.size()) : i);
    std::stable_sort(result.begin(), result.end(), [&](const RestockItem &a, const RestockItem &b) { return place[a.supplierId] < place[b.supplierId]; });
    return result;
}

QString ReportRepository::orderText(const QVector<RestockItem> &items, int supplierId, const QString &storeName) {
    QStringList lines;
    for (const RestockItem &r : items)
        if (r.supplierId == supplierId)
            lines << QString("• %1: %2").arg(r.title, Product::quantityText(r.suggested, r.byWeight) + (r.byWeight ? QString() : QObject::tr("common_pcs")));
    return lines.isEmpty() ? QString() : QObject::tr("restock_order_from").arg(storeName) + "\n" + lines.join('\n');
}

QVector<QStringList> ReportRepository::orderRows(const QVector<RestockItem> &items) {
    QVector<QStringList> out{{QObject::tr("report_barcode"), QObject::tr("common_product"), QObject::tr("restock_order"), QObject::tr("report_unit")}};
    for (const RestockItem &r : items) out << QStringList{r.barcode, r.title, amount(r.byWeight ? r.suggested / 1000 : r.suggested), unit(r.byWeight)};
    return out;
}

QVector<QStringList> ReportRepository::restockRows(const QVector<RestockItem> &items) {
    QVector<QStringList> out{{QObject::tr("suppliers_supplier"), QObject::tr("report_barcode"), QObject::tr("common_product"), QObject::tr("common_category"),
                              QObject::tr("report_unit"), QObject::tr("restock_order"), QObject::tr("report_stock"), QObject::tr("report_minimum"), QObject::tr("restock_per_day"),
                              QObject::tr("restock_days_left"), QObject::tr("report_unit_cost"), QObject::tr("restock_cost")}};
    for (const RestockItem &r : items) {
        const double scale = r.byWeight ? 1000 : 1;
        out << QStringList{r.supplier, r.barcode, r.title, r.category, unit(r.byWeight), amount(r.suggested / scale), amount(r.stock / scale), amount(r.minStock / scale),
                           QString::number(r.perDay / scale, 'f', 2), r.daysLeft() < 0 ? QString() : QString::number(int(r.daysLeft())),
                           r.cost > 0 ? money(r.cost * scale) : QString(), r.cost > 0 ? money(r.cost * r.suggested) : QString()};
    }
    return out;
}
