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
    // Mismas columnas que el historial de Corte de caja: esperado = fondo + ventas en efectivo + entradas - salidas.
    m_cutsTable = new QTableWidget(0, 14);
    m_cutsTable->setHorizontalHeaderLabels({QObject::tr("Fecha"), QObject::tr("Vendedor"), QObject::tr("Fondo"), QObject::tr("Ventas efectivo"),
                                            QObject::tr("Entradas"), QObject::tr("Salidas"), QObject::tr("Esperado"), QObject::tr("Contado"),
                                            QObject::tr("Diferencia"), QObject::tr("Tarjeta"), QObject::tr("Transferencia"), QObject::tr("Vales"),
                                            QObject::tr("Total vendido"), QObject::tr("Notas")});
    m_cutsTable->horizontalHeader()->setStretchLastSection(true);
    m_cutsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(m_cutsTable, 1);

    layout->addWidget(new QLabel(QObject::tr("<b>Log de movimientos de caja (aperturas, entradas y salidas de efectivo)</b>")));
    m_movementsTable = new QTableWidget(0, 5);
    m_movementsTable->setHorizontalHeaderLabels({QObject::tr("Fecha"), QObject::tr("Vendedor"), QObject::tr("Tipo"), QObject::tr("Monto"), QObject::tr("Motivo")});
    m_movementsTable->horizontalHeader()->setStretchLastSection(true);
    m_movementsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(m_movementsTable, 1);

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

    layout->addWidget(new QLabel(QObject::tr("<b>Log de autorizaciones (devoluciones, salidas, descuentos, cancelaciones y cortes)</b>")));
    m_authorizationsTable = new QTableWidget(0, 4);
    m_authorizationsTable->setHorizontalHeaderLabels({QObject::tr("Fecha"), QObject::tr("Acción"), QObject::tr("La hizo"), QObject::tr("Autorizó")});
    m_authorizationsTable->horizontalHeader()->setStretchLastSection(true);
    m_authorizationsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(m_authorizationsTable, 1);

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
        const QVector<double> amounts = {c.openingTotal, c.systemTotal, c.cashIn, c.cashOut, c.expectedCash(), c.countedTotal,
                                         c.difference, c.cardTotal, c.transferTotal, c.valeTotal, c.total()};
        m_cutsTable->setItem(i, 0, new QTableWidgetItem(c.timestamp.toString("dd/MM/yyyy HH:mm")));
        m_cutsTable->setItem(i, 1, new QTableWidgetItem(c.sellerName));
        for (int k = 0; k < amounts.size(); ++k) {
            auto *item = new QTableWidgetItem(QString::number(amounts[k], 'f', 2));
            item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_cutsTable->setItem(i, 2 + k, item);
        }
        m_cutsTable->setItem(i, 13, new QTableWidgetItem(c.notes));
    }
    m_cutsTable->resizeColumnsToContents(); // una vez al llenarla, no por celda

    const auto movements = SaleRepository::allCashMovements();
    m_movementsTable->setRowCount(movements.size());
    for (int i = 0; i < movements.size(); ++i) {
        const auto &m = movements[i];
        const bool out = m.kind == "salida";
        m_movementsTable->setItem(i, 0, new QTableWidgetItem(m.timestamp.toString("dd/MM/yyyy HH:mm")));
        m_movementsTable->setItem(i, 1, new QTableWidgetItem(m.sellerName));
        m_movementsTable->setItem(i, 2, new QTableWidgetItem(m.kind == "apertura" ? QObject::tr("Apertura (fondo)")
                                                             : out ? QObject::tr("Salida") : QObject::tr("Entrada")));
        auto *amount = new QTableWidgetItem(QString("%1%2").arg(out ? "-" : "").arg(m.amount, 0, 'f', 2));
        amount->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        if (out) amount->setForeground(Theme::color("danger"));
        m_movementsTable->setItem(i, 3, amount);
        m_movementsTable->setItem(i, 4, new QTableWidgetItem(m.reason));
    }
    m_movementsTable->resizeColumnsToContents();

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

    static const QHash<QString, QString> kinds = {{"users", QObject::tr("Usuario")}, {"customers", QObject::tr("Cliente")}, {"roles", QObject::tr("Rol")},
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

    const auto authorizations = DatabaseManager::authorizations();
    m_authorizationsTable->setRowCount(authorizations.size());
    for (int i = 0; i < authorizations.size(); ++i) {
        const auto &a = authorizations[i];
        m_authorizationsTable->setItem(i, 0, new QTableWidgetItem(a.timestamp.toString("dd/MM/yyyy HH:mm")));
        m_authorizationsTable->setItem(i, 1, new QTableWidgetItem(a.action));
        m_authorizationsTable->setItem(i, 2, new QTableWidgetItem(a.userName));
        m_authorizationsTable->setItem(i, 3, new QTableWidgetItem(a.authorizerName));
    }
}
