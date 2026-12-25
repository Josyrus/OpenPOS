#include "include/SaleSearchDialog.h"
#include "include/Theme.h"
#include "../database/include/SaleRepository.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QComboBox>
#include <QTableWidget>
#include <QHeaderView>
#include <QPushButton>
#include <QLabel>

QString SaleSearchDialog::paymentLabel(const QString &method) {
    if (method == "tarjeta") return QObject::tr("Tarjeta");
    if (method == "transferencia") return QObject::tr("Transferencia");
    if (method == "vales") return QObject::tr("Vales");
    if (method == "mixto") return QObject::tr("Mixto");
    return QObject::tr("Efectivo");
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
    setWindowTitle(reprint ? QObject::tr("Reimprimir ticket") : QObject::tr("Buscar venta"));
    resize(900, 620);
    auto *layout = new QVBoxLayout(this);

    auto *filters = new QHBoxLayout();
    m_searchEdit = new QLineEdit();
    m_searchEdit->setPlaceholderText(QObject::tr("No. de ticket, producto, vendedor o cliente…"));
    m_searchEdit->addAction(Theme::icon("search"), QLineEdit::LeadingPosition);
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setAccessibleName(QObject::tr("Buscar venta"));
    m_rangeCombo = new QComboBox();
    m_rangeCombo->setCursor(Qt::PointingHandCursor);
    m_rangeCombo->setAccessibleName(QObject::tr("Periodo"));
    m_rangeCombo->addItem(QObject::tr("Hoy"), 0);
    m_rangeCombo->addItem(QObject::tr("Últimos 7 días"), 6);
    m_rangeCombo->addItem(QObject::tr("Últimos 30 días"), 29);
    m_rangeCombo->addItem(QObject::tr("Últimos 90 días"), 89);
    m_rangeCombo->addItem(QObject::tr("Último año"), 364);
    m_rangeCombo->setCurrentIndex(2);
    filters->addWidget(m_searchEdit, 1);
    filters->addWidget(m_rangeCombo);
    layout->addLayout(filters);

    m_salesTable = table({QObject::tr("No."), QObject::tr("Fecha"), QObject::tr("Vendedor"), QObject::tr("Cliente"),
                          QObject::tr("Productos"), QObject::tr("Total"), QObject::tr("Pago")}, 4);
    m_salesTable->setAccessibleName(QObject::tr("Ventas"));
    layout->addWidget(m_salesTable, 3);

    auto *itemsTitle = new QLabel(reprint ? QObject::tr("Productos de la venta") : QObject::tr("Marca los productos que se devuelven:"));
    itemsTitle->setObjectName("hint");
    layout->addWidget(itemsTitle);
    m_itemsTable = table({QObject::tr("Producto"), QObject::tr("Cantidad"), QObject::tr("Pagado")}, 0);
    m_itemsTable->setAccessibleName(QObject::tr("Productos de la venta"));
    m_itemsTable->setObjectName("checkTable");
    layout->addWidget(m_itemsTable, 2);

    auto *buttons = new QHBoxLayout();
    buttons->addStretch();
    auto *cancel = new QPushButton(QObject::tr("Cancelar"));
    cancel->setCursor(Qt::PointingHandCursor);
    m_useBtn = new QPushButton(reprint ? QObject::tr("Reimprimir") : QObject::tr("Usar esta venta"));
    m_useBtn->setObjectName("primary");
    m_useBtn->setCursor(Qt::PointingHandCursor);
    m_useBtn->setDefault(true);
    m_useBtn->setEnabled(false);
    buttons->addWidget(cancel);
    buttons->addWidget(m_useBtn);
    layout->addLayout(buttons);

    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_useBtn, &QPushButton::clicked, this, &SaleSearchDialog::accept);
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
    m_itemsTable->setRowCount(0);
    if (!picked) return;
    for (const SaleItem &it : m_sales[m_shown[row]].items) {
        if (!m_reprint && it.productId <= 0) continue; // "Varios" sin producto: no hay qué devolver al inventario
        const int r = m_itemsTable->rowCount();
        m_itemsTable->insertRow(r);
        auto *title = new QTableWidgetItem(it.title);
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
