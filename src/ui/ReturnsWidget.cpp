#include "include/Theme.h"
#include "include/Authorization.h"
#include "include/ReturnsWidget.h"
#include "include/SaleSearchDialog.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/PromotionRepository.h"
#include "../services/include/TicketPrinter.h"
#include "include/CashCutWidget.h"
#include "../database/include/SaleRepository.h"
#include "../database/include/RestaurantRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TelegramService.h"
#include "../models/StoredText.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QPushButton>
#include <QButtonGroup>
#include <QTableWidget>
#include <QHeaderView>
#include <QMessageBox>
#include <QLabel>
#include <QFrame>
#include <QShortcut>
#include <QHash>

static QLabel *fieldLabel(const QString &text) {
    auto *l = new QLabel(text);
    l->setObjectName("hint");
    return l;
}

// Píldoras excluyentes (como las categorías de Ventas): la marcada, en el color del tema.
static QHBoxLayout *chips(QButtonGroup *group, const QList<QPair<QString, int>> &items, bool stretch) {
    auto *row = new QHBoxLayout();
    row->setSpacing(6);
    for (const auto &[text, id] : items) {
        auto *b = new QPushButton(text);
        b->setObjectName("chip");
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        group->addButton(b, id);
        row->addWidget(b, stretch ? 1 : 0);
    }
    if (!stretch) row->addStretch();
    group->setExclusive(true);
    return row;
}

static QFrame *kpiCard(const QString &title, QLabel **value, const QString &icon) {
    auto *frame = new QFrame();
    frame->setObjectName("card");
    auto *v = new QVBoxLayout(frame);
    v->setContentsMargins(16, 12, 16, 12);
    auto *top = new QHBoxLayout();
    top->addWidget(fieldLabel(title));
    top->addStretch();
    auto *i = new QLabel();
    i->setPixmap(Theme::icon(icon).pixmap(20, 20));
    top->addWidget(i);
    v->addLayout(top);
    *value = new QLabel("0");
    (*value)->setObjectName("kpi");
    v->addWidget(*value);
    return frame;
}

// La base guarda gramos o mililitros en lo que va a granel: se muestra en kg o litros.
static QString qtyText(double quantity, SaleUnit byWeight) {
    return byWeight ? QString::number(quantity / 1000, 'f', 3) + unitSuffix(byWeight) : QObject::tr("returns_pcs").arg(quantity, 0, 'g', 6);
}

ReturnsWidget::ReturnsWidget(QWidget *parent) : QWidget(parent) {
    auto *outer = new QHBoxLayout(this);
    outer->setSpacing(14);

    // ---------- Registrar ----------
    auto *form = new QFrame();
    form->setObjectName("card");
    form->setFixedWidth(460);
    auto *f = new QVBoxLayout(form);
    f->setContentsMargins(16, 14, 16, 14);
    f->setSpacing(6);
    auto *title = new QLabel(QObject::tr("returns_register"));
    title->setObjectName("cardTitle");
    f->addWidget(title);

    f->addWidget(fieldLabel(QObject::tr("returns_sale_no")));
    auto *saleRow = new QHBoxLayout();
    m_saleIdEdit = new QLineEdit();
    m_saleIdEdit->setPlaceholderText(QObject::tr("returns_number_original_ticket"));
    m_saleIdEdit->setAccessibleName(QObject::tr("returns_sale_number"));
    auto *searchBtn = new QPushButton(Theme::icon("search"), QObject::tr("common_search"));
    searchBtn->setCursor(Qt::PointingHandCursor);
    searchBtn->setToolTip(QObject::tr("returns_show_products_ticket_enter"));
    auto *listBtn = new QPushButton(Theme::icon("file-text"), QObject::tr("returns_sales_more"));
    listBtn->setCursor(Qt::PointingHandCursor);
    listBtn->setToolTip(QObject::tr("returns_find_ticket_among_sales"));
    saleRow->addWidget(m_saleIdEdit, 1);
    saleRow->addWidget(searchBtn);
    saleRow->addWidget(listBtn);
    f->addLayout(saleRow);
    m_saleInfo = fieldLabel(QString());
    m_saleInfo->setWordWrap(true);
    f->addWidget(m_saleInfo);
    m_wholeBtn = new QPushButton(QObject::tr("returns_cancel_whole_receipt")); // sale al encontrar el ticket
    m_wholeBtn->setObjectName("chip");
    m_wholeBtn->setCheckable(true);
    m_wholeBtn->setCursor(Qt::PointingHandCursor);
    m_wholeBtn->setToolTip(QObject::tr("returns_customer_returns_everything_whatever_left"));
    f->addWidget(m_wholeBtn);

    // Los productos de la venta: se marcan los que se devuelven, con cuánto. Escanear uno lo marca.
    f->addWidget(fieldLabel(QObject::tr("returns_products_return")));
    m_barcodeEdit = new QLineEdit();
    m_barcodeEdit->setPlaceholderText(QObject::tr("returns_scan_product_check"));
    m_barcodeEdit->setAccessibleName(QObject::tr("returns_barcode_returned_product"));
    f->addWidget(m_barcodeEdit);
    m_itemsTable = new QTableWidget(0, 4);
    m_itemsTable->setHorizontalHeaderLabels({QObject::tr("common_product"), QObject::tr("common_sold"), QObject::tr("returns_available"), QObject::tr("returns_return")});
    m_itemsTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_itemsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_itemsTable->verticalHeader()->hide();
    m_itemsTable->verticalHeader()->setDefaultSectionSize(38); // cabe el campo de cantidad
    m_itemsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_itemsTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_itemsTable->setMinimumHeight(120);
    m_itemsTable->setObjectName("checkTable");
    m_itemsTable->setAccessibleName(QObject::tr("common_products_sale"));
    f->addWidget(m_itemsTable, 1);

    // Por falla siempre (plazo de ley o garantía); sin falla, solo si el dueño puso una política en Configuración.
    f->addWidget(fieldLabel(QObject::tr("returns_return_type")));
    m_typeGroup = new QButtonGroup(this);
    f->addLayout(chips(m_typeGroup, {{QObject::tr("returns_product_defect"), 1}, {QObject::tr("returns_policy"), 0}}, true));
    const int policyDays = StoreConfigRepository::load().returnDays;
    m_typeGroup->button(1)->setToolTip(QObject::tr("returns_product_defect_up_calendar_days").arg(StoreConfig::DefectReturnDays));
    m_typeGroup->button(0)->setEnabled(policyDays > 0);
    m_typeGroup->button(0)->setToolTip(policyDays > 0 ? QObject::tr("returns_store_policy_no_defect_up").arg(policyDays)
                                                      : QObject::tr("returns_store_not_offer_returns_without"));

    f->addWidget(fieldLabel(QObject::tr("returns_product_destination")));
    m_destGroup = new QButtonGroup(this);
    f->addLayout(chips(m_destGroup, {{QObject::tr("returns_return_stock"), 1}, {QObject::tr("returns_shrinkage_damaged"), 0}}, true));

    f->addWidget(fieldLabel(QObject::tr("returns_refund_method")));
    m_methodCombo = new QComboBox();
    m_methodCombo->setCursor(Qt::PointingHandCursor);
    m_methodCombo->setAccessibleName(QObject::tr("returns_refund_method"));
    m_methodCombo->addItem(QObject::tr("returns_cash_taken_drawer"), "efectivo");
    m_methodCombo->addItem(QObject::tr("common_card"), "tarjeta");
    m_methodCombo->addItem(QObject::tr("settings_transfer"), "transferencia");
    m_methodCombo->addItem(QObject::tr("common_vouchers"), "vales");
    // Vale de despensa de la tienda por lo devuelto: solo a quien tiene el permiso (con candado, pide autorización).
    if (SessionManager::instance().currentUser().has(Perm::ValesDevolucion))
        m_methodCombo->addItem(QObject::tr("returns_store_voucher_gets_printed"), "vale");
    f->addWidget(m_methodCombo);

    f->addWidget(fieldLabel(QObject::tr("returns_reason_return")));
    m_reasonGroup = new QButtonGroup(this);
    f->addLayout(chips(m_reasonGroup, {{QObject::tr("returns_expired"), 0}, {QObject::tr("returns_damaged"), 1}, {QObject::tr("returns_charge_error"), 2}, {QObject::tr("common_other"), 3}}, false));
    for (QAbstractButton *b : m_reasonGroup->buttons()) b->setStyleSheet("padding: 6px 12px;"); // caben los cuatro en una fila
    m_reasonEdit = new QLineEdit();
    m_reasonEdit->setPlaceholderText(QObject::tr("returns_reason_additional_comments"));
    m_reasonEdit->setAccessibleName(QObject::tr("returns_reason_return"));
    m_reasonEdit->setMaxLength(500);
    f->addWidget(m_reasonEdit);

    auto *amountRow = new QHBoxLayout();
    amountRow->addWidget(new QLabel(QObject::tr("returns_amount_refund")));
    amountRow->addStretch();
    m_amountLabel = new QLabel();
    m_amountLabel->setObjectName("total");
    amountRow->addWidget(m_amountLabel);
    f->addLayout(amountRow);
    m_amountError = new QLabel();
    m_amountError->setObjectName("error");
    m_amountError->setWordWrap(true);
    f->addWidget(m_amountError);
    auto *buttons = new QHBoxLayout();
    auto *clearBtn = new QPushButton(QObject::tr("returns_clear_esc"));
    clearBtn->setCursor(Qt::PointingHandCursor);
    Theme::makeDanger(clearBtn); // el rojo de borrar de toda la app
    m_registerBtn = new QPushButton(Theme::icon("receipt-refund-w"), QObject::tr("returns_register_return_ctrl_enter"));
    m_registerBtn->setObjectName("primary");
    m_registerBtn->setCursor(Qt::PointingHandCursor);
    buttons->addWidget(clearBtn);
    buttons->addWidget(m_registerBtn, 1);
    f->addLayout(buttons);
    outer->addWidget(form);

    // ---------- Resumen e historial ----------
    auto *right = new QVBoxLayout();
    right->setSpacing(14);
    auto *kpis = new QHBoxLayout();
    kpis->addWidget(kpiCard(QObject::tr("returns_returns_today"), &m_todayCount, "receipt-refund"), 1);
    kpis->addWidget(kpiCard(QObject::tr("returns_refunded_today"), &m_todayAmount, "cash-register"), 1);
    kpis->addWidget(kpiCard(QObject::tr("returns_pending_notification"), &m_pendingCount, "send"), 1);
    right->addLayout(kpis);

    auto *history = new QFrame();
    history->setObjectName("card");
    auto *h = new QVBoxLayout(history);
    h->setContentsMargins(16, 14, 16, 14);
    auto *historyTitle = new QLabel(QObject::tr("returns_return_history"));
    historyTitle->setObjectName("cardTitle");
    h->addWidget(historyTitle);
    auto *filters = new QHBoxLayout();
    m_searchEdit = new QLineEdit();
    m_searchEdit->setPlaceholderText(QObject::tr("returns_search_product_ticket_cashier_reason"));
    m_searchEdit->addAction(Theme::icon("search"), QLineEdit::LeadingPosition);
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setAccessibleName(QObject::tr("returns_search_history"));
    m_filterCombo = new QComboBox();
    m_filterCombo->setCursor(Qt::PointingHandCursor);
    m_filterCombo->setAccessibleName(QObject::tr("returns_filter_destination"));
    m_filterCombo->addItems({QObject::tr("returns_all"), QObject::tr("returns_returned_stock"), QObject::tr("returns_waste"), QObject::tr("returns_pending_notification")});
    m_rangeCombo = new QComboBox();
    m_rangeCombo->setCursor(Qt::PointingHandCursor);
    m_rangeCombo->setAccessibleName(QObject::tr("common_period"));
    m_rangeCombo->addItem(QObject::tr("common_today"), 0);
    m_rangeCombo->addItem(QObject::tr("common_last_7_days"), 6);
    m_rangeCombo->addItem(QObject::tr("common_last_30_days"), 29);
    m_rangeCombo->addItem(QObject::tr("sell_all"), -1);
    m_rangeCombo->setCurrentIndex(2);
    filters->addWidget(m_searchEdit, 1);
    filters->addWidget(Theme::filterMark());
    filters->addWidget(m_filterCombo);
    filters->addWidget(m_rangeCombo);
    h->addLayout(filters);
    m_historyTable = new QTableWidget(0, 7);
    m_historyTable->setHorizontalHeaderLabels({QObject::tr("common_date"), QObject::tr("returns_product_ticket"), QObject::tr("returns_qty"), QObject::tr("common_cashier"),
                                               QObject::tr("common_amount"), QObject::tr("returns_destination"), QObject::tr("returns_notified")});
    m_historyTable->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_historyTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_historyTable->verticalHeader()->hide();
    m_historyTable->verticalHeader()->setDefaultSectionSize(38); // cabe el botón Reenviar
    m_historyTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_historyTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    h->addWidget(m_historyTable, 1);
    right->addWidget(history, 1);
    outer->addLayout(right, 1);

    // ---------- Comportamiento ----------
    connect(searchBtn, &QPushButton::clicked, this, [this] { searchSale(); });
    connect(m_saleIdEdit, &QLineEdit::returnPressed, this, [this] { searchSale(); });
    connect(listBtn, &QPushButton::clicked, this, &ReturnsWidget::openSaleSearch);
    connect(m_barcodeEdit, &QLineEdit::returnPressed, this, &ReturnsWidget::scanProduct);
    connect(m_itemsTable, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (item->column() != 0 || item->row() >= m_lines.size()) return;
        m_lines[item->row()].spin->setEnabled(item->checkState() == Qt::Checked);
        updateAmount();
    });
    connect(m_wholeBtn, &QPushButton::toggled, this, &ReturnsWidget::setWhole);
    connect(m_typeGroup, &QButtonGroup::idClicked, this, &ReturnsWidget::updateAmount);
    // El destino decide los motivos: lo que vuelve a stock está bien (error de cobro u otro); la merma es lo que
    // no se puede vender (caducado, dañado u otro). Los que no aplican no se muestran.
    connect(m_destGroup, &QButtonGroup::idClicked, this, &ReturnsWidget::syncReasons);
    connect(m_reasonGroup, &QButtonGroup::idClicked, m_reasonEdit, qOverload<>(&QWidget::setFocus));
    connect(clearBtn, &QPushButton::clicked, this, &ReturnsWidget::clearForm);
    connect(m_registerBtn, &QPushButton::clicked, this, &ReturnsWidget::registerReturn);
    for (const QKeySequence &key : {QKeySequence("Ctrl+Return"), QKeySequence("Ctrl+Enter")})
        connect(new QShortcut(key, this, nullptr, nullptr, Qt::WidgetWithChildrenShortcut), &QShortcut::activated, this, &ReturnsWidget::registerReturn);
    connect(new QShortcut(QKeySequence(Qt::Key_Escape), form, nullptr, nullptr, Qt::WidgetWithChildrenShortcut),
            &QShortcut::activated, this, &ReturnsWidget::clearForm);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &ReturnsWidget::refreshHistory);
    connect(m_filterCombo, &QComboBox::currentIndexChanged, this, &ReturnsWidget::refreshHistory);
    connect(m_rangeCombo, &QComboBox::currentIndexChanged, this, &ReturnsWidget::refreshHistory);
    connect(&TelegramService::instance(), &TelegramService::returnNotified, this, &ReturnsWidget::refreshHistory); // Telegram contesta después

    clearForm();
}

void ReturnsWidget::openSaleSearch() {
    SaleSearchDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted) return;
    m_saleIdEdit->setText(QString::number(dlg.saleId()));
    searchSale(dlg.productIds());
}

void ReturnsWidget::searchSale(const QSet<int> &checked) {
    m_sale = SaleRepository::findSale(m_saleIdEdit->text().remove('#').trimmed().toInt());
    if (m_sale && m_sale->pending) m_sale.reset(); // su número cambia al subirla: la devolución quedaría en otra venta
    m_lines.clear();
    m_itemsTable->setRowCount(0);
    m_wholeBtn->setChecked(false);
    m_wholeBtn->setVisible(m_sale.has_value());
    m_saleInfo->show();
    if (!m_sale) {
        m_saleInfo->setText(QObject::tr("returns_sale_not_exist"));
        m_saleInfo->setStyleSheet(QString("color: %1; font-weight: bold;").arg(Theme::color("danger").name()));
        m_saleIdEdit->selectAll();
        return updateAmount();
    }
    m_saleInfo->setStyleSheet(QString());
    m_saleInfo->setText(QObject::tr("returns_sale_days_ago")
                            .arg(m_sale->id).arg(m_sale->timestamp.toString("dd/MM/yyyy HH:mm"))
                            .arg(m_sale->timestamp.date().daysTo(QDate::currentDate())).arg(m_sale->sellerName)
                        + (m_sale->cardReference.isEmpty() ? QString() : "\n" + QObject::tr("returns_refund_in_mercado_pago").arg(m_sale->cardReference))
                        + (m_sale->creditAmount < 0.005 ? QString() : "\n" + QObject::tr("returns_credit_sale").arg(m_sale->creditAmount, 0, 'f', 2).arg(m_sale->customerName)));
    // Se propone reembolsar como pagó; lo mixto, en efectivo.
    m_methodCombo->setCurrentIndex(qMax(0, m_methodCombo->findData(m_sale->paymentMethod)));

    // Un renglón por producto (si se cobró en varios renglones, sumados); "Varios" sin producto no se devuelve.
    for (const SaleItem &it : m_sale->items) {
        if (it.productId <= 0) continue;
        auto line = std::find_if(m_lines.begin(), m_lines.end(), [&](const Line &l) { return l.productId == it.productId; });
        if (line == m_lines.end()) {
            const auto product = ProductRepository::findById(it.productId);
            m_lines.append({it.productId, it.title, 0, 0, product ? product->soldByWeight : ByPiece});
            line = m_lines.end() - 1;
        }
        line->sold += it.quantity;
    }
    const QHash<int, double> returned = SaleRepository::returnedQuantities(m_sale->id);
    const QSignalBlocker block(m_itemsTable); // itemChanged mientras se llena
    m_itemsTable->setRowCount(m_lines.size());
    for (int r = 0; r < m_lines.size(); ++r) {
        Line &l = m_lines[r];
        l.available = qMax(0.0, l.sold - returned.value(l.productId));
        auto *title = new QTableWidgetItem(l.title);
        title->setFlags(Qt::ItemIsEnabled | (l.available > 1e-6 ? Qt::ItemIsUserCheckable : Qt::NoItemFlags));
        title->setCheckState(l.available > 1e-6 && checked.contains(l.productId) ? Qt::Checked : Qt::Unchecked);
        if (l.available <= 1e-6) title->setToolTip(QObject::tr("returns_everything_already_returned"));
        m_itemsTable->setItem(r, 0, title);
        m_itemsTable->setItem(r, 1, new QTableWidgetItem(qtyText(l.sold, l.byWeight)));
        m_itemsTable->setItem(r, 2, new QTableWidgetItem(qtyText(l.available, l.byWeight)));
        // Por peso se captura en kg (la base guarda gramos); de entrada, todo lo que queda.
        l.spin = new QDoubleSpinBox();
        l.spin->setDecimals(l.byWeight ? 3 : 0);
        l.spin->setRange(l.byWeight ? 0.001 : 1, qMax(l.byWeight ? 0.001 : 1.0, l.byWeight ? l.available / 1000 : l.available));
        l.spin->setSingleStep(l.byWeight ? 0.1 : 1);
        l.spin->setValue(l.byWeight ? l.available / 1000 : 1);
        l.spin->setSuffix(unitSuffix(l.byWeight));
        l.spin->setEnabled(title->checkState() == Qt::Checked);
        l.spin->setAccessibleName(QObject::tr("returns_quantity_return").arg(l.title));
        connect(l.spin, &QDoubleSpinBox::valueChanged, this, &ReturnsWidget::updateAmount);
        m_itemsTable->setCellWidget(r, 3, l.spin);
    }
    updateAmount();
    m_barcodeEdit->setFocus();
}

void ReturnsWidget::setWhole(bool on) {
    // Todo marcado y completo, para ver qué se recibe; lo que se registra lo decide cancelSale.
    const QSignalBlocker block(m_itemsTable);
    for (int r = 0; r < m_lines.size(); ++r) {
        Line &l = m_lines[r];
        if (l.available <= 1e-6) continue;
        const QSignalBlocker blockSpin(l.spin);
        m_itemsTable->item(r, 0)->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        l.spin->setEnabled(on);
        if (on) l.spin->setValue(l.spin->maximum());
    }
    m_itemsTable->setEnabled(!on);
    m_barcodeEdit->setEnabled(!on);
    m_wholeBtn->setText(on ? QObject::tr("returns_whole_receipt_selected") : QObject::tr("returns_cancel_whole_receipt"));
    m_registerBtn->setText(on ? QObject::tr("returns_cancel_receipt_ctrl_enter") : QObject::tr("returns_register_return_ctrl_enter"));
    updateAmount();
}

void ReturnsWidget::scanProduct() {
    const QString code = m_barcodeEdit->text().trimmed();
    m_barcodeEdit->clear();
    if (code.isEmpty()) return;
    const auto product = ProductRepository::findByBarcode(code);
    for (int r = 0; product && r < m_lines.size(); ++r) {
        Line &l = m_lines[r];
        if (l.productId != product->id) continue;
        if (l.available <= 1e-6) {
            m_amountError->setText(QObject::tr("returns_all_already_returned").arg(l.title));
            return m_amountError->show();
        }
        if (product->scannedLot > 0) l.lotId = product->scannedLot;
        QTableWidgetItem *item = m_itemsTable->item(r, 0);
        if (item->checkState() == Qt::Checked && !l.byWeight) l.spin->stepUp(); // otra pieza del mismo
        else item->setCheckState(Qt::Checked);
        return;
    }
    m_amountError->setText(!m_sale ? QObject::tr("returns_first_look_up_sale_original")
                           : product ? QObject::tr("returns_not_sale").arg(product->title).arg(m_sale->id)
                                     : QObject::tr("returns_no_product_code"));
    m_amountError->show();
}

bool ReturnsWidget::plan(QVector<ReturnRecord> *returns, QVector<QVector<ReturnRecord>> *rows, QString *error) const {
    const User &me = SessionManager::instance().currentUser();
    const QString chip = m_reasonGroup->checkedButton() ? StoredText::saveReason(m_reasonGroup->checkedButton()->text()) : QString();
    const QString note = m_reasonEdit->text().trimmed();
    ReturnRecord base;
    base.saleId = m_sale->id;
    base.reason = chip.isEmpty() ? note : note.isEmpty() ? chip : chip + " — " + note;
    base.defect = m_typeGroup->checkedId() != 0;
    base.restock = m_destGroup->checkedId() != 0;
    base.refundMethod = m_methodCombo->currentData().toString();
    base.userId = me.id;
    base.sellerName = me.fullName;
    base.timestamp = QDateTime::currentDateTime();
    if (m_wholeBtn->isChecked()) {
        base.productTitle = QObject::tr("returns_whole_receipt");
        base.reason += " — " + StoredText::saveReason(QObject::tr("returns_whole_receipt_canceled")); // al final: Estadísticas agrupa por lo que va antes del guion
        QVector<ReturnRecord> planned;
        if (!SaleRepository::previewCancel(base, &planned, error)) return false;
        returns->append(base);
        rows->append(planned);
        return true;
    }
    QSet<int> covered; // ya entran por la promoción de uno anterior
    for (int r = 0; r < m_lines.size(); ++r) {
        const Line &l = m_lines[r];
        if (m_itemsTable->item(r, 0)->checkState() != Qt::Checked || covered.contains(l.productId)) continue;
        ReturnRecord ret = base;
        ret.productId = l.productId;
        ret.productTitle = l.title;
        ret.lotId = l.lotId;
        ret.quantity = l.byWeight ? l.spin->value() * 1000 : l.spin->value();
        QVector<ReturnRecord> planned;
        if (!SaleRepository::previewReturn(ret, &planned, error)) return false;
        for (const ReturnRecord &p : planned) covered.insert(p.productId);
        returns->append(ret);
        rows->append(planned);
    }
    return true;
}

void ReturnsWidget::updateAmount() {
    QVector<ReturnRecord> returns;
    QVector<QVector<ReturnRecord>> rows;
    QString error;
    const bool ok = m_sale && plan(&returns, &rows, &error);
    double refund = 0;
    for (const auto &planned : rows)
        for (const ReturnRecord &r : planned) refund += r.refund;
    m_amountLabel->setText(QString("$%1").arg(ok ? refund : 0, 0, 'f', 2));
    m_amountError->setText(error);
    m_amountError->setVisible(!error.isEmpty());
}

void ReturnsWidget::registerReturn() {
    if (!m_sale) return void(QMessageBox::warning(this, QObject::tr("common_missing_information"), QObject::tr("returns_first_look_up_sale_original")));
    QVector<ReturnRecord> returns;
    QVector<QVector<ReturnRecord>> rows;
    QString error;
    if (!plan(&returns, &rows, &error))
        return void(QMessageBox::warning(this, QObject::tr("returns_return_title"), QObject::tr("returns_return_not_recorded").arg(error)));
    if (returns.isEmpty())
        return void(QMessageBox::warning(this, QObject::tr("common_missing_information"), QObject::tr("returns_check_products_being_returned")));
    if (!m_reasonGroup->checkedButton() && m_reasonEdit->text().trimmed().isEmpty())
        return void(QMessageBox::warning(this, QObject::tr("common_missing_information"), QObject::tr("returns_enter_reason_return")));
    const bool whole = m_wholeBtn->isChecked();
    if (whole) {
        double total = 0;
        QStringList list;
        for (const ReturnRecord &r : std::as_const(rows.first())) {
            total += r.refund;
            const auto line = std::find_if(m_lines.cbegin(), m_lines.cend(), [&](const Line &l) { return l.productId == r.productId; });
            list << QString("• %1: %2").arg(r.productTitle, qtyText(r.quantity, line != m_lines.cend() ? line->byWeight : ByPiece));
        }
        if (QMessageBox::question(this, QObject::tr("returns_cancel_whole_receipt"),
                                  QObject::tr("returns_cancel_receipt_cannot_undone_collect")
                                      .arg(QString::number(m_sale->id), list.mid(0, 15).join('\n') + (list.size() > 15 ? "\n…" : ""),
                                           QString::number(total, 'f', 2), m_methodCombo->currentText())) != QMessageBox::Yes)
            return;
    }
    // NxM de categoría: entran productos que no se marcaron; que el cajero los tenga en la mano antes de registrar.
    QStringList extra;
    for (int i = 0; !whole && i < returns.size(); ++i)
        for (const ReturnRecord &r : rows[i])
            if (r.productId != returns[i].productId) extra << QString("• %1 ×%2").arg(r.productTitle).arg(r.quantity, 0, 'g', 6);
    if (!extra.isEmpty()
        && QMessageBox::question(this, QObject::tr("returns_whole_promotion"),
                                 QObject::tr("returns_some_products_part_promotion_returned")
                                     .arg(extra.join("\n"))) != QMessageBox::Yes)
        return;
    if (!Authorization::request(this, Perm::Devoluciones, whole ? QObject::tr("returns_cancel_whole_receipt_value").arg(m_sale->id) : QObject::tr("returns_record_return")))
        return;
    const bool voucher = m_methodCombo->currentData().toString() == "vale";
    if (voucher && !Authorization::request(this, Perm::ValesDevolucion, QObject::tr("returns_refund_store_voucher"))) return;
    // Con vale: uno solo por todo lo que sí se registró, en pesos y sobre cualquier producto (es dinero del cliente).
    const auto issueVoucher = [this, voucher](double amount) -> QString {
        if (!voucher || amount <= 0) return QString();
        const QVector<Voucher> v = PromotionRepository::createVouchers(1, false, amount, true);
        if (v.isEmpty()) return QObject::tr("returns_voucher_could_not_created_refund").arg(amount, 0, 'f', 2);
        TicketPrinter::printVouchers(v, StoreConfigRepository::load(), this);
        return QObject::tr("returns_store_voucher").arg(v.first().code).arg(amount, 0, 'f', 2);
    };

    // Lo reembolsado en efectivo queda como salida de caja.
    const auto takeCash = [this](double amount) {
        if (amount > 0 && m_methodCombo->currentData().toString() == "efectivo") CashCutWidget::popDrawer(this);
    };

    // Cada producto en su transacción: si uno falla, los anteriores ya quedaron y se dice cuáles.
    double refund = 0, credited = 0; // lo que se entrega, y lo que baja de lo que debe por ser una venta fiada
    QStringList done;
    for (ReturnRecord &ret : returns) {
        QVector<ReturnRecord> saved;
        if (!(whole ? SaleRepository::cancelSale(ret, &saved, &error) : SaleRepository::createReturn(ret, &error, &saved))) {
            takeCash(refund); // lo de los anteriores
            QMessageBox::warning(this, QObject::tr("returns_return_title"),
                                 (done.isEmpty() ? QString() : QObject::tr("returns_registered_refund").arg(done.join(", ")).arg(refund, 0, 'f', 2))
                                     + QObject::tr("returns_not_registered").arg(ret.productTitle, error) + issueVoucher(refund));
            searchSale();
            return refreshHistory();
        }
        if (whole) TelegramService::notifySaleCancelled(saved);
        for (const ReturnRecord &r : saved) {
            if (!whole) TelegramService::notifyReturn(r); // si el admin lo pidió, por Telegram; siempre queda en su log
            refund += r.refund - r.credited;
            credited += r.credited;
            done << r.productTitle;
        }
    }
    takeCash(refund);
    if (whole) { // el ticket otra vez, ya como cancelado
        Sale cancelled = *m_sale;
        SaleRepository::loadCancellation(cancelled);
        RestaurantRepository::loadTable(cancelled);
        TicketPrinter::printSaleTicket(cancelled, StoreConfigRepository::load(), this);
    }
    QMessageBox::information(this, QObject::tr("common_done"), (whole ? QObject::tr("returns_receipt_fully_canceled_refund_customer")
                                                                    : QObject::tr("returns_return_registered_refund_customer"))
                                                             .arg(refund, 0, 'f', 2).arg(m_methodCombo->currentText())
                                 + (credited < 0.005 ? QString() : "\n" + QObject::tr("returns_credited").arg(credited, 0, 'f', 2)) + issueVoucher(refund));
    clearForm();
    refreshHistory();
}

void ReturnsWidget::clearForm() {
    m_sale.reset();
    m_lines.clear();
    m_itemsTable->setRowCount(0);
    m_wholeBtn->setChecked(false);
    m_wholeBtn->hide();
    m_saleIdEdit->clear();
    m_saleInfo->hide();
    m_barcodeEdit->clear();
    m_typeGroup->button(1)->setChecked(true);
    m_destGroup->button(1)->setChecked(true);
    m_methodCombo->setCurrentIndex(0);
    if (QAbstractButton *b = m_reasonGroup->checkedButton()) { // excluyente no deja desmarcar: se apaga un momento
        m_reasonGroup->setExclusive(false);
        b->setChecked(false);
        m_reasonGroup->setExclusive(true);
    }
    m_reasonEdit->clear();
    syncReasons();
    updateAmount();
    m_saleIdEdit->setFocus();
}

void ReturnsWidget::syncReasons() {
    const bool restock = m_destGroup->checkedId() != 0;
    m_reasonGroup->button(0)->setVisible(!restock); // caducado
    m_reasonGroup->button(1)->setVisible(!restock); // dañado
    m_reasonGroup->button(2)->setVisible(restock);  // error de cobro
    if (QAbstractButton *b = m_reasonGroup->checkedButton(); b && b->isHidden()) { // excluyente no deja desmarcar: se apaga un momento
        m_reasonGroup->setExclusive(false);
        b->setChecked(false);
        m_reasonGroup->setExclusive(true);
    }
}

void ReturnsWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    refreshHistory(); // también las registradas desde el teléfono o en otra caja
    m_saleIdEdit->setFocus();
}

void ReturnsWidget::refreshHistory() {
    const QVector<ReturnRecord> all = SaleRepository::allReturns();
    QHash<int, SaleUnit> byWeight;
    for (const Product &p : ProductRepository::all(false)) byWeight.insert(p.id, p.soldByWeight);

    const QDate today = QDate::currentDate();
    int todayCount = 0, pending = 0;
    double todayAmount = 0;
    for (const ReturnRecord &r : all) {
        if (r.timestamp.date() == today) ++todayCount, todayAmount += r.refund;
        if (!r.adminNotified) ++pending;
    }
    m_todayCount->setText(QString::number(todayCount));
    m_todayAmount->setText(QString("$%1").arg(todayAmount, 0, 'f', 2));
    m_pendingCount->setText(QString::number(pending));
    m_pendingCount->setStyleSheet(pending ? QString("color: %1;").arg(Theme::color("warning").name()) : QString());

    const int range = m_rangeCombo->currentData().toInt(); // días hacia atrás; -1 = todo
    const QString search = m_searchEdit->text().trimmed().remove('#');
    const int filter = m_filterCombo->currentIndex();     // 0 todas, 1 stock, 2 merma, 3 pendientes
    QVector<ReturnRecord> shown;
    for (const ReturnRecord &r : all) {
        if (range >= 0 && r.timestamp.date().daysTo(today) > range) continue;
        if ((filter == 1 && !r.restock) || (filter == 2 && r.restock) || (filter == 3 && r.adminNotified)) continue;
        if (!search.isEmpty() && QString::number(r.saleId) != search && !r.productTitle.contains(search, Qt::CaseInsensitive)
            && !r.sellerName.contains(search, Qt::CaseInsensitive) && !StoredText::showReason(r.reason).contains(search, Qt::CaseInsensitive))
            continue;
        shown << r;
    }

    m_historyTable->setRowCount(0); // quita también los botones Reenviar
    m_historyTable->setRowCount(shown.size());
    for (int i = 0; i < shown.size(); ++i) {
        const ReturnRecord &r = shown[i];
        m_historyTable->setItem(i, 0, new QTableWidgetItem(r.timestamp.toString("dd/MM/yyyy HH:mm")));
        auto *product = new QTableWidgetItem(QString("%1 (#%2)").arg(r.productTitle).arg(r.saleId));
        product->setToolTip(StoredText::showReason(r.reason));
        m_historyTable->setItem(i, 1, product);
        m_historyTable->setItem(i, 2, new QTableWidgetItem(qtyText(r.quantity, byWeight.value(r.productId))));
        m_historyTable->setItem(i, 3, new QTableWidgetItem(r.sellerName));
        auto *amount = new QTableWidgetItem(r.refund > 0 ? QString("$%1").arg(r.refund, 0, 'f', 2) : QString("—")); // las de antes no lo guardaban
        amount->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_historyTable->setItem(i, 4, amount);
        auto *dest = new QTableWidgetItem(r.restock ? QObject::tr("returns_stock") : QObject::tr("returns_waste"));
        dest->setForeground(Theme::color(r.restock ? "accent-text" : "danger"));
        m_historyTable->setItem(i, 5, dest);
        if (r.adminNotified) {
            m_historyTable->setItem(i, 6, new QTableWidgetItem(QObject::tr("returns_yes")));
            continue;
        }
        auto *cell = new QWidget();
        auto *row = new QHBoxLayout(cell);
        row->setContentsMargins(4, 2, 4, 2);
        auto *pill = new QLabel(QObject::tr("common_pending"));
        pill->setStyleSheet(QString("color: %1; font-weight: bold;").arg(Theme::color("warning").name()));
        auto *resend = new QPushButton(QObject::tr("returns_resend"));
        resend->setObjectName("small");
        resend->setCursor(Qt::PointingHandCursor);
        row->addWidget(pill);
        row->addWidget(resend);
        m_historyTable->setCellWidget(i, 6, cell);
        connect(resend, &QPushButton::clicked, this, [this, r] {
            TelegramService::notifyReturn(r);
            QMetaObject::invokeMethod(this, &ReturnsWidget::refreshHistory, Qt::QueuedConnection); // no borrar el botón mientras se pulsa
        });
    }
}
