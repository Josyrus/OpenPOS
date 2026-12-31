#include "include/Theme.h"
#include "include/Authorization.h"
#include "include/CashCutWidget.h"
#include "include/CustomerAccountDialog.h"
#include "../database/include/CustomerRepository.h"
#include "../database/include/DatabaseManager.h"
#include "../database/include/SaleRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TelegramService.h"
#include "../services/include/TicketPrinter.h"
#include <QSettings>
#include <QVBoxLayout>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QMessageBox>
#include <QShowEvent>
#include <QMap>
#include <QDialogButtonBox>
#include <QDialog>
#include <QInputDialog>
#include <QLineEdit>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QGuiApplication>

namespace {
// Etiqueta + valor en una rejilla de dos parejas por renglón; la etiqueta se guarda para ocultarla junto con el valor.
QLabel *addPair(QGridLayout *grid, int row, int pair, const QString &caption, QWidget *value, QMap<QWidget *, QLabel *> &captions) {
    auto *label = new QLabel(caption);
    grid->addWidget(label, row, pair * 2);
    grid->addWidget(value, row, pair * 2 + 1);
    captions.insert(value, label);
    return label;
}

constexpr int HistoryPage = 50; // cortes por parte del historial

// Con palabra, no solo con color: se entiende sin distinguir el rojo. Menos de medio centavo es redondeo.
QString differenceText(double diff) {
    if (qAbs(diff) < 0.005) return "$0.00";
    return (diff > 0 ? QObject::tr("cut_over") : QObject::tr("cut_short")).arg(qAbs(diff), 0, 'f', 2);
}
} // namespace

CashCutWidget::CashCutWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);

    auto *titleRow = new QHBoxLayout();
    auto *title = new QLabel(QObject::tr("common_cash_count"));
    title->setObjectName("pageTitle");
    titleRow->addWidget(title);
    m_stateLabel = new QLabel();
    titleRow->addWidget(m_stateLabel);
    titleRow->addStretch();
    m_openBtn = new QPushButton(Theme::icon("cash-register"), QObject::tr("cut_open_drawer"));
    m_openBtn->setObjectName("primary");
    m_openBtn->setToolTip(QObject::tr("cut_count_money_register_start_selling"));
    m_inBtn = new QPushButton(Theme::icon("plus"), QObject::tr("cut_register_in"));
    m_inBtn->setToolTip(QObject::tr("cut_money_goes_into_register_without"));
    m_outBtn = new QPushButton(QObject::tr("cut_register_out"));
    m_outBtn->setToolTip(QObject::tr("cut_money_leaves_register_without_return"));
    const User &me = SessionManager::instance().currentUser();
    m_payBtn = new QPushButton(QObject::tr("credit_payment"));
    m_payBtn->setToolTip(QObject::tr("credit_payment_hint"));
    if (!me.canSell()) m_inBtn->hide(), m_payBtn->hide();
    if (!me.has(Perm::Retiros)) m_outBtn->hide();
    titleRow->addWidget(m_openBtn);
    titleRow->addWidget(m_payBtn);
    titleRow->addWidget(m_inBtn);
    titleRow->addWidget(m_outBtn);
    layout->addLayout(titleRow);

    QFont bold = font(); bold.setBold(true);
    auto money = [&bold](bool isBold = false) { auto *l = new QLabel(); if (isBold) l->setFont(bold); return l; };

    // Arriba, en dos columnas para dejarle la mayor parte de la altura al historial.
    auto *top = new QHBoxLayout();
    auto *cashBox = new QGroupBox(QObject::tr("common_cash_method"));
    auto *cashGrid = new QGridLayout(cashBox);
    cashGrid->setHorizontalSpacing(14);
    cashGrid->setColumnStretch(1, 1);
    cashGrid->setColumnStretch(3, 1);
    m_sinceLabel = money();
    m_openingLabel = money();
    m_systemTotalLabel = money(true);
    m_cashInLabel = money();
    m_cashOutLabel = money();
    m_expectedLabel = money(true);
    m_countedSpin = new QDoubleSpinBox();
    m_countedSpin->setCursor(Qt::PointingHandCursor);
    m_countedSpin->setRange(0, 99999999);
    m_countedSpin->setDecimals(2);
    m_countedSpin->setPrefix("$ ");
    m_differenceLabel = money(true);
    m_differenceLabel->setText("$0.00");
    addPair(cashGrid, 0, 0, QObject::tr("cut_since"), m_sinceLabel, m_captions);
    addPair(cashGrid, 0, 1, QObject::tr("cut_opening_float"), m_openingLabel, m_captions);
    addPair(cashGrid, 1, 0, QObject::tr("cut_cash_sales"), m_systemTotalLabel, m_captions);
    addPair(cashGrid, 1, 1, QObject::tr("cut_cash"), m_cashInLabel, m_captions);
    addPair(cashGrid, 2, 0, QObject::tr("cut_expected_cash"), m_expectedLabel, m_captions);
    addPair(cashGrid, 2, 1, QObject::tr("cut_cash_out_label"), m_cashOutLabel, m_captions);
    addPair(cashGrid, 3, 0, QObject::tr("cut_cash_counted_drawer"), m_countedSpin, m_captions);
    addPair(cashGrid, 3, 1, QObject::tr("cut_difference"), m_differenceLabel, m_captions);
    m_expectedLabel->setToolTip(QObject::tr("cut_opening_float_cash_sales_cash"));
    top->addWidget(cashBox, 3);

    auto *right = new QVBoxLayout();
    auto *cardBox = new QGroupBox(QObject::tr("cut_card_transfer_vouchers"));
    auto *cardGrid = new QGridLayout(cardBox);
    cardGrid->setColumnStretch(1, 1);
    m_cardTotalLabel = money(true);
    m_cardTotalLabel->setToolTip(QObject::tr("cut_matches_terminal_vouchers_money_not"));
    m_transferTotalLabel = money(true);
    m_transferTotalLabel->setToolTip(QObject::tr("cut_reconcile_deposits_bank_account_money"));
    m_valeTotalLabel = money(true);
    m_valeTotalLabel->setToolTip(QObject::tr("cut_external_vouchers_received_counted_apart"));
    addPair(cardGrid, 0, 0, QObject::tr("cut_card"), m_cardTotalLabel, m_captions);
    addPair(cardGrid, 1, 0, QObject::tr("cut_transfer"), m_transferTotalLabel, m_captions);
    addPair(cardGrid, 2, 0, QObject::tr("cut_vouchers"), m_valeTotalLabel, m_captions);
    m_creditTotalLabel = money(true);
    m_creditTotalLabel->setToolTip(QObject::tr("credit_cut_hint"));
    m_paymentsLabel = money();
    m_paymentsLabel->setToolTip(QObject::tr("credit_cut_payments_hint"));
    addPair(cardGrid, 3, 0, QObject::tr("common_credit") + ":", m_creditTotalLabel, m_captions);
    addPair(cardGrid, 4, 0, QObject::tr("credit_cut_payments"), m_paymentsLabel, m_captions);
    right->addWidget(cardBox);
    auto *totalBox = m_totalBox = new QGroupBox(QObject::tr("cut_total_sold_cash_card_transfer"));
    auto *totalLay = new QVBoxLayout(totalBox);
    m_grandTotalLabel = new QLabel();
    m_grandTotalLabel->setObjectName("total");
    totalLay->addWidget(m_grandTotalLabel);
    right->addWidget(totalBox);
    top->addLayout(right, 2);
    layout->addLayout(top);

    m_sellersTable = new QTableWidget(0, 7);
    m_sellersTable->setHorizontalHeaderLabels({QObject::tr("common_sold_user"), QObject::tr("common_cash_method"), QObject::tr("common_card"),
                                               QObject::tr("settings_transfer"), QObject::tr("common_vouchers"), QObject::tr("common_credit"), QObject::tr("cut_total_sold")});
    m_sellersTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_sellersTable->verticalHeader()->hide();
    m_sellersTable->verticalHeader()->setDefaultSectionSize(30);
    m_sellersTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_sellersTable->setSelectionMode(QAbstractItemView::NoSelection);
    layout->addWidget(m_sellersTable);

    auto *cutRow = new QHBoxLayout();
    m_notesEdit = new QLineEdit();
    m_notesEdit->setPlaceholderText(QObject::tr("cut_notes_remarks_about_cash_count"));
    cutRow->addWidget(m_notesEdit, 1);
    m_cutBtn = new QPushButton(Theme::icon("cash-w"), QObject::tr("cut_close_out_send_administrator"));
    m_cutBtn->setObjectName("primary");
    if (!SessionManager::instance().currentUser().has(Perm::Corte)) m_cutBtn->hide();
    cutRow->addWidget(m_cutBtn);
    layout->addLayout(cutRow);

    connect(m_countedSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double v) {
        double diff = v - m_expectedCash;
        if (qAbs(diff) < 0.005) diff = 0;
        m_differenceLabel->setText(differenceText(diff));
        m_differenceLabel->setStyleSheet(QString("color: %1;%2").arg(Theme::color(diff == 0 ? "accent-text" : "danger").name(), diff == 0 ? "" : " font-weight: bold;"));
    });
    connect(m_cutBtn, &QPushButton::clicked, this, &CashCutWidget::onDoCut);
    connect(m_openBtn, &QPushButton::clicked, this, [this] { if (openDrawer(this)) loadTotals(); });
    connect(m_inBtn, &QPushButton::clicked, this, [this] { registerMovement("entrada"); });
    connect(m_payBtn, &QPushButton::clicked, this, &CashCutWidget::payAccount);
    connect(m_outBtn, &QPushButton::clicked, this, [this] { registerMovement("salida"); });

    auto *historyRow = new QHBoxLayout();
    historyRow->addWidget(new QLabel(QObject::tr("cut_cash_count_history")));
    historyRow->addStretch();
    m_viewCutBtn = new QPushButton(Theme::icon("eye"), QObject::tr("cut_view"));
    m_newerBtn = new QPushButton("‹ " + QObject::tr("cut_newer"));
    m_pageLabel = new QLabel();
    m_olderBtn = new QPushButton(QObject::tr("cut_older") + " ›");
    for (QPushButton *b : {m_viewCutBtn, m_newerBtn, m_olderBtn}) b->setCursor(Qt::PointingHandCursor);
    for (QWidget *w : {static_cast<QWidget *>(m_viewCutBtn), static_cast<QWidget *>(m_newerBtn), static_cast<QWidget *>(m_pageLabel), static_cast<QWidget *>(m_olderBtn)})
        historyRow->addWidget(w);
    layout->addLayout(historyRow);
    const auto turn = [this](int step) {
        m_historyOffset += step;
        refreshHistory();
        m_historyTable->scrollToTop();
    };
    connect(m_newerBtn, &QPushButton::clicked, this, [turn] { turn(-HistoryPage); });
    connect(m_olderBtn, &QPushButton::clicked, this, [turn] { turn(HistoryPage); });
    connect(m_viewCutBtn, &QPushButton::clicked, this, &CashCutWidget::showCut);

    // Lo que se revisa de un vistazo; lo demás, al abrir el corte (showCut).
    m_historyTable = new QTableWidget(0, 7);
    m_historyTable->setHorizontalHeaderLabels({QObject::tr("common_date"), QObject::tr("common_closed"), QObject::tr("common_register"), QObject::tr("common_expected"),
                                               QObject::tr("common_counted"), QObject::tr("cut_difference_label"), QObject::tr("cut_total_sold")});
    m_historyTable->setSelectionMode(QAbstractItemView::SingleSelection);
    connect(m_historyTable, &QTableWidget::cellDoubleClicked, this, &CashCutWidget::showCut);
    connect(m_historyTable, &QTableWidget::itemSelectionChanged, this, [this] { m_viewCutBtn->setEnabled(!m_historyTable->selectedItems().isEmpty()); });
    m_historyTable->verticalHeader()->hide();
    m_historyTable->verticalHeader()->setDefaultSectionSize(36); // celdas más altas, más fáciles de leer
    m_historyTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_historyTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_historyTable->setAlternatingRowColors(true);
    layout->addWidget(m_historyTable, 1); // se queda con toda la altura que sobra

    loadTotals();
    refreshHistory();
}

bool CashCutWidget::openDrawer(QWidget *parent) {
    const User &user = SessionManager::instance().currentUser();
    bool ok = false;
    const double amount = QInputDialog::getDouble(parent, QObject::tr("cut_open_drawer"),
        QObject::tr("cut_register_closed_count_money_register"),
        0, 0, 99999999, 2, &ok);
    if (!ok) return false;
    CashMovement m{-1, user.id, user.fullName, QDateTime::currentDateTime(), "apertura", amount, QString()};
    if (!SaleRepository::addCashMovement(m)) {
        QMessageBox::critical(parent, QObject::tr("cut_open_drawer"), QObject::tr("cut_could_not_open_register_check"));
        return false;
    }
    TelegramService::notifyCashMovement(m);
    return true;
}

void CashCutWidget::popDrawer(QWidget *parent) {
    if (QSettings().value("ticket/drawerMovements").toBool() && !TicketPrinter::openDrawer())
        QMessageBox::warning(parent, QObject::tr("common_cash_drawer"), QObject::tr("cut_movement_recorded_but_drawer_could"));
}

void CashCutWidget::registerMovement(const QString &kind) {
    const bool in = kind == "entrada";
    if (!in && !Authorization::request(this, Perm::Retiros, QObject::tr("cut_record_cash_withdrawal"))) return;
    QDialog dlg(this);
    dlg.setWindowTitle(in ? QObject::tr("cut_cash_in") : QObject::tr("cut_cash_out"));
    auto *form = new QFormLayout(&dlg);
    auto *amount = new QDoubleSpinBox();
    amount->setCursor(Qt::PointingHandCursor);
    amount->setRange(0, 99999999);
    amount->setDecimals(2);
    amount->setPrefix("$ ");
    auto *reason = new QLineEdit();
    reason->setPlaceholderText(in ? QObject::tr("cut_e_g_owner_brought_change") : QObject::tr("cut_e_g_payment_soda_supplier"));
    form->addRow(QObject::tr("cut_amount"), amount);
    form->addRow(QObject::tr("common_reason"), reason);
    form->addRow(new QLabel(QObject::tr("cut_administrator_notified")));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(in ? QObject::tr("cut_register_in") : QObject::tr("cut_register_out"));
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        if (amount->value() <= 0) return void(QMessageBox::warning(&dlg, dlg.windowTitle(), QObject::tr("cut_enter_amount")));
        if (reason->text().trimmed().isEmpty()) return void(QMessageBox::warning(&dlg, dlg.windowTitle(), QObject::tr("cut_enter_reason")));
        dlg.accept();
    });
    amount->setFocus();
    if (dlg.exec() != QDialog::Accepted) return;
    const User &user = SessionManager::instance().currentUser();
    CashMovement m{-1, user.id, user.fullName, QDateTime::currentDateTime(), kind, amount->value(), reason->text().trimmed()};
    if (!SaleRepository::addCashMovement(m))
        return void(QMessageBox::critical(this, dlg.windowTitle(), QObject::tr("cut_could_not_record_check_connection")));
    TelegramService::notifyCashMovement(m);
    loadTotals();
    popDrawer(this);
}

void CashCutWidget::payAccount() {
    QVector<Customer> debtors = CustomerRepository::all();
    debtors.removeIf([](const Customer &c) { return c.balance <= 0; });
    if (debtors.isEmpty()) return void(QMessageBox::information(this, QObject::tr("credit_payment"), QObject::tr("credit_nobody_owes")));
    QStringList names;
    for (const Customer &c : std::as_const(debtors)) names << QString("%1 · %2 · %3").arg(c.name, c.number, balanceText(c.balance));
    bool ok = false;
    const QString chosen = QInputDialog::getItem(this, QObject::tr("credit_payment"), QObject::tr("credit_who_pays"), names, 0, false, &ok);
    if (!ok) return;
    showCustomerAccount(debtors[names.indexOf(chosen)].id, this);
    loadTotals();
}

void CashCutWidget::onDoCut() {
    // El corte compara contra las ventas de la central: con ventas sin subir saldría mal.
    auto &mgr = DatabaseManager::instance();
    mgr.db();
    const int pending = mgr.pendingSales();
    if (mgr.isOffline() || pending > 0) {
        QMessageBox::warning(this, QObject::tr("cut_cash_count_blocked"),
            mgr.isOffline() ? QObject::tr("cut_no_connection_central_database_cash").arg(pending)
                            : QObject::tr("cut_offline_sales_still_need_uploaded").arg(pending)
                                  + (mgr.syncError().isEmpty() ? QString() : "\n\n" + mgr.syncError()));
        return;
    }
    loadTotals(); // pudo entrar una devolución desde el teléfono con esta pantalla abierta
    if (!SaleRepository::isDrawerOpen()) return;
    // Confirmación: después del corte la caja queda cerrada hasta volver a abrirla contando el fondo.
    if (QMessageBox::question(this, QObject::tr("cut_cash_count"),
            QObject::tr("cut_cash_count_counted_afterwards_cannot").arg(m_countedSpin->value(), 0, 'f', 2))
        != QMessageBox::Yes)
        return;
    // Con el supervisor presente: autoriza al ver el conteo.
    if (!Authorization::request(this, Perm::Corte, QObject::tr("common_do_cash_count"))) return;
    CashCut cut;
    cut.userId = SessionManager::instance().currentUser().id;
    cut.sellerName = SessionManager::instance().currentUser().fullName;
    cut.registerName = DatabaseManager::registerName();
    cut.sellers = m_sellers;
    cut.timestamp = QDateTime::currentDateTime();
    cut.systemTotal = m_systemTotal;
    cut.openingTotal = m_openingTotal;
    cut.cashIn = m_cashIn;
    cut.cashOut = m_cashOut;
    cut.countedTotal = m_countedSpin->value();
    cut.difference = cut.countedTotal - cut.expectedCash();
    cut.notes = m_notesEdit->text().trimmed();
    cut.cardTotal = m_cardTotal;
    cut.transferTotal = m_transferTotal;
    cut.valeTotal = m_valeTotal;
    cut.creditTotal = m_creditTotal;

    if (!SaleRepository::createCashCut(cut)) {
        QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("cut_could_not_record_cash_count"));
        return;
    }

    QString msg = QObject::tr("cut_cash_count_register_4_closed")
                      .arg(cut.sellerName)
                      .arg(cut.expectedCash(), 0, 'f', 2)
                      .arg(cut.countedTotal, 0, 'f', 2)
                      .arg(cut.difference, 0, 'f', 2)
                      .arg(cut.cardTotal, 0, 'f', 2)
                      .arg(cut.transferTotal, 0, 'f', 2)
                      .arg(cut.total(), 0, 'f', 2)
                      .arg(cut.notes.isEmpty() ? "-" : cut.notes)
                      .arg(cut.valeTotal, 0, 'f', 2)
                      .arg(cut.openingTotal, 0, 'f', 2)
                      .arg(cut.systemTotal, 0, 'f', 2)
                      .arg(cut.cashIn, 0, 'f', 2)
                      .arg(cut.cashOut, 0, 'f', 2)
                      .arg(cut.registerName, cut.sellers.isEmpty() ? "-" : cut.sellers);
    SaleRepository::loadShift(cut); // los abonos sin efectivo, para el aviso y el corte impreso
    if (cut.creditTotal + cut.paidCard + cut.paidTransfer >= 0.005)
        msg += "\n" + QObject::tr("credit_cut_message").arg(cut.creditTotal, 0, 'f', 2).arg(cut.paidCard, 0, 'f', 2).arg(cut.paidTransfer, 0, 'f', 2);
    TelegramService::notify("corte", msg);

    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    const QString backupError = DatabaseManager::backupAfterCut();
    QGuiApplication::restoreOverrideCursor();
    if (!backupError.isEmpty())
        QMessageBox::warning(this, QObject::tr("cut_cash_count"), QObject::tr("cut_backup_failed").arg(backupError));

    // A ciegas también: el corte ya quedó guardado, así que ver lo esperado ya no cambia lo que contó.
    QMessageBox done(QMessageBox::Information, QObject::tr("cut_cash_count_recorded"),
        QObject::tr("cut_cash_count_saved_sent_administrator")
            .arg(cut.expectedCash(), 0, 'f', 2).arg(cut.countedTotal, 0, 'f', 2).arg(cut.difference, 0, 'f', 2),
        QMessageBox::Ok, this);
    QPushButton *print = done.addButton(QObject::tr("common_print"), QMessageBox::ActionRole);
    done.setDefaultButton(print);
    done.setEscapeButton(QMessageBox::Ok); // con dos botones, Qt no sabría cuál es y no dejaría cerrarla con Esc
    done.exec();
    if (done.clickedButton() == print) TicketPrinter::printCashCut(cut, StoreConfigRepository::load(), false, this);

    m_countedSpin->setValue(0);
    m_notesEdit->clear();
    m_historyOffset = 0; // a la vista, el corte recién hecho
    refreshHistory();

    loadTotals();
}

bool CashCutWidget::blind() const {
    return StoreConfigRepository::load().blindCut && !SessionManager::instance().currentUser().has(Perm::CorteEsperado);
}

void CashCutWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    loadTotals();
    refreshHistory();
}

void CashCutWidget::loadTotals() {
    auto money = [](double v) { return QString("$%1").arg(v, 0, 'f', 2); };
    // Desde la apertura y no desde el corte anterior: lo que se movió con la caja cerrada ya va en el fondo que se contó.
    const auto since = SaleRepository::drawerOpenedAt();
    const auto sellers = since ? SaleRepository::salesBySeller(*since) : QVector<SellerTotals>();
    m_systemTotal = m_cardTotal = m_transferTotal = m_valeTotal = m_creditTotal = m_openingTotal = m_cashIn = m_cashOut = 0;
    QStringList summary;
    m_sellersTable->setRowCount(sellers.size());
    for (int i = 0; i < sellers.size(); ++i) {
        const SellerTotals &s = sellers[i];
        m_systemTotal += s.cash;
        m_cardTotal += s.card;
        m_transferTotal += s.transfer;
        m_valeTotal += s.vale;
        m_creditTotal += s.credit;
        summary << s.sellerName + ": " + money(s.total());
        m_sellersTable->setItem(i, 0, new QTableWidgetItem(s.sellerName));
        const double amounts[] = {s.cash, s.card, s.transfer, s.vale, s.credit, s.total()};
        for (int k = 0; k < 6; ++k) {
            auto *item = new QTableWidgetItem(money(amounts[k]));
            item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_sellersTable->setItem(i, 1 + k, item);
        }
    }
    m_sellers = summary.join(" · ");
    // Alto para cuatro usuarios como mucho; con más, se recorre.
    m_sellersTable->setFixedHeight(m_sellersTable->horizontalHeader()->sizeHint().height() + 30 * qBound(1, int(sellers.size()), 4) + 4);
    if (since)
        for (const CashMovement &m : SaleRepository::cashMovementsSince(*since))
            (m.kind == "apertura" ? m_openingTotal : m.kind == "entrada" ? m_cashIn : m_cashOut) += m.amount;
    m_expectedCash = m_openingTotal + m_systemTotal + m_cashIn - m_cashOut;
    m_sinceLabel->setText(since ? since->toString("dd/MM/yyyy HH:mm") : "—");
    m_openingLabel->setText(money(m_openingTotal));
    m_systemTotalLabel->setText(money(m_systemTotal));
    m_cashInLabel->setText(money(m_cashIn));
    m_cashOutLabel->setText(money(m_cashOut));
    m_expectedLabel->setText(money(m_expectedCash));
    m_cardTotalLabel->setText(money(m_cardTotal));
    m_transferTotalLabel->setText(money(m_transferTotal));
    m_valeTotalLabel->setText(money(m_valeTotal));
    m_creditTotalLabel->setText(money(m_creditTotal));
    const auto [paidCard, paidTransfer] = since ? CustomerRepository::nonCashPayments(DatabaseManager::registerId(), since->toString(Qt::ISODate),
                                                                                     QDateTime::currentDateTime().toString(Qt::ISODate))
                                                : std::pair<double, double>(0, 0);
    m_paymentsLabel->setText(QObject::tr("credit_cut_payments_split").arg(paidCard, 0, 'f', 2).arg(paidTransfer, 0, 'f', 2));
    m_grandTotalLabel->setText(money(m_systemTotal + m_cardTotal + m_transferTotal + m_valeTotal + m_creditTotal));
    emit m_countedSpin->valueChanged(m_countedSpin->value()); // la diferencia contra el nuevo esperado

    // A ciegas: nada de lo que deje deducir el efectivo esperado. Fondo, entradas y salidas sí: los registró él.
    const bool hide = blind();
    for (QWidget *w : {static_cast<QWidget *>(m_systemTotalLabel), static_cast<QWidget *>(m_expectedLabel), static_cast<QWidget *>(m_differenceLabel)}) {
        w->setVisible(!hide);
        m_captions.value(w)->setVisible(!hide);
    }
    m_totalBox->setVisible(!hide);
    m_sellersTable->setVisible(!hide);

    // Caja cerrada (hubo corte y no se ha abierto): solo se puede abrir.
    const bool open = since.has_value();
    m_stateLabel->setText(open ? QObject::tr("cut_register_open") : QObject::tr("cut_register_closed_open_counting_money"));
    m_stateLabel->setStyleSheet(QString("color: %1; font-weight: bold;").arg(Theme::color(open ? "accent-text" : "danger").name()));
    m_openBtn->setVisible(!open && SessionManager::instance().currentUser().canSell());
    for (QWidget *w : {static_cast<QWidget *>(m_payBtn), static_cast<QWidget *>(m_inBtn), static_cast<QWidget *>(m_outBtn), static_cast<QWidget *>(m_cutBtn),
                       static_cast<QWidget *>(m_countedSpin), static_cast<QWidget *>(m_notesEdit)})
        w->setEnabled(open);
}

void CashCutWidget::refreshHistory() {
    // A ciegas, el historial tampoco muestra lo esperado, la diferencia ni el total.
    const bool hide = blind();
    for (int col : {3, 5, 6}) m_historyTable->setColumnHidden(col, hide);
    m_historyTable->setColumnHidden(2, !DatabaseManager::instance().isCentral()); // con una sola caja, siempre diría lo mismo
    const int total = SaleRepository::cashCutCount();
    if (m_historyOffset >= total) m_historyOffset = 0;
    m_historyOffset = qMax(0, m_historyOffset);
    m_cuts = SaleRepository::allCashCuts(HistoryPage, m_historyOffset);
    m_historyTable->clearSelection();
    m_historyTable->setRowCount(m_cuts.size());
    for (int i = 0; i < m_cuts.size(); ++i) {
        const CashCut &c = m_cuts[i];
        const QStringList cells = {c.timestamp.toString("dd/MM/yyyy HH:mm"), c.sellerName, c.registerName, QString("$%1").arg(c.expectedCash(), 0, 'f', 2),
                                   QString("$%1").arg(c.countedTotal, 0, 'f', 2), differenceText(c.difference), QString("$%1").arg(c.total(), 0, 'f', 2)};
        for (int k = 0; k < cells.size(); ++k) {
            auto *item = new QTableWidgetItem(cells[k]);
            if (k >= 3) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_historyTable->setItem(i, k, item);
        }
        if (qAbs(c.difference) >= 0.005) m_historyTable->item(i, 5)->setForeground(Theme::color("danger"));
        if (!c.notes.isEmpty()) m_historyTable->item(i, 0)->setToolTip(c.notes);
    }
    const int last = m_historyOffset + m_cuts.size();
    m_viewCutBtn->setEnabled(false); // nada elegido todavía
    m_pageLabel->setText(QObject::tr("cut_page_range").arg(m_cuts.isEmpty() ? 0 : m_historyOffset + 1).arg(last).arg(total));
    m_newerBtn->setEnabled(m_historyOffset > 0);
    m_olderBtn->setEnabled(last < total);
    for (QPushButton *b : {m_newerBtn, m_olderBtn}) b->setVisible(total > HistoryPage);
    fitHistoryColumns();
}

void CashCutWidget::showCut() {
    const int row = m_historyTable->currentRow();
    if (row < 0 || row >= m_cuts.size()) return;
    CashCut c = m_cuts[row];
    SaleRepository::loadShift(c);
    const bool hide = blind(); // a ciegas, sin lo que deje deducir el efectivo esperado
    QDialog dlg(this);
    dlg.setWindowTitle(QObject::tr("cut_detail").arg(c.timestamp.toString("dd/MM/yyyy HH:mm")));
    dlg.setMinimumWidth(420);
    auto *form = new QFormLayout(&dlg);
    const auto add = [form](const QString &caption, const QString &value, bool strong = false) {
        auto *label = new QLabel(value.isEmpty() ? "—" : value);
        label->setTextFormat(Qt::PlainText); // las notas y los nombres los escribe la gente
        label->setWordWrap(true);
        if (strong) {
            QFont f = label->font();
            f.setBold(true);
            label->setFont(f);
        }
        form->addRow(caption + ":", label);
    };
    const auto money = [](double v) { return QString("$%1").arg(v, 0, 'f', 2); };
    add(QObject::tr("common_closed"), c.sellerName);
    add(QObject::tr("common_register"), c.registerName);
    add(QObject::tr("common_float"), money(c.openingTotal));
    if (!hide) add(QObject::tr("common_cash_sales"), money(c.systemTotal));
    add(QObject::tr("cut_ins"), money(c.cashIn));
    add(QObject::tr("cut_outs"), money(c.cashOut));
    if (!hide) add(QObject::tr("common_expected"), money(c.expectedCash()), true);
    add(QObject::tr("common_counted"), money(c.countedTotal), true);
    if (!hide) add(QObject::tr("cut_difference_label"), differenceText(c.difference), true);
    add(QObject::tr("common_card"), money(c.cardTotal));
    add(QObject::tr("settings_transfer"), money(c.transferTotal));
    add(QObject::tr("common_vouchers"), money(c.valeTotal));
    add(QObject::tr("common_credit"), money(c.creditTotal));
    if (c.paidCard >= 0.005) add(QObject::tr("credit_paid_card"), money(c.paidCard));
    if (c.paidTransfer >= 0.005) add(QObject::tr("credit_paid_transfer"), money(c.paidTransfer));
    if (!hide) {
        add(QObject::tr("cut_total_sold"), money(c.total()), true);
        add(QObject::tr("common_sold_user"), QString(c.sellers).replace(" · ", "\n"));
    }
    add(QObject::tr("logs_notes"), c.notes);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons->addButton(QObject::tr("common_print"), QDialogButtonBox::ActionRole), &QPushButton::clicked, &dlg, [&] {
        TicketPrinter::printCashCut(c, StoreConfigRepository::load(), hide, &dlg);
    });
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);
    dlg.exec();
}

// Ancho al contenido medido una vez (ResizeToContents volvía a medir la tabla con cada celda y abrir tardaba un segundo),
// y lo que sobra del ancho se reparte entre las columnas para que la tabla llene su espacio.
void CashCutWidget::fitHistoryColumns() {
    m_historyTable->resizeColumnsToContents();
    QVector<int> visible;
    int used = 0;
    for (int c = 0; c < m_historyTable->columnCount(); ++c)
        if (!m_historyTable->isColumnHidden(c)) {
            visible << c;
            used += m_historyTable->columnWidth(c);
        }
    const int spare = m_historyTable->viewport()->width() - used;
    if (spare <= 0 || visible.isEmpty()) return; // no cabe: queda la barra horizontal
    for (int c : visible) m_historyTable->setColumnWidth(c, m_historyTable->columnWidth(c) + spare / visible.size());
}

void CashCutWidget::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    fitHistoryColumns();
}
