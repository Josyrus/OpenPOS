#include "include/Theme.h"
#include "include/AdminLogsWidget.h"
#include "include/SaleSearchDialog.h"
#include "include/StatsWidget.h"
#include "../database/include/SaleRepository.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../database/include/DatabaseManager.h"
#include <QDateEdit>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>
#include <QTableWidget>
#include <QTabWidget>
#include <QHash>
#include <QHeaderView>
#include <QPushButton>

static QTableWidget *addLog(QTabWidget *tabs, const QString &title, const QStringList &headers) {
    auto *t = new QTableWidget(0, headers.size());
    t->setHorizontalHeaderLabels(headers);
    t->setAccessibleName(title);
    t->horizontalHeader()->setStretchLastSection(true);
    t->verticalHeader()->hide();
    t->verticalHeader()->setDefaultSectionSize(36);
    t->setAlternatingRowColors(true);
    t->setWordWrap(false); // una línea con "…"; completo al pasar el cursor
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tabs->addTab(t, title);
    return t;
}

static QTableWidgetItem *cell(const QDateTime &when) { return new QTableWidgetItem(when.toString("dd/MM/yyyy HH:mm")); }
static QTableWidgetItem *cell(const QString &text) {
    auto *item = new QTableWidgetItem(text);
    item->setToolTip(text); // completo aunque la columna lo recorte
    return item;
}
static QTableWidgetItem *cell(double value, int decimals = 2) {
    auto *item = new QTableWidgetItem(QString::number(value, 'f', decimals));
    item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return item;
}

static void setRow(QTableWidget *t, int row, const QVector<QTableWidgetItem *> &cells) {
    for (int c = 0; c < cells.size(); ++c) t->setItem(row, c, cells[c]);
}

// Una vez al llenar la tabla, no por celda. Con tope: un texto largo no saca a las demás columnas de la pantalla.
static void fitColumns(QTableWidget *t) {
    t->resizeColumnsToContents();
    const int last = t->columnCount() - 1; // ocupa lo que sobre
    for (int c = 0; c <= last; ++c) t->setColumnWidth(c, qMin(t->columnWidth(c) + 12, c == last ? 200 : 420));
}

AdminLogsWidget::AdminLogsWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    m_from = new QDateEdit(m_today.addDays(-30));
    m_to = new QDateEdit(m_today);
    auto *period = periodRow(this, m_from, m_to, [this] { refresh(); });
    period->addStretch();
    layout->addLayout(period);
    m_limitNote = new QLabel(QObject::tr("Solo se muestran las %1 ventas más recientes del periodo: elige menos días para ver las demás.")
                                 .arg(SaleRepository::MaxSales));
    m_limitNote->setObjectName("hint");
    m_limitNote->setWordWrap(true);
    m_limitNote->hide();
    layout->addWidget(m_limitNote);
    auto *tabs = new QTabWidget();
    layout->addWidget(tabs, 1);

    m_salesTable = addLog(tabs, QObject::tr("Ventas"),
                          {QObject::tr("No."), QObject::tr("Fecha"), QObject::tr("Vendedor"), QObject::tr("Total"), QObject::tr("Descuento"),
                           QObject::tr("Pago"), QObject::tr("Cliente"), QObject::tr("Productos")});
    // Mismas columnas que el historial de Corte de caja: esperado = fondo + ventas en efectivo + entradas - salidas.
    m_cutsTable = addLog(tabs, QObject::tr("Cortes de caja"),
                         {QObject::tr("Fecha"), QObject::tr("Caja"), QObject::tr("Hizo el corte"), QObject::tr("Fondo"), QObject::tr("Ventas efectivo"),
                          QObject::tr("Entradas"), QObject::tr("Salidas"), QObject::tr("Esperado"), QObject::tr("Contado"),
                          QObject::tr("Diferencia"), QObject::tr("Tarjeta"), QObject::tr("Transferencia"), QObject::tr("Vales"),
                          QObject::tr("Total vendido"), QObject::tr("Vendido por usuario"), QObject::tr("Notas")});
    m_movementsTable = addLog(tabs, QObject::tr("Movimientos de caja"),
                              {QObject::tr("Fecha"), QObject::tr("Vendedor"), QObject::tr("Tipo"), QObject::tr("Monto"), QObject::tr("Motivo")});
    m_returnsTable = addLog(tabs, QObject::tr("Devoluciones"),
                            {QObject::tr("Fecha"), QObject::tr("Venta"), QObject::tr("Producto"), QObject::tr("Cantidad"),
                             QObject::tr("Reembolso"), QObject::tr("Vendedor"), QObject::tr("Motivo")});
    if (StoreConfigRepository::load().restaurant) tabs->setTabVisible(tabs->indexOf(m_returnsTable), false); // en restaurante no hay devoluciones
    m_stockTable = addLog(tabs, QObject::tr("Entradas de inventario"),
                          {QObject::tr("Fecha"), QObject::tr("Producto"), QObject::tr("Cantidad"), QObject::tr("Usuario")});
    tabs->setTabToolTip(tabs->indexOf(m_stockTable), QObject::tr("Las registradas desde el teléfono"));
    m_deletionsTable = addLog(tabs, QObject::tr("Borrados"),
                              {QObject::tr("Fecha"), QObject::tr("Qué"), QObject::tr("Detalle"), QObject::tr("Borró")});
    m_authorizationsTable = addLog(tabs, QObject::tr("Autorizaciones"),
                                   {QObject::tr("Fecha"), QObject::tr("Acción"), QObject::tr("La hizo"), QObject::tr("Autorizó")});

    auto *refreshBtn = new QPushButton(Theme::icon("refresh"), QObject::tr("Actualizar"));
    layout->addWidget(refreshBtn, 0, Qt::AlignRight);
    connect(refreshBtn, &QPushButton::clicked, this, &AdminLogsWidget::refresh);
}

void AdminLogsWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    // Si "al" era hoy y la app siguió abierta hasta otro día, avanza: si no, lo nuevo quedaría fuera.
    const QDate today = QDate::currentDate();
    if (m_to->date() == m_today && today != m_today) {
        const QSignalBlocker block(m_to); // refresh corre abajo
        m_to->setDate(today);
    }
    m_today = today;
    refresh();
}

void AdminLogsWidget::refresh() {
    const QDate from = qMin(m_from->date(), m_to->date()), to = qMax(m_from->date(), m_to->date()); // al revés también sirve
    const auto inPeriod = [&](auto rows) {
        rows.removeIf([&](const auto &r) { return r.timestamp.date() < from || r.timestamp.date() > to; });
        return rows;
    };
    const auto sales = SaleRepository::salesSince(from.startOfDay(), to.addDays(1).startOfDay());
    m_limitNote->setVisible(sales.size() >= SaleRepository::MaxSales);
    m_salesTable->setRowCount(sales.size());
    for (int i = 0; i < sales.size(); ++i) {
        const auto &s = sales[i];
        QStringList products;
        double discount = 0;
        for (const auto &it : s.items) { // sin cantidad: la venta no guarda si eran piezas o gramos
            products << it.title;
            discount += it.discount;
        }
        setRow(m_salesTable, i, {cell(QString("#%1").arg(s.id)), cell(s.timestamp), cell(s.sellerName), cell(s.total()), cell(discount),
                                 cell(SaleSearchDialog::paymentLabel(s.paymentMethod)), cell(s.customerName), cell(products.join(", "))});
    }

    const auto cuts = inPeriod(SaleRepository::allCashCuts());
    m_cutsTable->setRowCount(cuts.size());
    for (int i = 0; i < cuts.size(); ++i) {
        const auto &c = cuts[i];
        setRow(m_cutsTable, i, {cell(c.timestamp), cell(c.registerName), cell(c.sellerName), cell(c.openingTotal), cell(c.systemTotal), cell(c.cashIn), cell(c.cashOut),
                                cell(c.expectedCash()), cell(c.countedTotal), cell(c.difference), cell(c.cardTotal), cell(c.transferTotal),
                                cell(c.valeTotal), cell(c.total()), cell(c.sellers), cell(c.notes)});
    }

    const auto movements = inPeriod(SaleRepository::allCashMovements());
    m_movementsTable->setRowCount(movements.size());
    for (int i = 0; i < movements.size(); ++i) {
        const auto &m = movements[i];
        const bool out = m.kind == "salida";
        auto *amount = cell(out ? -m.amount : m.amount);
        if (out) amount->setForeground(Theme::color("danger"));
        setRow(m_movementsTable, i, {cell(m.timestamp), cell(m.sellerName),
                                     cell(m.kind == "apertura" ? QObject::tr("Apertura (fondo)") : out ? QObject::tr("Salida") : QObject::tr("Entrada")),
                                     amount, cell(m.reason)});
    }

    const auto returns = inPeriod(SaleRepository::allReturns());
    m_returnsTable->setRowCount(returns.size());
    for (int i = 0; i < returns.size(); ++i) {
        const auto &r = returns[i];
        setRow(m_returnsTable, i, {cell(r.timestamp), cell(r.saleId > 0 ? QString("#%1").arg(r.saleId) : QString()), cell(r.productTitle),
                                   cell(r.quantity, 3), cell(r.refund), cell(r.sellerName), cell(r.reason)});
    }

    const auto entries = inPeriod(ProductRepository::stockEntries());
    m_stockTable->setRowCount(entries.size());
    for (int i = 0; i < entries.size(); ++i) {
        const auto &e = entries[i];
        setRow(m_stockTable, i, {cell(e.timestamp), cell(e.productTitle), cell(e.quantity, 3), cell(e.userName)});
    }

    static const QHash<QString, QString> kinds = {{"products", QObject::tr("Producto")}, {"users", QObject::tr("Usuario")}, {"customers", QObject::tr("Cliente")}, {"roles", QObject::tr("Rol")},
                                                  {"game_prompts", QObject::tr("Frase del juego")}, {"game_characters", QObject::tr("Personaje del juego")}};
    const auto deletions = inPeriod(DatabaseManager::deletions());
    m_deletionsTable->setRowCount(deletions.size());
    for (int i = 0; i < deletions.size(); ++i) {
        const auto &d = deletions[i];
        setRow(m_deletionsTable, i, {cell(d.timestamp), cell(kinds.value(d.table, d.table)),
                                     cell(d.label.isEmpty() ? QString("#%1").arg(d.rowId) : d.label), cell(d.userName)});
    }

    const auto authorizations = inPeriod(DatabaseManager::authorizations());
    m_authorizationsTable->setRowCount(authorizations.size());
    for (int i = 0; i < authorizations.size(); ++i) {
        const auto &a = authorizations[i];
        setRow(m_authorizationsTable, i, {cell(a.timestamp), cell(a.action), cell(a.userName), cell(a.authorizerName)});
    }

    for (QTableWidget *t : {m_salesTable, m_cutsTable, m_movementsTable, m_returnsTable, m_stockTable, m_deletionsTable, m_authorizationsTable})
        fitColumns(t);
}
