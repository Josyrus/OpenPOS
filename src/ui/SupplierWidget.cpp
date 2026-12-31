#include "include/SupplierWidget.h"
#include "include/Authorization.h"
#include "include/Theme.h"
#include "../database/include/ReportRepository.h"
#include "../database/include/StoreConfigRepository.h"
#include "../database/include/SupplierRepository.h"
#include "../services/include/SessionManager.h"
#include <QApplication>
#include <QClipboard>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

static constexpr int SoldDays = 30; // con lo vendido en estos días se calcula el pedido, como en Estadísticas al abrirla

void copyOrder(QPushButton *button, const QString &order) {
    QApplication::clipboard()->setText(order);
    button->setText(QObject::tr("restock_copied"));
    QTimer::singleShot(2000, button, [button] { button->setText(QObject::tr("restock_copy_order")); });
}

int restockDays() { return QSettings().value("stats/restockDays", 7).toInt(); }

SupplierWidget::SupplierWidget(QWidget *parent) : QWidget(parent) {
    // Como Clientes: formulario a la izquierda y tabla a la derecha.
    auto *mainLayout = new QHBoxLayout(this);
    auto *layout = new QVBoxLayout();
    mainLayout->addLayout(layout, 1);
    m_modeLabel = new QLabel();
    m_modeLabel->setObjectName("panelTitle");
    layout->addWidget(m_modeLabel);

    auto *form = new QFormLayout();
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(10);
    m_nameEdit = new QLineEdit();
    m_nameEdit->setMaxLength(100);
    m_phoneEdit = new QLineEdit();
    m_phoneEdit->setMaxLength(30);
    m_phoneEdit->setPlaceholderText(QObject::tr("customers_optional"));
    m_notesEdit = new QLineEdit();
    m_notesEdit->setMaxLength(300);
    m_notesEdit->setPlaceholderText(QObject::tr("suppliers_notes_hint"));
    form->addRow(QObject::tr("common_name_label"), m_nameEdit);
    form->addRow(QObject::tr("customers_phone"), m_phoneEdit);
    form->addRow(QObject::tr("suppliers_notes_label"), m_notesEdit);
    layout->addLayout(form);

    auto *btnRow = new QHBoxLayout();
    auto *newBtn = new QPushButton(Theme::icon("plus"), QObject::tr("common_new"));
    auto *deleteBtn = new QPushButton(Theme::icon("trash"), QObject::tr("common_delete"));
    Theme::makeDelete(deleteBtn, this);
    auto *saveBtn = new QPushButton(Theme::icon("device-floppy-w"), QObject::tr("suppliers_save"));
    saveBtn->setObjectName("primary");
    btnRow->addWidget(newBtn);
    btnRow->addStretch();
    btnRow->addWidget(deleteBtn);
    btnRow->addWidget(saveBtn);
    layout->addLayout(btnRow);
    m_orderBtn = new QPushButton(Theme::icon("file-text"), QObject::tr("restock_copy_order"));
    layout->addWidget(m_orderBtn);
    auto *hint = new QLabel(QObject::tr("suppliers_hint"));
    hint->setObjectName("hint");
    hint->setWordWrap(true);
    layout->addWidget(hint);
    layout->addStretch();

    m_table = new QTableWidget(0, 4);
    m_table->setHorizontalHeaderLabels({QObject::tr("common_name"), QObject::tr("common_phone"), QObject::tr("suppliers_notes"), QObject::tr("suppliers_products")});
    m_table->setAccessibleName(QObject::tr("suppliers_title"));
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    mainLayout->addWidget(m_table, 2);

    connect(newBtn, &QPushButton::clicked, this, &SupplierWidget::clearForm);
    connect(saveBtn, &QPushButton::clicked, this, &SupplierWidget::onSave);
    connect(deleteBtn, &QPushButton::clicked, this, &SupplierWidget::onDelete);
    connect(m_orderBtn, &QPushButton::clicked, this, &SupplierWidget::onCopyOrder);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        const int row = m_table->currentRow();
        if (row < 0 || row >= m_suppliers.size() || m_table->selectedItems().isEmpty()) return;
        const Supplier &s = m_suppliers[row];
        m_editingId = s.id;
        m_nameEdit->setText(s.name);
        m_phoneEdit->setText(s.phone);
        m_notesEdit->setText(s.notes);
        m_modeLabel->setText(QObject::tr("common_editing") + s.name);
    });
    clearForm();
}

void SupplierWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    m_orderBtn->setToolTip(QObject::tr("restock_copy_hint").arg(SoldDays).arg(restockDays()));
    refreshTable(); // en Productos u otra caja pudieron cambiar
}

void SupplierWidget::clearForm() {
    m_editingId = -1;
    for (QLineEdit *e : {m_nameEdit, m_phoneEdit, m_notesEdit}) e->clear();
    m_modeLabel->setText(QObject::tr("suppliers_new"));
    m_table->clearSelection();
    m_nameEdit->setFocus();
}

void SupplierWidget::refreshTable() {
    const QSignalBlocker block(m_table); // lo que se está escribiendo no se pisa
    m_suppliers = SupplierRepository::all();
    m_table->clearSelection();
    m_table->setRowCount(m_suppliers.size());
    for (int i = 0; i < m_suppliers.size(); ++i) {
        const Supplier &s = m_suppliers[i];
        const QStringList cells{s.name, s.phone, s.notes, QString::number(s.products)};
        for (int c = 0; c < cells.size(); ++c) {
            auto *item = new QTableWidgetItem(cells[c]);
            item->setToolTip(cells[c]);
            if (c == 3) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_table->setItem(i, c, item);
        }
        if (s.id == m_editingId) m_table->selectRow(i);
    }
}

void SupplierWidget::onSave() {
    if (!Authorization::request(this, Perm::Productos, QObject::tr("suppliers_save"))) return;
    Supplier s;
    s.id = m_editingId;
    s.name = m_nameEdit->text();
    s.phone = m_phoneEdit->text().trimmed();
    s.notes = m_notesEdit->text().trimmed();
    QString error;
    if (!SupplierRepository::save(s, &error)) return void(QMessageBox::warning(this, QObject::tr("common_check_data"), error));
    clearForm();
    refreshTable();
}

void SupplierWidget::onDelete() {
    if (m_editingId < 0 || !Authorization::request(this, Perm::Productos, QObject::tr("suppliers_delete"))) return;
    const auto s = std::find_if(m_suppliers.cbegin(), m_suppliers.cend(), [this](const Supplier &x) { return x.id == m_editingId; });
    if (s == m_suppliers.cend()
        || !Theme::confirmDelete(this, QObject::tr("suppliers_delete"), QObject::tr("suppliers_delete_question").arg(s->name).arg(s->products))) return;
    if (!SupplierRepository::remove(m_editingId, SessionManager::instance().currentUser()))
        QMessageBox::critical(this, QObject::tr("suppliers_delete"), QObject::tr("suppliers_could_not_save"));
    clearForm();
    refreshTable();
}

void SupplierWidget::onCopyOrder() {
    if (m_editingId < 0) return void(QMessageBox::information(this, QObject::tr("restock_copy_order"), QObject::tr("suppliers_choose")));
    const QDate today = QDate::currentDate();
    const QString order = ReportRepository::orderText(ReportRepository::restock(today.addDays(-SoldDays), today, restockDays()), m_editingId,
                                                      StoreConfigRepository::load().storeName);
    if (order.isEmpty()) return void(QMessageBox::information(this, QObject::tr("restock_copy_order"), QObject::tr("restock_nothing")));
    copyOrder(m_orderBtn, order);
}
