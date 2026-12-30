#include "include/ReportRepository.h"
#include "include/DatabaseManager.h"
#include "include/SaleRepository.h"
#include "../models/StoredText.h"
#include "../models/User.h"
#include <QHash>
#include <QSqlError>
#include <QSqlQuery>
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
    // Como en el corte: lo que no es tarjeta, vales ni transferencia es efectivo; las transferencias de versiones viejas traen transfer_amount en 0.
    const QString paid = "CASE WHEN payment_method = 'transferencia' THEN 0 ELSE total - card_amount - vale_amount - transfer_amount END AS cash, "
                         "card_amount AS card, CASE WHEN payment_method = 'transferencia' THEN total ELSE transfer_amount END AS transfer, vale_amount AS vale";
    QVector<QStringList> out;

    switch (report) {
    case Daily:
        if (!run("SELECT day, SUM(n), SUM(total), SUM(cash), SUM(card), SUM(transfer), SUM(vale), SUM(refund) FROM ("
                 "SELECT substr(timestamp, 1, 10) AS day, 1 AS n, total, " + paid + ", 0 AS refund FROM sales WHERE timestamp >= ? AND timestamp < ? "
                 "UNION ALL SELECT substr(timestamp, 1, 10), 0, 0, 0, 0, 0, 0, refund FROM returns WHERE timestamp >= ? AND timestamp < ?"
                 ") moves GROUP BY day ORDER BY day")) return {};
        out << QStringList{QObject::tr("common_date"), QObject::tr("report_tickets"), QObject::tr("stats_sold"), QObject::tr("report_cash"), QObject::tr("common_card"),
                           QObject::tr("report_transfer"), QObject::tr("report_vouchers"), QObject::tr("report_refunded"), QObject::tr("report_net")};
        while (q.next())
            out << QStringList{text(0), QString::number(q.value(1).toInt()), money(number(2)), money(number(3)), money(number(4)), money(number(5)),
                               money(number(6)), money(number(7)), money(number(2) - number(7))};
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
                           QObject::tr("report_transfer"), QObject::tr("report_vouchers")};
        while (q.next())
            out << QStringList{text(0), day(text(1)), hour(text(1)), text(2), text(3), money(number(4)), money(number(5)), money(number(6)),
                               money(number(7)), money(number(8))};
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
                 "card_total, transfer_total, vale_total, notes FROM cash_cuts WHERE timestamp >= ? AND timestamp < ? ORDER BY timestamp, id")) return {};
        out << QStringList{QObject::tr("common_date"), QObject::tr("report_time"), QObject::tr("report_register"), QObject::tr("common_cashier"),
                           QObject::tr("report_opening"), QObject::tr("report_cash_sales"), QObject::tr("report_cash_in"), QObject::tr("report_cash_out"),
                           QObject::tr("report_expected"), QObject::tr("report_counted"), QObject::tr("report_difference"), QObject::tr("common_card"),
                           QObject::tr("report_transfer"), QObject::tr("report_vouchers"), QObject::tr("report_notes")};
        while (q.next())
            out << QStringList{day(text(0)), hour(text(0)), text(1), text(2), money(number(3)), money(number(4)), money(number(5)), money(number(6)),
                               money(number(3) + number(4) + number(5) - number(6)), money(number(7)), money(number(8)), money(number(9)),
                               money(number(10)), money(number(11)), text(12)};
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
