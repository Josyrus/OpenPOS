#include "include/SaleSearchDialog.h"
#include "include/Theme.h"
#include "../database/include/SaleRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QComboBox>
#include <QTableWidget>
#include <QHeaderView>
#include <QPushButton>
#include <QLabel>
#include <algorithm>

QString SaleSearchDialog::paymentLabel(const QString &method) {
    if (method == "tarjeta") return QObject::tr("common_card");
    if (method == "transferencia") return QObject::tr("settings_transfer");
    if (method == "vales") return QObject::tr("common_vouchers");
    if (method == "fiado") return QObject::tr("common_credit");
    if (method == "mixto") return QObject::tr("common_mixed");
    return QObject::tr("common_cash_method");
}

static QTableWidget *table(const QStringList &headers, int stretch) {
    auto *t = new QTableWidget(0, headers.size());
    t->setHorizontalHeaderLabels(headers);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->horizontalHeader()->setSectionResizeMode(stretch, QHeaderView::Stretch);
    t->verticalHeader()->hide();
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    return t;
}

SaleSearchDialog::SaleSearchDialog(QWidget *parent, bool reprint) : QDialog(parent), m_reprint(reprint) {
    setWindowTitle(reprint ? QObject::tr("sale_search_reprint_receipt") : QObject::tr("sale_search_find_sale"));
    resize(900, 620);
    auto *layout = new QVBoxLayout(this);

    auto *filters = new QHBoxLayout();
    m_searchEdit = new QLineEdit();
    m_searchEdit->setPlaceholderText(QObject::tr("sale_search_ticket_no_product_cashier_customer"));
    m_searchEdit->addAction(Theme::icon("search"), QLineEdit::LeadingPosition);
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setAccessibleName(QObject::tr("sale_search_find_sale"));
    m_rangeCombo = new QComboBox();
    m_rangeCombo->setCursor(Qt::PointingHandCursor);
    m_rangeCombo->setAccessibleName(QObject::tr("common_period"));
    m_rangeCombo->addItem(QObject::tr("common_today"), 0);
    m_rangeCombo->addItem(QObject::tr("common_last_7_days"), 6);
    m_rangeCombo->addItem(QObject::tr("common_last_30_days"), 29);
    m_rangeCombo->addItem(QObject::tr("sale_search_last_90_days"), 89);
    m_rangeCombo->addItem(QObject::tr("sale_search_last_year"), 364);
    m_rangeCombo->setCurrentIndex(2);
    filters->addWidget(m_searchEdit, 1);
    filters->addWidget(Theme::filterMark());
    filters->addWidget(m_rangeCombo);
    layout->addLayout(filters);

    m_salesTable = table({QObject::tr("common_number_abbr"), QObject::tr("common_date"), QObject::tr("common_cashier"), QObject::tr("common_customer"),
                          QObject::tr("common_products"), QObject::tr("common_total"), QObject::tr("common_payment")}, 4);
    m_salesTable->setAccessibleName(QObject::tr("returns_sales"));
    layout->addWidget(m_salesTable, 3);

    auto *itemsTitle = new QLabel(reprint ? QObject::tr("common_products_sale") : QObject::tr("sale_search_check_products_being_returned"));
    itemsTitle->setObjectName("hint");
    layout->addWidget(itemsTitle);
    m_itemsTable = table({QObject::tr("common_product"), QObject::tr("common_quantity"), QObject::tr("common_paid")}, 0);
    m_itemsTable->setAccessibleName(QObject::tr("common_products_sale"));
    m_itemsTable->setObjectName("checkTable");
    layout->addWidget(m_itemsTable, 2);

    auto *buttons = new QHBoxLayout();
    buttons->addStretch();
    auto *cancel = new QPushButton(QObject::tr("common_cancel"));
    cancel->setCursor(Qt::PointingHandCursor);
    m_useBtn = new QPushButton(reprint ? QObject::tr("sale_search_reprint") : QObject::tr("sale_search_use_sale"));
    m_useBtn->setObjectName("primary");
    m_useBtn->setCursor(Qt::PointingHandCursor);
    m_useBtn->setDefault(true);
    m_useBtn->setEnabled(false);
    if (reprint) {
        const StoreConfig cfg = StoreConfigRepository::load();
        m_restaurant = cfg.restaurant;
        m_prepCategories = cfg.prepCategories;
    }
    m_barBtn = new QPushButton(Theme::icon("tools-kitchen"), QObject::tr("sale_search_reprint_bar_order"));
    m_barBtn->setCursor(Qt::PointingHandCursor);
    m_barBtn->setAutoDefault(false);
    m_barBtn->setEnabled(false);
    buttons->addWidget(m_barBtn);
    if (!m_restaurant && m_prepCategories.isEmpty()) m_barBtn->hide();
    buttons->addWidget(cancel);
    buttons->addWidget(m_useBtn);
    layout->addLayout(buttons);

    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_useBtn, &QPushButton::clicked, this, &SaleSearchDialog::accept);
    connect(m_barBtn, &QPushButton::clicked, this, [this] { m_barOrder = true; accept(); });
    connect(m_searchEdit, &QLineEdit::textChanged, this, &SaleSearchDialog::filter);
    connect(m_rangeCombo, &QComboBox::currentIndexChanged, this, &SaleSearchDialog::load);
    connect(m_salesTable, &QTableWidget::itemSelectionChanged, this, &SaleSearchDialog::showItems);
    connect(m_salesTable, &QTableWidget::cellDoubleClicked, this, &SaleSearchDialog::accept);
    load();
    m_searchEdit->setFocus();
}

void SaleSearchDialog::load() {
    const int days = m_rangeCombo->currentData().toInt();
    m_sales = SaleRepository::salesSince(QDateTime(QDate::currentDate().addDays(-days), QTime(0, 0)));
    filter();
}

void SaleSearchDialog::filter() {
    const QString text = m_searchEdit->text().trimmed().remove('#');
    m_shown.clear();
    for (int i = 0; i < m_sales.size(); ++i) {
        const Sale &s = m_sales[i];
        bool match = text.isEmpty() || QString::number(s.id) == text || s.sellerName.contains(text, Qt::CaseInsensitive)
                     || s.customerName.contains(text, Qt::CaseInsensitive);
        for (const SaleItem &it : s.items) match = match || it.title.contains(text, Qt::CaseInsensitive);
        if (match) m_shown << i;
    }
    m_salesTable->setRowCount(m_shown.size());
    for (int row = 0; row < m_shown.size(); ++row) {
        const Sale &s = m_sales[m_shown[row]];
        QStringList titles;
        for (const SaleItem &it : s.items) titles << it.title;
        auto *id = new QTableWidgetItem(QString("#%1").arg(s.id));
        m_salesTable->setItem(row, 0, id);
        m_salesTable->setItem(row, 1, new QTableWidgetItem(s.timestamp.toString("dd/MM/yyyy HH:mm")));
        m_salesTable->setItem(row, 2, new QTableWidgetItem(s.sellerName));
        m_salesTable->setItem(row, 3, new QTableWidgetItem(s.customerName));
        auto *products = new QTableWidgetItem(titles.join(", "));
        products->setToolTip(titles.join("\n"));
        m_salesTable->setItem(row, 4, products);
        auto *total = new QTableWidgetItem(QString("$%1").arg(s.total(), 0, 'f', 2));
        total->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_salesTable->setItem(row, 5, total);
        m_salesTable->setItem(row, 6, new QTableWidgetItem(paymentLabel(s.paymentMethod)));
    }
    // Un número de ticket exacto, o un solo resultado: ya queda elegido.
    if (m_shown.size() == 1 || (!text.isEmpty() && !m_shown.isEmpty() && QString::number(m_sales[m_shown.first()].id) == text))
        m_salesTable->selectRow(0);
    else showItems();
}

void SaleSearchDialog::showItems() {
    const int row = m_salesTable->currentRow();
    const bool picked = row >= 0 && row < m_shown.size() && !m_salesTable->selectedItems().isEmpty();
    m_useBtn->setEnabled(picked);
    const QVector<SaleItem> items = picked ? m_sales[m_shown[row]].items : QVector<SaleItem>();
    m_barBtn->setEnabled(std::any_of(items.cbegin(), items.cend(), [this](const SaleItem &it) { return m_restaurant || m_prepCategories.contains(it.category); }));
    m_itemsTable->setRowCount(0);
    if (!picked) return;
    for (const SaleItem &it : items) {
        if (!m_reprint && it.productId <= 0) continue; // "Varios" sin producto: no hay qué devolver al inventario
        const int r = m_itemsTable->rowCount();
        m_itemsTable->insertRow(r);
        auto *title = new QTableWidgetItem(it.title + (it.note.isEmpty() ? QString() : "   → " + it.note));
        if (!m_reprint) {
            title->setFlags(title->flags() | Qt::ItemIsUserCheckable);
            title->setCheckState(Qt::Unchecked);
        }
        title->setData(Qt::UserRole, it.productId);
        m_itemsTable->setItem(r, 0, title);
        m_itemsTable->setItem(r, 1, new QTableWidgetItem(QString::number(it.quantity, 'g', 6)));
        auto *paid = new QTableWidgetItem(QString("$%1").arg(it.subtotal(), 0, 'f', 2));
        paid->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_itemsTable->setItem(r, 2, paid);
    }
}

void SaleSearchDialog::accept() {
    const int row = m_salesTable->currentRow();
    if (row < 0 || row >= m_shown.size()) return;
    m_sale = m_sales[m_shown[row]];
    m_productIds.clear();
    for (int r = 0; r < m_itemsTable->rowCount(); ++r)
        if (m_itemsTable->item(r, 0)->checkState() == Qt::Checked) m_productIds.insert(m_itemsTable->item(r, 0)->data(Qt::UserRole).toInt());
    QDialog::accept();
}
