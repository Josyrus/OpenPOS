#include "include/Theme.h"
#include "include/CustomerWidget.h"
#include "../services/include/SessionManager.h"
#include "../database/include/CustomerRepository.h"
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

CustomerWidget::CustomerWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    auto *title = new QLabel("Clientes");
    QFont f = title->font(); f.setBold(true); f.setPointSize(13); title->setFont(f);
    layout->addWidget(title);

    m_modeLabel = new QLabel();
    m_modeLabel->setObjectName("panelTitle");
    layout->addWidget(m_modeLabel);

    auto *form = new QFormLayout();
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(10);
    m_numberEdit = new QLineEdit();
    m_numberEdit->setPlaceholderText("Se asigna al guardar");
    m_numberEdit->setReadOnly(true);
    m_numberEdit->setToolTip("Segundos UNIX del alta. Con él y los últimos 4 dígitos de su teléfono se identifica en el menú web");
    m_nameEdit = new QLineEdit();
    m_phoneEdit = new QLineEdit();
    m_phoneEdit->setPlaceholderText("Ej. 555 123 4567");
    m_emailEdit = new QLineEdit();
    m_emailEdit->setPlaceholderText("Opcional");
    m_rfcEdit = new QLineEdit();
    m_rfcEdit->setPlaceholderText("Opcional, para facturar");
    m_rfcEdit->setMaxLength(13);
    m_discountSpin = new QDoubleSpinBox();
    m_discountSpin->setRange(0, 100);
    m_discountSpin->setDecimals(1);
    m_discountSpin->setSuffix(" %");
    m_discountSpin->setToolTip("Se descuenta de cada producto del ticket al elegir a este cliente en Ventas");
    form->addRow("No. de cliente:", m_numberEdit);
    form->addRow("Nombre:", m_nameEdit);
    form->addRow("Teléfono:", m_phoneEdit);
    form->addRow("Correo:", m_emailEdit);
    form->addRow("RFC:", m_rfcEdit);
    form->addRow("Descuento:", m_discountSpin);
    layout->addLayout(form);

    auto *btnRow = new QHBoxLayout();
    auto *newBtn = new QPushButton(Theme::icon("plus"), "Nuevo");
    auto *saveBtn = new QPushButton(Theme::icon("device-floppy-w"), "Guardar cliente");
    saveBtn->setObjectName("primary");
    auto *deleteBtn = new QPushButton(Theme::icon("trash"), "Eliminar");
    btnRow->addWidget(newBtn);
    btnRow->addStretch();
    btnRow->addWidget(deleteBtn);
    btnRow->addWidget(saveBtn);
    layout->addLayout(btnRow);

    m_table = new QTableWidget(0, 6);
    m_table->setHorizontalHeaderLabels({"No.", "Nombre", "Teléfono", "Correo", "RFC", "Descuento"});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(m_table, 1);

    connect(newBtn, &QPushButton::clicked, this, &CustomerWidget::clearForm);
    connect(saveBtn, &QPushButton::clicked, this, &CustomerWidget::onSave);
    connect(deleteBtn, &QPushButton::clicked, this, &CustomerWidget::onDelete);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] {
        const int row = m_table->currentRow();
        if (row < 0 || row >= m_customers.size() || m_table->selectedItems().isEmpty()) return;
        const Customer &c = m_customers[row];
        m_editingId = c.id;
        m_numberEdit->setText(c.number);
        m_nameEdit->setText(c.name);
        m_phoneEdit->setText(c.phone);
        m_emailEdit->setText(c.email);
        m_rfcEdit->setText(c.rfc);
        m_discountSpin->setValue(c.discount);
        m_modeLabel->setText("Editando: " + c.name);
    });

    clearForm();
    refreshTable();
}

void CustomerWidget::clearForm() {
    m_editingId = -1;
    for (QLineEdit *e : {m_numberEdit, m_nameEdit, m_phoneEdit, m_emailEdit, m_rfcEdit}) e->clear();
    m_discountSpin->setValue(0);
    m_modeLabel->setText("Nuevo cliente");
    m_table->clearSelection();
    m_nameEdit->setFocus();
}

void CustomerWidget::onSave() {
    Customer c;
    c.id = m_editingId;
    c.number = m_numberEdit->text();
    c.name = m_nameEdit->text();
    c.phone = m_phoneEdit->text();
    c.email = m_emailEdit->text();
    c.rfc = m_rfcEdit->text();
    c.discount = m_discountSpin->value();
    const QString error = CustomerRepository::validate(c);
    if (!error.isEmpty()) {
        QMessageBox::warning(this, "Revisa los datos", error);
        return;
    }
    if (!CustomerRepository::save(c)) {
        QMessageBox::critical(this, "Error", "No se pudo guardar el cliente.");
        return;
    }
    refreshTable();
    clearForm();
}

void CustomerWidget::onDelete() {
    const int row = m_table->currentRow();
    if (row < 0 || row >= m_customers.size() || m_table->selectedItems().isEmpty()) return;
    const Customer c = m_customers[row];
    if (QMessageBox::question(this, "Eliminar cliente", QString("¿Eliminar a %1? No se puede deshacer.").arg(c.name))
        != QMessageBox::Yes)
        return;
    if (!CustomerRepository::remove(c.id, SessionManager::instance().currentUser())) QMessageBox::critical(this, "Error", "No se pudo eliminar el cliente.");
    refreshTable();
    clearForm();
}

void CustomerWidget::refreshTable() {
    m_customers = CustomerRepository::all();
    m_table->setRowCount(m_customers.size());
    for (int i = 0; i < m_customers.size(); ++i) {
        const Customer &c = m_customers[i];
        m_table->setItem(i, 0, new QTableWidgetItem(c.number));
        m_table->setItem(i, 1, new QTableWidgetItem(c.name));
        m_table->setItem(i, 2, new QTableWidgetItem(c.phone));
        m_table->setItem(i, 3, new QTableWidgetItem(c.email));
        m_table->setItem(i, 4, new QTableWidgetItem(c.rfc));
        m_table->setItem(i, 5, new QTableWidgetItem(QString::number(c.discount, 'g', 4) + " %"));
    }
}
