#include "include/Theme.h"
#include "include/Authorization.h"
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

namespace {
// Etiqueta + valor en una rejilla de dos parejas por renglón; la etiqueta se guarda para ocultarla junto con el valor.
QLabel *addPair(QGridLayout *grid, int row, int pair, const QString &caption, QWidget *value, QMap<QWidget *, QLabel *> &captions) {
    auto *label = new QLabel(caption);
    grid->addWidget(label, row, pair * 2);
    grid->addWidget(value, row, pair * 2 + 1);
    captions.insert(value, label);
    return label;
}
} // namespace

CashCutWidget::CashCutWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);

    auto *titleRow = new QHBoxLayout();
    auto *title = new QLabel(QObject::tr("Corte de caja"));
    QFont f = title->font(); f.setBold(true); f.setPointSize(13); title->setFont(f);
    titleRow->addWidget(title);
    m_stateLabel = new QLabel();
    titleRow->addWidget(m_stateLabel);
    titleRow->addStretch();
    m_openBtn = new QPushButton(Theme::icon("cash-register"), QObject::tr("Abrir caja"));
    m_openBtn->setObjectName("primary");
    m_openBtn->setToolTip(QObject::tr("Cuenta el dinero que hay en la caja para empezar a vender"));
    m_inBtn = new QPushButton(Theme::icon("plus"), QObject::tr("Registrar entrada"));
    m_inBtn->setToolTip(QObject::tr("Dinero que entra a la caja sin ser venta (p. ej. cambio que trajo el dueño)"));
    m_outBtn = new QPushButton(QObject::tr("Registrar salida"));
    m_outBtn->setToolTip(QObject::tr("Dinero que sale de la caja sin ser devolución (p. ej. pago a un proveedor)"));
    const User &me = SessionManager::instance().currentUser();
    m_inBtn->setVisible(me.canSell());
    m_outBtn->setVisible(me.has(Perm::Retiros));
    titleRow->addWidget(m_openBtn);
    titleRow->addWidget(m_inBtn);
    titleRow->addWidget(m_outBtn);
    layout->addLayout(titleRow);

    QFont bold = font(); bold.setBold(true);
    auto money = [&bold](bool isBold = false) { auto *l = new QLabel(); if (isBold) l->setFont(bold); return l; };

    // Arriba, en dos columnas para dejarle la mayor parte de la altura al historial.
    auto *top = new QHBoxLayout();
    auto *cashBox = new QGroupBox(QObject::tr("Efectivo"));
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
    addPair(cashGrid, 0, 0, QObject::tr("Desde:"), m_sinceLabel, m_captions);
    addPair(cashGrid, 0, 1, QObject::tr("Fondo inicial:"), m_openingLabel, m_captions);
    addPair(cashGrid, 1, 0, QObject::tr("Ventas en efectivo:"), m_systemTotalLabel, m_captions);
    addPair(cashGrid, 1, 1, QObject::tr("Entradas:"), m_cashInLabel, m_captions);
    addPair(cashGrid, 2, 0, QObject::tr("Efectivo esperado:"), m_expectedLabel, m_captions);
    addPair(cashGrid, 2, 1, QObject::tr("Salidas:"), m_cashOutLabel, m_captions);
    addPair(cashGrid, 3, 0, QObject::tr("Dinero contado en caja:"), m_countedSpin, m_captions);
    addPair(cashGrid, 3, 1, QObject::tr("Diferencia:"), m_differenceLabel, m_captions);
    m_expectedLabel->setToolTip(QObject::tr("Fondo inicial + ventas en efectivo + entradas - salidas"));
    top->addWidget(cashBox, 3);

    auto *right = new QVBoxLayout();
    auto *cardBox = new QGroupBox(QObject::tr("Tarjeta, transferencia y vales"));
    auto *cardGrid = new QGridLayout(cardBox);
    cardGrid->setColumnStretch(1, 1);
    m_cardTotalLabel = money(true);
    m_cardTotalLabel->setToolTip(QObject::tr("Cuadra con los vouchers de la terminal; este dinero no está en la caja"));
    m_transferTotalLabel = money(true);
    m_transferTotalLabel->setToolTip(QObject::tr("Cuadra con los depósitos en la cuenta del banco; este dinero no está en la caja"));
    m_valeTotalLabel = money(true);
    m_valeTotalLabel->setToolTip(QObject::tr("Vales externos recibidos: se cuentan aparte del efectivo y se cambian con quien los emitió"));
    addPair(cardGrid, 0, 0, QObject::tr("Tarjeta:"), m_cardTotalLabel, m_captions);
    addPair(cardGrid, 1, 0, QObject::tr("Transferencia:"), m_transferTotalLabel, m_captions);
    addPair(cardGrid, 2, 0, QObject::tr("Vales:"), m_valeTotalLabel, m_captions);
    right->addWidget(cardBox);
    auto *totalBox = m_totalBox = new QGroupBox(QObject::tr("Total vendido (efectivo + tarjeta + transferencia + vales)"));
    auto *totalLay = new QVBoxLayout(totalBox);
    m_grandTotalLabel = new QLabel();
    m_grandTotalLabel->setObjectName("total");
    totalLay->addWidget(m_grandTotalLabel);
    right->addWidget(totalBox);
    top->addLayout(right, 2);
    layout->addLayout(top);

    m_sellersTable = new QTableWidget(0, 6);
    m_sellersTable->setHorizontalHeaderLabels({QObject::tr("Vendido por usuario"), QObject::tr("Efectivo"), QObject::tr("Tarjeta"),
                                               QObject::tr("Transferencia"), QObject::tr("Vales"), QObject::tr("Total vendido")});
    m_sellersTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_sellersTable->verticalHeader()->hide();
    m_sellersTable->verticalHeader()->setDefaultSectionSize(30);
    m_sellersTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_sellersTable->setSelectionMode(QAbstractItemView::NoSelection);
    layout->addWidget(m_sellersTable);

    auto *cutRow = new QHBoxLayout();
    m_notesEdit = new QLineEdit();
    m_notesEdit->setPlaceholderText(QObject::tr("Notas u observaciones del corte (opcional)..."));
    cutRow->addWidget(m_notesEdit, 1);
    m_cutBtn = new QPushButton(Theme::icon("cash-w"), QObject::tr("Realizar corte y enviar al administrador"));
    m_cutBtn->setObjectName("primary");
    m_cutBtn->setVisible(SessionManager::instance().currentUser().has(Perm::Corte));
    cutRow->addWidget(m_cutBtn);
    layout->addLayout(cutRow);

    connect(m_countedSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double v) {
        double diff = v - m_expectedCash;
        m_differenceLabel->setText(QString("$%1").arg(diff, 0, 'f', 2));
        m_differenceLabel->setStyleSheet(QString("color: %1;%2").arg(Theme::color(diff == 0 ? "accent-text" : "danger").name(), diff == 0 ? "" : " font-weight: bold;"));
    });
    connect(m_cutBtn, &QPushButton::clicked, this, &CashCutWidget::onDoCut);
    connect(m_openBtn, &QPushButton::clicked, this, [this] { if (openDrawer(this)) loadTotals(); });
    connect(m_inBtn, &QPushButton::clicked, this, [this] { registerMovement("entrada"); });
    connect(m_outBtn, &QPushButton::clicked, this, [this] { registerMovement("salida"); });

    layout->addWidget(new QLabel(QObject::tr("Historial de cortes:")));
    m_historyTable = new QTableWidget(0, 15);
    m_historyTable->setHorizontalHeaderLabels({QObject::tr("Fecha"), QObject::tr("Hizo el corte"), QObject::tr("Fondo"), QObject::tr("Ventas efectivo"),
                                               QObject::tr("Entradas"), QObject::tr("Salidas"), QObject::tr("Esperado"), QObject::tr("Contado"),
                                               QObject::tr("Diferencia"), QObject::tr("Tarjeta"), QObject::tr("Transferencia"), QObject::tr("Vales"),
                                               QObject::tr("Total vendido"), QObject::tr("Caja"), QObject::tr("Vendido por usuario")});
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
    const double amount = QInputDialog::getDouble(parent, QObject::tr("Abrir caja"),
        QObject::tr("La caja está cerrada.\n\nCuenta el dinero que hay en la caja (el fondo para dar cambio):"),
        0, 0, 99999999, 2, &ok);
    if (!ok) return false;
    CashMovement m{-1, user.id, user.fullName, QDateTime::currentDateTime(), "apertura", amount, QString()};
    if (!SaleRepository::addCashMovement(m)) {
        QMessageBox::critical(parent, QObject::tr("Abrir caja"), QObject::tr("No se pudo abrir la caja. Revisa la conexión e inténtalo de nuevo."));
        return false;
    }
    TelegramService::notifyCashMovement(m);
    return true;
}

void CashCutWidget::registerMovement(const QString &kind) {
    const bool in = kind == "entrada";
    if (!in && !Authorization::request(this, Perm::Retiros, QObject::tr("Registrar una salida de efectivo"))) return;
    QDialog dlg(this);
    dlg.setWindowTitle(in ? QObject::tr("Entrada de efectivo") : QObject::tr("Salida de efectivo"));
    auto *form = new QFormLayout(&dlg);
    auto *amount = new QDoubleSpinBox();
    amount->setCursor(Qt::PointingHandCursor);
    amount->setRange(0, 99999999);
    amount->setDecimals(2);
    amount->setPrefix("$ ");
    auto *reason = new QLineEdit();
    reason->setPlaceholderText(in ? QObject::tr("Ej. el dueño trajo cambio") : QObject::tr("Ej. pago al proveedor de refrescos"));
    form->addRow(QObject::tr("Monto:"), amount);
    form->addRow(QObject::tr("Motivo:"), reason);
    form->addRow(new QLabel(QObject::tr("Se avisará al administrador.")));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(in ? QObject::tr("Registrar entrada") : QObject::tr("Registrar salida"));
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&] {
        if (amount->value() <= 0) return void(QMessageBox::warning(&dlg, dlg.windowTitle(), QObject::tr("Escribe el monto.")));
        if (reason->text().trimmed().isEmpty()) return void(QMessageBox::warning(&dlg, dlg.windowTitle(), QObject::tr("Escribe el motivo.")));
        dlg.accept();
    });
    amount->setFocus();
    if (dlg.exec() != QDialog::Accepted) return;
    const User &user = SessionManager::instance().currentUser();
    CashMovement m{-1, user.id, user.fullName, QDateTime::currentDateTime(), kind, amount->value(), reason->text().trimmed()};
    if (!SaleRepository::addCashMovement(m))
        return void(QMessageBox::critical(this, dlg.windowTitle(), QObject::tr("No se pudo registrar. Revisa la conexión e inténtalo de nuevo.")));
    TelegramService::notifyCashMovement(m);
    loadTotals();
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
    loadTotals(); // pudo entrar una devolución desde el teléfono con esta pantalla abierta
    if (!SaleRepository::isDrawerOpen()) return;
    // Confirmación: después del corte la caja queda cerrada hasta volver a abrirla contando el fondo.
    if (QMessageBox::question(this, QObject::tr("Realizar corte"),
            QObject::tr("¿Realizar el corte de caja con $%1 contados?\n\n"
                        "Después no se podrá vender hasta abrir la caja de nuevo contando el dinero.").arg(m_countedSpin->value(), 0, 'f', 2))
        != QMessageBox::Yes)
        return;
    // Con el supervisor presente: autoriza al ver el conteo.
    if (!Authorization::request(this, Perm::Corte, QObject::tr("Hacer el corte de caja"))) return;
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

    if (!SaleRepository::createCashCut(cut)) {
        QMessageBox::critical(this, QObject::tr("Error"), QObject::tr("No se pudo registrar el corte."));
        return;
    }

    StoreConfig cfg = StoreConfigRepository::load();
    if (cfg.telegramEnabled) {
        static TelegramService telegram;
        QString msg = QObject::tr("*Corte de caja*\nCaja: %14\nHizo el corte: %1\nFondo: $%10\nVentas en efectivo: $%11\nEntradas: $%12\nSalidas: $%13\n"
                              "Efectivo esperado: $%2\nContado: $%3\nDiferencia: $%4\n"
                              "Tarjeta: $%5\nTransferencia: $%6\nVales: $%9\nTotal vendido: $%7\nVendido por usuario: %15\nNotas: %8")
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
        telegram.sendMessage(cfg.telegramBotToken, cfg.telegramChatId, msg);
    }

    // A ciegas también: el corte ya quedó guardado, así que ver lo esperado ya no cambia lo que contó.
    QMessageBox::information(this, QObject::tr("Corte registrado"),
        QObject::tr("Corte guardado y enviado al log del administrador.\n\n"
                    "Efectivo esperado: $%1\nEfectivo contado: $%2\nDiferencia: $%3\n\n"
                    "La caja quedó cerrada: para volver a vender hay que abrirla contando el dinero.")
            .arg(cut.expectedCash(), 0, 'f', 2).arg(cut.countedTotal, 0, 'f', 2).arg(cut.difference, 0, 'f', 2));

    m_countedSpin->setValue(0);
    m_notesEdit->clear();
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
    m_systemTotal = m_cardTotal = m_transferTotal = m_valeTotal = m_openingTotal = m_cashIn = m_cashOut = 0;
    QStringList summary;
    m_sellersTable->setRowCount(sellers.size());
    for (int i = 0; i < sellers.size(); ++i) {
        const SellerTotals &s = sellers[i];
        m_systemTotal += s.cash;
        m_cardTotal += s.card;
        m_transferTotal += s.transfer;
        m_valeTotal += s.vale;
        summary << s.sellerName + ": " + money(s.total());
        m_sellersTable->setItem(i, 0, new QTableWidgetItem(s.sellerName));
        const double amounts[] = {s.cash, s.card, s.transfer, s.vale, s.total()};
        for (int k = 0; k < 5; ++k) {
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
    m_grandTotalLabel->setText(money(m_systemTotal + m_cardTotal + m_transferTotal + m_valeTotal));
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
    m_stateLabel->setText(open ? QObject::tr("Caja abierta") : QObject::tr("Caja cerrada: ábrela contando el dinero para vender"));
    m_stateLabel->setStyleSheet(QString("color: %1; font-weight: bold;").arg(Theme::color(open ? "accent-text" : "danger").name()));
    m_openBtn->setVisible(!open && SessionManager::instance().currentUser().canSell());
    for (QWidget *w : {static_cast<QWidget *>(m_inBtn), static_cast<QWidget *>(m_outBtn), static_cast<QWidget *>(m_cutBtn),
                       static_cast<QWidget *>(m_countedSpin), static_cast<QWidget *>(m_notesEdit)})
        w->setEnabled(open);
}

void CashCutWidget::refreshHistory() {
    // A ciegas, el historial tampoco muestra ventas en efectivo, lo esperado, la diferencia ni el total.
    const bool hide = blind();
    for (int col : {3, 6, 8, 12, 14}) m_historyTable->setColumnHidden(col, hide);
    auto cuts = SaleRepository::allCashCuts();
    m_historyTable->setRowCount(cuts.size());
    for (int i = 0; i < cuts.size(); ++i) {
        const auto &c = cuts[i];
        const QVector<double> amounts = {c.openingTotal, c.systemTotal, c.cashIn, c.cashOut, c.expectedCash(), c.countedTotal,
                                         c.difference, c.cardTotal, c.transferTotal, c.valeTotal, c.total()};
        m_historyTable->setItem(i, 0, new QTableWidgetItem(c.timestamp.toString("dd/MM/yyyy HH:mm")));
        m_historyTable->setItem(i, 1, new QTableWidgetItem(c.sellerName));
        for (int k = 0; k < amounts.size(); ++k) {
            auto *item = new QTableWidgetItem(QString::number(amounts[k], 'f', 2));
            item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_historyTable->setItem(i, 2 + k, item);
        }
        m_historyTable->setItem(i, 13, new QTableWidgetItem(c.registerName));
        m_historyTable->setItem(i, 14, new QTableWidgetItem(c.sellers));
        if (!c.notes.isEmpty()) m_historyTable->item(i, 0)->setToolTip(c.notes);
    }
    fitHistoryColumns();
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
