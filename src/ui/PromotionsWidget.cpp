#include "include/Theme.h"
#include "include/Authorization.h"
#include "include/PromotionsWidget.h"
#include "../database/include/PromotionRepository.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../services/include/SessionManager.h"
#include "../services/include/TicketPrinter.h"
#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QDateEdit>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

static QTableWidget *makeTable(const QStringList &headers) {
    auto *t = new QTableWidget(0, headers.size());
    t->setHorizontalHeaderLabels(headers);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->horizontalHeader()->setStretchLastSection(true);
    t->verticalHeader()->hide();
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    return t;
}

PromotionsWidget::PromotionsWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    auto *title = new QLabel(QObject::tr("common_promotions"));
    title->setObjectName("pageTitle");
    layout->addWidget(title);
    auto *tabs = new QTabWidget();
    tabs->addTab(buildPromotionsPage(), QObject::tr("promotions_automatic_promotions"));
    tabs->addTab(buildVouchersPage(), QObject::tr("promotions_grocery_vouchers"));
    layout->addWidget(tabs, 1);
}

QWidget *PromotionsWidget::buildPromotionsPage() {
    auto *page = new QWidget();
    auto *layout = new QVBoxLayout(page);
    m_modeLabel = new QLabel();
    m_modeLabel->setObjectName("panelTitle");
    layout->addWidget(m_modeLabel);

    auto *form = m_promoForm = new QFormLayout();
    m_nameEdit = new QLineEdit();
    m_nameEdit->setPlaceholderText(QObject::tr("promotions_e_g_2_1_dairy"));
    m_targetCombo = new QComboBox();
    m_targetCombo->setCursor(Qt::PointingHandCursor);
    m_targetCombo->addItems({QObject::tr("promotions_one_product"), QObject::tr("promotions_one_category")});
    // Igual que la búsqueda de productos compuestos: se escribe o se escanea y se elige de las sugerencias.
    m_productSearch = new QLineEdit();
    m_productSearch->setPlaceholderText(QObject::tr("promotions_search_name_barcode"));
    m_productSearch->addAction(Theme::icon("search"), QLineEdit::LeadingPosition);
    m_productSearch->setClearButtonEnabled(true);
    m_productSearch->setAccessibleName(QObject::tr("promotions_search_promotion_product"));
    auto *completer = new QCompleter(new QStandardItemModel(this), this);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setFilterMode(Qt::MatchContains); // el texto lleva el código: también encuentra por código
    completer->setMaxVisibleItems(10);
    Theme::stylePopup(completer);
    m_productSearch->setCompleter(completer);
    m_categoryCombo = new QComboBox();
    m_categoryCombo->setCursor(Qt::PointingHandCursor);
    m_kindCombo = new QComboBox();
    m_kindCombo->setCursor(Qt::PointingHandCursor);
    m_kindCombo->addItem(QObject::tr("promotions_off"), "porcentaje");
    m_kindCombo->addItem(QObject::tr("promotions_buy_n_pay_m_hint"), "nxm");
    m_percentSpin = new QDoubleSpinBox();
    m_percentSpin->setCursor(Qt::PointingHandCursor);
    m_percentSpin->setRange(0.1, 100);
    m_percentSpin->setDecimals(1);
    m_percentSpin->setSuffix(" %");
    m_buySpin = new QSpinBox();
    m_buySpin->setCursor(Qt::PointingHandCursor);
    m_buySpin->setRange(2, 99);
    m_buySpin->setPrefix(QObject::tr("promotions_buy"));
    m_paySpin = new QSpinBox();
    m_paySpin->setCursor(Qt::PointingHandCursor);
    m_paySpin->setRange(1, 98);
    m_paySpin->setPrefix(QObject::tr("promotions_pay"));
    // Siempre se lleva al menos una más de las que se pagan: al mover un campo, el otro se recorre si hace falta.
    for (QSpinBox *b : {m_buySpin, m_paySpin}) b->setKeyboardTracking(false); // al terminar de escribir, no en el "2" de "20"
    connect(m_paySpin, &QSpinBox::valueChanged, this, [this](int pay) { if (m_buySpin->value() <= pay) m_buySpin->setValue(pay + 1); });
    connect(m_buySpin, &QSpinBox::valueChanged, this, [this](int buy) { if (m_paySpin->value() >= buy) m_paySpin->setValue(buy - 1); });
    m_nxmRow = new QHBoxLayout();
    m_nxmRow->addWidget(m_buySpin);
    m_nxmRow->addWidget(m_paySpin);
    m_startEdit = new QDateEdit();
    m_startEdit->setCursor(Qt::PointingHandCursor);
    m_endEdit = new QDateEdit();
    m_endEdit->setCursor(Qt::PointingHandCursor);
    for (QDateEdit *d : {m_startEdit, m_endEdit}) {
        d->setCalendarPopup(true);
        d->setDisplayFormat("dd/MM/yyyy");
    }
    auto *dates = new QHBoxLayout();
    dates->addWidget(m_startEdit);
    dates->addWidget(new QLabel(QObject::tr("common_to")));
    dates->addWidget(m_endEdit);
    form->addRow(QObject::tr("common_name_label"), m_nameEdit);
    form->addRow(QObject::tr("promotions_applies_label"), m_targetCombo);
    form->addRow(QObject::tr("promotions_product"), m_productSearch);
    form->addRow(QObject::tr("common_category_label"), m_categoryCombo);
    form->addRow(QObject::tr("promotions_type"), m_kindCombo);
    form->addRow(QObject::tr("common_discount"), m_percentSpin);
    form->addRow(QObject::tr("promotions_buy_n_pay_m"), m_nxmRow);
    form->addRow(QObject::tr("promotions_valid_label"), dates);
    layout->addLayout(form);
    auto *hint = Theme::help(QObject::tr("promotions_brief"), QObject::tr("promotions_applied_automatically_sales_active_product"));
    layout->addWidget(hint);

    auto *btnRow = new QHBoxLayout();
    auto *newBtn = new QPushButton(Theme::icon("plus"), QObject::tr("promotions_new"));
    auto *deleteBtn = new QPushButton(Theme::icon("trash"), QObject::tr("common_delete"));
    auto *saveBtn = new QPushButton(Theme::icon("device-floppy-w"), QObject::tr("promotions_save_promotion"));
    saveBtn->setObjectName("primary");
    btnRow->addWidget(newBtn);
    btnRow->addStretch();
    btnRow->addWidget(deleteBtn);
    btnRow->addWidget(saveBtn);
    layout->addLayout(btnRow);

    m_promoTable = makeTable({QObject::tr("common_name"), QObject::tr("promotions_applies"), QObject::tr("promotions_promotion"), QObject::tr("promotions_valid"), QObject::tr("common_status")});
    Theme::makeDelete(deleteBtn, m_promoTable); // Supr con la lista de promociones (no en la de vales)
    m_promoTable->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(m_promoTable, 1);

    connect(m_targetCombo, &QComboBox::currentIndexChanged, this, &PromotionsWidget::updateKind);
    connect(m_kindCombo, &QComboBox::currentIndexChanged, this, &PromotionsWidget::updateKind);
    // Enter (o el escáner) con un solo producto que coincida: queda escrito completo, como si se hubiera elegido.
    connect(m_productSearch, &QLineEdit::returnPressed, this, [this] {
        if (const int id = typedProduct(); id > 0) m_productSearch->setText(productText(id));
    });
    connect(newBtn, &QPushButton::clicked, this, &PromotionsWidget::clearForm);
    connect(saveBtn, &QPushButton::clicked, this, &PromotionsWidget::onSave);
    connect(deleteBtn, &QPushButton::clicked, this, &PromotionsWidget::onDelete);
    connect(m_promoTable, &QTableWidget::itemSelectionChanged, this, [this] {
        const int row = m_promoTable->currentRow();
        if (row < 0 || row >= m_promotions.size() || m_promoTable->selectedItems().isEmpty()) return;
        const Promotion &p = m_promotions[row];
        m_editingId = p.id;
        m_nameEdit->setText(p.name);
        m_targetCombo->setCurrentIndex(p.productId > 0 ? 0 : 1);
        m_productSearch->setText(p.productId > 0 ? productText(p.productId) : QString());
        m_categoryCombo->setCurrentText(p.category);
        m_kindCombo->setCurrentIndex(m_kindCombo->findData(p.kind));
        if (p.kind == "porcentaje") m_percentSpin->setValue(p.percent);
        else {
            m_buySpin->setValue(p.buy);
            m_paySpin->setValue(p.pay);
        }
        m_startEdit->setDate(p.start);
        m_endEdit->setDate(p.end);
        m_modeLabel->setText(QObject::tr("common_editing") + p.name);
    });
    return page;
}

QWidget *PromotionsWidget::buildVouchersPage() {
    auto *page = new QWidget();
    auto *layout = new QVBoxLayout(page);
    auto *form = new QFormLayout();
    m_countSpin = new QSpinBox();
    m_countSpin->setCursor(Qt::PointingHandCursor);
    m_countSpin->setRange(1, 500);
    m_voucherKindCombo = new QComboBox();
    m_voucherKindCombo->setCursor(Qt::PointingHandCursor);
    m_voucherKindCombo->addItems({QObject::tr("promotions_amount_pesos"), QObject::tr("promotions_receipt")});
    m_valueSpin = new QDoubleSpinBox();
    m_valueSpin->setCursor(Qt::PointingHandCursor);
    m_valueSpin->setRange(1, 99999);
    m_valueSpin->setDecimals(2);
    m_valueSpin->setValue(50);
    m_stackableCheck = new QCheckBox(QObject::tr("promotions_stackable_other_offers_otherwise_items"));
    m_stackableCheck->setCursor(Qt::PointingHandCursor);
    form->addRow(QObject::tr("promotions_number_vouchers"), m_countSpin);
    form->addRow(QObject::tr("promotions_type"), m_voucherKindCombo);
    form->addRow(QObject::tr("promotions_value_label"), m_valueSpin);
    form->addRow(QString(), m_stackableCheck);
    layout->addLayout(form);
    auto *hint = Theme::help(QObject::tr("promotions_vouchers_brief"), QObject::tr("promotions_each_voucher_random_single_use"));
    layout->addWidget(hint);

    auto *btnRow = new QHBoxLayout();
    auto *reprintBtn = new QPushButton(Theme::icon("printer"), QObject::tr("promotions_reprint_selected"));
    auto *createBtn = new QPushButton(QObject::tr("promotions_generate_print"));
    createBtn->setObjectName("primary");
    btnRow->addWidget(reprintBtn);
    btnRow->addStretch();
    btnRow->addWidget(createBtn);
    layout->addLayout(btnRow);

    m_voucherTable = makeTable({QObject::tr("promotions_code"), QObject::tr("promotions_value"), QObject::tr("promotions_stackable"), QObject::tr("promotions_created"), QObject::tr("promotions_used")});
    m_voucherTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    layout->addWidget(m_voucherTable, 1);

    connect(m_voucherKindCombo, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_valueSpin->setRange(1, i == 1 ? 100 : 99999);
        m_valueSpin->setPrefix(i == 1 ? QString() : "$ ");
        m_valueSpin->setSuffix(i == 1 ? " %" : QString());
    });
    m_valueSpin->setPrefix("$ ");
    connect(createBtn, &QPushButton::clicked, this, &PromotionsWidget::onCreateVouchers);
    connect(reprintBtn, &QPushButton::clicked, this, &PromotionsWidget::onReprint);
    return page;
}

void PromotionsWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    const QString category = m_categoryCombo->currentText();
    auto *model = static_cast<QStandardItemModel *>(m_productSearch->completer()->model());
    model->clear();
    for (const Product &p : ProductRepository::all()) {
        auto *item = new QStandardItem(p.barcode.isEmpty() ? p.title : p.title + "  —  " + p.barcode);
        item->setData(p.id, Qt::UserRole);
        model->appendRow(item);
    }
    m_categoryCombo->clear();
    m_categoryCombo->addItems(ProductRepository::categories());
    m_categoryCombo->setCurrentText(category);
    if (m_editingId < 0 && m_nameEdit->text().isEmpty()) clearForm();
    refreshPromotions();
    refreshVouchers();
}

void PromotionsWidget::updateKind() {
    // Solo se ve la fila que aplica: con las dos a la vista no queda claro cuál cuenta.
    const bool product = m_targetCombo->currentIndex() == 0;
    m_promoForm->setRowVisible(m_productSearch, product);
    m_promoForm->setRowVisible(m_categoryCombo, !product);
    const bool percent = m_kindCombo->currentData() == "porcentaje";
    m_promoForm->setRowVisible(m_percentSpin, percent);
    m_promoForm->setRowVisible(m_nxmRow, !percent);
}

void PromotionsWidget::clearForm() {
    m_editingId = -1;
    m_nameEdit->clear();
    m_productSearch->clear();
    m_categoryCombo->setCurrentIndex(-1); // sin categoría elegida: hay que escogerla
    m_percentSpin->setValue(10);
    m_buySpin->setValue(2);
    m_paySpin->setValue(1);
    m_startEdit->setDate(QDate::currentDate());
    m_endEdit->setDate(QDate::currentDate().addMonths(1));
    m_modeLabel->setText(QObject::tr("promotions_new_promotion"));
    m_promoTable->clearSelection();
    updateKind();
}

// Escrito a mano o escaneado sin elegir de la lista: código exacto, texto exacto o el único que lo contenga.
int PromotionsWidget::typedProduct() const {
    const QString term = m_productSearch->text().trimmed();
    if (term.isEmpty()) return -1;
    if (const auto byCode = ProductRepository::findByBarcode(term)) return byCode->id;
    const QAbstractItemModel *model = m_productSearch->completer()->model();
    int found = -1, matches = 0;
    for (int i = 0; i < model->rowCount(); ++i) {
        const QString text = model->index(i, 0).data().toString();
        const int id = model->index(i, 0).data(Qt::UserRole).toInt();
        if (text.compare(term, Qt::CaseInsensitive) == 0) return id;
        if (text.contains(term, Qt::CaseInsensitive)) { found = id; ++matches; }
    }
    return matches == 1 ? found : -1;
}

// El texto con que sale el producto en las sugerencias (nombre y código).
QString PromotionsWidget::productText(int id) const {
    const QAbstractItemModel *model = m_productSearch->completer()->model();
    for (int i = 0; i < model->rowCount(); ++i)
        if (model->index(i, 0).data(Qt::UserRole).toInt() == id) return model->index(i, 0).data().toString();
    return QString();
}

void PromotionsWidget::onSave() {
    Promotion p;
    p.id = m_editingId;
    p.name = m_nameEdit->text();
    if (m_targetCombo->currentIndex() == 0) {
        p.productId = typedProduct();
    } else {
        p.category = m_categoryCombo->currentText();
    }
    p.kind = m_kindCombo->currentData().toString();
    p.percent = m_percentSpin->value();
    p.buy = m_buySpin->value();
    p.pay = m_paySpin->value();
    p.start = m_startEdit->date();
    p.end = m_endEdit->date();
    if (const QString error = PromotionRepository::validate(p); !error.isEmpty())
        return void(QMessageBox::warning(this, QObject::tr("common_check_data"), error));
    if (!Authorization::request(this, Perm::Promociones, QObject::tr("promotions_auth_save"))) return;
    if (!PromotionRepository::save(p))
        return void(QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("promotions_could_not_save_promotion")));
    refreshPromotions();
    clearForm();
}

void PromotionsWidget::onDelete() {
    const int row = m_promoTable->currentRow();
    if (row < 0 || row >= m_promotions.size() || m_promoTable->selectedItems().isEmpty()) return;
    const Promotion p = m_promotions[row];
    if (!Theme::confirmDelete(this, QObject::tr("promotions_delete_promotion"), QObject::tr("common_delete_value").arg(p.name))) return;
    if (!Authorization::request(this, Perm::Promociones, QObject::tr("promotions_auth_delete"))) return;
    if (!PromotionRepository::remove(p.id, SessionManager::instance().currentUser()))
        QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("promotions_could_not_delete_promotion"));
    refreshPromotions();
    clearForm();
}

void PromotionsWidget::refreshPromotions() {
    m_promotions = PromotionRepository::all();
    const QDate today = QDate::currentDate();
    m_promoTable->setRowCount(m_promotions.size());
    for (int i = 0; i < m_promotions.size(); ++i) {
        const Promotion &p = m_promotions[i];
        const auto product = p.productId > 0 ? ProductRepository::findById(p.productId) : std::nullopt;
        const QString target = p.productId > 0 ? (product ? product->title : QObject::tr("promotions_deleted_product")) : QObject::tr("promotions_category") + p.category;
        m_promoTable->setItem(i, 0, new QTableWidgetItem(p.name));
        m_promoTable->setItem(i, 1, new QTableWidgetItem(target));
        m_promoTable->setItem(i, 2, new QTableWidgetItem(p.kind == "porcentaje" ? QString::number(p.percent, 'g', 4) + " %"
                                                                                : QString("%1x%2").arg(p.buy).arg(p.pay)));
        m_promoTable->setItem(i, 3, new QTableWidgetItem(p.start.toString("dd/MM/yyyy") + " – " + p.end.toString("dd/MM/yyyy")));
        m_promoTable->setItem(i, 4, new QTableWidgetItem(today < p.start ? QObject::tr("promotions_scheduled") : today > p.end ? QObject::tr("promotions_ended") : QObject::tr("promotions_active")));
    }
}

void PromotionsWidget::onCreateVouchers() {
    if (!Authorization::request(this, Perm::Promociones, QObject::tr("promotions_create_vouchers"))) return;
    const bool percent = m_voucherKindCombo->currentIndex() == 1;
    const QVector<Voucher> created = PromotionRepository::createVouchers(m_countSpin->value(), percent, m_valueSpin->value(), m_stackableCheck->isChecked());
    if (created.isEmpty())
        return void(QMessageBox::critical(this, QObject::tr("common_error"), QObject::tr("promotions_could_not_create_vouchers_check")));
    refreshVouchers();
    TicketPrinter::printVouchers(created, StoreConfigRepository::load(), this);
}

void PromotionsWidget::onReprint() {
    QVector<Voucher> selected;
    for (const QModelIndex &index : m_voucherTable->selectionModel()->selectedRows())
        if (index.row() < m_vouchers.size() && !m_vouchers[index.row()].usedAt.isValid()) selected << m_vouchers[index.row()];
    if (selected.isEmpty())
        return void(QMessageBox::information(this, QObject::tr("common_vouchers"), QObject::tr("promotions_select_unused_vouchers_want_reprint")));
    TicketPrinter::printVouchers(selected, StoreConfigRepository::load(), this);
}

void PromotionsWidget::refreshVouchers() {
    m_vouchers = PromotionRepository::allVouchers();
    m_voucherTable->setRowCount(m_vouchers.size());
    for (int i = 0; i < m_vouchers.size(); ++i) {
        const Voucher &v = m_vouchers[i];
        m_voucherTable->setItem(i, 0, new QTableWidgetItem(v.code));
        m_voucherTable->setItem(i, 1, new QTableWidgetItem(v.percent ? QString::number(v.value, 'g', 4) + " %" : "$" + QString::number(v.value, 'f', 2)));
        m_voucherTable->setItem(i, 2, new QTableWidgetItem(v.stackable ? QObject::tr("common_yes") : QObject::tr("common_no")));
        m_voucherTable->setItem(i, 3, new QTableWidgetItem(v.createdAt.toString("dd/MM/yyyy HH:mm")));
        m_voucherTable->setItem(i, 4, new QTableWidgetItem(v.usedAt.isValid() ? v.usedAt.toString("dd/MM/yyyy HH:mm") : QObject::tr("promotions_unused")));
    }
}
