#include "include/Theme.h"
#include "include/StatsWidget.h"
#include "include/TablesWidget.h"
#include "include/SupplierWidget.h"
#include "../database/include/StoreConfigRepository.h"
#include "include/Authorization.h"
#include "../database/include/ReportRepository.h"
#include "../services/include/ProductCsv.h"
#include "../services/include/SessionManager.h"
#include <QFileDialog>
#include <QMenu>
#include <QMessageBox>
#include <QSaveFile>
#include "../database/include/RestaurantRepository.h"
#include "../database/include/SaleRepository.h"
#include "../models/StoredText.h"
#include <QMap>
#include <QSet>
#include <functional>
#include <QDateEdit>
#include <QDateTime>
#include <QFrame>
#include <QGridLayout>
#include <QHeaderView>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

static constexpr int TopDishes = 10, MaxComments = 30;

static void clear(QLayout *layout) {
    while (QLayoutItem *item = layout->takeAt(0)) {
        if (item->layout()) clear(item->layout());
        delete item->widget();
        delete item;
    }
}

// Tarjeta blanca con título, como las secciones de la referencia.
static QFrame *card(const QString &title, QLayout *body, const QString &hint = QString()) {
    auto *frame = new QFrame();
    frame->setObjectName("card");
    auto *v = new QVBoxLayout(frame);
    v->setContentsMargins(16, 14, 16, 14);
    v->setSpacing(10);
    auto *t = new QLabel(title);
    t->setObjectName("cardTitle");
    v->addWidget(t);
    if (!hint.isEmpty()) {
        auto *h = new QLabel(hint);
        h->setObjectName("hint");
        h->setWordWrap(true);
        v->addWidget(h);
    }
    v->addLayout(body);
    v->addStretch();
    return frame;
}

static QProgressBar *bar(int value, int max, const QString &color) {
    auto *b = new QProgressBar();
    b->setRange(0, qMax(1, max));
    b->setValue(value);
    b->setTextVisible(false);
    b->setFixedHeight(10);
    b->setStyleSheet(QString("QProgressBar { background: %2; border: none; border-radius: 5px; }"
                             "QProgressBar::chunk { background: %1; border-radius: 5px; }").arg(color, Theme::color("divider").name()));
    return b;
}

QHBoxLayout *periodRow(QWidget *owner, QDateEdit *from, QDateEdit *to, const std::function<void()> &refresh) {
    auto *top = new QHBoxLayout();
    top->addWidget(Theme::filterMark());
    for (const auto &[label, days] : {std::pair{QObject::tr("common_today"), 0}, std::pair{QObject::tr("stats_7_days"), 7}, std::pair{QObject::tr("stats_30_days"), 30}}) {
        auto *b = new QPushButton(label);
        b->setObjectName("chip");
        b->setCursor(Qt::PointingHandCursor);
        QObject::connect(b, &QPushButton::clicked, owner, [from, to, days] {
            from->setDate(QDate::currentDate().addDays(-days));
            to->setDate(QDate::currentDate());
        });
        top->addWidget(b);
    }
    top->addSpacing(12);
    for (QDateEdit *d : {from, to}) {
        d->setCalendarPopup(true);
        d->setDisplayFormat("dd/MM/yyyy");
        d->setMinimumWidth(130);
        d->setCursor(Qt::PointingHandCursor);
        QObject::connect(d, &QDateEdit::dateChanged, owner, refresh);
    }
    top->addWidget(new QLabel(QObject::tr("stats_from")));
    top->addWidget(from);
    top->addWidget(new QLabel(QObject::tr("common_to")));
    top->addWidget(to);
    return top;
}

static void saveCsv(QWidget *owner, const QString &title, const QString &name, const QVector<QStringList> &rows) {
    const QString path = QFileDialog::getSaveFileName(owner, title, name + ".csv", QObject::tr("products_csv_csv"));
    if (path.isEmpty()) return;
    QSaveFile f(path);
    // El BOM hace que Excel lea los acentos como UTF-8.
    if (!f.open(QIODevice::WriteOnly) || f.write("\xEF\xBB\xBF" + ProductCsv::toCsv(rows).toUtf8()) < 0 || !f.commit())
        return void(QMessageBox::critical(owner, title, QObject::tr("products_could_not_save_file")));
    QMessageBox::information(owner, title, QObject::tr("report_saved").arg(rows.size() - 1));
}

static void exportReport(QWidget *owner, ReportRepository::Report report, const QDate &from, const QDate &to) {
    const QString title = ReportRepository::title(report);
    if (!Authorization::request(owner, ReportRepository::permission(report), title)) return;
    QString error;
    const QVector<QStringList> rows = ReportRepository::rows(report, from, to, &error);
    if (rows.isEmpty()) return void(QMessageBox::critical(owner, title, error));
    if (rows.size() == 1) return void(QMessageBox::information(owner, title, QObject::tr("report_empty")));
    QString name = title.toLower().replace(' ', '-');
    name += report == ReportRepository::Inventory ? "_" + QDate::currentDate().toString(Qt::ISODate)
                                                  : "_" + from.toString(Qt::ISODate) + "_" + to.toString(Qt::ISODate);
    saveCsv(owner, title, name, rows);
}

// Botón para llevarse a Excel lo de esas fechas.
static QPushButton *exportButton(QWidget *owner, QDateEdit *from, QDateEdit *to) {
    auto *button = new QPushButton(QObject::tr("report_export"));
    button->setCursor(Qt::PointingHandCursor);
    auto *menu = new QMenu(button);
    for (const auto report : {ReportRepository::Daily, ReportRepository::Products, ReportRepository::Customers, ReportRepository::Sales,
                              ReportRepository::Returns, ReportRepository::Cuts, ReportRepository::Inventory})
        if (SessionManager::instance().currentUser().has(ReportRepository::permission(report)))
            menu->addAction(ReportRepository::title(report), owner, [owner, from, to, report] { exportReport(owner, report, from->date(), to->date()); });
    button->setMenu(menu);
    return button;
}

// Tarjeta de un número grande con su explicación debajo.
static QFrame *kpiCard(const QString &label, const QString &value, const QString &note) {
    auto *frame = new QFrame();
    frame->setObjectName("card");
    auto *v = new QVBoxLayout(frame);
    v->setContentsMargins(16, 12, 16, 12);
    auto *l = new QLabel(label);
    l->setObjectName("hint");
    auto *n = new QLabel(value);
    n->setObjectName("kpi");
    n->setWordWrap(true);
    auto *s = new QLabel(note);
    s->setObjectName("hint");
    v->addWidget(l);
    v->addWidget(n);
    v->addWidget(s);
    return frame;
}

// Ganancias, igual en tienda y restaurante: resumen y productos que más dejan.
static void addProfits(QVBoxLayout *layout, QGridLayout *&money, QGridLayout *&products, QGridLayout *&losses) {
    money = new QGridLayout();
    money->setSpacing(16);
    layout->addLayout(money);
    for (QGridLayout **g : {&products, &losses}) {
        *g = new QGridLayout();
        (*g)->setHorizontalSpacing(12);
        (*g)->setVerticalSpacing(10);
        (*g)->setColumnStretch(1, 1);
    }
    layout->addWidget(card(QObject::tr("stats_most_profitable_products_top").arg(TopDishes), products, QObject::tr("stats_profit_hint")));
    layout->addWidget(card(QObject::tr("stats_losing_products_top").arg(TopDishes), losses, QObject::tr("stats_losing_hint")));
}

static void fillProfits(QGridLayout *money, QGridLayout *products, QGridLayout *losses, const QDate &from, const QDate &to) {
    const auto pesos = [](double v) { return (v < 0 ? "-$" : "$") + QString::number(qAbs(v), 'f', 2); };
    const QVector<ProductProfit> all = SaleRepository::profits(from, to); // el que más dejó, primero
    double sold = 0, cost = 0, uncosted = 0;
    const auto addRow = [&](QGridLayout *grid, const ProductProfit &p, double top, const QString &color) {
        const int row = grid->count() / 3; // tres celdas por renglón
        auto *amount = new QLabel(QString("<b>%1</b>  <span style='color:%3'>%2%</span>")
                                      .arg(pesos(p.profit())).arg(p.sold > 0 ? qRound(100 * p.profit() / p.sold) : 0).arg(Theme::color("muted").name()));
        amount->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        grid->addWidget(new QLabel(QString("%1. %2").arg(row + 1).arg(p.title)), row, 0);
        grid->addWidget(bar(qRound(1000 * p.profit() / top), 1000, color), row, 1);
        grid->addWidget(amount, row, 2);
    };
    for (int i = 0; i < all.size(); ++i) {
        sold += all[i].sold;
        cost += all[i].cost;
        uncosted += all[i].uncosted;
        const ProductProfit &worst = all[all.size() - 1 - i];
        if (i < TopDishes && all[i].profit() >= 0.005) addRow(products, all[i], all.first().profit(), Theme::color("accent").name());
        if (i < TopDishes && worst.profit() <= -0.005) addRow(losses, worst, all.last().profit(), Theme::color("danger").name());
    }
    losses->parentWidget()->setVisible(losses->count() > 0); // sin pérdidas, la tarjeta no estorba
    if (products->count() == 0) products->addWidget(new QLabel(QObject::tr("stats_no_profits_dates")), 0, 0);

    const bool known = qAbs(sold) >= 0.005 || qAbs(cost) >= 0.005; // sin ningún costo capturado no hay ganancia que mostrar
    const std::tuple<QString, QString, QString> kpis[] = {
        {QObject::tr("stats_sold"), pesos(sold + uncosted), QObject::tr("stats_sold_note")},
        {QObject::tr("products_cost"), known ? pesos(cost) : "—", QObject::tr("stats_cost_note")},
        {QObject::tr("stats_profit"), known ? pesos(sold - cost) : "—",
         qAbs(uncosted) >= 0.005 ? QObject::tr("stats_profit_uncosted").arg(pesos(uncosted)) : QObject::tr("stats_profit_note")},
        {QObject::tr("stats_margin"), sold > 0 ? QString("%1%").arg(100 * (sold - cost) / sold, 0, 'f', 1) : "—", QObject::tr("stats_margin_note")}};
    int col = 0;
    for (const auto &[label, value, note] : kpis) money->addWidget(kpiCard(label, value, note), 0, col++);
}

// Qué resurtir, igual en tienda y restaurante. refresh: vuelve a calcularlo con las fechas de ese momento.
static QFrame *restockCard(QWidget *owner, QDateEdit *from, QDateEdit *to, std::function<void()> *refresh) {
    auto *days = new QSpinBox();
    days->setRange(1, 90);
    days->setValue(restockDays());
    days->setCursor(Qt::PointingHandCursor);
    days->setAccessibleName(QObject::tr("restock_cover_days"));
    auto *total = new QLabel();
    auto *save = new QPushButton(QObject::tr("report_export"));
    save->setCursor(Qt::PointingHandCursor);
    auto *top = new QHBoxLayout();
    top->addWidget(new QLabel(QObject::tr("restock_cover_days")));
    top->addWidget(days);
    top->addSpacing(12);
    top->addWidget(total, 1);
    top->addWidget(save);
    auto *table = new QTableWidget(0, 6);
    table->setHorizontalHeaderLabels({QObject::tr("common_product"), QObject::tr("restock_order"), QObject::tr("common_stock"), QObject::tr("restock_per_day"),
                                      QObject::tr("restock_days_left"), QObject::tr("restock_cost")});
    table->setAccessibleName(QObject::tr("restock_title"));
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    auto *body = new QVBoxLayout();
    body->addLayout(top);
    body->addWidget(table);

    *refresh = [=] {
        const QVector<RestockItem> items = ReportRepository::restock(from->date(), to->date(), days->value());
        double cost = 0;
        bool unknown = false;
        QHash<int, std::pair<int, double>> groups; // proveedor -> cuántos productos y cuánto cuestan
        for (const RestockItem &r : items) {
            auto &[count, sum] = groups[r.supplierId];
            ++count;
            sum += r.cost * r.suggested;
        }
        table->clearSpans();
        table->setRowCount(0); // con los botones de antes
        table->setRowCount(items.size() + groups.size());
        const QString store = StoreConfigRepository::load().storeName;
        int i = -1, last = -2; // renglón, y proveedor del anterior
        for (const RestockItem &r : items) {
            if (r.supplierId != last) {
                last = r.supplierId;
                const auto [count, sum] = groups[last];
                QStringList title{r.supplierId < 0 ? QObject::tr("suppliers_none") : r.supplier};
                if (!r.supplierPhone.isEmpty()) title << r.supplierPhone;
                title << QObject::tr("restock_group").arg(count).arg(sum, 0, 'f', 2);
                auto *head = new QTableWidgetItem(title.join(" · "));
                head->setFlags(Qt::ItemIsEnabled);
                head->setToolTip(r.supplierNotes);
                head->setBackground(Theme::color("selection"));
                QFont bold = table->font();
                bold.setBold(true);
                head->setFont(bold);
                table->setItem(++i, 0, head);
                const int button = table->columnCount() - 1;
                table->setSpan(i, 0, 1, button);
                auto *copy = new QPushButton(QObject::tr("restock_copy_order"));
                copy->setObjectName("small");
                copy->setCursor(Qt::PointingHandCursor);
                copy->setAccessibleName(copy->text() + ": " + title.first());
                QObject::connect(copy, &QPushButton::clicked, copy, [copy, text = ReportRepository::orderText(items, last, store)] { copyOrder(copy, text); });
                table->setCellWidget(i, button, copy);
            }
            ++i;
            const double scale = r.byWeight ? 1000 : 1;
            cost += r.cost * r.suggested;
            unknown = unknown || r.cost <= 0;
            const QStringList cells{r.title, Product::quantityText(r.suggested, r.byWeight), Product::quantityText(r.stock, r.byWeight),
                                    QString::number(r.perDay / scale, 'f', 2) + unitSuffix(r.byWeight),
                                    r.daysLeft() < 0 ? QObject::tr("restock_not_sold") : QObject::tr("restock_days").arg(int(r.daysLeft())),
                                    r.cost > 0 ? "$" + QString::number(r.cost * r.suggested, 'f', 2) : "—"};
            for (int c = 0; c < cells.size(); ++c) {
                auto *item = new QTableWidgetItem(cells[c]);
                if (c > 0) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                if (c == 2 && r.stock <= 0) item->setForeground(Theme::color("danger"));
                table->setItem(i, c, item);
            }
        }
        total->setText(items.isEmpty() ? QObject::tr("restock_nothing")
                                       : (unknown ? QObject::tr("restock_total_partial") : QObject::tr("restock_total")).arg(items.size()).arg(cost, 0, 'f', 2));
        table->setVisible(!items.isEmpty());
        save->setEnabled(!items.isEmpty());
        // Hasta doce renglones a la vista; con más, la tabla se desplaza.
        table->setFixedHeight(table->horizontalHeader()->sizeHint().height() + qMin(12, table->rowCount()) * table->verticalHeader()->defaultSectionSize() + 4);
    };
    QObject::connect(days, &QSpinBox::valueChanged, owner, [again = *refresh](int value) {
        QSettings().setValue("stats/restockDays", value);
        again();
    });
    QObject::connect(save, &QPushButton::clicked, owner, [=] {
        const QString title = QObject::tr("restock_title");
        if (!Authorization::request(owner, Perm::Estadisticas, title)) return;
        saveCsv(owner, title, title.toLower().replace(' ', '-') + "_" + QDate::currentDate().toString(Qt::ISODate),
                ReportRepository::restockRows(ReportRepository::restock(from->date(), to->date(), days->value())));
    });
    return card(QObject::tr("restock_title"), body, QObject::tr("restock_hint"));
}

static QString stars(int n) { return QString(n, QChar(0x2605)) + QString(5 - n, QChar(0x2606)); } // ★★★★☆

StatsWidget::StatsWidget(QWidget *parent) : QWidget(parent) {
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 16, 24, 8);
    auto *top = new QHBoxLayout();
    auto *title = new QLabel(QObject::tr("common_statistics"));
    title->setObjectName("pageTitle");
    top->addWidget(title);
    top->addStretch();
    m_from = new QDateEdit(QDate::currentDate().addDays(-30));
    m_to = new QDateEdit(QDate::currentDate());
    top->addLayout(periodRow(this, m_from, m_to, [this] { refresh(); })); // atajos: lo que más se consulta, a un clic
    top->addWidget(exportButton(this, m_from, m_to));
    outer->addLayout(top);

    auto *scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *content = new QWidget();
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 8, 8, 8);
    layout->setSpacing(16);
    scroll->setWidget(content);
    outer->addWidget(scroll, 1);

    addProfits(layout, m_money, m_profits, m_losses);
    layout->addWidget(restockCard(this, m_from, m_to, &m_restock));
    m_summary = new QGridLayout();
    m_summary->setSpacing(16);
    layout->addLayout(m_summary);

    m_heat = new QGridLayout();
    m_heat->setSpacing(8);
    m_heat->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    layout->addWidget(card(QObject::tr("stats_most_used_tables"), m_heat, QObject::tr("stats_darker_occupied_more_times_same")));

    auto *row = new QHBoxLayout();
    row->setSpacing(16);
    m_dishes = new QGridLayout();
    m_dishes->setHorizontalSpacing(12);
    m_dishes->setVerticalSpacing(10);
    m_dishes->setColumnStretch(1, 1);
    row->addWidget(card(QObject::tr("stats_most_ordered_dishes_top").arg(TopDishes), m_dishes), 1);
    m_waiters = new QVBoxLayout();
    m_waiters->setSpacing(12);
    row->addWidget(card(QObject::tr("stats_waiter_ranking"), m_waiters,
                        QObject::tr("stats_score_0_100_half_stars")), 1);
    layout->addLayout(row);

    m_comments = new QVBoxLayout();
    m_comments->setSpacing(8);
    layout->addWidget(card(QObject::tr("stats_customer_comments"), m_comments));
    layout->addStretch();
}

void StatsWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    refresh();
}

void StatsWidget::refresh() {
    const QDate from = m_from->date(), to = m_to->date();
    for (QLayout *l : std::initializer_list<QLayout *>{m_money, m_profits, m_losses, m_summary, m_heat, m_dishes, m_waiters, m_comments}) clear(l);

    fillProfits(m_money, m_profits, m_losses, from, to);
    m_restock();
    const QVector<TableUsage> usage = RestaurantRepository::tableUsage(from, to);
    const QVector<DishStat> dishes = RestaurantRepository::topDishes(from, to, TopDishes);
    const QVector<WaiterStat> waiters = RestaurantRepository::waiterStats(from, to);
    const QVector<WaiterRating> comments = RestaurantRepository::ratings(from, to);

    // ---- Resumen: cuatro números grandes ----
    int visits = 0, guests = 0, max = 0, starSum = 0;
    for (const TableUsage &u : usage) {
        visits += u.visits;
        guests += u.guests;
        max = qMax(max, u.visits);
    }
    for (const WaiterRating &r : comments) starSum += r.stars;
    const QString avg = comments.isEmpty() ? "—" : QString::number(double(starSum) / comments.size(), 'f', 1) + " ★";
    const std::tuple<QString, QString, QString> kpis[] = {
        {QObject::tr("stats_tables_served"), QString::number(visits), QObject::tr("stats_times_table_occupied")},
        {QObject::tr("common_customers"), QString::number(guests), QObject::tr("stats_guests_recorded_opening_table")},
        {QObject::tr("stats_average_rating"), avg, QObject::tr("stats_ratings").arg(comments.size())},
        {QObject::tr("stats_most_ordered_dish"), dishes.isEmpty() ? "—" : dishes.first().title,
         dishes.isEmpty() ? QString() : QObject::tr("stats_orders").arg(dishes.first().quantity, 0, 'g', 6)}};
    int col = 0;
    for (const auto &[label, value, note] : kpis) m_summary->addWidget(kpiCard(label, value, note), 0, col++);

    // ---- Mapa de calor ----
    for (int i = 0; i < usage.size(); ++i) {
        const TableUsage &u = usage[i];
        const double heat = max ? double(u.visits) / max : 0; // 0 = nada, 1 = la más usada
        const QColor color = QColor::fromRgbF(1.0 - 0.1 * heat, 0.95 - 0.6 * heat, 0.88 - 0.88 * heat); // crema -> naranja oscuro
        // El número va escrito: se entiende sin distinguir colores.
        auto *cell = new QLabel(QObject::tr("stats_customers").arg(u.name).arg(u.visits).arg(u.visits == 1 ? QObject::tr("stats_time") : QObject::tr("stats_times")).arg(u.guests));
        cell->setAlignment(Qt::AlignCenter);
        cell->setFixedSize(TablesWidget::CellWidth, 64);
        cell->setStyleSheet(QString("background: %1; color: %2; border-radius: 10px; font-weight: bold;")
                                .arg(color.name(), heat > 0.55 ? "white" : "#1f2a24"));
        m_heat->addWidget(cell, i / TablesWidget::Columns, i % TablesWidget::Columns);
    }
    if (usage.isEmpty()) m_heat->addWidget(new QLabel(QObject::tr("stats_no_tables")), 0, 0);

    // ---- Platillos: nombre, barra y cantidad ----
    const double top = dishes.isEmpty() ? 1 : dishes.first().quantity;
    for (int i = 0; i < dishes.size(); ++i) {
        const DishStat &d = dishes[i];
        auto *name = new QLabel(QString("%1. %2").arg(i + 1).arg(d.title));
        auto *count = new QLabel(QString("<b>%1</b>  <span style='color:%3'>$%2</span>").arg(d.quantity, 0, 'g', 6).arg(d.amount, 0, 'f', 0).arg(Theme::color("muted").name()));
        count->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_dishes->addWidget(name, i, 0);
        m_dishes->addWidget(bar(qRound(d.quantity), qRound(top), Theme::color("accent").name()), i, 1);
        m_dishes->addWidget(count, i, 2);
    }
    if (dishes.isEmpty()) m_dishes->addWidget(new QLabel(QObject::tr("stats_no_orders_dates")), 0, 0);

    // ---- Meseros: posición, nombre, puntaje con barra y el detalle debajo ----
    for (int i = 0; i < waiters.size(); ++i) {
        const WaiterStat &w = waiters[i];
        auto *head = new QHBoxLayout();
        auto *name = new QLabel(QString("<b>%1.</b> %2").arg(i + 1).arg(w.name));
        auto *score = new QLabel(QObject::tr("stats_b_b_pts").arg(w.score, 0, 'f', 0));
        head->addWidget(name, 1);
        head->addWidget(score);
        auto *detail = new QLabel(QObject::tr("stats_tables_customers")
                                      .arg(w.tables).arg(w.guests)
                                      .arg(w.ratings ? QObject::tr("stats_ratings_value").arg(w.avgStars, 0, 'f', 1).arg(w.ratings)
                                                     : QObject::tr("stats_no_ratings")));
        detail->setObjectName("hint");
        m_waiters->addLayout(head);
        m_waiters->addWidget(bar(qRound(w.score), 100, Theme::color(i == 0 ? "accent" : "selection").name()));
        m_waiters->addWidget(detail);
    }
    if (waiters.isEmpty()) m_waiters->addWidget(new QLabel(QObject::tr("stats_no_waiters")));

    // ---- Comentarios: estrellas, texto y quién/cuándo ----
    int shown = 0;
    for (const WaiterRating &r : comments) {
        if (r.comment.isEmpty()) continue; // solo estrellas: ya cuentan en el promedio y el ranking
        if (shown++ == MaxComments) break;
        const QDateTime when = QDateTime::fromString(r.date, Qt::ISODate);
        auto *line = new QLabel(QObject::tr("stats_span_style_color_font_size")
                                    .arg(r.stars >= 4 ? "#f9a825" : r.stars == 3 ? "#8a968f" : "#e53935", stars(r.stars),
                                         r.comment.toHtmlEscaped(), r.waiter.toHtmlEscaped(),
                                         when.isValid() ? when.toString("dd/MM/yyyy HH:mm") : r.date.toHtmlEscaped(), Theme::color("muted").name()));
        line->setTextFormat(Qt::RichText);
        line->setWordWrap(true);
        line->setObjectName("commentRow");
        m_comments->addWidget(line);
    }
    if (shown == 0) m_comments->addWidget(new QLabel(QObject::tr("stats_no_comments_dates")));
}

// ======================= Devoluciones =======================

ReturnStatsWidget::ReturnStatsWidget(QWidget *parent) : QWidget(parent) {
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 16, 24, 8);
    auto *top = new QHBoxLayout();
    auto *title = new QLabel(QObject::tr("common_statistics"));
    title->setObjectName("pageTitle");
    top->addWidget(title);
    top->addStretch();
    m_from = new QDateEdit(QDate::currentDate().addDays(-30));
    m_to = new QDateEdit(QDate::currentDate());
    top->addLayout(periodRow(this, m_from, m_to, [this] { refresh(); }));
    top->addWidget(exportButton(this, m_from, m_to));
    outer->addLayout(top);

    auto *scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *content = new QWidget();
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 8, 8, 8);
    layout->setSpacing(16);
    scroll->setWidget(content);
    outer->addWidget(scroll, 1);

    addProfits(layout, m_money, m_profits, m_losses);
    layout->addWidget(restockCard(this, m_from, m_to, &m_restock));
    m_summary = new QGridLayout();
    m_summary->setSpacing(16);
    layout->addLayout(m_summary);
    auto grid = [] {
        auto *g = new QGridLayout();
        g->setHorizontalSpacing(12);
        g->setVerticalSpacing(10);
        g->setColumnStretch(1, 1);
        return g;
    };
    m_products = grid();
    m_reasons = grid();
    m_sellers = grid();
    layout->addWidget(card(QObject::tr("stats_most_returned_products_top").arg(TopDishes), m_products,
                           QObject::tr("stats_many_returns_one_product_may")));
    auto *row = new QHBoxLayout();
    row->setSpacing(16);
    row->addWidget(card(QObject::tr("stats_reasons"), m_reasons), 1);
    row->addWidget(card(QObject::tr("stats_cashier"), m_sellers, QObject::tr("stats_registered_return")), 1);
    layout->addLayout(row);
    layout->addStretch();
}

void ReturnStatsWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    refresh();
}

// Nombre, barra (proporcional al mayor) y "veces · $monto"; ordenado por veces.
struct Tally { int count = 0; double amount = 0; };
static void fillBars(QGridLayout *grid, const QMap<QString, Tally> &data, int limit, const QString &color, const QString &empty) {
    QVector<QPair<QString, Tally>> rows;
    for (auto it = data.cbegin(); it != data.cend(); ++it) rows.append({it.key(), it.value()});
    std::sort(rows.begin(), rows.end(), [](const auto &a, const auto &b) { return a.second.count > b.second.count; });
    const int top = rows.isEmpty() ? 1 : rows.first().second.count;
    for (int i = 0; i < qMin(limit, int(rows.size())); ++i) {
        const auto &[name, t] = rows[i];
        auto *count = new QLabel(QString("<b>%1</b>  <span style='color:%3'>$%2</span>").arg(t.count).arg(t.amount, 0, 'f', 2).arg(Theme::color("muted").name()));
        count->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        grid->addWidget(new QLabel(QString("%1. %2").arg(i + 1).arg(name)), i, 0);
        grid->addWidget(bar(t.count, top, color), i, 1);
        grid->addWidget(count, i, 2);
    }
    if (rows.isEmpty()) grid->addWidget(new QLabel(empty), 0, 0);
}

// "Falla: Dañado — se rompió" -> "Dañado". Lo escrito a mano (sin píldora) cuenta como "Otro".
static QString reasonOf(QString reason) {
    for (const char *prefix : {StoredText::Defect, StoredText::Policy})
        if (reason.startsWith(prefix)) reason.remove(0, QString(prefix).size()); // letras, no bytes: "í" ocupa dos
    const QString chip = reason.section(QString::fromUtf8(" — "), 0, 0).trimmed();
    const QString shown = StoredText::showReason(chip); // las de antes pudieron guardarse ya traducidas
    for (const QString &known : {QObject::tr("returns_expired"), QObject::tr("returns_damaged"), QObject::tr("returns_charge_error")})
        if (shown == known) return known;
    return QObject::tr("common_other");
}

void ReturnStatsWidget::refresh() {
    for (QLayout *l : std::initializer_list<QLayout *>{m_money, m_profits, m_losses, m_summary, m_products, m_reasons, m_sellers}) clear(l);
    const QDate from = m_from->date(), to = m_to->date();
    fillProfits(m_money, m_profits, m_losses, from, to);
    m_restock();
    QMap<QString, Tally> products, reasons, sellers;
    QSet<int> tickets;
    int count = 0, defects = 0;
    double amount = 0, shrink = 0;
    for (const ReturnRecord &r : SaleRepository::allReturns()) {
        if (r.timestamp.date() < from || r.timestamp.date() > to) continue;
        ++count;
        amount += r.refund;
        if (!r.restock) shrink += r.refund;
        if (r.reason.startsWith(StoredText::Defect)) ++defects;
        tickets.insert(r.saleId);
        for (auto *map : {&products, &reasons, &sellers}) {
            Tally &t = (*map)[map == &products ? r.productTitle : map == &reasons ? reasonOf(r.reason) : r.sellerName];
            ++t.count;
            t.amount += r.refund;
        }
    }
    const std::tuple<QString, QString, QString> kpis[] = {
        {QObject::tr("common_returns"), QString::number(count), QObject::tr("stats_tickets").arg(tickets.size())},
        {QObject::tr("stats_amount_refunded"), QString("$%1").arg(amount, 0, 'f', 2), QObject::tr("stats_refunded_customers")},
        {QObject::tr("stats_shrinkage_loss"), QString("$%1").arg(shrink, 0, 'f', 2), QObject::tr("stats_not_go_back_stock")},
        {QObject::tr("stats_defective"), count ? QString("%1%").arg(qRound(100.0 * defects / count)) : "—",
         QObject::tr("stats_defective_policy").arg(defects).arg(count - defects)}};
    int col = 0;
    for (const auto &[label, value, note] : kpis) m_summary->addWidget(kpiCard(label, value, note), 0, col++);

    const QString none = QObject::tr("stats_no_returns_dates");
    fillBars(m_products, products, TopDishes, Theme::color("accent").name(), none);
    fillBars(m_reasons, reasons, 4, Theme::color("danger").name(), none);
    fillBars(m_sellers, sellers, 10, Theme::color("selection").name(), none);
}
