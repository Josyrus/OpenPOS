#include "include/Theme.h"
#include "include/AdminLogsWidget.h"
#include "../database/include/SaleRepository.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../database/include/DatabaseManager.h"
#include <QVBoxLayout>
#include <QLabel>
#include <QTableWidget>
#include <QHash>
#include <QHeaderView>
#include <QPushButton>

AdminLogsWidget::AdminLogsWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);

    layout->addWidget(new QLabel(QObject::tr("<b>Log de cortes de caja (todos los vendedores)</b>")));
    m_cutsTable = new QTableWidget(0, 10);
    m_cutsTable->setHorizontalHeaderLabels({QObject::tr("Fecha"), QObject::tr("Vendedor"), QObject::tr("Efectivo (sistema)"), QObject::tr("Contado"), QObject::tr("Diferencia"), QObject::tr("Tarjeta"), QObject::tr("Transferencia"), QObject::tr("Vales"), QObject::tr("Total"), QObject::tr("Notas")});
    m_cutsTable->horizontalHeader()->setStretchLastSection(true);
    m_cutsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(m_cutsTable, 1);

    auto *returnsTitle = new QLabel(QObject::tr("<b>Log de devoluciones (todos los vendedores)</b>"));
    layout->addWidget(returnsTitle);
    m_returnsTable = new QTableWidget(0, 5);
    m_returnsTable->setHorizontalHeaderLabels({QObject::tr("Fecha"), QObject::tr("Producto"), QObject::tr("Cantidad"), QObject::tr("Vendedor"), QObject::tr("Motivo")});
    m_returnsTable->horizontalHeader()->setStretchLastSection(true);
    m_returnsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(m_returnsTable, 1);
    if (StoreConfigRepository::load().restaurant) { // en restaurante no hay devoluciones
        returnsTitle->hide();
        m_returnsTable->hide();
    }

    layout->addWidget(new QLabel(QObject::tr("<b>Log de entradas de inventario (desde el teléfono)</b>")));
    m_stockTable = new QTableWidget(0, 4);
    m_stockTable->setHorizontalHeaderLabels({QObject::tr("Fecha"), QObject::tr("Producto"), QObject::tr("Cantidad"), QObject::tr("Usuario")});
    m_stockTable->horizontalHeader()->setStretchLastSection(true);
    m_stockTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(m_stockTable, 1);

    layout->addWidget(new QLabel(QObject::tr("<b>Log de borrados (usuarios, clientes, frases y personajes)</b>")));
    m_deletionsTable = new QTableWidget(0, 4);
    m_deletionsTable->setHorizontalHeaderLabels({QObject::tr("Fecha"), QObject::tr("Qué"), QObject::tr("Detalle"), QObject::tr("Borró")});
    m_deletionsTable->horizontalHeader()->setStretchLastSection(true);
    m_deletionsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(m_deletionsTable, 1);

    auto *refreshBtn = new QPushButton(Theme::icon("refresh"), QObject::tr("Actualizar"));
    layout->addWidget(refreshBtn);
    connect(refreshBtn, &QPushButton::clicked, this, &AdminLogsWidget::refresh);

    refresh();
}

void AdminLogsWidget::refresh() {
    auto cuts = SaleRepository::allCashCuts();
    m_cutsTable->setRowCount(cuts.size());
    for (int i = 0; i < cuts.size(); ++i) {
        const auto &c = cuts[i];
        m_cutsTable->setItem(i, 0, new QTableWidgetItem(c.timestamp.toString("dd/MM/yyyy HH:mm")));
        m_cutsTable->setItem(i, 1, new QTableWidgetItem(c.sellerName));
        m_cutsTable->setItem(i, 2, new QTableWidgetItem(QString::number(c.systemTotal, 'f', 2)));
        m_cutsTable->setItem(i, 3, new QTableWidgetItem(QString::number(c.countedTotal, 'f', 2)));
        m_cutsTable->setItem(i, 4, new QTableWidgetItem(QString::number(c.difference, 'f', 2)));
        m_cutsTable->setItem(i, 5, new QTableWidgetItem(QString::number(c.cardTotal, 'f', 2)));
        m_cutsTable->setItem(i, 6, new QTableWidgetItem(QString::number(c.transferTotal, 'f', 2)));
        m_cutsTable->setItem(i, 7, new QTableWidgetItem(QString::number(c.valeTotal, 'f', 2)));
        m_cutsTable->setItem(i, 8, new QTableWidgetItem(QString::number(c.total(), 'f', 2)));
        m_cutsTable->setItem(i, 9, new QTableWidgetItem(c.notes));
    }

    auto returns = SaleRepository::allReturns();
    m_returnsTable->setRowCount(returns.size());
    for (int i = 0; i < returns.size(); ++i) {
        const auto &r = returns[i];
        m_returnsTable->setItem(i, 0, new QTableWidgetItem(r.timestamp.toString("dd/MM/yyyy HH:mm")));
        m_returnsTable->setItem(i, 1, new QTableWidgetItem(r.productTitle));
        m_returnsTable->setItem(i, 2, new QTableWidgetItem(QString::number(r.quantity, 'f', 3)));
        m_returnsTable->setItem(i, 3, new QTableWidgetItem(r.sellerName));
        m_returnsTable->setItem(i, 4, new QTableWidgetItem(r.reason));
    }

    auto entries = ProductRepository::stockEntries();
    m_stockTable->setRowCount(entries.size());
    for (int i = 0; i < entries.size(); ++i) {
        const auto &e = entries[i];
        m_stockTable->setItem(i, 0, new QTableWidgetItem(e.timestamp.toString("dd/MM/yyyy HH:mm")));
        m_stockTable->setItem(i, 1, new QTableWidgetItem(e.productTitle));
        m_stockTable->setItem(i, 2, new QTableWidgetItem(QString::number(e.quantity, 'f', 3)));
        m_stockTable->setItem(i, 3, new QTableWidgetItem(e.userName));
    }

    static const QHash<QString, QString> kinds = {{"users", QObject::tr("Usuario")}, {"customers", QObject::tr("Cliente")},
                                                  {"game_prompts", QObject::tr("Frase del juego")}, {"game_characters", QObject::tr("Personaje del juego")}};
    const auto deletions = DatabaseManager::deletions();
    m_deletionsTable->setRowCount(deletions.size());
    for (int i = 0; i < deletions.size(); ++i) {
        const auto &d = deletions[i];
        m_deletionsTable->setItem(i, 0, new QTableWidgetItem(d.timestamp.toString("dd/MM/yyyy HH:mm")));
        m_deletionsTable->setItem(i, 1, new QTableWidgetItem(kinds.value(d.table, d.table)));
        m_deletionsTable->setItem(i, 2, new QTableWidgetItem(d.label.isEmpty() ? QString("#%1").arg(d.rowId) : d.label));
        m_deletionsTable->setItem(i, 3, new QTableWidgetItem(d.userName));
    }
}
