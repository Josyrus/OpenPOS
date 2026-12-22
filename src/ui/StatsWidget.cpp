#include "include/Theme.h"
#include "include/StatsWidget.h"
#include "include/TablesWidget.h"
#include "../database/include/RestaurantRepository.h"
#include "../database/include/SaleRepository.h"
#include <QMap>
#include <QSet>
#include <functional>
#include <QDateEdit>
#include <QDateTime>
#include <QFrame>
#include <QGridLayout>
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

// Fila "Hoy · 7 días · 30 días · Del __ al __" de las dos pantallas de estadísticas.
static QHBoxLayout *periodRow(QWidget *owner, QDateEdit *from, QDateEdit *to, const std::function<void()> &refresh) {
    auto *top = new QHBoxLayout();
    for (const auto &[label, days] : {std::pair{QObject::tr("Hoy"), 0}, std::pair{QObject::tr("7 días"), 7}, std::pair{QObject::tr("30 días"), 30}}) {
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
    top->addWidget(new QLabel(QObject::tr("Del")));
    top->addWidget(from);
    top->addWidget(new QLabel("al"));
    top->addWidget(to);
    return top;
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

static QString stars(int n) { return QString(n, QChar(0x2605)) + QString(5 - n, QChar(0x2606)); } // ★★★★☆

StatsWidget::StatsWidget(QWidget *parent) : QWidget(parent) {
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 16, 24, 8);
    auto *top = new QHBoxLayout();
    auto *title = new QLabel(QObject::tr("Estadísticas"));
    title->setObjectName("pageTitle");
    top->addWidget(title);
    top->addStretch();
    m_from = new QDateEdit(QDate::currentDate().addDays(-30));
    m_to = new QDateEdit(QDate::currentDate());
    top->addLayout(periodRow(this, m_from, m_to, [this] { refresh(); })); // atajos: lo que más se consulta, a un clic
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

    m_summary = new QGridLayout();
    m_summary->setSpacing(16);
    layout->addLayout(m_summary);

    m_heat = new QGridLayout();
    m_heat->setSpacing(8);
    m_heat->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    layout->addWidget(card(QObject::tr("Mesas más usadas"), m_heat, QObject::tr("Más oscuro = se ocupó más veces. Mismo acomodo que la pantalla Mesas.")));

    auto *row = new QHBoxLayout();
    row->setSpacing(16);
    m_dishes = new QGridLayout();
    m_dishes->setHorizontalSpacing(12);
    m_dishes->setVerticalSpacing(10);
    m_dishes->setColumnStretch(1, 1);
    row->addWidget(card(QObject::tr("Platillos más pedidos (top %1)").arg(TopDishes), m_dishes), 1);
    m_waiters = new QVBoxLayout();
    m_waiters->setSpacing(12);
    row->addWidget(card(QObject::tr("Ranking de meseros"), m_waiters,
                        QObject::tr("Puntaje de 0 a 100: la mitad son sus estrellas y la otra mitad las mesas y clientes que atendió, "
                        "comparado con quien más atendió. Con pocas calificaciones, las estrellas cuentan como 3 hasta que "
                        "lleguen más: una sola de 5 no le gana a muchas de 4.8.")), 1);
    layout->addLayout(row);

    m_comments = new QVBoxLayout();
    m_comments->setSpacing(8);
    layout->addWidget(card(QObject::tr("Comentarios de los clientes"), m_comments));
    layout->addStretch();
}

void StatsWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    refresh();
}

void StatsWidget::refresh() {
    const QDate from = m_from->date(), to = m_to->date();
    for (QLayout *l : std::initializer_list<QLayout *>{m_summary, m_heat, m_dishes, m_waiters, m_comments}) clear(l);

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
        {QObject::tr("Mesas atendidas"), QString::number(visits), QObject::tr("veces que se ocupó una mesa")},
        {QObject::tr("Clientes"), QString::number(guests), QObject::tr("comensales registrados al abrir la mesa")},
        {QObject::tr("Calificación promedio"), avg, QObject::tr("%1 calificaciones").arg(comments.size())},
        {QObject::tr("Platillo más pedido"), dishes.isEmpty() ? "—" : dishes.first().title,
         dishes.isEmpty() ? QString() : QObject::tr("%1 pedidos").arg(dishes.first().quantity, 0, 'g', 6)}};
    int col = 0;
    for (const auto &[label, value, note] : kpis) m_summary->addWidget(kpiCard(label, value, note), 0, col++);

    // ---- Mapa de calor ----
    for (int i = 0; i < usage.size(); ++i) {
        const TableUsage &u = usage[i];
        const double heat = max ? double(u.visits) / max : 0; // 0 = nada, 1 = la más usada
        const QColor color = QColor::fromRgbF(1.0 - 0.1 * heat, 0.95 - 0.6 * heat, 0.88 - 0.88 * heat); // crema -> naranja oscuro
        // El número va escrito: se entiende sin distinguir colores.
        auto *cell = new QLabel(QObject::tr("%1\n%2 %3 · %4 clientes").arg(u.name).arg(u.visits).arg(u.visits == 1 ? QObject::tr("vez") : QObject::tr("veces")).arg(u.guests));
        cell->setAlignment(Qt::AlignCenter);
        cell->setFixedSize(TablesWidget::CellWidth, 64);
        cell->setStyleSheet(QString("background: %1; color: %2; border-radius: 10px; font-weight: bold;")
                                .arg(color.name(), heat > 0.55 ? "white" : "#1f2a24"));
        m_heat->addWidget(cell, i / TablesWidget::Columns, i % TablesWidget::Columns);
    }
    if (usage.isEmpty()) m_heat->addWidget(new QLabel(QObject::tr("No hay mesas.")), 0, 0);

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
    if (dishes.isEmpty()) m_dishes->addWidget(new QLabel(QObject::tr("Sin pedidos en estas fechas.")), 0, 0);

    // ---- Meseros: posición, nombre, puntaje con barra y el detalle debajo ----
    for (int i = 0; i < waiters.size(); ++i) {
        const WaiterStat &w = waiters[i];
        auto *head = new QHBoxLayout();
        auto *name = new QLabel(QString("<b>%1.</b> %2").arg(i + 1).arg(w.name));
        auto *score = new QLabel(QObject::tr("<b>%1</b> pts").arg(w.score, 0, 'f', 0));
        head->addWidget(name, 1);
        head->addWidget(score);
        auto *detail = new QLabel(QObject::tr("%1 mesas · %2 clientes · %3")
                                      .arg(w.tables).arg(w.guests)
                                      .arg(w.ratings ? QObject::tr("%1 ★ (%2 calificaciones)").arg(w.avgStars, 0, 'f', 1).arg(w.ratings)
                                                     : QObject::tr("sin calificaciones")));
        detail->setObjectName("hint");
        m_waiters->addLayout(head);
        m_waiters->addWidget(bar(qRound(w.score), 100, Theme::color(i == 0 ? "accent" : "selection").name()));
        m_waiters->addWidget(detail);
    }
    if (waiters.isEmpty()) m_waiters->addWidget(new QLabel(QObject::tr("No hay meseros.")));

    // ---- Comentarios: estrellas, texto y quién/cuándo ----
    int shown = 0;
    for (const WaiterRating &r : comments) {
        if (r.comment.isEmpty()) continue; // solo estrellas: ya cuentan en el promedio y el ranking
        if (shown++ == MaxComments) break;
        const QDateTime when = QDateTime::fromString(r.date, Qt::ISODate);
        auto *line = new QLabel(QObject::tr("<span style='color:%1; font-size:13pt'>%2</span>&nbsp;&nbsp;%3<br>"
                                        "<span style='color:%6'>%4 · %5</span>")
                                    .arg(r.stars >= 4 ? "#f9a825" : r.stars == 3 ? "#8a968f" : "#e53935", stars(r.stars),
                                         r.comment.toHtmlEscaped(), r.waiter.toHtmlEscaped(),
                                         when.isValid() ? when.toString("dd/MM/yyyy HH:mm") : r.date.toHtmlEscaped(), Theme::color("muted").name()));
        line->setTextFormat(Qt::RichText);
        line->setWordWrap(true);
        line->setObjectName("commentRow");
        m_comments->addWidget(line);
    }
    if (shown == 0) m_comments->addWidget(new QLabel(QObject::tr("Sin comentarios en estas fechas.")));
}

// ======================= Devoluciones =======================

ReturnStatsWidget::ReturnStatsWidget(QWidget *parent) : QWidget(parent) {
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(24, 16, 24, 8);
    auto *top = new QHBoxLayout();
    auto *title = new QLabel(QObject::tr("Estadísticas de devoluciones"));
    title->setObjectName("pageTitle");
    top->addWidget(title);
    top->addStretch();
    m_from = new QDateEdit(QDate::currentDate().addDays(-30));
    m_to = new QDateEdit(QDate::currentDate());
    top->addLayout(periodRow(this, m_from, m_to, [this] { refresh(); }));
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
    layout->addWidget(card(QObject::tr("Productos más devueltos (top %1)").arg(TopDishes), m_products,
                           QObject::tr("Muchas devoluciones de un producto pueden ser un proveedor o un lote malo.")));
    auto *row = new QHBoxLayout();
    row->setSpacing(16);
    row->addWidget(card(QObject::tr("Motivos"), m_reasons), 1);
    row->addWidget(card(QObject::tr("Por cajero"), m_sellers, QObject::tr("Quién registró la devolución.")), 1);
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
    for (const char *prefix : {"Falla: ", "Política de la tienda: "})
        if (reason.startsWith(prefix)) reason.remove(0, int(qstrlen(prefix)));
    const QString chip = reason.section(QString::fromUtf8(" — "), 0, 0).trimmed();
    for (const QString &known : {QObject::tr("Caducado"), QObject::tr("Dañado"), QObject::tr("Error de cobro")})
        if (chip == known) return chip;
    return QObject::tr("Otro");
}

void ReturnStatsWidget::refresh() {
    for (QLayout *l : std::initializer_list<QLayout *>{m_summary, m_products, m_reasons, m_sellers}) clear(l);
    const QDate from = m_from->date(), to = m_to->date();
    QMap<QString, Tally> products, reasons, sellers;
    QSet<int> tickets;
    int count = 0, defects = 0;
    double amount = 0, shrink = 0;
    for (const ReturnRecord &r : SaleRepository::allReturns()) {
        if (r.timestamp.date() < from || r.timestamp.date() > to) continue;
        ++count;
        amount += r.refund;
        if (!r.restock) shrink += r.refund;
        if (r.reason.startsWith("Falla: ")) ++defects;
        tickets.insert(r.saleId);
        for (auto *map : {&products, &reasons, &sellers}) {
            Tally &t = (*map)[map == &products ? r.productTitle : map == &reasons ? reasonOf(r.reason) : r.sellerName];
            ++t.count;
            t.amount += r.refund;
        }
    }
    const std::tuple<QString, QString, QString> kpis[] = {
        {QObject::tr("Devoluciones"), QString::number(count), QObject::tr("de %1 tickets").arg(tickets.size())},
        {QObject::tr("Monto devuelto"), QString("$%1").arg(amount, 0, 'f', 2), QObject::tr("reembolsado a clientes")},
        {QObject::tr("Pérdida por merma"), QString("$%1").arg(shrink, 0, 'f', 2), QObject::tr("no volvió al inventario")},
        {QObject::tr("Por falla"), count ? QString("%1%").arg(qRound(100.0 * defects / count)) : "—",
         QObject::tr("%1 por falla · %2 por política").arg(defects).arg(count - defects)}};
    int col = 0;
    for (const auto &[label, value, note] : kpis) m_summary->addWidget(kpiCard(label, value, note), 0, col++);

    const QString none = QObject::tr("Sin devoluciones en estas fechas.");
    fillBars(m_products, products, TopDishes, Theme::color("accent").name(), none);
    fillBars(m_reasons, reasons, 4, Theme::color("danger").name(), none);
    fillBars(m_sellers, sellers, 10, Theme::color("selection").name(), none);
}
