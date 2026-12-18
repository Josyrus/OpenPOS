#include "include/Theme.h"
#include "include/CashCutWidget.h"
#include "../database/include/DatabaseManager.h"
#include "../database/include/SaleRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TelegramService.h"
#include <QVBoxLayout>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QDoubleSpinBox>
#include <QTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QMessageBox>

CashCutWidget::CashCutWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);

    auto *title = new QLabel(QObject::tr("Corte de caja"));
    QFont f = title->font(); f.setBold(true); f.setPointSize(13); title->setFont(f);
    layout->addWidget(title);

    // El efectivo se cuenta y se compara; tarjeta y transferencia solo se informan; al final el total de todo.
    auto *cashBox = new QGroupBox(QObject::tr("Efectivo"));
    auto *cashForm = new QFormLayout(cashBox);
    m_sinceLabel = new QLabel();
    cashForm->addRow(QObject::tr("Desde:"), m_sinceLabel);
    m_systemTotalLabel = new QLabel();
    QFont bold = m_systemTotalLabel->font(); bold.setBold(true); m_systemTotalLabel->setFont(bold);
    cashForm->addRow(QObject::tr("Ventas en efectivo:"), m_systemTotalLabel);
    m_countedSpin = new QDoubleSpinBox();
    m_countedSpin->setRange(0, 99999999);
    m_countedSpin->setDecimals(2);
    m_countedSpin->setPrefix("$ ");
    cashForm->addRow(QObject::tr("Dinero contado en caja:"), m_countedSpin);
    m_differenceLabel = new QLabel("$0.00");
    cashForm->addRow(QObject::tr("Diferencia:"), m_differenceLabel);
    layout->addWidget(cashBox);

    auto *cardBox = new QGroupBox(QObject::tr("Tarjeta, transferencia y vales"));
    auto *cardForm = new QFormLayout(cardBox);
    m_cardTotalLabel = new QLabel();
    m_cardTotalLabel->setFont(bold);
    m_cardTotalLabel->setToolTip(QObject::tr("Cuadra con los vouchers de la terminal; este dinero no está en la caja"));
    cardForm->addRow(QObject::tr("Cobrado con tarjeta:"), m_cardTotalLabel);
    m_transferTotalLabel = new QLabel();
    m_transferTotalLabel->setFont(bold);
    m_transferTotalLabel->setToolTip(QObject::tr("Cuadra con los depósitos en la cuenta del banco; este dinero no está en la caja"));
    cardForm->addRow(QObject::tr("Cobrado por transferencia:"), m_transferTotalLabel);
    m_valeTotalLabel = new QLabel();
    m_valeTotalLabel->setFont(bold);
    m_valeTotalLabel->setToolTip(QObject::tr("Vales externos recibidos: se cuentan aparte del efectivo y se cambian con quien los emitió"));
    cardForm->addRow(QObject::tr("Cobrado con vales:"), m_valeTotalLabel);
    layout->addWidget(cardBox);

    auto *totalBox = new QGroupBox(QObject::tr("Total del corte"));
    auto *totalForm = new QFormLayout(totalBox);
    m_grandTotalLabel = new QLabel();
    m_grandTotalLabel->setObjectName("total");
    totalForm->addRow(QObject::tr("Efectivo + tarjeta + transferencia + vales:"), m_grandTotalLabel);
    layout->addWidget(totalBox);

    auto *notesForm = new QFormLayout();
    m_notesEdit = new QTextEdit();
    m_notesEdit->setMaximumHeight(80);
    m_notesEdit->setPlaceholderText(QObject::tr("Notas u observaciones (opcional)..."));
    notesForm->addRow(QObject::tr("Notas:"), m_notesEdit);
    layout->addLayout(notesForm);

    connect(m_countedSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double v) {
        double diff = v - m_systemTotal;
        m_differenceLabel->setText(QString("$%1").arg(diff, 0, 'f', 2));
        m_differenceLabel->setStyleSheet(QString("color: %1;%2").arg(Theme::color(diff == 0 ? "accent-text" : "danger").name(), diff == 0 ? "" : " font-weight: bold;"));
    });
    loadTotals();

    auto *cutBtn = new QPushButton(Theme::icon("cash-w"), QObject::tr("Realizar corte y enviar al administrador"));
    cutBtn->setObjectName("primary");
    layout->addWidget(cutBtn);
    connect(cutBtn, &QPushButton::clicked, this, &CashCutWidget::onDoCut);

    layout->addWidget(new QLabel(QObject::tr("Historial de cortes:")));
    m_historyTable = new QTableWidget(0, 9);
    m_historyTable->setHorizontalHeaderLabels({QObject::tr("Fecha"), QObject::tr("Vendedor"), QObject::tr("Efectivo (sistema)"), QObject::tr("Contado"), QObject::tr("Diferencia"), QObject::tr("Tarjeta"), QObject::tr("Transferencia"), QObject::tr("Vales"), QObject::tr("Total")});
    m_historyTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_historyTable->horizontalHeader()->setStretchLastSection(true);
    m_historyTable->verticalHeader()->hide();
    m_historyTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    layout->addWidget(m_historyTable, 1);

    refreshHistory();
}

void CashCutWidget::onDoCut() {
    // El corte compara contra las ventas de la central: con ventas sin subir saldría mal.
    auto &mgr = DatabaseManager::instance();
    mgr.db();
    const int pending = mgr.pendingSales();
    if (mgr.isOffline() || pending > 0) {
        QMessageBox::warning(this, QObject::tr("Corte bloqueado"),
            mgr.isOffline() ? QObject::tr("Sin conexión con la base central. El corte se habilita cuando vuelva la conexión "
                                      "y se suban las %1 ventas hechas sin conexión.").arg(pending)
                            : QObject::tr("Faltan subir %1 ventas hechas sin conexión. Espera unos segundos e inténtalo de nuevo.").arg(pending));
        return;
    }
    CashCut cut;
    cut.userId = SessionManager::instance().currentUser().id;
    cut.sellerName = SessionManager::instance().currentUser().fullName;
    cut.timestamp = QDateTime::currentDateTime();
    cut.systemTotal = m_systemTotal;
    cut.countedTotal = m_countedSpin->value();
    cut.difference = cut.countedTotal - cut.systemTotal;
    cut.notes = m_notesEdit->toPlainText().trimmed();
    cut.cardTotal = m_cardTotal;
    cut.transferTotal = m_transferTotal;
    cut.valeTotal = m_valeTotal;

    if (!SaleRepository::createCashCut(cut)) {
        QMessageBox::critical(this, QObject::tr("Error"), QObject::tr("No se pudo registrar el corte."));
        return;
    }

    StoreConfig cfg = StoreConfigRepository::load();
    if (cfg.telegramEnabled) {
        static TelegramService telegram;
        QString msg = QObject::tr("*Corte de caja*\nVendedor: %1\nEfectivo (sistema): $%2\nContado: $%3\nDiferencia: $%4\n"
                              "Tarjeta: $%5\nTransferencia: $%6\nVales: $%9\nTotal: $%7\nNotas: %8")
                          .arg(cut.sellerName)
                          .arg(cut.systemTotal, 0, 'f', 2)
                          .arg(cut.countedTotal, 0, 'f', 2)
                          .arg(cut.difference, 0, 'f', 2)
                          .arg(cut.cardTotal, 0, 'f', 2)
                          .arg(cut.transferTotal, 0, 'f', 2)
                          .arg(cut.total(), 0, 'f', 2)
                          .arg(cut.notes.isEmpty() ? "-" : cut.notes)
                          .arg(cut.valeTotal, 0, 'f', 2);
        telegram.sendMessage(cfg.telegramBotToken, cfg.telegramChatId, msg);
    }

    QMessageBox::information(this, QObject::tr("Corte registrado"),
        QObject::tr("Corte guardado y enviado al log del administrador.\nDiferencia: $%1")
            .arg(cut.difference, 0, 'f', 2));

    m_countedSpin->setValue(0);
    m_notesEdit->clear();
    refreshHistory();

    loadTotals();
}

void CashCutWidget::loadTotals() {
    const int userId = SessionManager::instance().currentUser().id;
    const QDateTime since = SaleRepository::lastCutTimestamp(userId);
    m_systemTotal = SaleRepository::totalSalesSince(userId, since);
    m_cardTotal = SaleRepository::totalSalesSince(userId, since, "tarjeta");
    m_transferTotal = SaleRepository::totalSalesSince(userId, since, "transferencia");
    m_valeTotal = SaleRepository::totalSalesSince(userId, since, "vales");
    m_sinceLabel->setText(since.toString("dd/MM/yyyy HH:mm")); // último corte, o el inicio del día si no hay
    m_systemTotalLabel->setText(QString("$%1").arg(m_systemTotal, 0, 'f', 2));
    m_cardTotalLabel->setText(QString("$%1").arg(m_cardTotal, 0, 'f', 2));
    m_transferTotalLabel->setText(QString("$%1").arg(m_transferTotal, 0, 'f', 2));
    m_valeTotalLabel->setText(QString("$%1").arg(m_valeTotal, 0, 'f', 2));
    m_grandTotalLabel->setText(QString("$%1").arg(m_systemTotal + m_cardTotal + m_transferTotal + m_valeTotal, 0, 'f', 2));
}

void CashCutWidget::refreshHistory() {
    auto cuts = SaleRepository::allCashCuts();
    m_historyTable->setRowCount(cuts.size());
    for (int i = 0; i < cuts.size(); ++i) {
        const auto &c = cuts[i];
        m_historyTable->setItem(i, 0, new QTableWidgetItem(c.timestamp.toString("dd/MM/yyyy HH:mm")));
        m_historyTable->setItem(i, 1, new QTableWidgetItem(c.sellerName));
        m_historyTable->setItem(i, 2, new QTableWidgetItem(QString::number(c.systemTotal, 'f', 2)));
        m_historyTable->setItem(i, 3, new QTableWidgetItem(QString::number(c.countedTotal, 'f', 2)));
        m_historyTable->setItem(i, 4, new QTableWidgetItem(QString::number(c.difference, 'f', 2)));
        m_historyTable->setItem(i, 5, new QTableWidgetItem(QString::number(c.cardTotal, 'f', 2)));
        m_historyTable->setItem(i, 6, new QTableWidgetItem(QString::number(c.transferTotal, 'f', 2)));
        m_historyTable->setItem(i, 7, new QTableWidgetItem(QString::number(c.valeTotal, 'f', 2)));
        m_historyTable->setItem(i, 8, new QTableWidgetItem(QString::number(c.total(), 'f', 2)));
    }
}
