#include "include/Theme.h"
#include "include/StockDialog.h"
#include "include/AdminLogsWidget.h"
#include "include/SaleSearchDialog.h"
#include "include/SaleTicketDialog.h"
#include "include/StatsWidget.h"
#include "../database/include/SaleRepository.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../database/include/DatabaseManager.h"
#include "../models/StoredText.h"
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
    m_limitNote = new QLabel(QObject::tr("logs_most_recent_sales_period_shown")
                                 .arg(SaleRepository::MaxSales));
    m_limitNote->setObjectName("hint");
    m_limitNote->setWordWrap(true);
    m_limitNote->hide();
    layout->addWidget(m_limitNote);
    auto *tabs = new QTabWidget();
    layout->addWidget(tabs, 1);

    m_salesTable = addLog(tabs, QObject::tr("returns_sales"),
                          {QObject::tr("common_number_abbr"), QObject::tr("common_date"), QObject::tr("common_cashier"), QObject::tr("common_total"), QObject::tr("sell_discount"),
                           QObject::tr("common_payment"), QObject::tr("common_customer"), QObject::tr("common_products")});
    // El corte completo (Corte de caja solo muestra lo principal): esperado = fondo + ventas en efectivo + entradas - salidas.
    m_cutsTable = addLog(tabs, QObject::tr("logs_cash_counts"),
                         {QObject::tr("common_date"), QObject::tr("common_register"), QObject::tr("common_closed"), QObject::tr("common_float"), QObject::tr("common_cash_sales"),
                          QObject::tr("cut_ins"), QObject::tr("cut_outs"), QObject::tr("common_expected"), QObject::tr("common_counted"),
                          QObject::tr("cut_difference_label"), QObject::tr("common_card"), QObject::tr("settings_transfer"), QObject::tr("common_vouchers"),
                          QObject::tr("cut_total_sold"), QObject::tr("common_sold_user"), QObject::tr("logs_notes")});
    m_movementsTable = addLog(tabs, QObject::tr("logs_cash_movements"),
                              {QObject::tr("common_date"), QObject::tr("common_cashier"), QObject::tr("printers_type"), QObject::tr("common_amount"), QObject::tr("returns_reason")});
    m_returnsTable = addLog(tabs, QObject::tr("common_returns"),
                            {QObject::tr("common_date"), QObject::tr("common_sale"), QObject::tr("common_product"), QObject::tr("common_quantity"),
                             QObject::tr("common_refund"), QObject::tr("common_cashier"), QObject::tr("returns_reason")});
    if (StoreConfigRepository::load().restaurant) tabs->setTabVisible(tabs->indexOf(m_returnsTable), false); // en restaurante no hay devoluciones
    m_stockTable = addLog(tabs, QObject::tr("logs_stock_movements"), stockEntryHeaders());
    tabs->setTabToolTip(tabs->indexOf(m_stockTable), QObject::tr("logs_stock_stock_out_adjustments_sales"));
    m_deletionsTable = addLog(tabs, QObject::tr("logs_deletions"),
                              {QObject::tr("common_date"), QObject::tr("logs_what"), QObject::tr("logs_detail"), QObject::tr("logs_deleted")});
    m_authorizationsTable = addLog(tabs, QObject::tr("logs_authorizations"),
                                   {QObject::tr("common_date"), QObject::tr("logs_action"), QObject::tr("logs_done"), QObject::tr("logs_authorized")});

    auto *refreshBtn = new QPushButton(Theme::icon("refresh"), QObject::tr("logs_refresh"));
    // Ventas y Devoluciones: el ticket original de la fila, comparado con lo devuelto. También con doble clic.
    auto *ticketBtn = new QPushButton(Theme::icon("eye"), QObject::tr("logs_view_receipt_compare"));
    ticketBtn->setToolTip(QObject::tr("logs_full_sale_receipt_what_returned"));
    auto *buttons = new QHBoxLayout();
    buttons->addStretch();
    buttons->addWidget(ticketBtn);
    buttons->addWidget(refreshBtn);
    layout->addLayout(buttons);
    const auto openTicket = [this, tabs] {
        auto *t = static_cast<QTableWidget *>(tabs->currentWidget());
        if ((t != m_salesTable && t != m_returnsTable) || t->selectedItems().isEmpty()) return;
        const QTableWidgetItem *first = t->item(t->currentRow(), 0);
        if (first) showSaleTicket(first->data(Qt::UserRole).toInt(), this, t == m_returnsTable ? first->data(Qt::UserRole + 1).toInt() : -1);
    };
    const auto updateButton = [this, tabs, ticketBtn] {
        auto *t = static_cast<QTableWidget *>(tabs->currentWidget());
        ticketBtn->setVisible(t == m_salesTable || t == m_returnsTable);
        ticketBtn->setEnabled(!t->selectedItems().isEmpty());
    };
    for (QTableWidget *t : {m_salesTable, m_returnsTable}) {
        t->setSelectionMode(QAbstractItemView::SingleSelection);
        connect(t, &QTableWidget::itemSelectionChanged, this, updateButton);
        connect(t, &QTableWidget::cellDoubleClicked, this, openTicket);
    }
    connect(tabs, &QTabWidget::currentChanged, this, updateButton);
    connect(ticketBtn, &QPushButton::clicked, this, openTicket);
    updateButton();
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
        m_salesTable->item(i, 0)->setData(Qt::UserRole, s.id);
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
                                     cell(m.kind == "apertura" ? QObject::tr("logs_opening_float") : out ? QObject::tr("common_cash_out") : QObject::tr("common_cash")),
                                     amount, cell(StoredText::showReason(m.reason))});
    }

    const auto returns = inPeriod(SaleRepository::allReturns());
    m_returnsTable->setRowCount(returns.size());
    for (int i = 0; i < returns.size(); ++i) {
        const auto &r = returns[i];
        setRow(m_returnsTable, i, {cell(r.timestamp), cell(r.saleId > 0 ? QString("#%1").arg(r.saleId) : QString()), cell(r.productTitle),
                                   cell(r.quantity, 3), cell(r.refund), cell(r.sellerName), cell(StoredText::showReason(r.reason))});
        m_returnsTable->item(i, 0)->setData(Qt::UserRole, r.saleId);
        m_returnsTable->item(i, 0)->setData(Qt::UserRole + 1, r.id);
    }

    const auto entries = inPeriod(ProductRepository::stockEntries());
    m_stockTable->setRowCount(entries.size());
    for (int i = 0; i < entries.size(); ++i) {
        QVector<QTableWidgetItem *> cells;
        for (const QString &text : stockEntryCells(entries[i])) cells << cell(text);
        cells[4]->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        if (entries[i].quantity < 0) cells[4]->setForeground(Theme::color("danger"));
        setRow(m_stockTable, i, cells);
    }

    static const QHash<QString, QString> kinds = {{"products", QObject::tr("common_product")}, {"users", QObject::tr("common_username")}, {"customers", QObject::tr("common_customer")}, {"roles", QObject::tr("users_role")}, {"suppliers", QObject::tr("suppliers_supplier")},
                                                  {"game_prompts", QObject::tr("logs_game_phrase")}, {"game_characters", QObject::tr("logs_game_character")}};
    const auto deletions = inPeriod(DatabaseManager::deletions());
    m_deletionsTable->setRowCount(deletions.size());
    for (int i = 0; i < deletions.size(); ++i) {
        const auto &d = deletions[i];
        setRow(m_deletionsTable, i, {cell(d.timestamp), cell(kinds.value(d.table, d.table)),
                                     cell(d.label.isEmpty() ? QString("#%1").arg(d.rowId) : d.table == "roles" ? StoredText::showRole(d.label) : d.label), cell(d.userName)});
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
